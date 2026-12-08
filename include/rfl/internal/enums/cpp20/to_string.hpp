#ifndef RFL_INTERNAL_ENUMS_CPP20_TO_STRING_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_TO_STRING_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>

#include "../lookup.hpp"
#include "enchantum.hpp"  // NOLINT(unused-includes)

namespace rfl::internal::enums::cpp20 {

template <class EnumType>
constexpr bool entries_sorted_by_value() noexcept {
  using E = std::remove_cv_t<EnumType>;
  using Underlying = std::underlying_type_t<E>;
  constexpr auto& entries = enchantum::entries<E>;
  for (std::size_t i = 1; i < entries.size(); ++i) {
    if (static_cast<Underlying>(entries[i - 1].first) >=
        static_cast<Underlying>(entries[i].first)) {
      return false;
    }
  }
  return true;
}

template <class EnumType>
std::string_view to_string_view(const EnumType _e) noexcept {
  using E = std::remove_cv_t<EnumType>;
  constexpr auto& entries = enchantum::entries<E>;
  if constexpr (entries.empty()) {
    return {};
  } else if constexpr (enchantum::ContiguousEnum<E> ||
                       entries.size() <= kLinearScanThreshold) {
    return enchantum::to_string(_e);
  } else if constexpr (entries_sorted_by_value<E>()) {
    const auto found = binary_search_by_value(entries, _e);
    return found ? *found : std::string_view{};
  } else {
    return enchantum::to_string(_e);
  }
}

template <class EnumType>
std::string to_string(const EnumType _e) {
  const auto s = to_string_view(_e);
  return s.empty()
             ? std::to_string(static_cast<std::underlying_type_t<EnumType>>(_e))
             : std::string(s);
}

}  // namespace rfl::internal::enums::cpp20

#endif
#endif
