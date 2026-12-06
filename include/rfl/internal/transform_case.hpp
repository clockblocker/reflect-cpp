#ifndef RFL_INTERNAL_TRANSFORMSNAKECASE_HPP_
#define RFL_INTERNAL_TRANSFORMSNAKECASE_HPP_

#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "StringLiteral.hpp"
#include "is_rename.hpp"

namespace rfl::internal {

constexpr bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }

constexpr char to_upper(char c) {
  return c >= 'a' && c <= 'z' ? c + ('A' - 'a') : c;
}

constexpr char to_lower(char c) { return is_upper(c) ? c - ('A' - 'a') : c; }

/// Transforms the field name to all uppercase letters.
template <internal::StringLiteral _name>
consteval auto to_all_caps() {
  constexpr auto src = _name.string_view();
  constexpr auto len = src.size();

  auto result = std::array<char, len + 1>{};
  for (std::size_t i = 0; i < len; ++i) {
    result[i] = to_upper(src[i]);
  }
  return StringLiteral<len + 1>(result);
}

/// Transforms the field name from snake_case to camelCase or PascalCase.
template <internal::StringLiteral _name, bool _capitalize>
consteval auto transform_snake_case() {
  constexpr auto src = _name.string_view();
  constexpr auto len = [&]() {
    std::size_t n = 0;
    for (const char c : src) {
      if (c != '_') ++n;
    }
    return n;
  }();

  auto result = std::array<char, len + 1>{};
  if constexpr (len == 0) return StringLiteral<len + 1>(result);
  result[0] = _capitalize ? to_upper(src[0]) : to_lower(src[0]);
  std::size_t shift = 1;
  for (std::size_t i = 1; i < src.size(); ++i) {
    if (src[i] == '_') continue;
    result[shift] = src[i - 1] == '_' ? to_upper(src[i]) : src[i];
    ++shift;
  }
  return StringLiteral<len + 1>(result);
}

/// Transforms the field name from camel case to snake case.
template <internal::StringLiteral _name>
consteval auto transform_camel_case() {
  constexpr auto src = _name.string_view();
  constexpr auto len = [&]() {
    std::size_t n = src.size();
    for (const char c : src) {
      if (is_upper(c)) ++n;
    }
    return n;
  }();

  auto result = std::array<char, len + 1>{};
  std::size_t shift = len;
  for (std::size_t i = src.size(); i > 0; --i) {
    const char c = src[i - 1];
    result[--shift] = to_lower(c);
    if (is_upper(c)) result[--shift] = '_';
  }

  if constexpr (!src.empty() && is_upper(src[0])) {
    return StringLiteral<len>(result.data() + 1);
  } else {
    return StringLiteral<len + 1>(result);
  }
}

/// Transforms the field name from snake_case to kebab-case.
template <internal::StringLiteral _name>
consteval auto transform_snake_to_kebab() {
  constexpr auto src = _name.string_view();

  auto result = std::array<char, src.size() + 1>{};
  std::size_t shift = 0;
  for (const char c : src) {
    result[shift++] = c == '_' ? '-' : c;
  }
  return StringLiteral<src.size() + 1>(result);
}

struct SnakeCaseToCamelCaseTransform {
  template <StringLiteral _name>
  static consteval auto apply() {
    return transform_snake_case<_name, /*_capitalize=*/false>();
  }
};

struct SnakeCaseToPascalCaseTransform {
  template <StringLiteral _name>
  static consteval auto apply() {
    return transform_snake_case<_name, /*_capitalize=*/true>();
  }
};

struct SnakeCaseToKebabCaseTransform {
  template <StringLiteral _name>
  static consteval auto apply() {
    return transform_snake_to_kebab<_name>();
  }
};

struct CamelCaseToSnakeCaseTransform {
  template <StringLiteral _name>
  static consteval auto apply() {
    return transform_camel_case<_name>();
  }
};

struct ToAllCapsTransform {
  template <StringLiteral _name>
  static consteval auto apply() {
    return to_all_caps<_name>();
  }
};

template <class NameTransform, class FieldType,
          bool ShouldTransform =
              (std::remove_cvref_t<FieldType>::name() != "xml_content" &&
               !is_rename_v<typename std::remove_cvref_t<FieldType>::Type>)>
struct transform_case_field {
  using type = std::remove_cvref_t<FieldType>;
};

template <class NameTransform, class FieldType>
struct transform_case_field<NameTransform, FieldType, true> {
  using CleanField = std::remove_cvref_t<FieldType>;
  using type = Field<NameTransform::template apply<CleanField::name_>(),
                     typename CleanField::Type>;
};

/// Transforms all eligible field names of a NamedTuple in-place by moving its
/// underlying values tuple directly without intermediate field-tuple copies.
template <class NameTransform, class... FieldTypes>
auto transform_named_tuple_case(NamedTuple<FieldTypes...>&& _named_tuple) {
  if constexpr (sizeof...(FieldTypes) == 0) {
    return NamedTuple<>();
  } else {
    using NewNamedTuple = NamedTuple<
        typename transform_case_field<NameTransform, FieldTypes>::type...>;
    return NewNamedTuple(from_values_tuple, std::move(_named_tuple.values()));
  }
}

/// Transforms all eligible field names of a NamedTuple by copying its
/// underlying values tuple directly without intermediate field-tuple copies.
template <class NameTransform, class... FieldTypes>
auto transform_named_tuple_case(const NamedTuple<FieldTypes...>& _named_tuple) {
  if constexpr (sizeof...(FieldTypes) == 0) {
    return NamedTuple<>();
  } else {
    using NewNamedTuple = NamedTuple<
        typename transform_case_field<NameTransform, FieldTypes>::type...>;
    return NewNamedTuple(from_values_tuple, _named_tuple.values());
  }
}

}  // namespace rfl::internal

#endif
