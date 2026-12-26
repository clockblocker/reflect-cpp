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

consteval bool is_clean_json_key(const std::string_view s) noexcept {
  for (const char c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20U || u == '"' || u == '\\') return false;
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

/// Shared pure-`.rodata` index materialization helper used by BOTH
/// `RecordSlots` and `ViewReader`, avoiding any duplicate index build blocks.
template <bool Positional, std::size_t ExtraIndex, auto& Fields>
const internal::StaticIndexView* record_index_view() noexcept {
  constexpr std::size_t N = Fields.size();
  if constexpr (!Positional && N >= kRecordLookupThreshold) {
    using PlanT = internal::StaticIndexPlan<N, kRecordLookupThreshold>;
    constexpr auto kPlan =
        PlanT::build_record(extract_field_names(Fields), ExtraIndex);
    if constexpr (kPlan.strategy != internal::NameIndexStrategy::empty &&
                  kPlan.strategy != internal::NameIndexStrategy::linear) {
      static constexpr auto kStorage =
          internal::materialize_static_index<N, kPlan.active, PlanT::kTableCap,
                                             kPlan.strategy>(kPlan);
      static constexpr auto kView = kStorage.view();
      return &kView;
    }
  }
  return nullptr;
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
      std::string tmp;
      if (!fill(tmp)) [[unlikely]] return false;
      ::new (dst) std::string(std::move(tmp));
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
  void accept_escaped_string_from_cursor(const std::size_t idx,
                                         [[maybe_unused]] const std::string_view name,
                                         Cursor& cursor,
                                         const char* const first_bs) const {
    const auto& f = fields[idx];
    const std::size_t word = idx >> 6U;
    const std::uint64_t bit = std::uint64_t{1} << (idx & 63U);
    seen[word] |= bit;
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      write_string_leaf_with(
          targets[idx], f.live_leaf, f.leaf_wrap, [&](std::string& dst) {
            cursor.consume_escaped_string_into(first_bs, dst);
            return true;
          });
      if (!written.empty()) written[word] |= bit;
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      report_exception(idx, name, e.what());
    } catch (...) {
      report_unknown_exception(idx, name);
    }
#endif
  }

  template <class Cursor>
#if defined(_MSC_VER)
  __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
  __attribute__((noinline))
#endif
  void accept_nonleaf_from_cursor(const std::size_t idx,
                                  const std::string_view name,
                                  Cursor& cursor) const {
    Input item;
    cursor.read_value_fast(item);
    accept_impl(idx, name, item);
  }

  template <class Cursor>
  RFL_COLD void accept_from_cursor_slow(std::size_t idx, std::string_view name,
                                        Cursor& cursor) const {
    Input item;
    cursor.read_value_fast(item);
    accept_impl(idx, name, item);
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
  RFL_ALWAYS_INLINE static bool try_consume_int_kind(
      Cursor& cursor, const FastLeafKind kind, void* const target,
      const bool live, const FastLeafWrap wrap) noexcept {
    const std::size_t ki =
        static_cast<std::size_t>(kind) -
        static_cast<std::size_t>(FastLeafKind::i8);
    const bool is_signed = (ki < 4U);
    bool neg = false;
    std::uint64_t mag = 0U;
    const char* next_p = nullptr;
    if (!cursor.try_consume_int_digits(is_signed, neg, mag, next_p)) {
      return false;
    }
    const std::uint64_t max_mag =
        record_reader_detail::kFastIntMaxPos[ki] +
        static_cast<std::uint64_t>(neg);
    if (mag > max_mag) [[unlikely]] {
      return false;
    }
    // Commit cursor before writing through `void* target` so `uint8_t*` stores
    // cannot alias `cursor.rest.bytes` and force mid-step pointer reloads.
    cursor.commit_int_digits(next_p);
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
  /// field.
  template <class Cursor>
    requires requires(Cursor& c, Input& tok, std::string_view& k, bool& b,
                      bool& neg, std::uint64_t& mag, const char*& next_p,
                      float& f32, double& f64, std::string_view& sv) {
      { c.has_more() } -> std::convertible_to<bool>;
      { c.try_match_key_fast(k) } -> std::convertible_to<bool>;
      { c.next_key_fast(k) } -> std::convertible_to<bool>;
      c.read_value_fast(tok);
      c.skip_value_fast();
      { c.try_consume_bool(b) } -> std::convertible_to<bool>;
      { c.try_consume_int_digits(true, neg, mag, next_p) }
          -> std::convertible_to<bool>;
      c.commit_int_digits(next_p);
      { c.try_consume_float_into(true, f32, f64) } -> std::convertible_to<bool>;
      { c.try_consume_clean_string_view(sv) } -> std::convertible_to<bool>;
    }
  inline void read_object_direct(Cursor& cursor) const {
    const Field* const fptr = fields.data();
    const std::size_t fcount = fields.size();
    void* const* const tptr = targets.data();
    std::uint64_t* const sptr = seen.data();
    std::uint64_t* const wptr = written.empty() ? nullptr : written.data();
    const std::size_t extra_idx = extra_index;
    std::size_t h = hint;

    while (cursor.has_more()) {
      std::size_t idx;
      if (h < fcount && h != extra_idx && fptr[h].clean_key &&
          cursor.try_match_key_fast(fptr[h].name)) [[likely]] {
        idx = h;
      } else {
        std::string_view parsed_name;
        if (!cursor.next_key_fast(parsed_name)) break;
        if (h < fcount && h != extra_idx &&
            internal::name_index_detail::key_eq(fptr[h].name, parsed_name)) {
          idx = h;
        } else {
          idx = find_field_slow(parsed_name);
        }
        if (idx == kSkipField) [[unlikely]] {
          cursor.skip_value_fast();
          if (stopped()) [[unlikely]] break;
          continue;
        }
        if (idx == extra_idx) [[unlikely]] {
          accept_nonleaf_from_cursor(idx, parsed_name, cursor);
          h = idx + 1U;
          if (stopped()) [[unlikely]] break;
          continue;
        }
      }

      const Field& f = fptr[idx];
      h = idx + 1U;
      if constexpr (kHasPullBasicInto) {
        const FastLeafKind kind = f.fast_leaf;
        if (kind != FastLeafKind::none) [[likely]] {
          const std::size_t word = idx >> 6U;
          const std::uint64_t bit = std::uint64_t{1} << (idx & 63U);
          if ((sptr[word] & bit) != 0U) [[unlikely]] {
            on_declared_duplicate(fptr[idx].name);
            cursor.skip_value_fast();
            if (stopped()) [[unlikely]] break;
            continue;
          }
          void* const target = tptr[idx];
          const bool live = f.live_leaf;
          const FastLeafWrap wrap = f.leaf_wrap;
          bool ok = false;
          switch (kind) {
            case FastLeafKind::boolean: {
              bool tmp = false;
              if (cursor.try_consume_bool(tmp)) [[likely]] {
                store_scalar_leaf<bool>(target, tmp, live, wrap);
                ok = true;
              }
              break;
            }
            case FastLeafKind::i8:
            case FastLeafKind::i16:
            case FastLeafKind::i32:
            case FastLeafKind::i64:
            case FastLeafKind::u8:
            case FastLeafKind::u16:
            case FastLeafKind::u32:
            case FastLeafKind::u64:
              ok = try_consume_int_kind(cursor, kind, target, live, wrap);
              break;
            case FastLeafKind::f32:
            case FastLeafKind::f64: {
              const bool is_f32 = (kind == FastLeafKind::f32);
              float tmp_f32 = 0.0F;
              double tmp_f64 = 0.0;
              if (cursor.try_consume_float_into(is_f32, tmp_f32, tmp_f64))
                  [[likely]] {
                if (is_f32) {
                  store_scalar_leaf<float>(target, tmp_f32, live, wrap);
                } else {
                  store_scalar_leaf<double>(target, tmp_f64, live, wrap);
                }
                ok = true;
              }
              break;
            }
            case FastLeafKind::string: {
              constexpr bool kHasEscapedFastPath =
                  requires(Cursor& c, std::string_view& out_sv,
                           const char*& bs, std::string& dst) {
                    {
                      c.try_consume_clean_string_view(out_sv, bs)
                    } -> std::convertible_to<bool>;
                    c.consume_escaped_string_into(bs, dst);
                  };
              std::string_view sv;
              const char* first_bs = nullptr;
              bool got_clean = false;
              if constexpr (kHasEscapedFastPath) {
                got_clean = cursor.try_consume_clean_string_view(sv, first_bs);
              } else {
                got_clean = cursor.try_consume_clean_string_view(sv);
              }
              if (got_clean) [[likely]] {
                sptr[word] |= bit;
#if RFL_HAS_EXCEPTIONS
                try {
#endif
                  if (!live && wrap == FastLeafWrap::bare) [[likely]] {
                    ::new (target) std::string(sv.data(), sv.size());
                  } else {
                    store_clean_string_slow(target, sv, live, wrap);
                  }
                  if (wptr != nullptr) wptr[word] |= bit;
#if RFL_HAS_EXCEPTIONS
                } catch (const std::exception& e) {
                  report_exception(idx, fptr[idx].name, e.what());
                  if (stopped()) [[unlikely]] break;
                } catch (...) {
                  report_unknown_exception(idx, fptr[idx].name);
                  if (stopped()) [[unlikely]] break;
                }
#endif
                continue;
              }
              if constexpr (kHasEscapedFastPath) {
                if (first_bs != nullptr) [[unlikely]] {
                  accept_escaped_string_from_cursor(idx, fptr[idx].name, cursor,
                                                    first_bs);
                  if (stopped()) [[unlikely]] break;
                  continue;
                }
              }
              break;
            }
            case FastLeafKind::none:
              break;
          }
          if (ok) [[likely]] {
            sptr[word] |= bit;
            if (wptr != nullptr) wptr[word] |= bit;
            continue;
          }
          accept_from_cursor_slow(idx, fptr[idx].name, cursor);
          if (stopped()) [[unlikely]] break;
          continue;
        }
      }
      accept_nonleaf_from_cursor(idx, fptr[idx].name, cursor);
      if (stopped()) [[unlikely]] break;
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

  inline void accept_impl(std::size_t i, std::string_view name,
                          const Input& value) const {
    const auto& f = fields[i];
    hint = i + 1U;
    const std::size_t word = i >> 6U;
    const std::uint64_t bit = std::uint64_t{1} << (i & 63U);
    if ((seen[word] & bit) != 0U && !f.extra) [[unlikely]] {
      on_declared_duplicate(name);
      return;
    }
    seen[word] |= bit;
    if (!f.convert) [[unlikely]] return;
    void* const target = targets[i];
    if (f.extra) [[unlikely]] {
      accept_extra(i, f, target, name, value);
      return;
    }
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
  RFL_ALWAYS_INLINE std::optional<Error> finish() const {
    if (masks.finish.size() == 1U) [[likely]] {
      const std::uint64_t effective_seen = seen[0] & masks.convert[0];
      const std::uint64_t todo = masks.finish[0] & ~effective_seen;
      if (todo == 0U && !has_errors()) [[likely]] {
        return std::nullopt;
      }
    } else if (masks.finish.empty() && !has_errors()) {
      return std::nullopt;
    }
    return finish_slow();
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

  std::optional<Error> finish_slow() const {
    const std::size_t words = masks.finish.size();
    for (std::size_t w = 0; w < words && !stopped(); ++w) {
      const std::uint64_t effective_seen = seen[w] & masks.convert[w];
      std::uint64_t todo = masks.finish[w] & ~effective_seen;
      while (todo != 0U && !stopped()) {
        const std::size_t bit =
            static_cast<std::size_t>(std::countr_zero(todo));
        todo &= (todo - 1U);
        const std::size_t i = (w << 6) + bit;
        const auto& f = fields[i];
        if (f.required) [[unlikely]] {
          report_missing_field(i, f.name);
        } else if (f.initialize) {
#if RFL_HAS_EXCEPTIONS
          try {
#endif
            f.initialize(targets[i]);
            mark_written(i);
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
      return finalize_errors();
    }
    return {};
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
/// container (`InputArrayType` or `InputObjectType`) so callers that validate
/// container kind before target construction never invoke `to_object`/`to_array`
/// twice (SIMP-142).
template <bool Positional, class R, class P, class Container>
std::optional<Error> read_record_erased_container(
    const R& reader, Container&& container,
    std::span<const typename RecordReader<R, P>::Field> fields,
    typename RecordReader<R, P>::Masks masks,
    std::span<void*> targets,
    std::span<std::uint64_t> seen,
    std::span<std::uint64_t> written,
    const internal::StaticIndexView* index_view,
    std::size_t extra_index,
    void* extras,
    bool (*remember_extra)(void*, std::string_view)) {
  RecordReader<R, P> record{reader,      fields,     targets,    masks,
                            seen,        written,    index_view, extra_index,
                            extras,      remember_extra,         Positional};
  const record_reader_detail::RecordDepthGuard<P> depth_guard{};
  if constexpr (internal::max_depth_v<P> > 0) {
    if (depth_guard.exceeded()) [[unlikely]] {
      return depth_guard.make_error();
    }
  }
  if constexpr (Positional) {
    if (auto err =
            reader.read_array(record, std::forward<Container>(container)))
        [[unlikely]]
      return err;
  } else {
    if (auto err =
            reader.read_object(record, std::forward<Container>(container)))
        [[unlikely]]
      return err;
  }
  return record.finish();
}

/// Single width-erased schemaless record driver: ONE instantiation per
/// `(Positional, R, P)` shared across all DTO field counts `0..1024`.
template <bool Positional, class R, class P>
std::optional<Error> read_record_erased(
    const R& reader, const typename R::InputVarType& input,
    std::span<const typename RecordReader<R, P>::Field> fields,
    typename RecordReader<R, P>::Masks masks,
    std::span<void*> targets,
    std::span<std::uint64_t> seen,
    std::span<std::uint64_t> written,
    const internal::StaticIndexView* index_view,
    std::size_t extra_index,
    void* extras,
    bool (*remember_extra)(void*, std::string_view)) {
  if constexpr (Positional) {
    if constexpr (requires {
                    reader.read_array_value(
                        std::declval<RecordReader<R, P>&>(), input);
                  }) {
      RecordReader<R, P> record{reader,      fields,     targets,    masks,
                                seen,        written,    index_view, extra_index,
                                extras,      remember_extra,         Positional};
      const record_reader_detail::RecordDepthGuard<P> depth_guard{};
      if constexpr (internal::max_depth_v<P> > 0) {
        if (depth_guard.exceeded()) [[unlikely]] {
          return depth_guard.make_error();
        }
      }
      if (auto err = reader.read_array_value(record, input)) [[unlikely]]
        return err;
      return record.finish();
    } else {
      auto arr = reader.to_array(input);
      if (!arr) [[unlikely]] return std::move(arr).error();
      return read_record_erased_container<Positional, R, P>(
          reader, std::move(*arr), fields, masks, targets, seen, written,
          index_view, extra_index, extras, remember_extra);
    }
  } else {
    if constexpr (requires {
                    reader.read_object_value(
                        std::declval<RecordReader<R, P>&>(), input);
                  }) {
      RecordReader<R, P> record{reader,      fields,     targets,    masks,
                                seen,        written,    index_view, extra_index,
                                extras,      remember_extra,         Positional};
      const record_reader_detail::RecordDepthGuard<P> depth_guard{};
      if constexpr (internal::max_depth_v<P> > 0) {
        if (depth_guard.exceeded()) [[unlikely]] {
          return depth_guard.make_error();
        }
      }
      if (auto err = reader.read_object_value(record, input)) [[unlikely]]
        return err;
      return record.finish();
    } else {
      auto obj = reader.to_object(input);
      if (!obj) [[unlikely]] return std::move(obj).error();
      return read_record_erased_container<Positional, R, P>(
          reader, std::move(*obj), fields, masks, targets, seen, written,
          index_view, extra_index, extras, remember_extra);
    }
  }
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
    bool (*remember_extra)(void*, std::string_view)) {
  using Masks = typename RecordReader<R, P>::Masks;
  return read_record_erased_container<Positional, R, P>(
      reader, std::forward<Container>(container), fields,
      Masks{static_masks.convert, static_masks.finish}, targets, seen, written,
      index_view, extra_index, extras, remember_extra);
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
    bool (*remember_extra)(void*, std::string_view)) {
  using Masks = typename RecordReader<R, P>::Masks;
  if constexpr (!schemaful::IsSchemafulReader<R>) {
    return read_record_erased<Positional, R, P>(
        reader, input, fields, Masks{static_masks.convert, static_masks.finish},
        targets, seen, written, index_view, extra_index, extras,
        remember_extra);
  } else {
    SizedRecord<R, P, N> record{
        {reader,
         fields,
         targets,
         Masks{static_masks.convert, static_masks.finish},
         seen,
         written,
         index_view,
         extra_index,
         extras,
         remember_extra,
         Positional}};
    const record_reader_detail::RecordDepthGuard<P> depth_guard{};
    if constexpr (internal::max_depth_v<P> > 0) {
      if (depth_guard.exceeded()) [[unlikely]] {
        return depth_guard.make_error();
      }
    }
    if constexpr (Positional) {
      auto arr = reader.to_array(input);
      if (!arr) [[unlikely]] return std::move(arr).error();
      if (auto err = reader.read_array(record, std::move(*arr))) [[unlikely]]
        return err;
    } else {
      auto obj = reader.to_object(input);
      if (!obj) [[unlikely]] return std::move(obj).error();
      if (auto err = reader.read_object(record, std::move(*obj))) [[unlikely]]
        return err;
    }
    return record.finish();
  }
}
}  // namespace rfl::parsing
#endif
