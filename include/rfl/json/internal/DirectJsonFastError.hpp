#ifndef RFL_JSON_INTERNAL_DIRECTJSONFASTERROR_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONFASTERROR_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../common.hpp"
#include "../../internal/Error.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/bind_to_tuple.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/direct/KeyMatch.hpp"
#include "../../internal/has_reflector.hpp"
#include "DirectJsonKeyHash.hpp"
#include "DirectJsonPrimitives.hpp"

namespace rfl::json::internal {

// ---------------------------------------------------------------------------
// Zero-DOM NoExtraFields / FailFast Error Collector
// ---------------------------------------------------------------------------

struct DirectFastErrBasic {
  std::uint64_t missing_mask = 0;
};

struct DirectFastErrNoExtra : DirectFastErrBasic {
  static constexpr std::size_t kInlineViewsCap = 16U;
  std::string_view inline_views[kInlineViewsCap];
  // Lazily heap-allocated ONLY on escaped keys or >16 unknown keys;
  // always nullptr on the happy path and on <=16 unescaped unknown keys.
  std::vector<std::string>* extra_keys = nullptr;
  std::uint8_t view_count = 0;
  bool has_unused_key = false;
  bool using_vec = false;

  DirectFastErrNoExtra() noexcept = default;
  ~DirectFastErrNoExtra() noexcept {
    if (extra_keys) [[unlikely]] {
      destroy_extra_keys_cold(extra_keys);
    }
  }
  DirectFastErrNoExtra(const DirectFastErrNoExtra&) = delete;
  DirectFastErrNoExtra& operator=(const DirectFastErrNoExtra&) = delete;

  RFL_API RFL_COLD static void destroy_extra_keys_cold(
      std::vector<std::string>* _p) noexcept;

  RFL_ALWAYS_INLINE void record_unused_view(const std::string_view _sv) {
    if (!using_vec && view_count < kInlineViewsCap) [[likely]] {
      inline_views[view_count++] = _sv;
      has_unused_key = true;
      return;
    }
    spill_unused_view_cold(_sv);
  }

  RFL_API RFL_COLD void ensure_extra_keys();
  RFL_API RFL_COLD void spill_unused_view_cold(std::string_view _sv);
  RFL_API RFL_COLD void record_unused_owned_cold(std::string&& _key);
};

RFL_API RFL_COLD Error finalize_no_extra_error_cold(
    const DirectFastErrNoExtra& _fe, const void* _packed_names, std::size_t _n,
    bool _with_default);

// ---------------------------------------------------------------------------
// Out-of-Line Shared Slow-Key Resolver & Error Wrapper (DirectJsonDiag.cpp)
// ---------------------------------------------------------------------------

using DirectReadExtraFn = const char* (*)(std::string_view _key, const char* _p,
                                          const char* _end, void* _storage,
                                          int _depth);

inline constexpr std::uint8_t kDirectSlowNoExtraFields = 1U << 0;
inline constexpr std::uint8_t kDirectSlowFailFast = 1U << 1;

struct DirectStructSlowDesc {
  rfl::internal::direct::StructKeyMatchDesc key_match;
  DirectReadExtraFn read_extra;
  std::uint8_t flags;
};

struct DirectStructSlowArgs {
  void* storage;
  std::uint64_t seen_lo;
  std::uint64_t seen_hi;
  const std::string_view* ignore_key;
  DirectFastErrNoExtra* no_extra_out;
  int depth;
  bool ignored_key_seen;
};

struct DirectNextFieldResult {
  const char* p;
  /// >= 0: unseen known field index to read;
  /// -1: object closed ('}') cleanly;
  /// -2: parse error (return nullptr);
  /// -3: fast-error short-circuit (return p).
  int idx;
};

RFL_API DirectNextFieldResult resolve_struct_key_slow(
    const DirectStructSlowDesc& _desc, const void* _packed_names,
    const rfl::internal::direct::StructKeyHashSlot* _hash_table, const char* _p,
    const char* _end, DirectStructSlowArgs& _args);

RFL_API RFL_COLD void wrap_definitive_field_error_if_set_cold(
    std::string_view _field_name);

RFL_API RFL_COLD void wrap_definitive_field_error_packed_if_set_cold(
    const void* _packed_names, std::size_t _uidx);

// ---------------------------------------------------------------------------
// Table-Driven Direct JSON Struct Reader Descriptor & Driver (DirectJsonDiag.cpp)
// ---------------------------------------------------------------------------

/// Low 4 bits encode base primitive kind (0..14); bits 4..5 encode target
/// storage mode:
///   0x00 = InPlace (`T*`, integral writes via memcpy for alias safety)
///   0x10 = Opt     (`std::optional<T>*`, accepts `null` -> reset)
///   0x20 = Slot    (`std::optional<T>*`, rejects `null`; used for
///                   non-inplace required fields and in-place `Omittable<T>`)
///   0x30 = SlotOpt (`std::optional<std::optional<T>>*`, accepts `null` ->
///                   emplace(nullopt))
/// Special sentinel values:
///   0xFD = SingleLiteral
///   0xFE = Custom (`desc.custom_fn(p, _end, field_ptr, _depth)`, or when
///          `desc.custom_fn == nullptr`, a built-in known-validator tag in
///          `desc.lit_len` — eliminating per-field PIE relocations without
///          disturbing the 0..12 primitive table switch).
///   0xFF = Skip   (`kMetaSkipReadMask`: `skip_json_value_fast`)
enum class DirectJsonFieldKind : std::uint8_t {
  BaseBool = 0,
  BaseI8 = 1,
  BaseI16 = 2,
  BaseI32 = 3,
  BaseI64 = 4,
  BaseU8 = 5,
  BaseU16 = 6,
  BaseU32 = 7,
  BaseU64 = 8,
  BaseF32 = 9,
  BaseF64 = 10,
  BaseString = 11,
  BaseRaw = 12,
  BaseNonEmptyString = 13,
  BaseNonNegI64 = 14,

