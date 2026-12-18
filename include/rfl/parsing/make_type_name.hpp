#ifndef RFL_PARSING_MAKETYPENAME_HPP_
#define RFL_PARSING_MAKETYPENAME_HPP_

#include <cctype>
#include <string>
#include <type_traits>

#include "../SchemaName.hpp"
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
template <class U, class ProcessorsType = Processors<>>
static std::string make_type_name() {
  using T = std::remove_cvref_t<U>;
  if constexpr (is_tagged_union_wrapper_v<T>) {
    return make_type_name<typename T::Type, ProcessorsType>() + "__tagged";
  } else {
    if constexpr (internal::has_schema_name_v<T>) {
      auto name = internal::get_schema_name<T>();
      if (!name.empty()) {
        return name;
      }
    }
    if constexpr (internal::unqualified_schema_names_v<ProcessorsType> &&
                  has_inferred_schema_name_v<T>) {
      return std::string(inferred_schema_name<T>());
    }
    return replace_non_alphanumeric(type_name_t<T>().str());
  }
}

template <class T>
inline constexpr bool has_schema_name_for_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (is_tagged_union_wrapper_v<U>) {
    return internal::has_schema_name_v<typename U::Type>;
  } else {
    return internal::has_schema_name_v<U>;
  }
}();

template <class T, class ProcessorsType = Processors<>>
inline constexpr bool uses_private_definition_key_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (is_tagged_union_wrapper_v<U>) {
    return uses_private_definition_key_v<typename U::Type, ProcessorsType>;
  } else {
    return internal::has_schema_name_v<U> ||
           (internal::unqualified_schema_names_v<ProcessorsType> &&
            has_inferred_schema_name_v<U>);
  }
}();

// A public name alone cannot distinguish a recursive reference from a second
// type claiming the same name. Overrides and opt-in unqualified schema names
// therefore use a private key while building the map. Separate the full type
// (including tagged-union discriminator wrappers) and its public name with NULs
// so malformed names and conflicting types reach finalize_definition_names
// intact while true recursive references still hit their own placeholder.
template <class T, class ProcessorsType = Processors<>>
decltype(auto) definition_key(const std::string& _name) {
  using U = std::remove_cvref_t<T>;
  if constexpr (uses_private_definition_key_v<U, ProcessorsType>) {
    std::string key(1, '\0');
    key.append(internal::get_type_name_str_view<U>());
    key.push_back('\0');
    key.append(_name);
    return key;
  } else {
    return (_name);
  }
}

}  // namespace rfl::parsing

#endif
