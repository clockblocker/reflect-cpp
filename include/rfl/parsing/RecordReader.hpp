#ifndef RFL_PARSING_RECORDREADER_HPP_
#define RFL_PARSING_RECORDREADER_HPP_

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/no_extra_fields_v.hpp"
#include "../wire.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "cold_errors.hpp"
#include "detail/DuplicateKeySet.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "to_single_error_message.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

// Linear key comparison with inline word-eq beats hash-table setup & `.rodata`
// index emission for small records (N <= 8); N >= 9 uses StaticIndexView.
inline constexpr std::size_t kRecordLookupThreshold = 9U;

template <std::size_t N>
inline constexpr std::size_t kRecordMaskWords = (N + 63U) / 64U;

template <std::size_t N>
struct StaticRecordMasks {
  static constexpr std::size_t kWords = kRecordMaskWords<N>;
  std::array<std::uint64_t, kWords> convert{};
  std::array<std::uint64_t, kWords> finish{};
};

/// Inline primitive leaf dispatch tag packed into `RecordReader::Field`'s
/// existing trailing padding (0-byte struct growth). Uses lowercase enumerator
/// names to avoid Linux X11 (`None`, `Bool`) macro collisions across all
/// formats. Keeps dispatch inside the single shared D3 `RecordReader` executor
/// while eliminating indirect `f.convert(...)` calls on plain primitives.
enum class FastLeafKind : std::uint8_t {
  none = 0,
  boolean,
  i8,
  i16,
  i32,
  i64,
  u8,
  u16,
  u32,
  u64,
  f32,
  f64,
  string,
  empty_vec,
  null_ptr,
  i64_arr2,
};

namespace record_reader_detail {
static_assert(static_cast<std::size_t>(FastLeafKind::i16) ==
                  static_cast<std::size_t>(FastLeafKind::i8) + 1U &&
              static_cast<std::size_t>(FastLeafKind::i32) ==
                  static_cast<std::size_t>(FastLeafKind::i8) + 2U &&
              static_cast<std::size_t>(FastLeafKind::i64) ==
                  static_cast<std::size_t>(FastLeafKind::i8) + 3U &&
              static_cast<std::size_t>(FastLeafKind::u8) ==
                  static_cast<std::size_t>(FastLeafKind::i8) + 4U &&
              static_cast<std::size_t>(FastLeafKind::u16) ==
                  static_cast<std::size_t>(FastLeafKind::i8) + 5U &&
              static_cast<std::size_t>(FastLeafKind::u32) ==
                  static_cast<std::size_t>(FastLeafKind::i8) + 6U &&
              static_cast<std::size_t>(FastLeafKind::u64) ==
                  static_cast<std::size_t>(FastLeafKind::i8) + 7U,
              "kFastIntMaxPos requires contiguous FastLeafKind i8..u64.");

// Hidden inline bounds table (no GOT indirection under -fPIC, ODR-clean)
// indexed by
// `static_cast<std::size_t>(kind) - static_cast<std::size_t>(FastLeafKind::i8)`.
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32) && \
    !defined(__CYGWIN__)
[[gnu::visibility("hidden")]]
#endif
inline constexpr std::uint64_t kFastIntMaxPos[8] = {
    static_cast<std::uint64_t>((std::numeric_limits<std::int8_t>::max)()),
    static_cast<std::uint64_t>((std::numeric_limits<std::int16_t>::max)()),
    static_cast<std::uint64_t>((std::numeric_limits<std::int32_t>::max)()),
    static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()),
    static_cast<std::uint64_t>((std::numeric_limits<std::uint8_t>::max)()),
    static_cast<std::uint64_t>((std::numeric_limits<std::uint16_t>::max)()),
    static_cast<std::uint64_t>((std::numeric_limits<std::uint32_t>::max)()),
    (std::numeric_limits<std::uint64_t>::max)(),
};
}  // namespace record_reader_detail

/// Wrapper modifier for `FastLeafKind`, packed into `RecordReader::Field`'s
/// remaining trailing padding bytes (0-byte struct growth).
enum class FastLeafWrap : std::uint8_t {
  bare = 0,
  optional = 1,
};

consteval bool is_clean_quoted_key(const std::string_view s) noexcept {
  for (const char c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20U || u >= 0x7FU || u == '"' || u == '\\') return false;
  }
  return true;
}

template <class Field, std::size_t N>
consteval StaticRecordMasks<N> make_record_masks(
    const std::array<Field, N>& fields) noexcept {
  StaticRecordMasks<N> masks{};
  for (std::size_t i = 0; i < N; ++i) {
    const std::uint64_t bit = std::uint64_t{1} << (i & 63U);
    if (fields[i].convert != nullptr ||
        fields[i].fast_leaf != FastLeafKind::none) {
      masks.convert[i >> 6] |= bit;
    }
    if (fields[i].required || fields[i].initialize != nullptr) {
      masks.finish[i >> 6] |= bit;
    }
  }
  return masks;
}

template <class Field, std::size_t N>
consteval std::array<std::string_view, N> extract_field_names(
    const std::array<Field, N>& fields) noexcept {
  std::array<std::string_view, N> names{};
  for (std::size_t i = 0; i < N; ++i) {
    names[i] = fields[i].name;
  }
  return names;
}

/// Pure-`.rodata` C++20 index materializer so `RecordReader::Table` can store a
/// `static constexpr const StaticIndexView*` with zero runtime init guard.
template <bool Positional, std::size_t ExtraIndex, auto& Fields,
          bool Active =
              (!Positional && Fields.size() >= kRecordLookupThreshold)>
struct RecordIndexHolder {
  static constexpr const internal::StaticIndexView* kViewPtr = nullptr;
};

template <bool Positional, std::size_t ExtraIndex, auto& Fields>
struct RecordIndexHolder<Positional, ExtraIndex, Fields, true> {
  static constexpr std::size_t kN = Fields.size();
  using PlanT = internal::StaticIndexPlan<kN, kRecordLookupThreshold>;
  static constexpr auto kPlan =
      PlanT::build_record(extract_field_names(Fields), ExtraIndex);
  static constexpr bool kMaterialize =
      kPlan.strategy != internal::NameIndexStrategy::empty &&
      kPlan.strategy != internal::NameIndexStrategy::linear;

  template <bool Mat, class Dummy = void>
  struct Impl {
    static constexpr const internal::StaticIndexView* kPtr = nullptr;
  };
  template <class Dummy>
  struct Impl<true, Dummy> {
    static constexpr auto kStorage =
        internal::materialize_static_index<kN, kPlan.active, PlanT::kTableCap,
                                           kPlan.strategy>(kPlan);
    static constexpr auto kView = kStorage.view();
    static constexpr const internal::StaticIndexView* kPtr = &kView;
  };
  static constexpr const internal::StaticIndexView* kViewPtr =
      Impl<kMaterialize>::kPtr;
};

/// Shared pure-`.rodata` index materialization helper used by BOTH
/// `RecordSlots` and `ViewReader`, avoiding any duplicate index build blocks.
template <bool Positional, std::size_t ExtraIndex, auto& Fields>
const internal::StaticIndexView* record_index_view() noexcept {
  return RecordIndexHolder<Positional, ExtraIndex, Fields>::kViewPtr;
}

// Keep dispatch, presence bitsets and diagnostics shared across DTOs and
// formats. Only the storage address, conversion and initialization operations
// depend on a particular member.
template <class R, class P>
struct RecordReader {
  using Input = typename R::InputVarType;
  static constexpr std::uint32_t kNotFound = internal::StaticIndexView::kNotFound;
  static constexpr std::size_t kSkipField =
      (std::numeric_limits<std::size_t>::max)();
  static constexpr bool no_duplicate_keys = internal::no_duplicate_keys_v<P>;
  static constexpr bool handles_duplicate_keys = true;
  static_assert(!no_duplicate_keys ||
                    internal::reader_supports_no_duplicate_keys_v<R>,
                "rfl::NoDuplicateKeys is not supported by this reader.");