  ModeInPlace = 0x00U,
  ModeOpt = 0x10U,
  ModeSlot = 0x20U,
  ModeSlotOpt = 0x30U,

  SingleLiteral = 0xFDU,
  Custom = 0xFEU,
  Skip = 0xFFU,
};

enum class DirectJsonKnownValidatorTag : std::uint8_t {
  None = 0,
  NonEmptyStringInPlace = 1,
  NonEmptyStringOpt = 2,
  NonEmptyStringSlot = 3,
  NonEmptyStringSlotOpt = 4,
  NonNegI64InPlace = 5,
  NonNegI64Opt = 6,
  NonNegI64Slot = 7,
  NonNegI64SlotOpt = 8,
};

constexpr DirectJsonFieldKind make_json_field_kind(
    const DirectJsonFieldKind _mode, const DirectJsonFieldKind _base) noexcept {
  return static_cast<DirectJsonFieldKind>(static_cast<std::uint8_t>(_mode) |
                                          static_cast<std::uint8_t>(_base));
}

using DirectJsonFieldReadFn = const char* (*)(const char* _p, const char* _end,
                                              void* _field_ptr, int _depth);

struct DirectJsonReadFieldDesc {
  DirectJsonFieldReadFn custom_fn;
  std::uint16_t key_off;
  std::uint16_t key_len;
  DirectJsonFieldKind kind;
  std::uint8_t lit_len;
  std::uint16_t lit_off;
};

static_assert(sizeof(DirectJsonReadFieldDesc) == 16U);

constexpr DirectJsonReadFieldDesc make_json_prim_field_desc(
    const std::uint16_t _key_off, const std::uint16_t _key_len,
    const DirectJsonFieldKind _mode, const DirectJsonFieldKind _base) noexcept {
  const auto m = static_cast<std::uint8_t>(_mode);
  const auto b = static_cast<std::uint8_t>(_base);
  if (b == static_cast<std::uint8_t>(DirectJsonFieldKind::BaseNonEmptyString)) {
    const auto tag = static_cast<std::uint8_t>(
        static_cast<std::uint8_t>(
            DirectJsonKnownValidatorTag::NonEmptyStringInPlace) +
        (m >> 4));
    return DirectJsonReadFieldDesc{nullptr, _key_off, _key_len,
                                   DirectJsonFieldKind::Custom, tag, 0U};
  }
  if (b == static_cast<std::uint8_t>(DirectJsonFieldKind::BaseNonNegI64)) {
    const auto tag = static_cast<std::uint8_t>(
        static_cast<std::uint8_t>(
            DirectJsonKnownValidatorTag::NonNegI64InPlace) +
        (m >> 4));
    return DirectJsonReadFieldDesc{nullptr, _key_off, _key_len,
                                   DirectJsonFieldKind::Custom, tag, 0U};
  }
  return DirectJsonReadFieldDesc{nullptr, _key_off, _key_len,
                                 make_json_field_kind(_mode, _base), 0U, 0U};
}

inline constexpr std::uint8_t kDirectPlanUseCursor = 1U << 0;
inline constexpr std::uint8_t kDirectPlanHasOptional = 1U << 1;
inline constexpr std::uint8_t kDirectPlanNoExtraFields = 1U << 2;
inline constexpr std::uint8_t kDirectPlanFailFast = 1U << 3;
inline constexpr std::uint8_t kDirectPlanEmbedNames = 1U << 4;

struct DirectJsonReadStructPlan {
  DirectStructSlowDesc slow_desc;
  std::uint64_t required_mask;
  std::uint16_t n_fields;
  std::uint8_t flags;
  std::uint8_t pad[5]{};
};

static_assert(sizeof(DirectJsonReadStructPlan) %
                  alignof(DirectJsonReadFieldDesc) ==
              0U);

/// Single packed standard-layout COMDAT bundle holding the plan header,
/// per-field descriptors, and `"key":` / literal byte blob contiguously so each
/// struct emits only ONE `.data.rel.ro` COMDAT section with zero internal
/// relocations.
template <std::size_t _kN, std::size_t _kBlobBytes>
struct DirectJsonReadPlanStorage {
  DirectJsonReadStructPlan plan;
  DirectJsonReadFieldDesc fields[_kN];
  char key_blob[_kBlobBytes];
};

using DirectJsonReadPlanStorageSample = DirectJsonReadPlanStorage<1U, 8U>;
static_assert(offsetof(DirectJsonReadPlanStorageSample, plan) == 0U);
static_assert(offsetof(DirectJsonReadPlanStorageSample, fields) ==
              sizeof(DirectJsonReadStructPlan));
static_assert(offsetof(DirectJsonReadPlanStorageSample, key_blob) ==
              sizeof(DirectJsonReadStructPlan) +
                  sizeof(DirectJsonReadFieldDesc));

/// Optional cold extension passed only for TaggedUnion `_ignore_key` or
/// `kLeafStraightLine` cold fall-through resume.
struct DirectJsonTableExt {
  const std::string_view* ignore_key = nullptr;
  std::uint64_t init_seen = 0ULL;
  std::size_t init_next_idx = 0U;
  bool has_resume = false;
  bool init_finished = false;
};

/// Exactly 16 bytes so SysV x86-64 / AAPCS64 return it in registers (`rax:rdx`
/// / `x0:x1`) without hidden `sret` stack traffic. Deferred fast-error state is
/// already carried in `_fast_err_out`.
struct DirectJsonTableReadResult {
  const char* p;
  std::uint64_t seen_mask;
};

static_assert(sizeof(DirectJsonTableReadResult) == 16U);

RFL_API DirectJsonTableReadResult read_json_struct_table(
    const char* _p, const char* _end, const void* _plan_bundle,
    void* const* _field_ptrs, int _depth, DirectFastErrBasic* _fast_err_out);

RFL_API DirectJsonTableReadResult read_json_struct_table_ext(
    const char* _p, const char* _end, const void* _plan_bundle,
    void* const* _field_ptrs, int _depth, DirectFastErrBasic* _fast_err_out,
    const DirectJsonTableExt* _ext);

// ---------------------------------------------------------------------------
// GeoJSON Coordinate-Pair Vector Fast Loop
// ---------------------------------------------------------------------------

template <class E>
inline constexpr bool is_direct_geojson_pair_v =
    (std::is_same_v<E, std::tuple<double, double>> ||
     std::is_same_v<E, std::pair<double, double>> ||
     std::is_same_v<E, std::array<double, 2>>) &&
    !rfl::internal::has_read_reflector<E> &&
    !rfl::internal::has_read_reflector<double>;

template <class E, class A>
RFL_ALWAYS_INLINE const char* read_geojson_pair_vector(
    const char* p, const char* const _end, std::vector<E, A>& _vec) {
  if (_vec.capacity() == 0) _vec.reserve(16U);
  for (;;) {
    if (p >= _end || *p != '[') [[unlikely]] {
      return nullptr;
    }
    p = skip_ws_fast(p + 1, _end);
    double d0 = 0.0;
    p = scan_f64_fast(p, _end, d0);
    if (!p) [[unlikely]] {
      return nullptr;
    }
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ',') [[unlikely]] {
      return nullptr;
    }
    p = skip_ws_fast(p + 1, _end);
    double d1 = 0.0;
    p = scan_f64_fast(p, _end, d1);
    if (!p) [[unlikely]] {
      return nullptr;
    }
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ']') [[unlikely]] {
      return nullptr;
    }
    ++p;
    if constexpr (std::is_same_v<E, std::array<double, 2>>) {
      _vec.push_back(std::array<double, 2>{d0, d1});
    } else {
      _vec.emplace_back(d0, d1);
    }
    p = skip_ws_fast(p, _end);
    if (p < _end && *p == ',') [[likely]] {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    if (p < _end && *p == ']') return p + 1;
    return nullptr;
  }
}

