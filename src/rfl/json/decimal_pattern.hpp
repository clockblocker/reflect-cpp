#ifndef RFL_JSON_DECIMAL_PATTERN_HPP_
#define RFL_JSON_DECIMAL_PATTERN_HPP_

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "rfl/parsing/schema/ValidationType.hpp"

namespace rfl::json::internal {

// JSON Schema's numeric keywords have no effect on strings. Split an inclusive
// range into decimal prefixes. Only the two edge prefixes need subdivision.
class DecimalPattern {
 public:
  template <class I>
  void add(I lo, I hi) {
    if (lo > hi) return;
    if constexpr (std::is_signed_v<I>) {
      if (lo < 0) {
        // Unsigned subtraction also handles INT64_MIN.
        magnitudes("-", hi < 0 ? 0ULL - hi : 1, 0ULL - lo);
        if (hi < 0) return;
        lo = 0;
      }
    }
    magnitudes("", lo, hi);
  }

  std::string pattern() const {
    return alternatives_.empty() ? "^(?!)"
                                 : "^(?:" + alternatives_ + ")(?![\\s\\S])";
  }

 private:
  std::string alternatives_;

  void append(const std::string& part) {
    if (!alternatives_.empty()) alternatives_ += '|';
    alternatives_ += part;
  }

  void digits(std::string prefix, std::string_view lo, std::string_view hi) {
    const auto i = lo.find_first_not_of('0');
    if (i == std::string_view::npos && hi.find_first_not_of('9') == i) {
      if (!lo.empty()) prefix += "[0-9]{" + std::to_string(lo.size()) + "}";
      append(prefix);
      return;
    }
    if (lo == hi) {
      prefix += lo;
      append(prefix);
      return;
    }
    char first = lo.front(), last = hi.front();
    lo.remove_prefix(1);
    hi.remove_prefix(1);
    if (first == last) return digits(prefix + first, lo, hi);
    if (lo.find_first_not_of('0') != std::string_view::npos)
      digits(prefix + first++, lo, std::string(lo.size(), '9'));
    if (hi.find_first_not_of('9') != std::string_view::npos)
      digits(prefix + last--, std::string(hi.size(), '0'), hi);
    if (first > last) return;
    if (first == last)
      prefix += first;
    else
      prefix += std::string("[") + first + "-" + last + "]";
    if (!lo.empty()) prefix += "[0-9]{" + std::to_string(lo.size()) + "}";
    append(prefix);
  }

  void magnitudes(const std::string& sign, std::uint64_t lo, std::uint64_t hi) {
    const auto a = std::to_string(lo), b = std::to_string(hi);
    if (a.size() == b.size()) return digits(sign, a, b);
    digits(sign, a, std::string(a.size(), '9'));
    if (b.size() > a.size() + 1)
      append(sign + "[1-9][0-9]{" + std::to_string(a.size()) + "," +
             std::to_string(b.size() - 2) + "}");
    digits(sign, "1" + std::string(b.size() - 1, '0'), b);
  }
};

template <class I, class Rule = std::nullptr_t>
std::string decimal_pattern(const Rule& rule = nullptr) {
  using V = parsing::schema::ValidationType;
  constexpr I lo = (std::numeric_limits<I>::min)();
  constexpr I hi = (std::numeric_limits<I>::max)();
  DecimalPattern result;
  if constexpr (std::is_same_v<Rule, std::nullptr_t>) {
    result.add(lo, hi);
  } else {
    // Match the native validators' static_cast<T>(threshold).
    rule.value_.visit([&](auto n) {
      if constexpr (std::is_floating_point_v<decltype(n)>) {
        if (!(n >= static_cast<double>(lo) && n < static_cast<double>(hi)))
          return;
      }
      const I v = static_cast<I>(n);
      if constexpr (std::is_same_v<Rule, V::Minimum>) result.add(v, hi);
      if constexpr (std::is_same_v<Rule, V::Maximum>) result.add(lo, v);
      if constexpr (std::is_same_v<Rule, V::EqualTo>) result.add(v, v);
      if constexpr (std::is_same_v<Rule, V::ExclusiveMinimum> ||
                    std::is_same_v<Rule, V::NotEqualTo>) {
        if (v != hi) result.add<I>(v + 1, hi);
      }
      if constexpr (std::is_same_v<Rule, V::ExclusiveMaximum> ||
                    std::is_same_v<Rule, V::NotEqualTo>) {
        if (v != lo) result.add<I>(lo, v - 1);
      }
    });
  }
  return result.pattern();
}

}  // namespace rfl::json::internal
#endif
