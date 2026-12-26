#ifndef RFL_INTERNAL_ISFLATTENFIELD_HPP_
#define RFL_INTERNAL_ISFLATTENFIELD_HPP_

#include <type_traits>

#include "../Flatten.hpp"

namespace rfl {
namespace internal {

template <class T>
class is_flatten_field;

template <class T>
class is_flatten_field : public std::false_type {};

template <class T>
class is_flatten_field<Flatten<T>> : public std::true_type {};

template <class T>
constexpr bool is_flatten_field_v =
    is_flatten_field<std::remove_cvref_t<std::remove_pointer_t<T>>>::value;

/// Recursively strips arbitrary nested `Flatten<Flatten<...>>` (and pointers)
/// to yield the underlying flattened record type (D17).
template <class T>
struct UnwrapFlatten {
  using Type = std::remove_cvref_t<T>;
};

template <class T>
struct UnwrapFlatten<Flatten<T>> {
  using Type = typename UnwrapFlatten<
      std::remove_cvref_t<std::remove_pointer_t<T>>>::Type;
};

template <class T>
using unwrap_flatten_t = typename UnwrapFlatten<
    std::remove_cvref_t<std::remove_pointer_t<T>>>::Type;

template <class T>
constexpr decltype(auto) unwrap_flatten_ref(T& _v) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<U>) {
    return unwrap_flatten_ref(*_v);
  } else if constexpr (is_flatten_field<U>::value) {
    return unwrap_flatten_ref(_v.get());
  } else {
    return (_v);
  }
}

}  // namespace internal
}  // namespace rfl

#endif