// ---------------------------------------------------------------------------
// Straight-Line Sequential Reader for All-Scalar Required Leaf Structs (4..16)
// ---------------------------------------------------------------------------

template <class FlatList, std::size_t _n, bool _all_simple, bool _has_opt,
          int _pos_extra, bool _any_skip>
consteval bool direct_is_leaf_straight_line() {
  if constexpr (_n < 4U || _n > 16U || !_all_simple || _has_opt ||
                _pos_extra >= 0 || _any_skip) {
    return false;
  } else {
    return []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
      auto is_scalar = [&]<class F>() consteval -> bool {
        using U = std::remove_cvref_t<F>;
        return std::is_arithmetic_v<U> || std::is_same_v<U, std::string>;
      };
      return (true && ... && is_scalar.template operator()<Fs>());
    }(FlatList{});
  }
}

template <class DirectReader, class S, class RefsT, std::size_t _i>
RFL_ALWAYS_INLINE const char* read_leaf_field_seq(
    const char* p, const char* const _end, const RefsT& _refs,
    std::size_t& _matched, bool& _finished, bool& _fell_through,
    const int _depth) {
  using M = typename DirectReader::template StructMeta<S>;
  constexpr std::string_view kName = M::Names::names_[_i];
  constexpr auto kCk = make_prefixed_key_colon<',', kName.size()>(kName);
  constexpr std::size_t kLen = kName.size() + 3U;

  bool key_matched = false;
  if constexpr (_i > 0U) {
    // Compact JSON fast path: match `,"key":` in one memcmp.
    if (static_cast<std::size_t>(_end - p) >= kLen + 1U &&
        std::memcmp(p, kCk.data, kLen + 1U) == 0) [[likely]] {
      p += kLen + 1U;
      key_matched = true;
    } else {
      if (p < _end && static_cast<unsigned char>(*p) <= 0x20U) {
        p = skip_ws_fast(p, _end);
      }
      if (p < _end && *p == '}') {
        _finished = true;
        return p + 1;
      }
      if (p >= _end || *p != ',') [[unlikely]] {
        return nullptr;
      }
      p = skip_ws_fast(p + 1, _end);
    }
  }

  if (!key_matched) {
    if (static_cast<std::size_t>(_end - p) >= kLen &&
        std::memcmp(p, kCk.data + 1, kLen) == 0) [[likely]] {
      p += kLen;
    } else {
      _fell_through = true;
      return p;
    }
  }

  if (p < _end && static_cast<unsigned char>(*p) <= 0x20U) [[unlikely]] {
    p = skip_ws_fast(p, _end);
  }
  p = DirectReader::read_val(p, _end, direct::get_slot<_i>(_refs), _depth);
  if (!p) [[unlikely]] {
    return nullptr;
  }
  _matched = _i + 1U;

  if constexpr (_i + 1U == M::kN) {
    if (p < _end && *p == '}') [[likely]] {
      _finished = true;
      return p + 1;
    }
    p = skip_ws_fast(p, _end);
    if (p < _end && *p == '}') [[likely]] {
      _finished = true;
      return p + 1;
    }
    if (p < _end && *p == ',') {
      _fell_through = true;
      return skip_ws_fast(p + 1, _end);
    }
    return nullptr;
  }
  return p;
}

