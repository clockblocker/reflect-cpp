#ifndef RFL_JSON_WRITE_HPP_
#define RFL_JSON_WRITE_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <iosfwd>
#include <string>
#include <type_traits>

#include "../Processors.hpp"
#include "../parsing/Parent.hpp"
#include "Parser.hpp"
#include "Writer.hpp"
#include "internal/DirectGeneric.hpp"
#include "internal/DirectJsonWriter.hpp"
#include "internal/stream_io.hpp"

namespace rfl {
namespace json {

/// Write JSON pretty-printed with 4-space indentation.
inline constexpr yyjson_write_flag pretty = YYJSON_WRITE_PRETTY;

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
                                            const yyjson_write_flag _flag) {
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  return write_doc_to_string(w.doc(), _flag);
}

template <class T, class... Ps>
RFL_COLD void write_dom_str_into_fallback(const T& _obj, std::string& _out,
                                          const yyjson_write_flag _flag) {
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  write_doc_to_string_into(w.doc(), _flag, _out);
}

template <class T, class... Ps>
RFL_COLD void write_dom_stream_fallback(const T& _obj, std::ostream& _stream,
                                        const yyjson_write_flag _flag) {
  using ParentType = parsing::Parent<Writer>;
  auto w = Writer();
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
  write_doc_to_ostream(w.doc(), _stream, _flag);
}

}  // namespace internal

/// Returns a JSON string representation of the object (default compact format).
/// Separate 1-arg overload avoids instantiating DOM pretty-print fallback code
/// on compact write-only call sites.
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

/// Returns a JSON string representation of the object with explicit yyjson
/// write flags (e.g. `rfl::json::pretty`).
template <class... Ps>
std::string write(const auto& _obj, const yyjson_write_flag _flag) {
  if (_flag == 0) [[likely]] {
    return write<Ps...>(_obj);
  }
  using T = std::remove_cvref_t<decltype(_obj)>;
  return internal::write_dom_str_fallback<T, Ps...>(_obj, _flag);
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

/// Writes a JSON representation into an ostream with explicit yyjson flags.
template <class... Ps>
std::ostream& write(const auto& _obj, std::ostream& _stream,
                    const yyjson_write_flag _flag) {
  if (_flag == 0) [[likely]] {
    return write<Ps...>(_obj, _stream);
  }
  using T = std::remove_cvref_t<decltype(_obj)>;
  internal::write_dom_stream_fallback<T, Ps...>(_obj, _stream, _flag);
  return _stream;
}

/// Writes a compact JSON representation into an existing `std::string` buffer
/// (overwriting its contents while reusing capacity to avoid heap allocation).
///
/// Precondition: `_out` must not be indirectly aliased through heap containers,
/// nested pointers, or nested `std::string_view`s inside `_obj` (for example,
/// `write(vec, vec[0])`, `write(map, map["k"])`, or
/// `Holder{std::string_view(out)}`). Direct self-aliasing, direct member
/// subobjects, and root views/spans/refs/ pointers to `_out` are detected and
/// staged safely.
///
/// Exception safety: basic guarantee — if serialization throws, `_out` remains
/// a valid `std::string` (empty if direct-bound writing had already begun;
/// previous contents otherwise; capacity may grow if buffer growth occurred).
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

/// Writes a JSON representation with explicit yyjson write flags into an
/// existing `std::string` buffer (overwriting its contents while reusing
/// capacity). See the 2-argument `write(_obj, _out)` overload for aliasing and
/// exception-safety guarantees.
template <class... Ps>
std::string& write(const auto& _obj, std::string& _out,
                   const yyjson_write_flag _flag) {
  if (_flag == 0) [[likely]] {
    return write<Ps...>(_obj, _out);
  }
  using T = std::remove_cvref_t<decltype(_obj)>;
  internal::write_dom_str_into_fallback<T, Ps...>(_obj, _out, _flag);
  return _out;
}

}  // namespace json
}  // namespace rfl

#endif
