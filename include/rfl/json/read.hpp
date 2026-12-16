#ifndef RFL_JSON_READ_HPP_
#define RFL_JSON_READ_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <iosfwd>
#include <string>
#include <string_view>

#include "../Processors.hpp"
#include "../Result.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "../parsing/variant_probe_state.hpp"
#include "Parser.hpp"
#include "Reader.hpp"
#include "internal/DirectGeneric.hpp"
#include "internal/DirectJsonReader.hpp"
#include "internal/stream_io.hpp"

namespace rfl {
namespace json {

using InputObjectType = typename Reader::InputObjectType;
using InputVarType = typename Reader::InputVarType;

/// Parses an object from a JSON var.
/// A JSON var is the internal representation used by the yyjson library.
/// @tparam T The type to parse into
/// @tparam Ps Processors to apply during parsing (transforms the data)
/// @param _obj The JSON variant object to parse from
/// @return Result containing either the parsed object of type T or an error
template <class T, class... Ps>
auto read(const InputVarType& _obj) {
  const parsing::VariantProbeSuspendGuard suspend_probe;
  const auto r = Reader();
  return Parser<T, Processors<Ps...>>::read(r, _obj);
}

namespace internal {

template <class T, class... Ps>
RFL_COLD Result<rfl::internal::wrap_in_rfl_array_t<T>> read_yyjson_fallback(
    const std::string_view _json_str, const yyjson_read_flag _flag) {
  if (_flag & YYJSON_READ_INSITU) {
    return error("YYJSON_READ_INSITU is not supported");
  }
  char stack_pool[16384];
  yyjson_alc alc;
  yyjson_alc* alc_ptr = nullptr;
  if (yyjson_read_max_memory_usage(_json_str.size(), _flag) <=
          sizeof(stack_pool) &&
      yyjson_alc_pool_init(&alc, stack_pool, sizeof(stack_pool))) {
    alc_ptr = &alc;
  }
  yyjson_read_err err;
  // According to yyjson's doc, it's safe castaway constness as long as
  // YYJSON_READ_INSITU is not set
  yyjson_doc* doc = yyjson_read_opts(const_cast<char*>(_json_str.data()),
                                     _json_str.size(), _flag, alc_ptr, &err);
  if (!doc && alc_ptr != nullptr &&
      err.code == YYJSON_READ_ERROR_MEMORY_ALLOCATION) [[unlikely]] {
    doc = yyjson_read_opts(const_cast<char*>(_json_str.data()),
                           _json_str.size(), _flag, nullptr, &err);
  }
  if (!doc) {
    return error("Could not parse document: " + std::string(err.msg));
  }
  yyjson_val* root = yyjson_doc_get_root(doc);
  const auto r = Reader();
  auto res = Parser<T, Processors<Ps...>>::read(r, InputVarType(root));
  yyjson_doc_free(doc);
  return res;
}

}  // namespace internal

/// Parses an object from JSON using reflection.
/// This function reads a JSON string and constructs a C++ object using
/// compile-time reflection.
/// @tparam T The type to parse into
/// @tparam Ps Processors to apply during parsing (transforms the data)
/// @param _json_str The JSON string to parse
/// @param _flag Optional yyjson flags for parsing (default: 0). Note:
/// YYJSON_READ_INSITU is not supported.
/// @return Result containing either the parsed object (or array of objects) or
/// an error message
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const std::string_view _json_str, const yyjson_read_flag _flag = 0) {
  const parsing::VariantProbeSuspendGuard suspend_probe;
  if constexpr (std::is_same_v<T, Generic> &&
                rfl::internal::direct::is_direct_processor_pack_v<
                    Processors<Ps...>> &&
                !internal::DirectJsonLegacyHooks<>::template has_read_hook_v<
                    Generic, Processors<Ps...>> &&
                !rfl::internal::has_read_reflector<Generic>) {
    if (_flag == 0) [[likely]] {
      Generic out;
      if (internal::try_read_generic_direct(_json_str, out)) [[likely]] {
        return Result<Generic>(std::move(out));
      }
    }
    return internal::read_yyjson_fallback<T, Ps...>(_json_str, _flag);
  } else if constexpr (std::is_same_v<T, std::remove_cvref_t<T>> &&
                       !rfl::internal::allow_raw_ptrs_v<Processors<Ps...>> &&
                       !(rfl::internal::fail_fast_v<Processors<Ps...>> &&
                         rfl::internal::direct::fail_fast_has_user_reflection<
                             T>()) &&
                       internal::is_direct_json_read_root_v<
                           T, Processors<Ps...>>) {
    if constexpr (!internal::DirectJsonLegacyHooks<>::template has_read_hook_v<
                      T, Processors<Ps...>>) {
      if (_flag == 0) [[likely]] {
        using CanonProcessors =
            rfl::internal::direct::canonical_direct_reader_processors_t<
                Processors<Ps...>>;
        using ReaderProcessors =
            std::conditional_t<internal::DirectJsonLegacyHooks<>::
                                   template has_read_hook_v<T, CanonProcessors>,
                               Processors<Ps...>, CanonProcessors>;
        std::optional<T> out;
        std::optional<Error> fast_err;
        if (internal::DirectJsonReader<ReaderProcessors>::template try_read_str<
                T>(_json_str, out, fast_err)) [[likely]] {
          if (fast_err.has_value()) [[unlikely]] {
            return error(std::move(*fast_err));
          }
          return Result<T>(std::move(*out));
        }
      }
    }
    return internal::read_yyjson_fallback<T, Ps...>(_json_str, _flag);
  } else {
    return internal::read_yyjson_fallback<T, Ps...>(_json_str, _flag);
  }
}

/// Parses an object from a stringstream.
/// Reads the entire stream content and parses it as JSON.
/// @tparam T The type to parse into
/// @tparam Ps Processors to apply during parsing (transforms the data)
/// @param _stream The input stream containing JSON data
/// @param _flag Optional yyjson flags for parsing (default: 0)
/// @return Result containing either the parsed object (or array of objects) or
/// an error message
template <class T, class... Ps>
auto read(std::istream& _stream, const yyjson_read_flag _flag = 0) {
  const auto json_str = internal::read_from_istream(_stream);
  if (_stream.bad()) {
    return Result<rfl::internal::wrap_in_rfl_array_t<T>>(
        error("Could not read JSON from input stream."));
  }
  return read<T, Ps...>(json_str, _flag);
}

}  // namespace json
}  // namespace rfl

#endif
