#ifndef RFL_INTERNAL_ENUMS_CPP20_GET_ENUM_NAMES_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_GET_ENUM_NAMES_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../../../Literal.hpp"
#include "../Names.hpp"
#include "../is_flag_enum.hpp"
#include "enchantum_traits.hpp"

namespace rfl::internal::enums::cpp20 {

template <enchantum::Enum EnumType>
consteval auto get_enum_names() {
  return []<std::size_t... Is>(std::index_sequence<Is...>) {
    constexpr auto& entries = enchantum::entries<EnumType>;
    return Names<EnumType,
                 Literal<StringLiteral<entries[Is].second.size() + 1>(
                     entries[Is].second)...>,
                 entries.size(), is_flag_enum<EnumType>,
                 entries[Is].first...>{};
  }(std::make_index_sequence<enchantum::count<EnumType>>{});
}
}  // namespace rfl::internal::enums::cpp20

#endif
#endif
