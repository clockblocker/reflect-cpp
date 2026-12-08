#ifndef RFL_CAPNPROTO_GET_ROOT_NAME_HPP_
#define RFL_CAPNPROTO_GET_ROOT_NAME_HPP_

#include <string>
#include <type_traits>

#include "../Processors.hpp"
#include "../internal/has_custom_parser.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/strings/strings.hpp"
#include "../parsing/make_type_name.hpp"
#include "Parser.hpp"

namespace rfl::internal::capnproto {

template <class T, class... Ps>
inline const std::string& cached_root_name() {
  using U = std::remove_cvref_t<T>;
  if constexpr (internal::has_reflection_type_v<U>) {
    return cached_root_name<std::remove_cvref_t<typename U::ReflectionType>>();
  } else if constexpr (internal::has_custom_parser<
                           rfl::capnproto::Reader, rfl::capnproto::Writer, U,
                           Processors<Ps...>>) {
    return cached_root_name<
        typename rfl::capnproto::Parser<U, Processors<Ps...>>::
            CustomParserHelperStruct>();
  } else {
    static const std::string name =
        internal::strings::to_pascal_case(parsing::make_type_name<U>());
    return name;
  }
}

}  // namespace rfl::internal::capnproto

namespace rfl::capnproto {

template <class T, class... Ps>
inline std::string get_root_name() {
  return internal::capnproto::cached_root_name<T, Ps...>();
}

}  // namespace rfl::capnproto

#endif
