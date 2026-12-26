#ifndef RFL_PARSING_DETAIL_TREAT_AS_MAP_HPP_
#define RFL_PARSING_DETAIL_TREAT_AS_MAP_HPP_

#include <string>
#include <type_traits>

#include "../../internal/has_reflection_method_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../num_fields.hpp"
#include "../StringMapKey.hpp"
#include "../is_map_like_not_multimap.hpp"

namespace rfl::parsing::detail {

/// Single codec-free predicate deciding whether a map-like container's key
/// serializes as a JSON/object string key (StringMap) rather than an array of
/// `[key, value]` pairs. Shared by `VectorParser`, `rfl::schema::make`, and
/// `default_to_generic` (SIMP-75 / SIMP-86).
template <class Key, class ProcessorsType>
consteval bool is_object_map_key() noexcept {
  using K = std::remove_cvref_t<Key>;
  if constexpr (std::is_same_v<K, std::string>) {
    return true;
  } else if constexpr (StringMapKey<K, ProcessorsType>::enabled) {
    return true;
  } else if constexpr (internal::has_reflection_type_v<K>) {
    constexpr bool has_projection =
        internal::has_reflection_method_v<K> ||
        (std::is_aggregate_v<K> && num_fields<K> == 1);
    if constexpr (!has_projection) {
      return false;
    } else {
      using U = std::remove_cvref_t<typename K::ReflectionType>;
      return std::is_same_v<U, std::string> || std::is_integral_v<U> ||
             std::is_floating_point_v<U>;
    }
  } else if constexpr (std::is_integral_v<K> || std::is_floating_point_v<K>) {
    return true;
  } else {
    return false;
  }
}

template <class MapType, class ProcessorsType>
consteval bool treat_as_map() noexcept {
  using M = std::remove_cvref_t<MapType>;
  if constexpr (is_map_like_not_multimap<M>::value) {
    return is_object_map_key<typename M::value_type::first_type,
                             ProcessorsType>();
  } else {
    return false;
  }
}

}  // namespace rfl::parsing::detail

#endif