  struct Field {
    using Read = bool (*)(const R&, const Input&, void*, std::string_view,
                          std::optional<Error>&);
    std::string_view name;
    Read convert;
    void (*initialize)(void*);
    bool required;
    bool extra;
    FastLeafKind fast_leaf = FastLeafKind::none;
    bool clean_key = false;
    bool live_leaf = false;
    FastLeafWrap leaf_wrap = FastLeafWrap::bare;
    bool pure_init = false;
  };
  static_assert(sizeof(void*) != 8U || sizeof(Field) == 40U,
                "FastLeafWrap must pack into RecordReader::Field's existing "
                "trailing padding (40 B on 64-bit).");
  static_assert(sizeof(void*) != 4U || sizeof(Field) == 24U,
                "FastLeafWrap must pack into RecordReader::Field's existing "
                "trailing padding (24 B on 32-bit).");

  struct Masks {
    std::span<const std::uint64_t> convert;
    std::span<const std::uint64_t> finish;
  };

  /// Immutable per-(T, P, R, W) `.rodata` descriptor passed as a single
  /// register pointer into `read_record_erased` (eliminates 10 stack/register
  /// arguments at every DTO call site).
  struct Table {
    const Field* fields = nullptr;
    std::size_t field_count = 0U;
    const std::uint64_t* convert_masks = nullptr;
    const std::uint64_t* finish_masks = nullptr;
    std::size_t mask_words = 0U;
    const internal::StaticIndexView* index_view = nullptr;
    std::size_t extra_index = 0U;
    bool (*remember_extra)(void*, std::string_view) = nullptr;
    const char* quoted_blob = nullptr;
    const std::uint32_t* quoted_offsets = nullptr;
  };

  const R& reader;
  std::span<const Field> fields;
  std::span<void*> targets;
  Masks masks;
  std::span<std::uint64_t> seen;
  std::span<std::uint64_t> written;
  const internal::StaticIndexView* index_view = nullptr;
  std::size_t extra_index = 0;
  void* extras = nullptr;
  bool (*remember_extra)(void*, std::string_view) = nullptr;
  bool positional = false;
  const char* quoted_blob = nullptr;
  const std::uint32_t* quoted_offsets = nullptr;
  std::uint8_t* next_order = nullptr;
  mutable FieldErrors<P> errors{};
  mutable std::optional<Error> pending_error{};
  mutable std::size_t position = 0;
  mutable std::size_t hint = 0;
  struct EmptyUnknownKeyTracker {};
  struct LazyUnknownKeyTracker {
    std::optional<detail::DuplicateKeySet> set{};
  };
  [[no_unique_address]] mutable std::conditional_t<
      no_duplicate_keys, LazyUnknownKeyTracker, EmptyUnknownKeyTracker>
      unknown_keys{};

  enum class ClaimStatus : std::uint8_t {
    target = 0,
    duplicate = 1,
    skip = 2,
    extra = 3,
  };

  /// Single authoritative D3 declared-field claim shared by both
  /// `read_object_direct` and `accept_impl`. Marks `seen` exactly once before
  /// conversion so slow retries never re-claim the field.
  RFL_ALWAYS_INLINE ClaimStatus claim(const std::size_t i,
                                      const std::string_view name) const {
    const Field& f = fields[i];
    const std::size_t word = i >> 6U;
    const std::uint64_t bit = std::uint64_t{1} << (i & 63U);
    if (f.extra) [[unlikely]] {
      seen[word] |= bit;
      return f.convert ? ClaimStatus::extra : ClaimStatus::skip;
    }
    if ((seen[word] & bit) != 0U) [[unlikely]] {
      on_declared_duplicate(name);
      return ClaimStatus::duplicate;
    }
    seen[word] |= bit;
    if (!f.convert) [[unlikely]] {
      return ClaimStatus::skip;
    }
    return ClaimStatus::target;
  }

  RFL_ALWAYS_INLINE void on_declared_duplicate(std::string_view name) const {
    if constexpr (no_duplicate_keys) {
      report_duplicate_key(name);
    }
  }

  RFL_ALWAYS_INLINE bool stopped() const noexcept {
    return should_stop_on_field_error<P>(errors);
  }

  void add_error(Error&& err) const { errors.emplace_back(std::move(err)); }

  RFL_ALWAYS_INLINE bool has_errors() const noexcept {
    if constexpr (internal::fail_fast_v<P>) {
      return errors.should_stop();
    } else {
      return !errors.empty();
    }
  }

  RFL_ALWAYS_INLINE bool is_seen(const std::size_t i) const noexcept {
    return (seen[i >> 6] & (std::uint64_t{1} << (i & 63U))) != 0U;
  }

  RFL_ALWAYS_INLINE void mark_seen(const std::size_t i) const noexcept {
    seen[i >> 6] |= (std::uint64_t{1} << (i & 63U));
  }

  RFL_ALWAYS_INLINE bool is_written(const std::size_t i) const noexcept {
    return !written.empty() &&
           (written[i >> 6] & (std::uint64_t{1} << (i & 63U))) != 0U;
  }

  RFL_ALWAYS_INLINE void mark_written(const std::size_t i) const noexcept {
    if (!written.empty()) {
      written[i >> 6] |= (std::uint64_t{1} << (i & 63U));
    }
  }

  /// Resolves an incoming key via ordered-cursor hit first, falling back to
  /// `find_field_slow`. Returns the field index (`0..fields.size()-1`,
  /// including `extra_index` on first unseen extra key) or `kSkipField`.
  RFL_ALWAYS_INLINE std::size_t resolve_name(
      const std::string_view name) const {
    const std::size_t h = hint;
    if (h < fields.size() && h != extra_index &&
        internal::name_index_detail::key_eq(fields[h].name, name)) [[likely]] {
      return h;
    }
    return find_field_slow(name);
  }

  std::size_t find_field_slow(const std::string_view name) const {
    if (index_view != nullptr) {
      const std::uint32_t idx = internal::lookup_static_index<false>(
          *index_view, name,
          [this](const std::uint32_t i) noexcept -> std::string_view {
            return fields[i].name;
          });
      if (idx != kNotFound) {
        return static_cast<std::size_t>(idx);
      }
    } else {
      const std::size_t count = fields.size();
      const Field* const ptr = fields.data();
      for (std::size_t i = 0; i < count; ++i) {
        if (i != extra_index &&
            internal::name_index_detail::key_eq(ptr[i].name, name)) {
          return i;
        }
      }
    }
    if (extra_index < fields.size() && fields[extra_index].extra) {
      if (remember_extra(extras, name)) return extra_index;
      if constexpr (no_duplicate_keys) {
        report_duplicate_key(name);
      }
      return kSkipField;
    }
    if constexpr (no_duplicate_keys) {
      if (!remember_unknown_key(name)) {
        report_duplicate_key(name);
        return kSkipField;
      }
    }
    if constexpr (internal::no_extra_fields_v<P>) {
      report_unused_field(name);
    }
    return kSkipField;
  }

  // First decoded occurrence wins, even if conversion failed or was skipped.
  // Never send a repeated declared name to the extras collector.
  RFL_ALWAYS_INLINE void read(std::string_view name, const Input& value) const {
    if (stopped()) [[unlikely]] return;
    const std::size_t idx = resolve_name(name);
    if (idx != kSkipField) [[likely]] {
      accept(idx, name, value);
    }
  }

  template <bool ResetOnFail, class WrapT, class FillFn>
  RFL_ALWAYS_INLINE static bool write_wrapped_string_with(
      WrapT* const w, const bool live, FillFn&& fill) {
    if (live && w->has_value()) {
      if (!fill(**w)) [[unlikely]] {
        if constexpr (ResetOnFail) w->reset();
        return false;
      }
      return true;
    }
    std::string tmp;
    if (!fill(tmp)) [[unlikely]] return false;
    if (live) {
      w->emplace(std::move(tmp));
    } else {
      std::construct_at(w, std::in_place, std::move(tmp));
    }
    return true;
  }

