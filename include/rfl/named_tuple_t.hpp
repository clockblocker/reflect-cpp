#ifndef RFL_NAMED_TUPLE_T_HPP_
#define RFL_NAMED_TUPLE_T_HPP_

#include "NamedTuple.hpp"
#include "Processors.hpp"
#include "internal/processed_t.hpp"

namespace rfl {

/// Generates the named tuple that is equivalent to the struct T.
/// This is the result you would expect from calling to_named_tuple(my_struct).
template <class T, class... Ps>
using named_tuple_t = internal::processed_t<T, Processors<Ps...>>;

}  // namespace rfl

#endif
