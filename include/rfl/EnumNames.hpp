#ifndef RFL_ENUMNAMES_HPP_
#define RFL_ENUMNAMES_HPP_

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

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
    (std::is_array_v<std::remove_cvref_t<R>> &&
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
  requires EnumOverrideContiguousRange<decltype(EnumNames<E>::overrides), E>;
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

template <class E>
inline constexpr bool has_enum_overrides_v =
    HasEnumOverridesVar<std::remove_cvref_t<E>> ||
    HasAnyEnumOverridesFn<std::remove_cvref_t<E>>;

template <class E, EnumNameTransform _transform = EnumNameTransform::none>
inline constexpr bool has_custom_enum_names_for_transform_v =
    has_enum_overrides_v<E> ||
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

template <class E>
struct IndexedEnumOverride {
  std::underlying_type_t<E> value;
  std::size_t first_index;
  std::string_view wire;
};

template <class E>
inline const std::vector<IndexedEnumOverride<std::remove_cvref_t<E>>>&
get_sorted_enum_overrides() {
  using U = std::remove_cvref_t<E>;
  static const auto kSorted = []() {
    using Underlying = std::underlying_type_t<U>;
    const auto raw = get_enum_overrides<U>();
    std::vector<IndexedEnumOverride<U>> sorted;
    sorted.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
      sorted.push_back(IndexedEnumOverride<U>{
          static_cast<Underlying>(raw[i].first), i, raw[i].second});
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const IndexedEnumOverride<U>& _a,
                 const IndexedEnumOverride<U>& _b) {
                if (_a.value != _b.value) {
                  return _a.value < _b.value;
                }
                return _a.first_index < _b.first_index;
              });
    sorted.erase(std::unique(sorted.begin(), sorted.end(),
                             [](const IndexedEnumOverride<U>& _a,
                                const IndexedEnumOverride<U>& _b) {
                               return _a.value == _b.value;
                             }),
                 sorted.end());
    return sorted;
  }();
  return kSorted;
}

template <class E, EnumNameTransform _transform = EnumNameTransform::none>
inline std::string transform_enum_raw_name_for_transform(
    const std::string_view _raw_name) {
  using U = std::remove_cvref_t<E>;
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
  if constexpr (has_enum_overrides_v<U>) {
    using Underlying = std::underlying_type_t<U>;
    const auto target = static_cast<Underlying>(_val);
    const auto& sorted = get_sorted_enum_overrides<U>();
    const auto it = std::lower_bound(
        sorted.begin(), sorted.end(), target,
        [](const IndexedEnumOverride<U>& _entry, const Underlying _key) {
          return _entry.value < _key;
        });
    if (it != sorted.end() && it->value == target) {
      return std::string(it->wire);
    }
  }
  return transform_enum_raw_name_for_transform<U, _transform>(_raw_name);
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
