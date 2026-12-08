#ifndef RFL_INTERNAL_CALC_FLATTENED_SIZE_HPP_
#define RFL_INTERNAL_CALC_FLATTENED_SIZE_HPP_

#include <array>
#include <cstddef>
#include <tuple>
#include <type_traits>

#include "../Tuple.hpp"
#include "is_flatten_field.hpp"
#include "ptr_tuple_t.hpp"

namespace rfl {

template <class... FieldTypes>
class NamedTuple;

namespace internal {

template <class T>
consteval std::size_t calc_flattened_size();

template <class... Ts>
consteval std::size_t calc_flattened_tuple_size(rfl::Tuple<Ts...>*) {
  return (std::size_t{0} + ... + rfl::internal::calc_flattened_size<Ts>());
}

template <class... Ts>
consteval std::size_t calc_flattened_tuple_size(std::tuple<Ts...>*) {
  return (std::size_t{0} + ... + rfl::internal::calc_flattened_size<Ts>());
}

template <class Inner>
struct FlattenedInnerSize {
  static consteval std::size_t value() {
    using Tuple = ptr_tuple_t<Inner>;
    return rfl::internal::calc_flattened_tuple_size(
        static_cast<Tuple*>(nullptr));
  }
};

template <class... Fields>
struct FlattenedInnerSize<rfl::NamedTuple<Fields...>> {
  static consteval std::size_t value() { return sizeof...(Fields); }
};

/// Calculates the flattened field count of a type (recursively for
/// rfl::Flatten).
template <class T>
consteval std::size_t calc_flattened_size() {
  using U = std::remove_cvref_t<std::remove_pointer_t<T>>;
  if constexpr (is_flatten_field_v<U>) {
    using Inner = std::remove_cvref_t<std::remove_pointer_t<typename U::Type>>;
    return FlattenedInnerSize<Inner>::value();
  } else {
    return 1;
  }
}

/// Computes a prefix-sum array of starting indices from per-member flattened
/// sizes in a single consteval loop.
template <std::size_t _begin, std::size_t... _sizes>
consteval auto calc_indptr_from_sizes() noexcept {
  std::array<std::size_t, sizeof...(_sizes) + 1> indptr{};
  indptr[0] = _begin;
  if constexpr (sizeof...(_sizes) > 0) {
    constexpr std::array<std::size_t, sizeof...(_sizes)> sizes{_sizes...};
    for (std::size_t i = 0; i < sizeof...(_sizes); ++i) {
      indptr[i + 1] = indptr[i] + sizes[i];
    }
  }
  return indptr;
}

template <std::size_t _begin, class... Ts>
consteval auto calc_indptr_for_tuple(rfl::Tuple<Ts...>*) noexcept {
  return rfl::internal::calc_indptr_from_sizes<
      _begin, rfl::internal::calc_flattened_size<Ts>()...>();
}

template <std::size_t _begin, class... Ts>
consteval auto calc_indptr_for_tuple(std::tuple<Ts...>*) noexcept {
  return rfl::internal::calc_indptr_from_sizes<
      _begin, rfl::internal::calc_flattened_size<Ts>()...>();
}

/// Calculates the indptr array for a tuple, mapping each member back to its
/// starting offset in the flattened representation.
template <class Tuple, std::size_t _begin>
consteval auto calc_indptr() noexcept {
  return rfl::internal::calc_indptr_for_tuple<_begin>(
      static_cast<std::remove_cvref_t<Tuple>*>(nullptr));
}

}  // namespace internal
}  // namespace rfl

#endif
