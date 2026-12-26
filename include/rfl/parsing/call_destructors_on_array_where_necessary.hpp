#ifndef RFL_PARSING_CALL_DESTRUCTORS_ON_ARRAY_WHERE_NECESSARY_HPP_
#define RFL_PARSING_CALL_DESTRUCTORS_ON_ARRAY_WHERE_NECESSARY_HPP_

#include <algorithm>
#include <array>
#include <memory>
#include <type_traits>

namespace rfl::parsing {

/**
 * @brief Calls the destructors on the elements of an array, if necessary.
 *
 * @tparam T The type of the elements in the array.
 * @tparam _size The size of the array.
 * @param _num_set The number of elements that have been set.
 * @param _array The array to call the destructors on.
 */
template <class T, size_t _size>
void call_destructors_on_array_where_necessary(const size_t _num_set,
                                               std::array<T, _size>* _array) {
  for (size_t i = 0; i < (std::min)(_num_set, _size); ++i) {
    std::destroy_at(const_cast<std::remove_cv_t<T>*>(&(*_array)[i]));
  }
}

}  // namespace rfl::parsing

#endif
