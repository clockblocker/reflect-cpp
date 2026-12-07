#ifndef RFL_INTERNAL_ENUMS_GET_ENUMERATOR_ARRAY_HPP_
#define RFL_INTERNAL_ENUMS_GET_ENUMERATOR_ARRAY_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
#include "cpp20/enchantum.hpp"
#else
#include <meta>
#endif

namespace rfl::internal::enums {

template <class EnumType>
constexpr auto make_enumerator_array() {
  using E = std::remove_cv_t<EnumType>;
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  constexpr auto& entries = enchantum::entries<E>;
  std::array<std::pair<std::string_view, E>, entries.size()> res{};
  for (std::size_t i = 0; i < entries.size(); ++i) {
    res[i] = {entries[i].second, entries[i].first};
  }
  return res;
#else
  constexpr auto enumerators =
      std::define_static_array(std::meta::enumerators_of(^^E));
  std::array<std::pair<std::string_view, E>, enumerators.size()> res{};
  if constexpr (enumerators.size() > 0) {
    std::size_t i = 0;
    template for (constexpr auto e : enumerators) {
      res[i++] = {std::meta::identifier_of(e), [:e:]};
    }
  }
  return res;
#endif
}

template <class EnumType>
inline constexpr auto kEnumeratorArray =
    make_enumerator_array<std::remove_cv_t<EnumType>>();

template <class EnumType>
constexpr auto get_enumerator_array() {
  return kEnumeratorArray<EnumType>;
}

template <class EnumType>
constexpr auto get_underlying_enumerator_array() {
  using E = std::remove_cv_t<EnumType>;
  using Underlying = std::underlying_type_t<E>;
  constexpr auto& enumerators = kEnumeratorArray<E>;
  std::array<std::pair<std::string_view, Underlying>, enumerators.size()> res{};
  for (std::size_t i = 0; i < enumerators.size(); ++i) {
    res[i] = {enumerators[i].first,
              static_cast<Underlying>(enumerators[i].second)};
  }
  return res;
}

}  // namespace rfl::internal::enums

#endif
