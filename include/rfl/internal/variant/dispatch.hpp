#ifndef RFL_INTERNAL_VARIANT_DISPATCH_HPP_
#define RFL_INTERNAL_VARIANT_DISPATCH_HPP_

#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>

#include "../ptr_cast.hpp"

namespace rfl::internal::variant {

struct Access;

template <class AltRef, class StoragePtr, class F, class ResultType>
ResultType visit_alt(StoragePtr _data, F&& _f) {
  using AltType = std::remove_reference_t<AltRef>;
  auto* ptr = internal::ptr_cast<AltType*>(_data);
  if constexpr (std::is_void_v<ResultType>) {
    std::forward<F>(_f)(static_cast<AltRef>(*ptr));
  } else {
    return std::forward<F>(_f)(static_cast<AltRef>(*ptr));
  }
}

template <class AltType>
void copy_construct_alt(unsigned char* _dst, const unsigned char* _src) {
  ::new (static_cast<void*>(_dst))
      AltType(*internal::ptr_cast<const AltType*>(_src));
}

template <class AltType>
void move_construct_alt(unsigned char* _dst, unsigned char* _src) noexcept {
  ::new (static_cast<void*>(_dst))
      AltType(std::move(*internal::ptr_cast<AltType*>(_src)));
}

inline void destroy_noop(unsigned char*) noexcept {}

template <class AltType>
void destroy_alt(unsigned char* _data) noexcept {
  internal::ptr_cast<AltType*>(_data)->~AltType();
}

template <class AltType>
constexpr auto destroy_fn_for() noexcept -> void (*)(unsigned char*) noexcept {
  if constexpr (!std::is_trivially_destructible_v<AltType> &&
                std::is_destructible_v<AltType>) {
    return &destroy_alt<AltType>;
  } else {
    return &destroy_noop;
  }
}

template <class AltType>
bool eq_alt(const unsigned char* _lhs, const unsigned char* _rhs) {
  return *internal::ptr_cast<const AltType*>(_lhs) ==
         *internal::ptr_cast<const AltType*>(_rhs);
}

template <class T, class... AlternativeTypes>
consteval std::size_t count_alternatives() {
  using Target = std::remove_cvref_t<T>;
  return (std::size_t{0} + ... +
          std::size_t{
              std::is_same_v<Target, std::remove_cvref_t<AlternativeTypes>>});
}

}  // namespace rfl::internal::variant

#endif
