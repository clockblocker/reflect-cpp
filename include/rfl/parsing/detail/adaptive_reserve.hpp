#ifndef RFL_PARSING_DETAIL_ADAPTIVE_RESERVE_HPP_
#define RFL_PARSING_DETAIL_ADAPTIVE_RESERVE_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"

namespace rfl::parsing::detail {

template <class W>
concept HasReserveHint = requires(const W& w) {
  { w.current_size() } -> std::convertible_to<std::size_t>;
  w.reserve_hint(std::size_t{});
};

/// Two-stage skew- and volume-bounded adaptive reserve estimator shared by
/// `VectorParser` and `MapParser` (SIMP-173 / SIMP-178 / SIMP-187 / SIMP-192).
///
/// - Stage 1 (`idx == 8`): collects per-element byte deltas across the first 8
///   elements, drops the largest observation (`s[7]`), declines on high
///   dispersion (`s[6] > s[4] * 4 + 64`), and bounds the speculative jump by
///   observed output volume (`min(256 KiB, max(64 KiB, observed * 8))`).
/// - Stage 2 (`idx == 64`, reached only when `total > 64`, `cur_pos < 4 MiB`,
///   and Stage 1 was capped or declined): groups `[8..63]` into 8 buckets of 7
///   elements in the same `deltas[8]` buffer and runs `estimate_remaining()`,
///   ensuring single-element spikes (`v[8]=16 KiB` among 100k empty strings)
///   and bursts are trimmed/rejected identically to Stage 1.
/// - Total-target cap: every speculative jump is clamped so `cur_pos + extra <=
///   kMaxAdaptiveReserve` (4 MiB, matching Writer's TLS retention cap). No
///   speculative hint ever evicts TLS or allocates > 4 MiB; allocations above
///   4 MiB are demand-driven by the writer's own growth policy.
struct AdaptiveReserveSampler {
  static constexpr std::size_t kMinTotal = 16U;
  static constexpr std::uint8_t kWindow = 8U;
  static constexpr std::uint8_t kStage2Group = 7U;
  static constexpr std::uint8_t kStage2Idx =
      static_cast<std::uint8_t>(kWindow + kWindow * kStage2Group);  // 64
  static constexpr std::size_t kStage1Floor = 64U * 1024U;
  static constexpr std::size_t kStage1MaxCap = 256U * 1024U;
  static constexpr std::size_t kMaxAdaptiveReserve = 4U * 1024U * 1024U;

  std::size_t total = 0U;
  std::size_t start_pos = 0U;
  std::size_t prev_pos = 0U;
  std::uint8_t idx = 0U;
  std::uint8_t next_sample_idx =
      static_cast<std::uint8_t>(kWindow + kStage2Group);
  std::uint8_t bucket_idx = 0U;
  bool active = false;
  // Uninitialized until written sequentially in `after_element_active()`
  // (all `kWindow` slots are populated before `estimate_remaining()` reads
  // them), preventing 64B AVX2 YMM zeroing and `vzeroupper` emission in
  // every container-write prologue.
  std::array<std::size_t, kWindow> deltas;

  AdaptiveReserveSampler(const std::size_t _total,
                         const std::size_t _start_pos) noexcept
      : total(_total),
        start_pos(_start_pos),
        prev_pos(_start_pos),
        active(_total >= kMinTotal && _start_pos < kMaxAdaptiveReserve) {}

  static std::size_t project_remaining(const std::size_t avg_per_unit,
                                       const std::size_t remaining_units,
                                       const std::size_t cur_pos) noexcept {
    if (avg_per_unit == 0U || remaining_units == 0U ||
        cur_pos >= kMaxAdaptiveReserve) {
      return 0U;
    }
    const std::size_t max_extra = kMaxAdaptiveReserve - cur_pos;
    if (avg_per_unit >= max_extra) {
      return max_extra;
    }
    const std::size_t per_unit = avg_per_unit + (avg_per_unit >> 3U) + 1U;
    if (per_unit >= max_extra || remaining_units > max_extra / per_unit) {
      return max_extra;
    }
    return remaining_units * per_unit;
  }