  template <bool ResetOnFail = false, class FillFn>
  RFL_ALWAYS_INLINE static bool write_string_leaf_with(
      void* const target, const bool live, const FastLeafWrap wrap,
      FillFn&& fill) {
    if (wrap == FastLeafWrap::bare) [[likely]] {
      auto* const dst = static_cast<std::string*>(target);
      if (live) {
        return fill(*dst);
      }
      ::new (dst) std::string();
      struct DestroyOnFail {
        std::string* ptr;
        bool armed = true;
        ~DestroyOnFail() noexcept {
          if (armed) std::destroy_at(ptr);
        }
      } guard{dst};
      if (!fill(*dst)) [[unlikely]] return false;
      guard.armed = false;
      return true;
    }
    return write_wrapped_string_with<ResetOnFail>(
        static_cast<std::optional<std::string>*>(target), live,
        std::forward<FillFn>(fill));
  }

  template <class Cursor>
#if defined(_MSC_VER)
  __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
  __attribute__((noinline))
#endif
  void accept_claimed_escaped_string_from_cursor(
      const std::size_t idx, [[maybe_unused]] const std::string_view name,
      Cursor& cursor, const char* const first_bs) const {
    const auto& f = fields[idx];
    const std::size_t word = idx >> 6U;
    const std::uint64_t bit = std::uint64_t{1} << (idx & 63U);
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      const bool ok = write_string_leaf_with(
          targets[idx], f.live_leaf, f.leaf_wrap, [&](std::string& dst) {
            cursor.consume_escaped_string_into(first_bs, dst);
            return !cursor_has_syntax_error(cursor);
          });
      if (ok && !written.empty()) written[word] |= bit;
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      report_exception(idx, name, e.what());
    } catch (...) {
      report_unknown_exception(idx, name);
    }
#endif
  }

  template <class Cursor>
  RFL_ALWAYS_INLINE static bool cursor_has_syntax_error(
      const Cursor& cursor) noexcept {
    if constexpr (requires(const Cursor& c) {
                    { c.has_syntax_error() } -> std::convertible_to<bool>;
                  }) {
      return static_cast<bool>(cursor.has_syntax_error());
    } else {
      return false;
    }
  }

  template <class Cursor>
  RFL_ALWAYS_INLINE static void note_cursor_fast_leaf(Cursor& cursor) noexcept {
    if constexpr (requires(Cursor& c) { c.note_fast_leaf_commit(); }) {
      cursor.note_fast_leaf_commit();
    }
  }

  template <class Cursor>
  RFL_ALWAYS_INLINE static void note_cursor_fast_decline(
      Cursor& cursor) noexcept {
    if constexpr (requires(Cursor& c) { c.note_fast_decline(); }) {
      cursor.note_fast_decline();
    }
  }

  template <class Cursor>
#if defined(_MSC_VER)
  __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
  __attribute__((noinline))
#endif
  void convert_claimed_from_cursor(const std::size_t idx,
                                   const std::string_view name,
                                   Cursor& cursor) const {
    Input item;
    if constexpr (requires(Cursor& c, Input& tok) {
                    c.begin_value_token_stream(tok);
                    c.end_value_token_stream(tok);
                  }) {
      cursor.begin_value_token_stream(item);
      convert_claimed(idx, name, item);
      cursor.end_value_token_stream(item);
    } else if constexpr (requires(Cursor& c, Input& tok) {
                           c.begin_value_token(tok);
                           c.end_value_token(tok);
                         }) {
      cursor.begin_value_token(item);
      convert_claimed(idx, name, item);
      cursor.end_value_token(item);
    } else {
      cursor.read_value_fast(item);
      convert_claimed(idx, name, item);
    }
  }

  template <class Cursor>
  RFL_COLD void convert_claimed_from_cursor_slow(const std::size_t idx,
                                                 const std::string_view name,
                                                 Cursor& cursor) const {
    Input item;
    if constexpr (requires(Cursor& c, Input& tok) {
                    c.begin_value_token_stream(tok);
                    c.end_value_token_stream(tok);
                  }) {
      cursor.begin_value_token_stream(item);
      convert_claimed(idx, name, item);
      cursor.end_value_token_stream(item);
    } else if constexpr (requires(Cursor& c, Input& tok) {
                           c.begin_value_token(tok);
                           c.end_value_token(tok);
                         }) {
      cursor.begin_value_token(item);
      convert_claimed(idx, name, item);
      cursor.end_value_token(item);
    } else {
      cursor.read_value_fast(item);
      convert_claimed(idx, name, item);
    }
  }

  template <class Cursor>
  RFL_COLD void accept_claimed_extra_from_cursor(const std::size_t idx,
                                                 const std::string_view name,
                                                 Cursor& cursor) const {
    Input item;
    if constexpr (requires(Cursor& c, Input& tok) {
                    c.begin_value_token_stream(tok);
                    c.end_value_token_stream(tok);
                  }) {
      cursor.begin_value_token_stream(item);
      accept_extra(idx, fields[idx], targets[idx], name, item);
      cursor.end_value_token_stream(item);
    } else if constexpr (requires(Cursor& c, Input& tok) {
                           c.begin_value_token(tok);
                           c.end_value_token(tok);
                         }) {
      cursor.begin_value_token(item);
      accept_extra(idx, fields[idx], targets[idx], name, item);
      cursor.end_value_token(item);
    } else {
      cursor.read_value_fast(item);
      accept_extra(idx, fields[idx], targets[idx], name, item);
    }
  }

  template <class T>
  RFL_ALWAYS_INLINE static void store_scalar_leaf(
      void* const target, const T val, const bool live,
      const FastLeafWrap wrap) noexcept {
    if (wrap == FastLeafWrap::bare) [[likely]] {
      if (live) {
        *static_cast<T*>(target) = val;
      } else {
        std::construct_at(static_cast<T*>(target), val);
      }
    } else {
      auto* const opt = static_cast<std::optional<T>*>(target);
      if (live) {
        opt->emplace(val);
      } else {
        std::construct_at(opt, std::in_place, val);
      }
    }
  }

  template <bool BareOnly>
  RFL_ALWAYS_INLINE static void store_int_bits(
      const FastLeafKind kind, void* const target, const std::uint64_t bits,
      const bool live, const FastLeafWrap wrap) noexcept {
    const FastLeafWrap eff_wrap = BareOnly ? FastLeafWrap::bare : wrap;
    switch (kind) {
      case FastLeafKind::i8:
        store_scalar_leaf<std::int8_t>(target, static_cast<std::int8_t>(bits),
                                       live, eff_wrap);
        break;
      case FastLeafKind::i16:
        store_scalar_leaf<std::int16_t>(
            target, static_cast<std::int16_t>(bits), live, eff_wrap);
        break;
      case FastLeafKind::i32:
        store_scalar_leaf<std::int32_t>(
            target, static_cast<std::int32_t>(bits), live, eff_wrap);
        break;
      case FastLeafKind::i64:
        store_scalar_leaf<std::int64_t>(
            target, static_cast<std::int64_t>(bits), live, eff_wrap);
        break;
      case FastLeafKind::u8:
        store_scalar_leaf<std::uint8_t>(
            target, static_cast<std::uint8_t>(bits), live, eff_wrap);
        break;
      case FastLeafKind::u16:
        store_scalar_leaf<std::uint16_t>(
            target, static_cast<std::uint16_t>(bits), live, eff_wrap);
        break;
      case FastLeafKind::u32:
        store_scalar_leaf<std::uint32_t>(
            target, static_cast<std::uint32_t>(bits), live, eff_wrap);
        break;
      case FastLeafKind::u64:
        store_scalar_leaf<std::uint64_t>(target, bits, live, eff_wrap);
        break;
      default:
        break;
    }
  }

  template <class Cursor>
  RFL_ALWAYS_INLINE static bool try_consume_int_kind_raw(
      Cursor& cursor, const FastLeafKind kind, void* const target,
      const bool live, const FastLeafWrap wrap, const char*& next_p) noexcept {
    const std::size_t ki =
        static_cast<std::size_t>(kind) -
        static_cast<std::size_t>(FastLeafKind::i8);
    const bool is_signed = (ki < 4U);
    bool neg = false;
    std::uint64_t mag = 0U;
    if (!cursor.try_consume_int_digits(is_signed, neg, mag, next_p)) {
      return false;
    }
    const std::uint64_t max_mag =
        record_reader_detail::kFastIntMaxPos[ki] +
        static_cast<std::uint64_t>(neg);
    if (mag > max_mag) [[unlikely]] {
      return false;
    }
    const std::uint64_t bits = neg ? (0ULL - mag) : mag;
    if (wrap == FastLeafWrap::bare) [[likely]] {
      store_int_bits<true>(kind, target, bits, live, FastLeafWrap::bare);
    } else {
      store_wrapped_int_leaf(kind, target, bits, live, wrap);
    }
    return true;
  }

