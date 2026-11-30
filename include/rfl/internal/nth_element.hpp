#ifndef RFL_INTERNAL_NTH_ELEMENT_HPP_
#define RFL_INTERNAL_NTH_ELEMENT_HPP_

#include <cstddef>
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

/// Returns the N-th argument with perfect forwarding (`decltype(auto)`):
/// lvalues are returned as lvalue references and rvalues as rvalue references,
/// avoiding copies and supporting move-only types. Callers passing temporaries
/// must consume or copy the returned reference within the full-expression.
template <int N, class... Ts>
constexpr decltype(auto) nth_element(Ts&&... _ts) noexcept {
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
