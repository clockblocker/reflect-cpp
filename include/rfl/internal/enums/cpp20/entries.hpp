#ifndef RFL_INTERNAL_ENUMS_CPP20_ENTRIES_HPP_
#define RFL_INTERNAL_ENUMS_CPP20_ENTRIES_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <type_traits>

#include "enchantum.hpp"  // NOLINT(unused-includes)

namespace rfl::internal::enums::cpp20 {

template <class EnumType>
struct EnchantumEntries {
  static constexpr const auto& get() noexcept {
    return enchantum::entries<std::remove_cv_t<EnumType>>;
  }
};

}  // namespace rfl::internal::enums::cpp20

#endif
#endif
