#ifndef RFL_INTERNAL_ISRENAME_HPP_
#define RFL_INTERNAL_ISRENAME_HPP_

#include <type_traits>

#include "unwrap_field.hpp"

namespace rfl {
namespace internal {

template <class T>
using rename_name_t = typename UnwrapField<
    std::remove_pointer_t<std::remove_cvref_t<T>>>::RenameName;

template <class T>
struct is_rename : std::bool_constant<!std::is_void_v<rename_name_t<T>>> {};

template <class T>
constexpr bool is_rename_v = is_rename<T>::value;

}  // namespace internal
}  // namespace rfl

#endif