template <class DirectReader, class S, class RefsT, std::size_t... _is>
RFL_ALWAYS_INLINE const char* read_leaf_struct_seq_impl(
    const char* p, const char* const _end, const RefsT& _refs,
    std::size_t& _matched, bool& _finished_obj, const int _depth,
    std::index_sequence<_is...>) {
  bool fell_through = false;
  bool leaf_ok = true;
  (((!leaf_ok || fell_through || _finished_obj)
        ? void()
        : ((p = read_leaf_field_seq<DirectReader, S, RefsT, _is>(
                p, _end, _refs, _matched, _finished_obj, fell_through, _depth)),
           (!p ? (leaf_ok = false, void()) : void()))),
   ...);
  return leaf_ok ? p : nullptr;
}

template <class DirectReader, class S>
RFL_ALWAYS_INLINE const char* read_leaf_struct_seq(
    const char* p, const char* const _end, S& _target,
    typename DirectReader::template StructMeta<S>::MaskT& _seen,
    std::size_t& _next_idx, bool& _finished_obj, const int _depth) {
  using M = typename DirectReader::template StructMeta<S>;
  const direct::DirectFieldPtrs<typename M::FlatList, false> refs =
      direct::tie_flattened_fields(_target);
  std::size_t matched = 0U;
  p = read_leaf_struct_seq_impl<DirectReader, S>(
      p, _end, refs, matched, _finished_obj, _depth,
      std::make_index_sequence<M::kN>{});
  if (!p) [[unlikely]] {
    return nullptr;
  }
  if (matched == M::kN) [[likely]] {
    _seen = M::kRequiredMask;
    _next_idx = M::kN;
  } else {
    _seen.w[0] = (std::uint64_t{1} << matched) - 1ULL;
    _next_idx = matched;
  }
  return p;
}

}  // namespace rfl::json::internal

#endif
