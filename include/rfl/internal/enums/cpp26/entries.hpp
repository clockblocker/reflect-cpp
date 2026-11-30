#ifndef RFL_INTERNAL_ENUMS_CPP26_ENTRIES_HPP_
#define RFL_INTERNAL_ENUMS_CPP26_ENTRIES_HPP_

#ifdef REFLECTCPP_USE_CPP26_REFLECTION

#include <array>
#include <meta>
#include <type_traits>
#include <utility>

#include "../lookup.hpp"

namespace rfl::internal::enums::cpp26 {

template <class EnumType>
consteval auto make_entries() {
  using CleanEnum = std::remove_cv_t<EnumType>;
  using Underlying = std::underlying_type_t<CleanEnum>;
  constexpr auto enumerators =
      std::define_static_array(std::meta::enumerators_of(^^CleanEnum));
  if constexpr (enumerators.size() == 0) {
    return std::array<ValueEntry<Underlying>, 0>{};
  } else {
    constexpr auto [... is] = std::make_index_sequence<enumerators.size()>();
    return std::array<ValueEntry<Underlying>, enumerators.size()>{{
        ValueEntry<Underlying>{
            static_cast<Underlying>([:enumerators[is]:]),
            std::meta::identifier_of(enumerators[is])}...}};
  }
}

template <class EnumType>
struct Cpp26Entries {
  static constexpr auto entries = make_entries<EnumType>();

  static constexpr const auto& get() noexcept { return entries; }
};

}  // namespace rfl::internal::enums::cpp26

#endif
#endif
