#ifndef RFL_PARSING_ISVIEWREADER_HPP_
#define RFL_PARSING_ISVIEWREADER_HPP_

#include "ViewReader.hpp"

namespace rfl ::parsing {

/**
 * @brief Trait to check if a type is a view reader.
 *
 * @tparam T The type to check.
 */
template <class T>
class is_view_reader;

template <class T>
class is_view_reader : public std::false_type {};

template <class R, class P>
class is_view_reader<RecordReader<R, P>> : public std::true_type {};

template <class R, class P, size_t N>
class is_view_reader<SizedRecord<R, P, N>>
    : public std::true_type {};

template <class T>
constexpr bool is_view_reader_v =
    is_view_reader<std::remove_cvref_t<std::remove_pointer_t<T>>>::value;

}  // namespace rfl::parsing

#endif
