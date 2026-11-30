#ifndef RFL_INTERNAL_NTH_ELEMENT_HPP_
#define RFL_INTERNAL_NTH_ELEMENT_HPP_

#include <cstddef>

#if defined(__cpp_pack_indexing) && __cpp_pack_indexing >= 202311L && \
    (__cplusplus > 202302L || (defined(_MSVC_LANG) && _MSVC_LANG > 202302L))

namespace rfl::internal {

/// Returns the N-th argument by decayed value (`auto`). Non-selected arguments
/// are bound by reference only and never copied or moved; only the selected
/// N-th argument is copied (if lvalue) or moved (if rvalue) into the prvalue
/// return value, so binding `const auto&` to the result extends its lifetime
/// safely.
template <int N, class... Ts>
constexpr auto nth_element(Ts&&... _ts) {
  static_assert(N >= 0, "N out of bounds.");
  static_assert(static_cast<std::size_t>(N) < sizeof...(Ts),
                "N out of bounds.");
  if constexpr (N >= 0 && static_cast<std::size_t>(N) < sizeof...(Ts)) {
    return static_cast<Ts...[static_cast<std::size_t>(N)]&&>(
        _ts...[static_cast<std::size_t>(N)]);
  }
}

}  // namespace rfl::internal

#else

#include <utility>

namespace rfl::internal {

template <std::size_t _i, class T>
struct IndexedValue {
  T&& value_;
};

template <class Seq, class... Ts>
struct IndexedValuePack;

template <std::size_t... _is, class... Ts>
struct IndexedValuePack<std::index_sequence<_is...>, Ts...>
    : IndexedValue<_is, Ts>... {};

template <class... Ts>
constexpr auto make_indexed_value_pack(Ts&&... _ts) noexcept {
  return IndexedValuePack<std::index_sequence_for<Ts...>, Ts...>{
      {static_cast<Ts&&>(_ts)}...};
}

template <std::size_t _i, class T>
constexpr T&& select_indexed_value(const IndexedValue<_i, T>& _v) noexcept {
  return static_cast<T&&>(_v.value_);
}

/// Returns the N-th argument by decayed value (`auto`). Non-selected arguments
/// are bound by reference only and never copied or moved; only the selected
/// N-th argument is copied (if lvalue) or moved (if rvalue) into the prvalue
/// return value, so binding `const auto&` to the result extends its lifetime
/// safely.
template <int N, class... Ts>
constexpr auto nth_element(Ts&&... _ts) {
  static_assert(N >= 0, "N out of bounds.");
  static_assert(static_cast<std::size_t>(N) < sizeof...(Ts),
                "N out of bounds.");
  if constexpr (N >= 0 && static_cast<std::size_t>(N) < sizeof...(Ts)) {
    return rfl::internal::select_indexed_value<static_cast<std::size_t>(N)>(
        rfl::internal::make_indexed_value_pack(static_cast<Ts&&>(_ts)...));
  }
}

}  // namespace rfl::internal

#endif

#endif