#if defined(_MSC_VER)
  __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
  __attribute__((noinline))
#endif
  static void store_wrapped_int_leaf(const FastLeafKind kind,
                                     void* const target,
                                     const std::uint64_t bits, const bool live,
                                     const FastLeafWrap wrap) noexcept {
    store_int_bits<false>(kind, target, bits, live, wrap);
  }

 private:
  template <class WrapT>
  RFL_ALWAYS_INLINE static void store_clean_wrapped_sv(
      WrapT* const w, const std::string_view sv, const bool live) {
    if (!live) {
      ::new (w) WrapT(std::in_place, sv.data(), sv.size());
    } else if (w->has_value()) {
      (**w).assign(sv.data(), sv.size());
    } else {
      w->emplace(sv.data(), sv.size());
    }
  }

#if defined(_MSC_VER)
  __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
  __attribute__((noinline))
#endif
  static void store_clean_string_slow(void* const target,
                                      const std::string_view sv,
                                      const bool live,
                                      const FastLeafWrap wrap) {
    if (wrap == FastLeafWrap::bare) {
      if (!live) {
        ::new (target) std::string(sv.data(), sv.size());
      } else {
        static_cast<std::string*>(target)->assign(sv.data(), sv.size());
      }
    } else {
      store_clean_wrapped_sv(static_cast<std::optional<std::string>*>(target),
                             sv, live);
    }
  }

 public:
  /// Fused predicted-key + direct-leaf streaming object loop. Loops internally
  /// so callers invoke one width-erased call per object instead of one per
  /// field. Hot leaf kinds (`string`, `boolean`, `i64`) bypass the indirect
  /// jump table and converge all non-string commits onto one `commit_fast_value`
  /// site to stay compact in L1i and `.text`.
  template <class Cursor>
    requires requires(Cursor& c, Input& tok, std::string_view& k, bool& b,
                      std::int64_t& i64, bool& neg, std::uint64_t& mag,
                      const char*& next_p, float& f32, double& f64,
                      std::string_view& sv) {
      { c.has_more() } -> std::convertible_to<bool>;
      { c.try_match_key_fast(k) } -> std::convertible_to<bool>;
      { c.next_key_fast(k) } -> std::convertible_to<bool>;
      c.read_value_fast(tok);
      c.skip_value_fast();
      { c.try_consume_bool_raw(b, next_p) } -> std::convertible_to<bool>;
      { c.try_consume_i64_raw(i64, next_p) } -> std::convertible_to<bool>;
      { c.try_consume_int_digits(true, neg, mag, next_p) }
          -> std::convertible_to<bool>;
      { c.try_consume_float_raw(true, f32, f64, next_p) }
          -> std::convertible_to<bool>;
      { c.try_consume_clean_string_view(sv) } -> std::convertible_to<bool>;
      c.commit_fast_value(next_p);
    }
  inline void read_object_direct(Cursor& cursor) const {
    constexpr bool kHasStreamMethods = requires(
        Cursor& c, const char* qp, std::size_t ql, std::string_view& k,
        std::string_view& sv, const char*& bs, bool& b, const char*& np,
        std::int64_t (&arr2)[2]) {
      { c.has_more_stream() } -> std::convertible_to<bool>;
      { c.try_match_quoted_key_stream(qp, ql) } -> std::convertible_to<bool>;
      { c.next_key_stream(k) } -> std::convertible_to<bool>;
      { c.try_consume_clean_string_view_stream(sv, bs) }
          -> std::convertible_to<bool>;
      { c.try_consume_null_raw_stream(np) } -> std::convertible_to<bool>;
      { c.try_consume_bool_raw_stream(b, np) } -> std::convertible_to<bool>;
      { c.try_consume_empty_array_raw_stream(np) }
          -> std::convertible_to<bool>;
      { c.try_consume_i64_arr2_raw_stream(arr2, np) }
          -> std::convertible_to<bool>;
      c.commit_fast_value_stream(np);
    };
    const Field* const fptr = fields.data();
    const std::size_t fcount = fields.size();
    void* const* const tptr = targets.data();
    std::uint64_t* const wptr = written.empty() ? nullptr : written.data();
    const std::size_t extra_idx = extra_index;
    const char* const qblob = quoted_blob;
    const std::uint32_t* const qoffs = quoted_offsets;
    std::uint8_t* const norder = next_order;
    std::size_t prev_slot = fcount;
    std::uint8_t miss_streak = 0U;
    std::size_t h = (norder != nullptr && norder[fcount] < fcount)
                        ? static_cast<std::size_t>(norder[fcount])
                        : hint;

    auto loop_has_more = [&]() noexcept -> bool {
      if constexpr (kHasStreamMethods) {
        return cursor.has_more_stream();
      } else {
        return cursor.has_more();
      }
    };

    while (loop_has_more()) {
      std::size_t idx = kSkipField;
      std::string_view key_name;
      bool matched = false;
      if (miss_streak < 4U && h < fcount) {
        if constexpr (kHasStreamMethods) {
          if (qblob != nullptr && qoffs != nullptr) [[likely]] {
            const std::uint32_t qoff = qoffs[h];
            const std::uint32_t qlen = qoffs[h + 1U] - qoff;
            if (qlen != 0U &&
                cursor.try_match_quoted_key_stream(qblob + qoff, qlen))
                [[likely]] {
              matched = true;
            }
          } else if (h != extra_idx && fptr[h].clean_key &&
                     cursor.try_match_key_fast(fptr[h].name)) [[likely]] {
            matched = true;
          }
        } else if (h != extra_idx && fptr[h].clean_key) {
          if constexpr (requires(Cursor& c, const char* qp, std::size_t ql) {
                          {
                            c.try_match_quoted_key(qp, ql)
                          } -> std::convertible_to<bool>;
                        }) {
            if (qblob != nullptr && qoffs != nullptr) {
              const std::uint32_t qoff = qoffs[h];
              const std::uint32_t qlen = qoffs[h + 1U] - qoff;
              if (qlen != 0U &&
                  cursor.try_match_quoted_key(qblob + qoff, qlen)) [[likely]] {
                matched = true;
              }
            } else if (cursor.try_match_key_fast(fptr[h].name)) [[likely]] {
              matched = true;
            }
          } else if (cursor.try_match_key_fast(fptr[h].name)) [[likely]] {
            matched = true;
          }
        }
      }
      if (matched) [[likely]] {
        idx = h;
        key_name = fptr[h].name;
        miss_streak = 0U;
      } else {
        std::string_view parsed_name;
        const bool got_key = [&]() {
          if constexpr (kHasStreamMethods) {
            return cursor.next_key_stream(parsed_name);
          } else {
            return cursor.next_key_fast(parsed_name);
          }
        }();
        if (!got_key) break;
        if (h < fcount && h != extra_idx &&
            internal::name_index_detail::key_eq(fptr[h].name, parsed_name)) {
          idx = h;
        } else {
          idx = find_field_slow(parsed_name);
        }
        if (idx == kSkipField) [[unlikely]] {
          cursor.skip_value_fast();
          if (stopped()) [[unlikely]] break;
          if constexpr (!kHasStreamMethods) {
            if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
          }
          continue;
        }
        if (norder != nullptr && idx != extra_idx && idx != prev_slot) {
          norder[prev_slot] = static_cast<std::uint8_t>(idx);
        }
        if (idx == h) {
          miss_streak = 0U;
        } else if (miss_streak < 4U) {
          ++miss_streak;
        }
        key_name = (idx == extra_idx) ? parsed_name : fptr[idx].name;
      }

      if (norder != nullptr && idx != extra_idx) {
        prev_slot = idx;
        h = static_cast<std::size_t>(norder[idx]);
      } else {
        h = idx + 1U;
      }
      const ClaimStatus cs = claim(idx, key_name);
      if (cs == ClaimStatus::duplicate || cs == ClaimStatus::skip) [[unlikely]] {
        cursor.skip_value_fast();
        if (stopped()) [[unlikely]] break;
        if constexpr (!kHasStreamMethods) {
          if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
        }
        continue;
      }
      if (cs == ClaimStatus::extra) [[unlikely]] {
        accept_claimed_extra_from_cursor(idx, key_name, cursor);
        if (stopped()) [[unlikely]] break;
        if constexpr (!kHasStreamMethods) {
          if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
        }
        continue;
      }

      const Field& f = fptr[idx];
      if constexpr (kHasPullBasicInto) {
        const FastLeafKind kind = f.fast_leaf;
        if (kind != FastLeafKind::none) [[likely]] {
          const std::size_t word = idx >> 6U;
          const std::uint64_t bit = std::uint64_t{1} << (idx & 63U);
          void* const target = tptr[idx];
          const bool live = f.live_leaf;
          const FastLeafWrap wrap = f.leaf_wrap;
          [[maybe_unused]] constexpr bool kHasTryNullRaw =
              requires(Cursor& c, const char*& np) {
                { c.try_consume_null_raw(np) } -> std::convertible_to<bool>;
              };
          auto try_null_raw = [&](const char*& np) noexcept -> bool {
            if constexpr (kHasStreamMethods) {
              return cursor.try_consume_null_raw_stream(np);
            } else if constexpr (kHasTryNullRaw) {
              return cursor.try_consume_null_raw(np);
            } else {
              (void)np;
              return false;
            }
          };
          const char* next_p = nullptr;
          bool ok = false;
          if (kind == FastLeafKind::string) [[likely]] {
            [[maybe_unused]] constexpr bool kHasEscapedFastPath =
                requires(Cursor& c, std::string_view& out_sv, const char*& bs,
                         std::string& dst) {
                  {
                    c.try_consume_clean_string_view(out_sv, bs)
                  } -> std::convertible_to<bool>;
                  c.consume_escaped_string_into(bs, dst);
                };
            if (wrap == FastLeafWrap::optional && try_null_raw(next_p)) {
              auto* const opt =
                  static_cast<std::optional<std::string>*>(target);
              if (live) {
                if (opt->has_value()) opt->reset();
              } else {
                std::construct_at(opt);
              }
              ok = true;
            } else {
              std::string_view sv;
              const char* first_bs = nullptr;
              bool got_clean = false;
              if constexpr (kHasStreamMethods) {
                got_clean =
                    cursor.try_consume_clean_string_view_stream(sv, first_bs);
              } else if constexpr (kHasEscapedFastPath) {
                got_clean = cursor.try_consume_clean_string_view(sv, first_bs);
              } else {
                got_clean = cursor.try_consume_clean_string_view(sv);
              }
              if (got_clean) [[likely]] {
#if RFL_HAS_EXCEPTIONS
                try {
#endif
                  if (!live) [[likely]] {
                    if (wrap == FastLeafWrap::bare) [[likely]] {
                      ::new (target) std::string(sv.data(), sv.size());
                    } else {
                      ::new (target) std::optional<std::string>(
                          std::in_place, sv.data(), sv.size());
                    }
                  } else {
                    store_clean_string_slow(target, sv, live, wrap);
                  }
                  if (wptr != nullptr) wptr[word] |= bit;
                  note_cursor_fast_leaf(cursor);
#if RFL_HAS_EXCEPTIONS
                } catch (const std::exception& e) {
                  report_exception(idx, key_name, e.what());
                  if (stopped()) [[unlikely]] break;
                } catch (...) {
                  report_unknown_exception(idx, key_name);
                  if (stopped()) [[unlikely]] break;
                }
#endif
                if constexpr (!kHasStreamMethods) {
                  if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                }
                continue;
              }
              if constexpr (kHasEscapedFastPath) {
                if (first_bs != nullptr) [[unlikely]] {
                  accept_claimed_escaped_string_from_cursor(idx, key_name,
                                                            cursor, first_bs);
                  if (stopped()) [[unlikely]] break;
                  if constexpr (!kHasStreamMethods) {
                    if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                  }
                  continue;
                }
              }
            }
          } else if (kind == FastLeafKind::boolean) {
            bool tmp = false;
            const bool got_bool = [&]() noexcept {
              if constexpr (kHasStreamMethods) {
                return cursor.try_consume_bool_raw_stream(tmp, next_p);
              } else {
                return cursor.try_consume_bool_raw(tmp, next_p);
              }
            }();
            if (got_bool) [[likely]] {
              store_scalar_leaf<bool>(target, tmp, live, wrap);
              ok = true;
            } else if (wrap == FastLeafWrap::optional && try_null_raw(next_p)) {
              auto* const opt = static_cast<std::optional<bool>*>(target);
              if (live) {
                if (opt->has_value()) opt->reset();
              } else {
                std::construct_at(opt);
              }
              ok = true;
            }
          } else if (kind == FastLeafKind::i64) {
            if (wrap == FastLeafWrap::optional && try_null_raw(next_p)) {
              auto* const opt =
                  static_cast<std::optional<std::int64_t>*>(target);
              if (live) {
                if (opt->has_value()) opt->reset();
              } else {
                std::construct_at(opt);
              }
              ok = true;
            } else {
              std::int64_t tmp = 0;
              if (cursor.try_consume_i64_raw(tmp, next_p)) [[likely]] {
                store_scalar_leaf<std::int64_t>(target, tmp, live, wrap);
                ok = true;
              }
            }
          } else if (kind == FastLeafKind::u64) {
            if (wrap == FastLeafWrap::optional && try_null_raw(next_p)) {
              auto* const opt =
                  static_cast<std::optional<std::uint64_t>*>(target);
              if (live) {
                if (opt->has_value()) opt->reset();
              } else {
                std::construct_at(opt);
              }
              ok = true;
            } else if constexpr (requires(Cursor& c, std::uint64_t& u,
                                          const char*& np) {
                                   {
                                     c.try_consume_u64_raw(u, np)
                                   } -> std::convertible_to<bool>;
                                 }) {
              std::uint64_t tmp = 0U;
              if (cursor.try_consume_u64_raw(tmp, next_p)) [[likely]] {
                store_scalar_leaf<std::uint64_t>(target, tmp, live, wrap);
                ok = true;
              }
            } else {
              ok = try_consume_int_kind_raw(cursor, kind, target, live, wrap,
                                            next_p);
            }
          } else {
            switch (kind) {
              case FastLeafKind::i8:
              case FastLeafKind::i16:
              case FastLeafKind::i32:
              case FastLeafKind::u8:
              case FastLeafKind::u16:
              case FastLeafKind::u32:
              case FastLeafKind::u64:
                ok = try_consume_int_kind_raw(cursor, kind, target, live, wrap,
                                              next_p);
                break;
              case FastLeafKind::f32:
              case FastLeafKind::f64: {
                const bool is_f32 = (kind == FastLeafKind::f32);
                float tmp_f32 = 0.0F;
                double tmp_f64 = 0.0;
                if (cursor.try_consume_float_raw(is_f32, tmp_f32, tmp_f64,
                                                 next_p)) [[likely]] {
                  if (is_f32) {
                    store_scalar_leaf<float>(target, tmp_f32, live, wrap);
                  } else {
                    store_scalar_leaf<double>(target, tmp_f64, live, wrap);
                  }
                  ok = true;
                }
                break;
              }
              case FastLeafKind::empty_vec: {
                if constexpr (kHasStreamMethods) {
                  if (f.initialize != nullptr &&
                      cursor.try_consume_empty_array_raw_stream(next_p))
                      [[likely]] {
                    f.initialize(target);
                    ok = true;
                  }
                } else if constexpr (requires(Cursor& c, const char*& np) {
                                       {
                                         c.try_consume_empty_array_raw(np)
                                       } -> std::convertible_to<bool>;
                                     }) {
                  if (f.initialize != nullptr &&
                      cursor.try_consume_empty_array_raw(next_p)) [[likely]] {
                    f.initialize(target);
                    ok = true;
                  }
                }
                if (!ok) {
                  if constexpr (!kHasStreamMethods) {
                    if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                  }
                  convert_claimed_from_cursor(idx, key_name, cursor);
                  if (stopped()) [[unlikely]] break;
                  if constexpr (!kHasStreamMethods) {
                    if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                  }
                  continue;
                }
                break;
              }
              case FastLeafKind::null_ptr: {
                if (f.initialize != nullptr && try_null_raw(next_p)) {
                  f.initialize(target);
                  ok = true;
                }
                if (!ok) {
                  if constexpr (!kHasStreamMethods) {
                    if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                  }
                  convert_claimed_from_cursor(idx, key_name, cursor);
                  if (stopped()) [[unlikely]] break;
                  if constexpr (!kHasStreamMethods) {
                    if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                  }
                  continue;
                }
                break;
              }
              case FastLeafKind::i64_arr2: {
                std::int64_t tmp[2];
                bool got_arr2 = false;
                if constexpr (kHasStreamMethods) {
                  got_arr2 = cursor.try_consume_i64_arr2_raw_stream(tmp, next_p);
                } else if constexpr (requires(Cursor& c, std::int64_t (&a)[2],
                                              const char*& np) {
                                       {
                                         c.try_consume_i64_arr2_raw(a, np)
                                       } -> std::convertible_to<bool>;
                                     }) {
                  got_arr2 = cursor.try_consume_i64_arr2_raw(tmp, next_p);
                }
                if (got_arr2) [[likely]] {
                  auto* const dst =
                      static_cast<std::array<std::int64_t, 2>*>(target);
                  if (live) {
                    (*dst)[0] = tmp[0];
                    (*dst)[1] = tmp[1];
                  } else {
                    std::construct_at(
                        dst, std::array<std::int64_t, 2>{tmp[0], tmp[1]});
                  }
                  ok = true;
                }
                if (!ok) {
                  if constexpr (!kHasStreamMethods) {
                    if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                  }
                  convert_claimed_from_cursor(idx, key_name, cursor);
                  if (stopped()) [[unlikely]] break;
                  if constexpr (!kHasStreamMethods) {
                    if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
                  }
                  continue;
                }
                break;
              }
              default:
                break;
            }
          }
          if (ok) [[likely]] {
            if (wptr != nullptr) wptr[word] |= bit;
            if constexpr (kHasStreamMethods) {
              cursor.commit_fast_value_stream(next_p);
              note_cursor_fast_leaf(cursor);
            } else {
              cursor.commit_fast_value(next_p);
              note_cursor_fast_leaf(cursor);
              if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
            }
            continue;
          }
          if (stopped() || !loop_has_more()) [[unlikely]] break;
          note_cursor_fast_decline(cursor);
          convert_claimed_from_cursor_slow(idx, key_name, cursor);
          if (stopped()) [[unlikely]] break;
          if constexpr (!kHasStreamMethods) {
            if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
          }
          continue;
        }
      }
      convert_claimed_from_cursor(idx, key_name, cursor);
      if (stopped()) [[unlikely]] break;
      if constexpr (!kHasStreamMethods) {
        if (cursor_has_syntax_error(cursor)) [[unlikely]] break;
      }
    }
    hint = h;
  }

  void read(int index, const Input& value) const {
    if (stopped()) [[unlikely]] return;
    if (index >= 0 && static_cast<std::size_t>(index) < fields.size())
      accept(static_cast<std::size_t>(index),
             fields[static_cast<std::size_t>(index)].name, value);
    else if constexpr (internal::no_extra_fields_v<P>)
      report_unused_index(index);
  }

  std::optional<Error> read(const Input& value) const {
    if (stopped()) [[unlikely]] return {};
    if (position >= fields.size()) [[unlikely]] {
      if (position == fields.size()) report_too_many_fields(position);
      ++position;
      return {};
    }
    const auto i = position++;
    accept(i, fields[i].name, value);
    return {};
  }

  static constexpr bool kHasPullBasicInto =
      requires(const R& r, const Input& v, std::int32_t& i32,
               std::string* sp, std::optional<Error>& err) {
        r.template read_basic_into<std::int32_t>(v, i32, err);
        r.template construct_basic_at<std::string>(v, sp, err);
      };

  inline void convert_claimed(const std::size_t i, const std::string_view name,
                              const Input& value) const {
    const auto& f = fields[i];
    const std::size_t word = i >> 6U;
    const std::uint64_t bit = std::uint64_t{1} << (i & 63U);
    void* const target = targets[i];
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      if (!f.convert(reader, value, target, name, pending_error)) [[unlikely]] {
        report_pending(i, name);
      } else if (!written.empty()) {
        written[word] |= bit;
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      report_exception(i, name, e.what());
    } catch (...) {
      report_unknown_exception(i, name);
    }
#endif
  }

  inline void accept_impl(std::size_t i, std::string_view name,
                          const Input& value) const {
    hint = i + 1U;
    const ClaimStatus cs = claim(i, name);
    if (cs == ClaimStatus::duplicate || cs == ClaimStatus::skip) [[unlikely]] {
      return;
    }
    if (cs == ClaimStatus::extra) [[unlikely]] {
      accept_extra(i, fields[i], targets[i], name, value);
      return;
    }
    convert_claimed(i, name, value);
  }

  RFL_ALWAYS_INLINE void accept(std::size_t i, std::string_view name,
                                const Input& value) const {
    accept_impl(i, name, value);
  }

  RFL_COLD void accept_extra(std::size_t i, const Field& f, void* target,
                             std::string_view name, const Input& value) const {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      if (!is_written(i) && f.initialize) {
        if (!f.pure_init && !guard_observable_effect(reader)) [[unlikely]] {
          return;
        }
        f.initialize(target);
        mark_written(i);
      }
      if (!f.convert(reader, value, target, name, pending_error)) [[unlikely]] {
        report_pending(i, name);
      } else {
        mark_written(i);
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      report_exception(i, name, e.what());
    } catch (...) {
      report_unknown_exception(i, name);
    }
#endif
  }

  RFL_COLD void report_pending(std::size_t i, std::string_view name) const {
    Error failure = std::move(*pending_error);
    pending_error.reset();
    report(i, name, std::move(failure));
  }

  RFL_COLD void report_exception(std::size_t i, std::string_view name,
                                 const char* what) const {
    report(i, name, Error(what));
  }

  RFL_COLD void report_unknown_exception(std::size_t i,
                                         std::string_view name) const {
    report(i, name, Error("Exception constructing field."));
  }

  RFL_COLD bool remember_unknown_key(std::string_view name) const {
    if constexpr (no_duplicate_keys) {
      if (!unknown_keys.set) {
        unknown_keys.set.emplace();
      }
      return unknown_keys.set->insert(name);
    } else {
      (void)name;
      return true;
    }
  }

  RFL_COLD void report_duplicate_key(std::string_view name) const {
    std::string key_copy(name);
    errors.emplace_back(
        make_nested_error(key_copy, "Duplicate key '" + key_copy + "'."));
  }

  RFL_COLD void report_unused_field(std::string_view name) const {
    errors.emplace_back(make_unused_field_error(name));
  }

  RFL_COLD void report_unused_index(int index) const {
    errors.emplace_back(make_unused_index_error(index));
  }

  RFL_COLD void report_too_many_fields(std::size_t pos) const {
    errors.emplace_back(
        wrap_error("", pos, make_stripped_view_too_many_fields_error(pos)));
  }

  RFL_COLD void report(std::size_t i, std::string_view name,
                       Error failure) const {
    if (positional)
      errors.emplace_back(
          wrap_error("Failed to parse field '" + std::string(name) + "': ", i,
                     std::move(failure)));
    else
      errors.emplace_back(wrap_field_error(name, std::move(failure)));
  }

  // Multiword presence enumeration (P4): O(ceil(K/64) + missing/uninitialized)
  // in exact ascending declaration order, preserving FailFast and skipped
  // fields across 63/64/65 and wide-record boundaries.
  RFL_ALWAYS_INLINE bool finish_into(std::optional<Error>& err_out) const {
    if (fields.size() <= 64U) [[likely]] {
      if (!has_errors() && !stopped() && !reader_has_syntax_error(reader))
          [[likely]] {
        if (masks.finish.empty() ||
            (masks.finish[0] & ~(seen[0] & masks.convert[0])) == 0U)
            [[likely]] {
          return true;
        }
      }
    } else if (!has_errors() && !stopped() &&
               !reader_has_syntax_error(reader) && masks.finish.empty()) {
      return true;
    }
    return finish_slow_into(err_out);
  }

  RFL_ALWAYS_INLINE std::optional<Error> finish() const {
    std::optional<Error> err;
    finish_into(err);
    return err;
  }

  RFL_COLD void report_missing_field(const std::size_t i,
                                     const std::string_view name) const {
    if (positional)
      errors.emplace_back(make_nested_error(
          i, "Field named '" + std::string(name) + "' not found."));
    else
      errors.emplace_back(make_field_not_found_error(name));
  }

  RFL_COLD void report_default_ctor_failure(const std::string_view name,
                                            const char* what) const {
    errors.emplace_back(make_field_default_ctor_error(name, what));
  }

  RFL_COLD std::optional<Error> finalize_errors() const {
    if constexpr (internal::fail_fast_v<P>)
      return std::move(errors).error();
    else
      return to_single_error(std::move(errors));
  }

  bool finish_slow_into(std::optional<Error>& err_out) const {
    if (reader_has_syntax_error(reader)) [[unlikely]] {
      err_out.emplace("Could not parse document.");
      return false;
    }
    const Field* const fptr = fields.data();
    std::uint64_t* const wptr = written.empty() ? nullptr : written.data();
    const std::size_t words = masks.finish.size();
    for (std::size_t w = 0; w < words && !stopped(); ++w) {
      const std::uint64_t effective_seen = seen[w] & masks.convert[w];
      std::uint64_t todo = masks.finish[w] & ~effective_seen;
      while (todo != 0U && !stopped()) {
        const std::size_t bit =
            static_cast<std::size_t>(std::countr_zero(todo));
        todo &= (todo - 1U);
        const std::size_t i = (w << 6) + bit;
        const auto& f = fptr[i];
        if (f.required) [[unlikely]] {
          report_missing_field(i, f.name);
        } else if (f.initialize) {
          if (!f.pure_init && !guard_observable_effect(reader)) [[unlikely]] {
            err_out.emplace("Could not parse document.");
            return false;
          }
#if RFL_HAS_EXCEPTIONS
          try {
#endif
            f.initialize(targets[i]);
            if (wptr != nullptr) wptr[w] |= (std::uint64_t{1} << bit);
#if RFL_HAS_EXCEPTIONS
          } catch (const std::exception& e) {
            report_default_ctor_failure(f.name, e.what());
          } catch (...) {
            report_default_ctor_failure(f.name, "unknown exception.");
          }
#endif
        }
      }
    }
    if (has_errors()) [[unlikely]] {
      err_out = finalize_errors();
      return false;
    }
    return true;
  }
};