  static std::size_t estimate_remaining(std::array<std::size_t, kWindow> s,
                                        const std::size_t remaining_units,
                                        const std::size_t cur_pos) noexcept {
    for (std::size_t i = 1U; i < kWindow; ++i) {
      const std::size_t key = s[i];
      std::size_t j = i;
      while (j > 0U && s[j - 1U] > key) {
        s[j] = s[j - 1U];
        --j;
      }
      s[j] = key;
    }
    // Decline on extreme single-value magnitude or multi-outlier dispersion
    // (even after dropping max s[7]), avoiding overflow on synthetic inputs.
    if (s[6] > kMaxAdaptiveReserve ||
        (s[4] <= (kMaxAdaptiveReserve - 64U) / 4U && s[6] > s[4] * 4U + 64U)) {
      return 0U;
    }
    std::size_t sum7 = 0U;
    for (std::size_t i = 0U; i < kWindow - 1U; ++i) {
      sum7 += s[i];
    }
    if (sum7 == 0U) {
      return 0U;
    }
    const std::size_t trimmed_avg = 1U + (sum7 - 1U) / (kWindow - 1U);
    return project_remaining(trimmed_avg, remaining_units, cur_pos);
  }

  template <HasReserveHint W>
  RFL_ALWAYS_INLINE void after_element(const W& _w) noexcept(
      noexcept(_w.current_size()) &&
      std::is_nothrow_convertible_v<decltype(_w.current_size()), std::size_t> &&
      noexcept(_w.reserve_hint(std::size_t{}))) {
    if (active) [[unlikely]] {
      after_element_active(_w);
    }
  }

  template <HasReserveHint W>
  RFL_COLD void after_element_active(const W& _w) noexcept(
      noexcept(_w.current_size()) &&
      std::is_nothrow_convertible_v<decltype(_w.current_size()), std::size_t> &&
      noexcept(_w.reserve_hint(std::size_t{}))) {
    if (idx < kWindow) {
      const std::size_t cur_pos = _w.current_size();
      deltas[idx] = cur_pos > prev_pos ? (cur_pos - prev_pos) : 0U;
      prev_pos = cur_pos;
      ++idx;
      if (idx == kWindow) {
        if (cur_pos >= kMaxAdaptiveReserve) {
          active = false;
          return;
        }
        const std::size_t est =
            estimate_remaining(deltas, total - kWindow, cur_pos);
        const std::size_t observed =
            cur_pos > start_pos ? (cur_pos - start_pos) : 0U;
        const std::size_t scaled_obs =
            observed > kStage1MaxCap / 8U ? kStage1MaxCap : (observed * 8U);
        const std::size_t stage1_cap =
            scaled_obs > kStage1Floor ? scaled_obs : kStage1Floor;
        const std::size_t capped = est > stage1_cap ? stage1_cap : est;
        // Continue to Stage 2 only when more elements remain and Stage 1
        // either declined or was volume-capped. Update `active` before
        // invoking `_w.reserve_hint` so throwing writers match Stage 2.
        if (total <= kStage2Idx || (est > 0U && est <= stage1_cap)) {
          active = false;
        }
        if (capped > 0U) {
          _w.reserve_hint(capped);
        }
      }
      return;
    }
    ++idx;
    if (idx == next_sample_idx) {
      const std::size_t cur_pos = _w.current_size();
      if (cur_pos >= kMaxAdaptiveReserve) {
        active = false;
        return;
      }
      deltas[bucket_idx++] = cur_pos > prev_pos ? (cur_pos - prev_pos) : 0U;
      prev_pos = cur_pos;
      next_sample_idx = static_cast<std::uint8_t>(next_sample_idx + kStage2Group);
      if (bucket_idx == kWindow) {
        active = false;
        const std::size_t rem_groups =
            (total - kStage2Idx + (kStage2Group - 1U)) / kStage2Group;
        const std::size_t est2 =
            estimate_remaining(deltas, rem_groups, cur_pos);
        if (est2 > 0U) {
          _w.reserve_hint(est2);
        }
      }
    }
  }
};

}  // namespace rfl::parsing::detail

#endif
