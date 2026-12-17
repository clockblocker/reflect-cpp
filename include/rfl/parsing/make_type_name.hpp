#ifndef RFL_PARSING_MAKETYPENAME_HPP_
#define RFL_PARSING_MAKETYPENAME_HPP_

#include <cctype>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "../SchemaName.hpp"
#include "../internal/exceptions.hpp"
#include "../type_name_t.hpp"
#include "is_tagged_union_wrapper.hpp"

namespace rfl::parsing {

/// Replace non-alphanumeric characters with underscores.
inline std::string replace_non_alphanumeric(std::string _str) {
  for (auto& ch : _str) {
    ch = std::isalnum(static_cast<unsigned char>(ch)) ? ch : '_';
  }
  return _str;
}

/// Generate the public schema identifier for U.
template <class U>
static std::string make_type_name() {
  using T = std::remove_cvref_t<U>;
  if constexpr (is_tagged_union_wrapper_v<T>) {
    return make_type_name<typename T::Type>() + "__tagged";
  } else {
    if constexpr (internal::has_schema_name_v<T>) {
      auto name = internal::get_schema_name<T>();
      if (!name.empty()) {
        // Keep the identifier safe as a single JSON Pointer / URI fragment.
        if (name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopq"
                                   "rstuvwxyz0123456789_.-") !=
            std::string::npos) {
          RFL_THROW_OR_ABORT(
              std::invalid_argument("Invalid schema name: " + name));
        }
        return name;
      }
    }
    return replace_non_alphanumeric(type_name_t<T>().str());
  }
}

// A public name alone cannot distinguish a recursive reference from a second
// type claiming the same name. Only overrides need a private key while building
// the map. '!' and ':' never occur in generated or user-specified identifiers.
template <class T>
decltype(auto) definition_key(const std::string& _name) {
  if constexpr (is_tagged_union_wrapper_v<T>) {
    return definition_key<typename T::Type>(_name);
  } else if constexpr (internal::has_schema_name_v<T>) {
    return "!" + _name + ":" +
           std::string(internal::get_type_name_str_view<T>());
  } else {
    return (_name);
  }
}

}  // namespace rfl::parsing

#endif