template <class R, class P, std::size_t N>
struct SizedRecord : RecordReader<R, P> {
  static constexpr std::size_t size() { return N; }
};

namespace record_reader_detail {
struct NoopDepthGuard {
  static constexpr bool exceeded() noexcept { return false; }
  static Error make_error() { return Error(""); }
};
template <class P>
using RecordDepthGuard = std::conditional_t<
    (internal::max_depth_v<P> > 0),
    internal::ParseDepthGuard<internal::max_depth_v<P>>, NoopDepthGuard>;
}  // namespace record_reader_detail

/// Width-erased schemaless record driver operating on an already-opened
/// container (`InputArrayType` or `InputObjectType`) taking a single `.rodata`
/// `Table` pointer and returning `bool` (zero 48B `optional<Error>` sret on
/// the happy path).
template <bool Positional, class R, class P, class Container>
bool read_record_erased_container_into(
    const R& reader, Container&& container,
    const typename RecordReader<R, P>::Table& table, void** targets,
    std::uint64_t* seen, std::optional<Error>& err_out,
    std::uint64_t* written, void* extras, std::uint8_t* next_order) {
  RecordReader<R, P> record{
      reader,
      {table.fields, table.field_count},
      {targets, table.field_count},
      {{table.convert_masks, table.mask_words},
       {table.finish_masks, table.mask_words}},
      {seen, table.mask_words},
      written != nullptr ? std::span<std::uint64_t>{written, table.mask_words}
                         : std::span<std::uint64_t>{},
      table.index_view,
      table.extra_index,
      extras,
      table.remember_extra,
      Positional,
      table.quoted_blob,
      table.quoted_offsets,
      next_order};
  const record_reader_detail::RecordDepthGuard<P> depth_guard{};
  if constexpr (internal::max_depth_v<P> > 0) {
    if (depth_guard.exceeded()) [[unlikely]] {
      err_out.emplace(depth_guard.make_error());
      return false;
    }
  }
  if constexpr (Positional) {
    if (auto err =
            reader.read_array(record, std::forward<Container>(container)))
        [[unlikely]] {
      err_out.emplace(std::move(*err));
      return false;
    }
  } else {
    if (auto err =
            reader.read_object(record, std::forward<Container>(container)))
        [[unlikely]] {
      err_out.emplace(std::move(*err));
      return false;
    }
  }
  return record.finish_into(err_out);
}

