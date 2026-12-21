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

#include "../../internal/Error.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/bind_to_tuple.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/noinline.hpp"
#include "../../parsing/cold_errors.hpp"
#include "DirectJsonKeyHash.hpp"
#include "DirectJsonPrimitives.hpp"

namespace rfl::json::internal {

// ---------------------------------------------------------------------------
// Zero-DOM NoExtraFields / FailFast Error Collector
// ---------------------------------------------------------------------------

struct DirectFastErrNoExtra {
  static constexpr std::size_t kInlineViewsCap = 16U;
  std::uint64_t missing_mask = 0;
  std::string_view inline_views[kInlineViewsCap]{};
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

  RFL_COLD static void destroy_extra_keys_cold(
      std::vector<std::string>* const _p) noexcept {
    delete _p;
  }

  RFL_ALWAYS_INLINE void record_unused_view(const std::string_view _sv) {
    if (!using_vec && view_count < kInlineViewsCap) [[likely]] {
      inline_views[view_count++] = _sv;
      has_unused_key = true;
      return;
    }
    spill_unused_view_cold(_sv);
  }

  RFL_COLD void ensure_extra_keys() {
    if (!extra_keys) {
      extra_keys = new std::vector<std::string>();
      extra_keys->reserve(static_cast<std::size_t>(view_count) + 4U);
      for (std::size_t i = 0; i < view_count; ++i) {
        extra_keys->emplace_back(inline_views[i]);
      }
      using_vec = true;
    }
    has_unused_key = true;
  }

  RFL_COLD void spill_unused_view_cold(const std::string_view _sv) {
    ensure_extra_keys();
    extra_keys->emplace_back(_sv);
  }

