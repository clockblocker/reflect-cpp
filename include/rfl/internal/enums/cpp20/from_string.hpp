#ifndef RFL_INTERNAL_ENUMS_CPP20_FROM_STRING_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_FROM_STRING_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <optional>
#include <string_view>
#include <type_traits>

#include "../get_enumerator_array.hpp"
#include "../lookup.hpp"
#include "enchantum.hpp"  // NOLINT(unused-includes)

namespace rfl::internal::enums::cpp20 {

template <class EnumType>
constexpr auto make_sorted_entries() noexcept {
  auto sorted = kEnumeratorArray<EnumType>;
  heapsort(sorted, [](const auto& _a, const auto& _b) noexcept {
    return shortlex_less(_a.first, _b.first);
  });
  return sorted;
}

template <class EnumType>
inline constexpr auto kSortedEntries = make_sorted_entries<EnumType>();

template <class EnumType>
std::optional<std::remove_cv_t<EnumType>> from_string(
    const std::string_view _str) noexcept {
  using E = std::remove_cv_t<EnumType>;
  constexpr auto& entries = enchantum::entries<E>;
  if constexpr (entries.size() <= kLinearScanThreshold) {
    for (const auto& [val, name] : entries) {
      if (string_view_equals(name, _str)) {
        return val;
      }
    }
    return std::nullopt;
  } else {
    return binary_search_by_name<E>(kSortedEntries<E>, _str);
  }
}

}  // namespace rfl::internal::enums::cpp20

#endif
#endif
