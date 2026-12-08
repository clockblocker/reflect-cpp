#ifndef RFL_INTERNAL_ENUMS_LOOKUP_HPP_
#define RFL_INTERNAL_ENUMS_LOOKUP_HPP_

#include <cstddef>
#include <optional>
#include <string_view>
#include <type_traits>

namespace rfl::internal::enums {

inline constexpr std::size_t kLinearScanThreshold = 16;

inline constexpr bool shortlex_less(const std::string_view _a,
                                    const std::string_view _b) noexcept {
  if (_a.size() != _b.size()) {
    return _a.size() < _b.size();
  }
  return _a < _b;
}

template <class Container, class Compare>
constexpr void heapsort(Container& _c, const Compare& _less) {
  const std::size_t n = _c.size();
  const auto sift_down = [&](std::size_t _root, const std::size_t _end) {
    while (_root * 2 + 1 < _end) {
      std::size_t child = _root * 2 + 1;
      if (child + 1 < _end && _less(_c[child], _c[child + 1])) {
        ++child;
      }
      if (!_less(_c[_root], _c[child])) {
        return;
      }
      auto tmp = _c[_root];
      _c[_root] = _c[child];
      _c[child] = tmp;
      _root = child;
    }
  };
  for (std::size_t start = n / 2; start > 0; --start) {
    sift_down(start - 1, n);
  }
  for (std::size_t end = n; end > 1; --end) {
    auto tmp = _c[0];
    _c[0] = _c[end - 1];
    _c[end - 1] = tmp;
    sift_down(0, end - 1);
  }
}

inline bool string_view_equals(const std::string_view _a,
                               const std::string_view _b) noexcept {
  return _a.size() == _b.size() &&
         (_a.empty() ||
          std::char_traits<char>::compare(_a.data(), _b.data(), _a.size()) ==
              0);
}

// Binary search over a shortlex-sorted range of (std::string_view, EnumType).
template <class EnumType, class Range>
std::optional<EnumType> binary_search_by_name(
    const Range& _sorted, const std::string_view _name) noexcept {
  std::size_t lo = 0;
  std::size_t hi = _sorted.size();
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    const std::string_view entry_name = _sorted[mid].first;
    if (entry_name.size() != _name.size()) {
      if (entry_name.size() < _name.size()) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    } else {
      const int cmp = _name.empty()
                          ? 0
                          : std::char_traits<char>::compare(
                                entry_name.data(), _name.data(), _name.size());
      if (cmp < 0) {
        lo = mid + 1;
      } else if (cmp > 0) {
        hi = mid;
      } else {
        return _sorted[mid].second;
      }
    }
  }
  return std::nullopt;
}

// Binary search over an ascending-value-sorted range of (EnumType, string_view).
template <class EnumType, class Range>
std::optional<std::string_view> binary_search_by_value(
    const Range& _sorted, const EnumType _val) noexcept {
  using Underlying = std::underlying_type_t<EnumType>;
  const auto target = static_cast<Underlying>(_val);
  std::size_t lo = 0;
  std::size_t hi = _sorted.size();
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    const auto mid_val = static_cast<Underlying>(_sorted[mid].first);
    if (mid_val < target) {
      lo = mid + 1;
    } else if (mid_val > target) {
      hi = mid;
    } else {
      return std::string_view(_sorted[mid].second);
    }
  }
  return std::nullopt;
}

}  // namespace rfl::internal::enums

#endif
