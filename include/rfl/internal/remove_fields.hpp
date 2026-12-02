#ifndef RFL_INTERNAL_REMOVEFIELDS_HPP_
#define RFL_INTERNAL_REMOVEFIELDS_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../NamedTuple.hpp"
#include "IndexedTypeMap.hpp"
#include "StringLiteral.hpp"
#include "is_named_tuple.hpp"

namespace rfl {
namespace internal {

template <std::size_t N>
struct KeepFieldsPlan {
  std::array<std::size_t, N> indices{};
  std::size_t count = 0;
};

template <class NamedTupleType, StringLiteral... _names>
struct KeepFieldsPlanHolder;

template <class... FieldTypes, StringLiteral... _names>
struct KeepFieldsPlanHolder<NamedTuple<FieldTypes...>, _names...> {
  static consteval KeepFieldsPlan<sizeof...(FieldTypes)> compute() noexcept {
    KeepFieldsPlan<sizeof...(FieldTypes)> result{};
    if constexpr (sizeof...(FieldTypes) > 0) {
      if constexpr (sizeof...(_names) == 0) {
        for (std::size_t i = 0; i < sizeof...(FieldTypes); ++i) {
          result.indices[i] = i;
        }
        result.count = sizeof...(FieldTypes);
      } else {
        constexpr std::array<std::string_view, sizeof...(FieldTypes)>
            field_names{
                std::remove_cvref_t<FieldTypes>::name_.string_view()...};
        constexpr std::array<std::string_view, sizeof...(_names)> remove_names{
            _names.string_view()...};
        for (std::size_t i = 0; i < sizeof...(FieldTypes); ++i) {
          bool remove = false;
          for (std::size_t j = 0; j < sizeof...(_names); ++j) {
            if (field_names[i] == remove_names[j]) {
              remove = true;
              break;
            }
          }
          if (!remove) {
            result.indices[result.count++] = i;
          }
        }
      }
    }
    return result;
  }

  static constexpr auto plan = compute();
};

template <class PlanHolder, class Map, std::size_t I>
struct keep_field_at {
  using type = indexed_type_at_t<PlanHolder::plan.indices[I], Map>;
};

template <class PlanHolder, class Map, class Seq>
struct build_filtered_named_tuple;

template <class PlanHolder, class Map, std::size_t... Is>
struct build_filtered_named_tuple<PlanHolder, Map,
                                  std::index_sequence<Is...>> {
  using type =
      NamedTuple<typename keep_field_at<PlanHolder, Map, Is>::type...>;
};

/// Removes all of the fields signified by _names from the NamedTupleType in a
/// single pass.
template <class _NamedTupleType, StringLiteral... _names>
struct remove_fields {
  using CleanType = std::remove_cvref_t<_NamedTupleType>;
  static_assert(is_named_tuple<CleanType>::value,
                "rfl::remove_fields_t requires an rfl::NamedTuple type.");
  using type =
      typename std::conditional_t<is_named_tuple<CleanType>::value,
                                  remove_fields<CleanType, _names...>,
                                  std::type_identity<NamedTuple<>>>::type;
};

template <class... FieldTypes, StringLiteral... _names>
struct remove_fields<NamedTuple<FieldTypes...>, _names...> {
  using PlanHolder = KeepFieldsPlanHolder<NamedTuple<FieldTypes...>, _names...>;
  using Map = IndexedTypeMap<std::remove_cvref_t<FieldTypes>...>;
  using type = typename build_filtered_named_tuple<
      PlanHolder, Map, std::make_index_sequence<PlanHolder::plan.count>>::type;
};

template <StringLiteral... _names>
struct remove_fields<NamedTuple<>, _names...> {
  using type = NamedTuple<>;
};

}  // namespace internal
}  // namespace rfl

#endif  // RFL_INTERNAL_REMOVEFIELDS_HPP_
