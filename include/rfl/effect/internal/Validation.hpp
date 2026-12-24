#ifndef RFL_EFFECT_INTERNAL_VALIDATION_HPP_
#define RFL_EFFECT_INTERNAL_VALIDATION_HPP_

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../../Result.hpp"
#include "../../Variant.hpp"
#include "../../json/write.hpp"
#include "../../parsing/schema/Type.hpp"
#include "../../parsing/schema/ValidationType.hpp"

namespace rfl::effect::internal::validation {

using Type = parsing::schema::Type;
using Rule = parsing::schema::ValidationType;

template <class T>
inline bool is(const Type& type) {
  return rfl::holds_alternative<T>(type.variant_);
}

using Range = Type::BoundedInteger;

inline std::optional<Range> int64_range(const Type& type) {
  if (is<Type::Int64>(type)) return Range{INT64_MIN, INT64_MAX};
  if (is<Type::UInt64>(type)) return Range{0, UINT64_MAX};
  if (const auto* range = rfl::get_if<Range>(&type.variant_);
      range && range->maximum_ > UINT32_MAX)
    return *range;
  return std::nullopt;
}

inline Result<std::string> bigint_bound(const Rule::BoundValue& value,
                                        const Range& range) {
  return value.visit([&](auto n) -> Result<std::string> {
    if constexpr (std::is_same_v<decltype(n), double>) {
      if (!std::isfinite(n) || std::trunc(n) != n ||
          std::abs(n) > 9007199254740991.0)
        return error("Inexact integer validator bound");
      return bigint_bound(Rule::BoundValue{static_cast<std::int64_t>(n)},
                          range);
    } else {
      if (std::cmp_less(n, range.minimum_) ||
          std::cmp_greater(n, range.maximum_))
        return error("Validator bound outside field range");
      return std::to_string(n) + "n";
    }
  });
}

// JS number literals cannot faithfully express arbitrary 64-bit bounds.
inline Result<std::string> bound(const Rule::BoundValue& value,
                                 const Type& type) {
  return value.visit([&](auto n) -> Result<std::string> {
    using N = decltype(n);
    if constexpr (std::is_same_v<N, double>) {
      if (!std::isfinite(n)) return error("Non-finite validator bound");
    } else {
      constexpr std::int64_t limit = 9007199254740991LL;
      if (n > limit)
        return error("Validator bound exceeds JS safe integer range");
      if constexpr (std::is_signed_v<N>) {
        if (n < -limit)
          return error("Validator bound exceeds JS safe integer range");
      }
    }
    const auto number = static_cast<double>(n);
    if (is<Type::Float>(type)) {
      const auto rounded = static_cast<float>(n);
      if (!std::isfinite(rounded))
        return error("Validator bound exceeds float range");
      return json::write(static_cast<double>(rounded));
    }
    if (!is<Type::Double>(type)) {
      if (std::trunc(number) != number || std::abs(number) > 9007199254740991.0)
        return error("Inexact integer validator bound");
      if ((is<Type::UInt32>(type) && (number < 0 || number > 4294967295.0)) ||
          (is<Type::UInt64>(type) && number < 0) ||
          (is<Type::Int32>(type) &&
           (number < -2147483648.0 || number > 2147483647.0)))
        return error("Validator bound outside field range");
      if (const auto* range = rfl::get_if<Type::BoundedInteger>(&type.variant_);
          range && (number < static_cast<double>(range->minimum_) ||
                    number > static_cast<double>(range->maximum_)))
        return error("Validator bound outside field range");
    }
    return json::write(n);
  });
}

// CTRE matches the entire std::string. Only accept syntax shared by CTRE
// and ECMAScript. In particular, never turn a PCRE escape into a JS literal.
inline Result<std::string> pattern(std::string_view regex, bool as_check) {
  // ParserBitset uses this exact end-of-input assertion.
  constexpr std::string_view end = R"((?![\s\S]))";
  if (regex.ends_with(end)) regex.remove_suffix(end.size());
  std::string translated;
  bool in_class = false;
  bool bytes = false;
  for (std::size_t i = 0; i < regex.size(); ++i) {
    const auto c = regex[i];
    if (static_cast<unsigned char>(c) >= 128)
      return error("Non-ASCII pattern source is unsupported in Effect");
    if (c == '\\') {
      constexpr std::string_view escapes = R"(dDwWnrtf\^$.*+?()[]{}|/-)";
      if (++i == regex.size()) return error("Incomplete Effect pattern escape");
      if (regex[i] == 's' || (regex[i] == 'S' && !in_class)) {
        // CTRE's whitespace set is ASCII, unlike ECMAScript's.
        if (!in_class) translated += regex[i] == 'S' ? "[^" : "[";
        translated += R"(\x09-\x0D )";
        if (!in_class) translated += ']';
        bytes |= regex[i] == 'S';
        continue;
      }
      if (escapes.find(regex[i]) == std::string_view::npos)
        return error("Unsupported Effect pattern escape");
      bytes |= regex[i] == 'D' || regex[i] == 'W';
      translated += regex.substr(i - 1, 2);
      continue;
    }
    if (c == '[') {
      if (in_class) return error("Unsupported nested pattern class");
      in_class = true;
      bytes |= regex.substr(i).starts_with("[^");
    } else if (c == ']') {
      in_class = false;
    } else if (!in_class) {
      const auto tail = regex.substr(i);
      if ((tail.starts_with("(?") && !tail.starts_with("(?:")) ||
          tail.starts_with("*+") || tail.starts_with("++") ||
          tail.starts_with("?+") || tail.starts_with("}+"))
        return error("Unsupported Effect pattern construct");
      bytes |= c == '.';
    }
    translated += c;
  }
  if (in_class) return error("Unterminated pattern class");
  const auto regexp = "new globalThis.RegExp(" +
                      json::write("^(?:" + translated + ")$") +
                      (bytes ? ", \"s\")" : ")");
  if (as_check && !bytes) return "Schema.isPattern(" + regexp + ")";
  // A wildcard or complemented class consumes one byte, even for non-ASCII
  // input. Positive ASCII classes can match the original string directly.
  const auto input =
      bytes
          ? "globalThis.Array.from(new globalThis.TextEncoder().encode(value), "
            "(byte) => globalThis.String.fromCharCode(byte)).join(\"\")"
          : "value";
  const auto test = regexp + ".test(" + input + ")";
  if (!as_check) return test;
  return "Schema.makeFilter((value) => " + test + ", { expected: " +
         json::write("a string matching " + std::string(regex)) + " })";
}

inline Result<std::string> size_of(const Type& type) {
  if (is<Type::String>(type))
    return std::string("new globalThis.TextEncoder().encode(value).length");
  if (is<Type::StringMap>(type))
    return std::string("globalThis.Object.keys(value).length");
  if (is<Type::TypedArray>(type) || is<Type::FixedSizeTypedArray>(type) ||
      is<Type::Tuple>(type) || is<Type::Bytestring>(type) ||
      is<Type::Vectorstring>(type))
    return std::string("value.length");
  return error("Unsupported Effect size validator target");
}

// Use Effect's built-in checks when possible. A disjunction or exclusive
// choice needs a single predicate over its entire subtree.
enum class Mode { Check, Predicate };

inline Result<std::string> checks(const Rule& rule, const Type& type,
                                  std::optional<Range> bigint = std::nullopt,
                                  Mode mode = Mode::Check,
                                  const std::string& input = "value") {
  const bool as_check = mode == Mode::Check;
  const auto filter = [&](const std::string& test,
                          const std::string& expected) {
    if (!as_check) return test;
    return "Schema.makeFilter((value) => " + test +
           ", { expected: " + json::write(expected) + " })";
  };
  return rule.variant_.visit([&](const auto& v) -> Result<std::string> {
    using V = std::remove_cvref_t<decltype(v)>;
    if constexpr (std::is_same_v<V, Rule::AllOf> ||
                  std::is_same_v<V, Rule::AnyOf> ||
                  std::is_same_v<V, Rule::OneOf>) {
      if (v.types_.empty())
        return error("Validator provided no portable constraints for Effect");
      constexpr bool one = std::is_same_v<V, Rule::OneOf>;
      constexpr bool all = std::is_same_v<V, Rule::AllOf>;
      const bool separate = all && as_check;
      const auto separator = (one || separate) ? ", " : (all ? " && " : " || ");
      std::string terms;
      for (const auto& child : v.types_) {
        auto term = checks(child, type, bigint,
                           separate ? Mode::Check : Mode::Predicate, input);
        if (!term) return error(term.error());
        if (!terms.empty()) terms += separator;
        terms += *term;
      }
      if (separate) return terms;
      if constexpr (one)
        return filter("([" + terms + "].filter((ok) => ok).length === 1)",
                      "exactly one matching constraint");
      return filter("(" + terms + ")", "a matching alternative");
    } else if constexpr (std::is_same_v<V, Rule::Size>) {
      const auto size = size_of(type);
      if (!size) return error(size.error());
      return checks(*v.size_limit_, Type{Type::UInt64{}}, std::nullopt, mode,
                    *size);
    } else if constexpr (std::is_same_v<V, Rule::Regex>) {
      if (!is<Type::String>(type))
        return error("Expected string for Effect pattern");
      return pattern(v.pattern_, as_check);
    } else {
      if (!(is<Type::UInt32>(type) || is<Type::Int32>(type) ||
            is<Type::UInt64>(type) || is<Type::Int64>(type) ||
            is<Type::Integer>(type) || is<Type::BoundedInteger>(type) ||
            is<Type::Float>(type) || is<Type::Double>(type)))
        return error("Expected number for Effect comparison");
      const auto n =
          bigint ? bigint_bound(v.value_, *bigint) : bound(v.value_, type);
      if (!n) return error(n.error());
      const bool single = is<Type::Float>(type);
      const auto compare = [&](std::string op, std::string builtin = {}) {
        if (as_check && !builtin.empty() && input == "value" && !single)
          return "Schema." + builtin + (bigint ? "BigInt(" : "(") + *n + ")";
        const auto lhs =
            single ? "globalThis.Math.fround(" + input + ")" : input;
        const auto what = input == "value" ? "a value " : "a size ";
        return filter(lhs + " " + op + " " + *n, what + op + " " + *n);
      };
      if constexpr (std::is_same_v<V, Rule::Minimum>)
        return compare(">=", "isGreaterThanOrEqualTo");
      if constexpr (std::is_same_v<V, Rule::Maximum>)
        return compare("<=", "isLessThanOrEqualTo");
      if constexpr (std::is_same_v<V, Rule::ExclusiveMinimum>)
        return compare(">", "isGreaterThan");
      if constexpr (std::is_same_v<V, Rule::ExclusiveMaximum>)
        return compare("<", "isLessThan");
      if constexpr (std::is_same_v<V, Rule::EqualTo>) return compare("===");
      if constexpr (std::is_same_v<V, Rule::NotEqualTo>) return compare("!==");
      return error("Unsupported Effect validator");
    }
  });
}

}  // namespace rfl::effect::internal::validation

#endif