/// Single width-erased schemaless record driver: ONE instantiation per
/// `(Positional, R, P)` shared across all DTO field counts `0..1024`,
/// returning `bool` so happy-path calls avoid 48B `std::optional<Error>` sret.
template <bool Positional, class R, class P>
bool read_record_erased_into(
    const R& reader, const typename R::InputVarType& input,
    const typename RecordReader<R, P>::Table& table, void** targets,
    std::uint64_t* seen, std::optional<Error>& err_out,
    std::uint64_t* written, void* extras, std::uint8_t* next_order) {
  if constexpr (Positional) {
    if constexpr (requires {
                    reader.read_array_value(
                        std::declval<RecordReader<R, P>&>(), input);
                  }) {
      RecordReader<R, P> record{
          reader,
          {table.fields, table.field_count},
          {targets, table.field_count},
          {{table.convert_masks, table.mask_words},
           {table.finish_masks, table.mask_words}},
          {seen, table.mask_words},
          written != nullptr
              ? std::span<std::uint64_t>{written, table.mask_words}
              : std::span<std::uint64_t>{},
          table.index_view,
          table.extra_index,
          extras,
          table.remember_extra,
          Positional,
          table.quoted_blob,
          table.quoted_offsets,
          next_order};
      const record_reader_detail::RecordDepthGuard<P> depth_guard{};
      if constexpr (internal::max_depth_v<P> > 0) {
        if (depth_guard.exceeded()) [[unlikely]] {
          err_out.emplace(depth_guard.make_error());
          return false;
        }
      }
      if (auto err = reader.read_array_value(record, input)) [[unlikely]] {
        err_out.emplace(std::move(*err));
        return false;
      }
      return record.finish_into(err_out);
    } else {
      auto arr = reader.to_array(input);
      if (!arr) [[unlikely]] {
        err_out.emplace(std::move(arr).error());
        return false;
      }
      return read_record_erased_container_into<Positional, R, P>(
          reader, std::move(*arr), table, targets, seen, err_out, written,
          extras, next_order);
    }
  } else {
    if constexpr (requires {
                    reader.read_object_value_into(
                        std::declval<RecordReader<R, P>&>(), input, err_out);
                  }) {
      RecordReader<R, P> record{
          reader,
          {table.fields, table.field_count},
          {targets, table.field_count},
          {{table.convert_masks, table.mask_words},
           {table.finish_masks, table.mask_words}},
          {seen, table.mask_words},
          written != nullptr
              ? std::span<std::uint64_t>{written, table.mask_words}
              : std::span<std::uint64_t>{},
          table.index_view,
          table.extra_index,
          extras,
          table.remember_extra,
          Positional,
          table.quoted_blob,
          table.quoted_offsets,
          next_order};
      const record_reader_detail::RecordDepthGuard<P> depth_guard{};
      if constexpr (internal::max_depth_v<P> > 0) {
        if (depth_guard.exceeded()) [[unlikely]] {
          err_out.emplace(depth_guard.make_error());
          return false;
        }
      }
      if (!reader.read_object_value_into(record, input, err_out)) [[unlikely]] {
        return false;
      }
      return record.finish_into(err_out);
    } else if constexpr (requires {
                           reader.read_object_value(
                               std::declval<RecordReader<R, P>&>(), input);
                         }) {
      RecordReader<R, P> record{
          reader,
          {table.fields, table.field_count},
          {targets, table.field_count},
          {{table.convert_masks, table.mask_words},
           {table.finish_masks, table.mask_words}},
          {seen, table.mask_words},
          written != nullptr
              ? std::span<std::uint64_t>{written, table.mask_words}
              : std::span<std::uint64_t>{},
          table.index_view,
          table.extra_index,
          extras,
          table.remember_extra,
          Positional,
          table.quoted_blob,
          table.quoted_offsets,
          next_order};
      const record_reader_detail::RecordDepthGuard<P> depth_guard{};
      if constexpr (internal::max_depth_v<P> > 0) {
        if (depth_guard.exceeded()) [[unlikely]] {
          err_out.emplace(depth_guard.make_error());
          return false;
        }
      }
      if (auto err = reader.read_object_value(record, input)) [[unlikely]] {
        err_out.emplace(std::move(*err));
        return false;
      }
      return record.finish_into(err_out);
    } else {
      auto obj = reader.to_object(input);
      if (!obj) [[unlikely]] {
        err_out.emplace(std::move(obj).error());
        return false;
      }
      return read_record_erased_container_into<Positional, R, P>(
          reader, std::move(*obj), table, targets, seen, err_out, written,
          extras, next_order);
    }
  }
}

