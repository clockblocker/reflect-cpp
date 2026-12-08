#ifndef RFL_PARSING_CALL_DESTRUCTORS_ON_TUPLE_WHERE_NECESSARY_HPP_
#define RFL_PARSING_CALL_DESTRUCTORS_ON_TUPLE_WHERE_NECESSARY_HPP_

#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "call_destructors_where_necessary.hpp"

namespace rfl::parsing {

template <class ElemType>
inline constexpr bool needs_tuple_element_destructor_v =
    !std::is_trivially_destructible_v<
        std::remove_all_extents_t<std::remove_cvref_t<ElemType>>>;

/**
 * @brief Calls the destructor on a single tuple element if it was set.
 * Free function parameterized only by ElemType (never TupleType or index)
 * so instantiations do not carry the enclosing tuple in mangled symbol names
 * or DWARF debug info.
 */
template <class ElemType>
inline void destroy_tuple_element_if_set(const bool _is_set,
                                         ElemType& _elem) noexcept {
  using ValueType = std::remove_cv_t<ElemType>;
  if constexpr (std::is_array_v<ValueType>) {
    if constexpr (!std::is_trivially_destructible_v<
                      std::remove_all_extents_t<ValueType>>) {
      if (_is_set) {
        call_destructor_on_array(sizeof(_elem) / sizeof(_elem[0]), _elem);
      }
    }
  } else if constexpr (std::is_destructible_v<ValueType> &&
                       !std::is_trivially_destructible_v<ValueType>) {
    if (_is_set) {
      _elem.~ValueType();
    }
  }
}

template <template <class...> class TupleTemplate, class... Ts, int... is>
inline void call_destructors_on_tuple_impl(
    const size_t _num_set, TupleTemplate<Ts...>* _tup,
    std::integer_sequence<int, is...>) noexcept {
  using TupleType = TupleTemplate<Ts...>;
  if constexpr ((needs_tuple_element_destructor_v<Ts> || ...)) {
    if constexpr (internal::tuple::is_rfl_tuple_v<TupleType>) {
      auto* const data = internal::tuple::StorageAccess<TupleType>::data(*_tup);
      constexpr auto& pos = internal::tuple::StorageAccess<TupleType>::positions;
      (destroy_tuple_element_if_set(
           static_cast<size_t>(is) < _num_set,
           internal::tuple::element_at<Ts>(
               data, pos[static_cast<std::size_t>(is)])),
       ...);
    } else {
      (destroy_tuple_element_if_set(
           static_cast<size_t>(is) < _num_set,
           std::get<static_cast<std::size_t>(is)>(*_tup)),
       ...);
    }
  } else {
    static_cast<void>(_num_set);
    static_cast<void>(_tup);
  }
}

/**
 * @brief Calls the destructors on the elements of a tuple, if necessary.
 *
 * @tparam TupleType The type of the tuple.
 * @param _num_set The number of elements that have been set.
 * @param _tup The tuple to call the destructors on.
 */
template <class TupleType>
void call_destructors_on_tuple_where_necessary(const size_t _num_set,
                                               TupleType* _tup) {
  constexpr size_t size = rfl::tuple_size_v<TupleType>;
  if constexpr (size > 0) {
    call_destructors_on_tuple_impl(
        _num_set, const_cast<std::remove_const_t<TupleType>*>(_tup),
        std::make_integer_sequence<int, static_cast<int>(size)>());
  } else {
    static_cast<void>(_num_set);
    static_cast<void>(_tup);
  }
}

}  // namespace rfl::parsing

#endif
