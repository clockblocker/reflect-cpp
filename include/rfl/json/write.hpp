#ifndef RFL_JSON_WRITE_HPP_
#define RFL_JSON_WRITE_HPP_

#include <iosfwd>
#include <string>
#include <type_traits>

#include "../Processors.hpp"
#include "../parsing/Parent.hpp"
#include "Flags.hpp"
#include "Parser.hpp"
#include "Writer.hpp"
#include "internal/DirectGeneric.hpp"
#include "internal/DirectJsonTraits.hpp"
#include "internal/DirectJsonWriter.hpp"
#include "internal/stream_io.hpp"

namespace rfl {
namespace json {

namespace internal {

template <class T, class... Ps>
inline constexpr bool use_direct_generic_writer_v =
    std::is_same_v<T, Generic> &&
    rfl::internal::direct::is_direct_processor_pack_v<Processors<Ps...>> &&
    !DirectJsonLegacyHooks<>::template has_write_hook_v<Generic,
                                                        Processors<Ps...>> &&
    !rfl::internal::has_write_reflector<Generic>;

template <class T, class... Ps>
inline constexpr bool use_direct_json_writer_v =
    is_direct_json_write_root_v<T, Processors<Ps...>> &&
    !DirectJsonLegacyHooks<>::template has_write_hook_v<T, Processors<Ps...>>;

template <class T, class... Ps>
using direct_json_writer_for_t = DirectJsonWriter<std::conditional_t<
    DirectJsonLegacyHooks<>::template has_write_hook_v<
        T, rfl::internal::direct::canonical_direct_writer_processors_t<
               Processors<Ps...>>>,
    Processors<Ps...>,
    rfl::internal::direct::canonical_direct_writer_processors_t<
        Processors<Ps...>>>>;

template <class T, class... Ps>
RFL_COLD std::string write_dom_str_fallback(const T& _obj,
                                            const WriteFlag _flag) {
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  return write_doc_to_string(w.doc(), _flag);
}

template <class T, class... Ps>
RFL_COLD void write_dom_str_into_fallback(const T& _obj, std::string& _out,
                                          const WriteFlag _flag) {
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  write_doc_to_string_into(w.doc(), _flag, _out);
}

template <class T, class... Ps>
RFL_COLD void write_dom_stream_fallback(const T& _obj, std::ostream& _stream,
                                        const WriteFlag _flag) {
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  write_doc_to_ostream(w.doc(), _stream, _flag);
}

}  // namespace internal

/// Returns a JSON string representation of the object (default compact format).
template <class... Ps>
std::string write(const auto& _obj) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  if constexpr (internal::use_direct_generic_writer_v<T, Ps...>) {
    return internal::write_generic_direct_str(_obj);
  } else if constexpr (internal::use_direct_json_writer_v<T, Ps...>) {
    return internal::direct_json_writer_for_t<T, Ps...>::write_str(_obj);
  } else {
    return internal::write_dom_str_fallback<T, Ps...>(_obj, 0);
  }
}

/// Returns a JSON string representation of the object with explicit JSON write
/// flags (e.g. `rfl::json::pretty`).
template <class... Ps>
std::string write(const auto& _obj, const WriteFlag _flag) {
  if (_flag == 0) [[likely]] {
    return write<Ps...>(_obj);
  }
  using T = std::remove_cvref_t<decltype(_obj)>;
  if constexpr (internal::use_direct_generic_writer_v<T, Ps...>) {
    return internal::write_generic_direct_flags_str(_obj, _flag);
  } else if constexpr (internal::use_direct_json_writer_v<T, Ps...>) {
    return internal::direct_json_writer_for_t<T, Ps...>::write_str_flags(_obj,
                                                                         _flag);
  } else {
    return internal::write_dom_str_fallback<T, Ps...>(_obj, _flag);
  }
}

/// Writes a JSON representation into an ostream (default compact format).
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  if constexpr (internal::use_direct_generic_writer_v<T, Ps...>) {
    internal::write_generic_direct_stream(_obj, _stream);
    return _stream;
  } else if constexpr (internal::use_direct_json_writer_v<T, Ps...>) {
    internal::direct_json_writer_for_t<T, Ps...>::write_stream(_obj, _stream);
    return _stream;
  } else {
    internal::write_dom_stream_fallback<T, Ps...>(_obj, _stream, 0);
    return _stream;
  }
}

/// Writes a JSON representation into an ostream with explicit JSON write flags.
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream,
                    const WriteFlag _flag) {
  if (_flag == 0) [[likely]] {
    return write<Ps...>(_obj, _stream);
  }
  using T = std::remove_cvref_t<decltype(_obj)>;
  if constexpr (internal::use_direct_generic_writer_v<T, Ps...>) {
    internal::write_generic_direct_flags_stream(_obj, _stream, _flag);
    return _stream;
  } else if constexpr (internal::use_direct_json_writer_v<T, Ps...>) {
    internal::direct_json_writer_for_t<T, Ps...>::write_stream_flags(
        _obj, _stream, _flag);
    return _stream;
  } else {
    internal::write_dom_stream_fallback<T, Ps...>(_obj, _stream, _flag);
    return _stream;
  }
}

/// Writes a compact JSON representation into an existing `std::string` buffer
/// (overwriting its contents while reusing capacity to avoid heap allocation).
template <class... Ps>
std::string& write(const auto& _obj, std::string& _out) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  if constexpr (internal::use_direct_generic_writer_v<T, Ps...>) {
    internal::write_generic_direct_into(_obj, _out);
    return _out;
  } else if constexpr (internal::use_direct_json_writer_v<T, Ps...>) {
    internal::direct_json_writer_for_t<T, Ps...>::write_into(_obj, _out);
    return _out;
  } else {
    internal::write_dom_str_into_fallback<T, Ps...>(_obj, _out, 0);
    return _out;
  }
}

/// Writes a JSON representation with explicit JSON write flags into an existing
/// `std::string` buffer (overwriting its contents while reusing capacity).
template <class... Ps>
std::string& write(const auto& _obj, std::string& _out, const WriteFlag _flag) {
  if (_flag == 0) [[likely]] {
    return write<Ps...>(_obj, _out);
  }
  using T = std::remove_cvref_t<decltype(_obj)>;
  if constexpr (internal::use_direct_generic_writer_v<T, Ps...>) {
    internal::write_generic_direct_flags_into(_obj, _out, _flag);
    return _out;
  } else if constexpr (internal::use_direct_json_writer_v<T, Ps...>) {
    internal::direct_json_writer_for_t<T, Ps...>::write_into_flags(_obj, _out,
                                                                   _flag);
    return _out;
  } else {
    internal::write_dom_str_into_fallback<T, Ps...>(_obj, _out, _flag);
    return _out;
  }
}

}  // namespace json
}  // namespace rfl

#endif
