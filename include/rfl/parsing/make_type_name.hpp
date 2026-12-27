#ifndef RFL_PARSING_MAKETYPENAME_HPP_
#define RFL_PARSING_MAKETYPENAME_HPP_

#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../SchemaName.hpp"
#include "../type_name_t.hpp"
#include "is_tagged_union_wrapper.hpp"

namespace rfl::parsing {

/**
 * @brief Replaces all non-alphanumeric ASCII characters with underscores.
 *
 * @param _str The string to process.
 * @return The processed string.
 */
inline std::string replace_non_alphanumeric(std::string _str) {
  return internal::sanitize_schema_type_name(std::move(_str));
}

template <class T, class ProcessorsType = Processors<>>
inline constexpr bool uses_private_definition_key_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (is_tagged_union_wrapper_v<U>) {
    return uses_private_definition_key_v<typename U::Type, ProcessorsType>;
  } else {
    return internal::has_maybe_nonempty_schema_name_v<U> ||
           (internal::unqualified_schema_names_v<ProcessorsType> &&
            has_inferred_schema_name_v<U>);
  }
}();

/**
 * @brief Generates the public schema identifier for U.
 *
 * Uses `rfl::SchemaName<U>` if specialized (non-empty), or the conservative
 * unqualified C++ identifier under `rfl::UnqualifiedSchemaNames`, otherwise
 * falls back to the sanitized full type name. For tagged-union wrappers,
 * explicit `SchemaName` / `UnqualifiedSchemaNames` emits `<Name>__tagged`
 * (with private definition-key collision detection across differing
 * discriminators), while default wrappers preserve `__tagged_<discriminator>`.
 */
inline void append_encoded_discriminator(std::string& _out,
                                         const std::string_view _disc) {
  constexpr char hex[] = "0123456789abcdef";
  for (const unsigned char c : _disc) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9')) {
      _out += static_cast<char>(c);
    } else {
      _out += '_';
      _out += hex[c >> 4];
      _out += hex[c & 15];
    }
  }
}

template <class U, class ProcessorsType = Processors<>>
static std::string make_type_name() {
  using T = std::remove_cvref_t<U>;
  if constexpr (is_tagged_union_wrapper_v<T>) {
    using Inner = typename T::Type;
    if constexpr (internal::has_maybe_nonempty_schema_name_v<Inner>) {
      auto name = internal::get_schema_name<Inner>();
      if (!name.empty()) {
        name += "__tagged";
        return name;
      }
    }
    if constexpr (internal::unqualified_schema_names_v<ProcessorsType> &&
                  has_inferred_schema_name_v<Inner>) {
      return std::string(inferred_schema_name<Inner>()) + "__tagged";
    }
    // Encode every non-alphanumeric byte, including the escape marker.
    // Two discriminator spellings cannot collapse through sanitization.
    auto name =
        replace_non_alphanumeric(type_name_t<Inner>().str()) + "__tagged_";
    append_encoded_discriminator(name, T::discriminator.string_view());
    return name;
  } else {
    if constexpr (internal::has_maybe_nonempty_schema_name_v<T>) {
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

// A public name alone cannot distinguish a recursive reference from a second
// type claiming the same name. Overrides and opt-in unqualified schema names
// therefore use a private key while building the map. Separate the full type
// (including tagged-union discriminator wrappers) and its public name with NULs
// so malformed names and conflicting types reach finalize_definition_names
// intact while true recursive references still hit their own placeholder.
template <class T>
std::string make_private_definition_key(const std::string_view _name) {
  using U = std::remove_cvref_t<T>;
  const auto tname = internal::get_type_name_str_view<U>();
  std::string key;
  key.reserve(tname.size() + _name.size() + 2U);
  key.push_back('\0');
  key.append(tname);
  key.push_back('\0');
  key.append(_name);
  return key;
}

template <class T, class ProcessorsType = Processors<>>
decltype(auto) definition_key(const std::string& _name) {
  using U = std::remove_cvref_t<T>;
  if constexpr (uses_private_definition_key_v<U, ProcessorsType>) {
    return make_private_definition_key<U>(_name);
  } else {
    return (_name);
  }
}

}  // namespace rfl::parsing

#endif
