#ifndef RFL_ENUMNAMES_HPP_
#define RFL_ENUMNAMES_HPP_

#include <concepts>
#include <cstddef>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Processors.hpp"
#include "TransformEnumNames.hpp"
#include "internal/enum_name_transform_v.hpp"

namespace rfl {

/// Pair of `(enumerator, wire_name)` for per-enumerator overrides in
/// `rfl::EnumNames<E>`.
template <class EnumType>
using EnumOverride = std::pair<EnumType, std::string_view>;

/// Specialize `rfl::EnumNames<E>` to customize wire names for enum `E` across
/// JSON, CLI, Generic, YAML, XML, and JSON Schema without duplicating
/// enumerators as `rfl::Literal<...>`.
///
/// Supported members (individually or combined; `overrides` takes precedence):
/// - `static constexpr EnumNameTransform transform = EnumNameTransform::snake_to_kebab;`
///   OR `static std::string transform(std::string_view _raw_name);`
///   (any return type convertible or explicitly constructible into `std::string`,
///   such as `std::string_view`, is accepted)
/// - `static constexpr std::array<rfl::EnumOverride<E>, N> overrides = {{ ... }};`
///   OR `static std::span<const rfl::EnumOverride<E>> overrides();`
template <class EnumType>
struct EnumNames {};

namespace internal {

template <class T>
struct is_std_span : std::false_type {};

template <class T, std::size_t Extent>
struct is_std_span<std::span<T, Extent>> : std::true_type {};

template <class R, class E>
concept EnumOverrideContiguousRange =
    (std::is_bounded_array_v<std::remove_cvref_t<R>> &&
     std::same_as<
         std::remove_cv_t<std::remove_extent_t<std::remove_cvref_t<R>>>,
         EnumOverride<E>>) ||
    requires(const std::remove_reference_t<R>& _r) {
      { _r.data() } -> std::convertible_to<const EnumOverride<E>*>;
      { _r.size() } -> std::convertible_to<std::size_t>;
    };

template <class R>
concept BorrowedEnumOverridesResult =
    std::is_lvalue_reference_v<R> ||
    is_std_span<std::remove_cvref_t<R>>::value;

template <class E>
concept HasEnumOverridesVar = requires {
  // Force Clang to instantiate the initializer and deduce the array bound for
  // partial specializations declaring `static constexpr EnumOverride<E> overrides[]`.
  sizeof(EnumNames<E>::overrides);
  requires EnumOverrideContiguousRange<decltype(EnumNames<E>::overrides), E>;
  requires !std::is_member_object_pointer_v<decltype(&EnumNames<E>::overrides)>;
};

template <class E>
concept HasAnyEnumOverridesFn = requires {
  requires EnumOverrideContiguousRange<decltype(EnumNames<E>::overrides()), E>;
};

template <class E>
concept HasEnumOverridesFn =
    HasAnyEnumOverridesFn<E> &&
    BorrowedEnumOverridesResult<decltype(EnumNames<E>::overrides())>;

template <class E>
concept HasEnumTransformConst = requires {
  { EnumNames<E>::transform } -> std::convertible_to<EnumNameTransform>;
};

template <class E>
concept HasEnumTransformFn = requires(std::string_view _s) {
  requires std::constructible_from<std::string,
                                   decltype(EnumNames<E>::transform(_s))>;
};

template <class E, EnumNameTransform _transform = EnumNameTransform::none>
inline constexpr bool has_custom_enum_names_for_transform_v =
    HasEnumOverridesVar<std::remove_cvref_t<E>> ||
    HasAnyEnumOverridesFn<std::remove_cvref_t<E>> ||
    HasEnumTransformConst<std::remove_cvref_t<E>> ||
    HasEnumTransformFn<std::remove_cvref_t<E>> ||
    (_transform != EnumNameTransform::none);

template <class E, class ProcessorsType = Processors<>>
inline constexpr bool has_custom_enum_names_v =
    has_custom_enum_names_for_transform_v<
        E, enum_name_transform_v<ProcessorsType>>;

template <class E>
inline std::span<const EnumOverride<std::remove_cvref_t<E>>>
get_enum_overrides() {
  using U = std::remove_cvref_t<E>;
  static_assert(
      !HasAnyEnumOverridesFn<U> || HasEnumOverridesFn<U>,
      "rfl::EnumNames<E>::overrides() must return a borrowed contiguous range "
      "(for example, std::span<const rfl::EnumOverride<E>> or const auto&).");
  if constexpr (HasEnumOverridesFn<U>) {
    auto&& r = EnumNames<U>::overrides();
    return std::span<const EnumOverride<U>>(std::data(r), std::size(r));
  } else if constexpr (HasEnumOverridesVar<U>) {
    return std::span<const EnumOverride<U>>(std::data(EnumNames<U>::overrides),
                                            std::size(EnumNames<U>::overrides));
  } else {
    return {};
  }
}

template <class E, EnumNameTransform _transform = EnumNameTransform::none>
inline std::string resolve_enum_wire_name_for_transform(
    const E _val, const std::string_view _raw_name,
    const std::span<const EnumOverride<std::remove_cvref_t<E>>> _overrides) {
  using U = std::remove_cvref_t<E>;
  for (const auto& [e, wire] : _overrides) {
    if (e == _val) {
      return std::string(wire);
    }
  }
  if constexpr (HasEnumTransformFn<U>) {
    return std::string(EnumNames<U>::transform(_raw_name));
  } else if constexpr (HasEnumTransformConst<U>) {
    return apply_enum_name_transform(_raw_name, EnumNames<U>::transform);
  } else if constexpr (_transform != EnumNameTransform::none) {
    return apply_enum_name_transform(_raw_name, _transform);
  } else {
    return std::string(_raw_name);
  }
}

template <class E, EnumNameTransform _transform = EnumNameTransform::none>
inline std::string resolve_enum_wire_name_for_transform(
    const E _val, const std::string_view _raw_name) {
  using U = std::remove_cvref_t<E>;
  return resolve_enum_wire_name_for_transform<E, _transform>(
      _val, _raw_name, get_enum_overrides<U>());
}

template <class E, class ProcessorsType = Processors<>>
inline std::string resolve_enum_wire_name(const E _val,
                                          const std::string_view _raw_name) {
  return resolve_enum_wire_name_for_transform<
      E, enum_name_transform_v<ProcessorsType>>(_val, _raw_name);
}

}  // namespace internal
}  // namespace rfl

#endif  // RFL_ENUMNAMES_HPP_