template <bool Positional, class R, class P, class Container>
RFL_ALWAYS_INLINE bool read_record_container_table_into(
    const R& reader, Container&& container,
    const typename RecordReader<R, P>::Table& table, void** targets,
    std::uint64_t* seen, std::optional<Error>& err_out,
    std::uint64_t* written = nullptr, void* extras = nullptr,
    std::uint8_t* next_order = nullptr) {
  return read_record_erased_container_into<Positional, R, P>(
      reader, std::forward<Container>(container), table, targets, seen, err_out,
      written, extras, next_order);
}

template <bool Positional, class R, class P, std::size_t N>
RFL_ALWAYS_INLINE bool read_record_table_into(
    const R& reader, const typename R::InputVarType& input,
    const typename RecordReader<R, P>::Table& table, void** targets,
    std::uint64_t* seen, std::optional<Error>& err_out,
    std::uint64_t* written = nullptr, void* extras = nullptr,
    std::uint8_t* next_order = nullptr) {
  if constexpr (!schemaful::IsSchemafulReader<R>) {
    return read_record_erased_into<Positional, R, P>(
        reader, input, table, targets, seen, err_out, written, extras,
        next_order);
  } else {
    SizedRecord<R, P, N> record{
        {reader,
         {table.fields, table.field_count},
         {targets, table.field_count},
         {{table.convert_masks, table.mask_words},
          {table.finish_masks, table.mask_words}},
         {seen, table.mask_words},
         written != nullptr
             ? std::span<std::uint64_t>{written, table.mask_words}
             : std::span<std::uint64_t>{},
         table.index_view,
         table.extra_index,
         extras,
         table.remember_extra,
         Positional,
         table.quoted_blob,
         table.quoted_offsets,
         next_order}};
    const record_reader_detail::RecordDepthGuard<P> depth_guard{};
    if constexpr (internal::max_depth_v<P> > 0) {
      if (depth_guard.exceeded()) [[unlikely]] {
        err_out.emplace(depth_guard.make_error());
        return false;
      }
    }
    if constexpr (Positional) {
      auto arr = reader.to_array(input);
      if (!arr) [[unlikely]] {
        err_out.emplace(std::move(arr).error());
        return false;
      }
      if (auto err = reader.read_array(record, std::move(*arr))) [[unlikely]] {
        err_out.emplace(std::move(*err));
        return false;
      }
    } else {
      auto obj = reader.to_object(input);
      if (!obj) [[unlikely]] {
        err_out.emplace(std::move(obj).error());
        return false;
      }
      if (auto err = reader.read_object(record, std::move(*obj))) [[unlikely]] {
        err_out.emplace(std::move(*err));
        return false;
      }
    }
    return record.finish_into(err_out);
  }
}