  RFL_COLD void record_unused_owned_cold(std::string&& _key) {
    ensure_extra_keys();
    extra_keys->push_back(std::move(_key));
  }
};

template <bool _with_default>
RFL_COLD Error finalize_no_extra_error_cold(
    const DirectFastErrNoExtra& _fe, const std::string_view* const _names,
    const std::size_t _n) {
  const std::size_t key_cnt = _fe.using_vec
                                  ? _fe.extra_keys->size()
                                  : static_cast<std::size_t>(_fe.view_count);
  const std::size_t miss_cnt =
      static_cast<std::size_t>(std::popcount(_fe.missing_mask));
  const std::size_t total = key_cnt + miss_cnt;
  if (total == 1U && key_cnt == 1U) {
    const std::string_view key = _fe.using_vec
                                     ? std::string_view((*_fe.extra_keys)[0])
                                     : _fe.inline_views[0];
    if constexpr (_with_default) {
      return parsing::make_unused_field_with_default_error(key);
    } else {
      return Error::make_lazy_unused_field(key);
    }
  }

  constexpr std::size_t kErrLimit = 10U;
  std::string what;
  what.reserve(24U + (total < kErrLimit ? total : kErrLimit) *
                         (_with_default ? 128U : 48U));
  what.append("Found ");
  what.append(std::to_string(total));
  what.append(" errors:");

  std::vector<rfl::internal::ErrorDetail> details;
  details.reserve(total);

  std::size_t err_idx = 0U;
  auto append_one = [&](const std::string_view _seg, const std::string_view _p1,
                        const std::string_view _p2) {
    std::string msg;
    msg.reserve(_p1.size() + _seg.size() + _p2.size());
    msg.append(_p1);
    msg.append(_seg);
    msg.append(_p2);
    if (err_idx < kErrLimit) {
      what.push_back('\n');
      what.append(std::to_string(err_idx + 1U));
      what.append(") ");
      if (msg.find('\n') == std::string::npos) [[likely]] {
        what.append(msg);
      } else {
        for (const char ch : msg) {
          if (ch == '\n')
            what.append("\n    ");
          else
            what.push_back(ch);
        }
      }
    }
    ++err_idx;
    rfl::internal::ErrorDetail det;
    det.path.emplace_back(std::string(_seg));
    det.message = std::move(msg);
    details.push_back(std::move(det));
  };

  constexpr std::string_view kUnusedPrefix = "Value named '";
  constexpr std::string_view kUnusedSuffix =
      _with_default
          ? "' not used. Remove the rfl::NoExtraFields processor or add "
            "rfl::ExtraFields to avoid this error message."
          : "' not used.";
  if (_fe.using_vec) {
    for (const auto& k : *_fe.extra_keys) {
      append_one(k, kUnusedPrefix, kUnusedSuffix);
    }
  } else {
    for (std::size_t i = 0; i < key_cnt; ++i) {
      append_one(_fe.inline_views[i], kUnusedPrefix, kUnusedSuffix);
    }
  }

  std::uint64_t m = _fe.missing_mask;
  while (m != 0ULL) {
    const auto i = static_cast<std::size_t>(std::countr_zero(m));
    m &= (m - 1ULL);
    if (i < _n) append_one(_names[i], "Field named '", "' not found.");
  }

  if (total > kErrLimit) {
    what.append(
        "\n...\nMore than 10 errors occurred, but I am only showing "
        "the first 10.");
  }
  return Error(std::move(what), std::move(details));
}

template <bool _fail_fast, bool _with_default>
RFL_ALWAYS_INLINE Error finish_no_extra_fast_err(
    const DirectFastErrNoExtra& _fe, const std::string_view* const _names,
    const std::size_t _n) {
  if constexpr (_fail_fast && !_with_default) {
    if (!_fe.using_vec) [[likely]] {
      return Error::make_lazy_unused_field(_fe.inline_views[0]);
    }
  }
  return finalize_no_extra_error_cold<_with_default>(_fe, _names, _n);
}

// ---------------------------------------------------------------------------
// Bounded O(1)-Prefix Vector Pre-Sizing Helper
// ---------------------------------------------------------------------------

/// Estimates a bounded initial capacity for arrays of small delimited elements
/// (GeoJSON pairs, fixed tuples/arrays, small trivially-copyable structs) by
/// scanning at most 128 bytes from `_p` (zero full-buffer rescan, zero hot-loop
/// overhead):
/// - Tiny arrays whose closing `_close` + `]` appears within 128 bytes reserve
///   the exact observed element count (no wasted memory on 1..N-element arrays).
/// - Malformed inputs lacking at least 2 closing delimiters within 128 bytes
///   stay capped at a tiny reserve (`4`), preventing speculative allocation.
/// - Valid larger arrays reserve up to `_max_cap`, clamped by `rem / avg_bytes`
///   and `rem / _min_elem_bytes + 1`.
RFL_NOINLINE inline std::size_t estimate_small_vec_init_cap(
    const char* const _p, const char* const _end, const char _open,
    const char _close, const std::size_t _min_elem_bytes,
    const std::size_t _max_cap) noexcept {
  const std::size_t rem = static_cast<std::size_t>(_end - _p);
  if (rem == 0U || *_p != _open) [[unlikely]] {
    return 4U;
  }
  const std::size_t max_possible = rem / _min_elem_bytes + 1U;
  const std::size_t sample = rem < 128U ? rem : 128U;
  std::size_t elems = 0U;
  for (std::size_t k = 0U; k + 1U < sample; ++k) {
    if (_p[k] == _close) {
      ++elems;
      if (_p[k + 1U] == ']') {
        return elems < _max_cap ? elems : _max_cap;
      }
    }
  }
  if (elems < 2U) {
    const std::size_t small_cap = (elems == 1U) ? 8U : 4U;
    return max_possible < small_cap ? max_possible : small_cap;
  }
  const std::size_t avg = sample / elems;
  const std::size_t denom = avg > _min_elem_bytes ? avg : _min_elem_bytes;
  const std::size_t est = rem / denom + 1U;
  std::size_t cap = est < _max_cap ? est : _max_cap;
  if (max_possible < cap) cap = max_possible;
  return cap > 4U ? cap : 4U;
}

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
  if (_vec.capacity() == 0) {
    _vec.reserve(estimate_small_vec_init_cap(p, _end, '[', ']', 6U, 128U));
  }
  if (p >= _end || *p != '[') [[unlikely]] {
    return nullptr;
  }
  ++p;
  for (;;) {
    if (p < _end && static_cast<unsigned char>(*p) <= 0x20U) [[unlikely]] {
      p = skip_ws_slow(p, _end);
    }
    double d0 = 0.0;
    p = scan_f64_fast(p, _end, d0);
    if (!p) [[unlikely]] {
      return nullptr;
    }
    if (static_cast<std::size_t>(_end - p) >= 2U && p[0] == ',' &&
        static_cast<unsigned char>(p[1]) > 0x20U) [[likely]] {
      ++p;
    } else {
      p = skip_ws_fast(p, _end);
      if (p >= _end || *p != ',') [[unlikely]] {
        return nullptr;
      }
      p = skip_ws_fast(p + 1, _end);
    }
    double d1 = 0.0;
    p = scan_f64_fast(p, _end, d1);
    if (!p) [[unlikely]] {
      return nullptr;
    }
    if (static_cast<std::size_t>(_end - p) >= 3U && p[0] == ']' &&
        p[1] == ',' && p[2] == '[') [[likely]] {
      p += 3;
      if constexpr (std::is_same_v<E, std::array<double, 2>>) {
        _vec.push_back(std::array<double, 2>{d0, d1});
      } else {
        _vec.emplace_back(d0, d1);
      }
      continue;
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
      if (p >= _end || *p != '[') [[unlikely]] {
        return nullptr;
      }
      ++p;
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