template <bool Positional, class R, class P, class Container>
RFL_ALWAYS_INLINE std::optional<Error> read_record_container_table(
    const R& reader, Container&& container,
    const typename RecordReader<R, P>::Table& table, void** targets,
    std::uint64_t* seen, std::uint64_t* written = nullptr,
    void* extras = nullptr, std::uint8_t* next_order = nullptr) {
  std::optional<Error> err;
  read_record_container_table_into<Positional, R, P>(
      reader, std::forward<Container>(container), table, targets, seen, err,
      written, extras, next_order);
  return err;
}

template <bool Positional, class R, class P, std::size_t N>
RFL_ALWAYS_INLINE std::optional<Error> read_record_table(
    const R& reader, const typename R::InputVarType& input,
    const typename RecordReader<R, P>::Table& table, void** targets,
    std::uint64_t* seen, std::uint64_t* written = nullptr,
    void* extras = nullptr, std::uint8_t* next_order = nullptr) {
  std::optional<Error> err;
  read_record_table_into<Positional, R, P, N>(
      reader, input, table, targets, seen, err, written, extras, next_order);
  return err;
}

template <bool Positional, class R, class P, class Container, std::size_t N>
RFL_ALWAYS_INLINE std::optional<Error> read_record_container(
    const R& reader, Container&& container,
    const std::array<typename RecordReader<R, P>::Field, N>& fields,
    const StaticRecordMasks<N>& static_masks,
    std::array<void*, N>& targets,
    std::array<std::uint64_t, kRecordMaskWords<N>>& seen,
    std::span<std::uint64_t> written,
    const internal::StaticIndexView* index_view,
    std::size_t extra_index,
    void* extras,
    bool (*remember_extra)(void*, std::string_view),
    const char* quoted_blob = nullptr,
    const std::uint32_t* quoted_offsets = nullptr,
    std::uint8_t* next_order = nullptr) {
  const typename RecordReader<R, P>::Table table{
      fields.data(),  N,
      static_masks.convert.data(), static_masks.finish.data(),
      kRecordMaskWords<N>, index_view, extra_index, remember_extra,
      quoted_blob,    quoted_offsets};
  return read_record_container_table<Positional, R, P>(
      reader, std::forward<Container>(container), table, targets.data(),
      seen.data(), written.empty() ? nullptr : written.data(), extras,
      next_order);
}

// Only schemaful/archive readers require static `ObjectReader::size()`. All
// schemaless readers share ONE width-erased `read_record_erased<Positional, R, P>`.
template <bool Positional, class R, class P, std::size_t N>
RFL_ALWAYS_INLINE std::optional<Error> read_record(
    const R& reader, const typename R::InputVarType& input,
    const std::array<typename RecordReader<R, P>::Field, N>& fields,
    const StaticRecordMasks<N>& static_masks,
    std::array<void*, N>& targets,
    std::array<std::uint64_t, kRecordMaskWords<N>>& seen,
    std::span<std::uint64_t> written,
    const internal::StaticIndexView* index_view,
    std::size_t extra_index,
    void* extras,
    bool (*remember_extra)(void*, std::string_view),
    const char* quoted_blob = nullptr,
    const std::uint32_t* quoted_offsets = nullptr,
    std::uint8_t* next_order = nullptr) {
  const typename RecordReader<R, P>::Table table{
      fields.data(),  N,
      static_masks.convert.data(), static_masks.finish.data(),
      kRecordMaskWords<N>, index_view, extra_index, remember_extra,
      quoted_blob,    quoted_offsets};
  return read_record_table<Positional, R, P, N>(
      reader, input, table, targets.data(), seen.data(),
      written.empty() ? nullptr : written.data(), extras, next_order);
}
}  // namespace rfl::parsing
#endif
