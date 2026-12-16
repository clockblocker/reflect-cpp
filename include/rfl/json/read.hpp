#ifndef RFL_JSON_READ_HPP_
#define RFL_JSON_READ_HPP_

#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Processors.hpp"
#include "../Result.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "../parsing/variant_probe_state.hpp"
#include "Flags.hpp"
#include "Parser.hpp"
#include "Reader.hpp"
#include "internal/DirectGeneric.hpp"
#include "internal/DirectJsonDiag.hpp"
#include "internal/DirectJsonPrimitives.hpp"
#include "internal/DirectJsonReader.hpp"
#include "internal/JsonDom.hpp"
#include "internal/stream_io.hpp"

namespace rfl {
namespace json {

using InputObjectType = typename Reader::InputObjectType;
using InputVarType = typename Reader::InputVarType;

/// Parses an object from a JSON var (native DOM representation used by custom
/// `from_json_obj` constructors and custom `Parser` specializations).
template <class T, class... Ps>
auto read(const InputVarType& _obj) {
  const parsing::VariantProbeSuspendGuard suspend_probe;
  const auto r = Reader();
  return Parser<T, Processors<Ps...>>::read(r, _obj);
}

namespace internal {

template <class T, class... Ps>
inline constexpr bool use_direct_generic_reader_v =
    std::is_same_v<T, Generic> &&
    rfl::internal::direct::is_direct_processor_pack_v<Processors<Ps...>> &&
    !DirectJsonLegacyHooks<>::template has_read_hook_v<Generic,
                                                       Processors<Ps...>> &&
    !rfl::internal::has_read_reflector<Generic>;

template <class T, class... Ps>
inline constexpr bool use_direct_json_reader_v =
    std::is_same_v<T, std::remove_cvref_t<T>> &&
    !rfl::internal::allow_raw_ptrs_v<Processors<Ps...>> &&
    !(rfl::internal::fail_fast_v<Processors<Ps...>> &&
      rfl::internal::direct::fail_fast_has_user_reflection<T>()) &&
    is_direct_json_read_root_v<T, Processors<Ps...>> &&
    !DirectJsonLegacyHooks<>::template has_read_hook_v<T, Processors<Ps...>>;

template <class T, class... Ps>
using direct_json_reader_processors_t = std::conditional_t<
    DirectJsonLegacyHooks<>::template has_read_hook_v<
        T, rfl::internal::direct::canonical_direct_reader_processors_t<
               Processors<Ps...>>>,
    Processors<Ps...>,
    rfl::internal::direct::canonical_direct_reader_processors_t<
        Processors<Ps...>>>;

template <class T, class... Ps>
RFL_COLD Result<rfl::internal::wrap_in_rfl_array_t<T>> read_dom_fallback(
    const std::string_view _json_str, const ReadFlag _flag) {
  JsonDomDoc doc;
  std::string err_msg;
  if (!parse_json_dom(_json_str, _flag, doc, err_msg,
                      rfl::internal::max_depth_v<Processors<Ps...>>)) {
    return error(std::move(err_msg));
  }
  const auto r = Reader();
  return Parser<T, Processors<Ps...>>::read(r, InputVarType(doc.root));
}

template <class T, class ReaderProcessors>
RFL_COLD Result<T> read_direct_with_flags(const std::string_view _json_str,
                                          const ReadFlag _flag) {
  std::string pre_storage;
  std::string_view sv = _json_str;
  std::string err_msg;
  if (_flag & (allow_bom | allow_comments | allow_trailing_commas)) {
    if (!preprocess_json_read_flags(_json_str, _flag, pre_storage, sv,
                                    err_msg)) {
      return error(std::move(err_msg));
    }
  }
  DirectAllowInfNanGuard inf_guard((_flag & allow_inf_and_nan) != 0U);
  std::optional<T> out;
  std::optional<Error> fast_err;
  if (DirectJsonReader<ReaderProcessors>::template try_read_str<T, false>(
          sv, out, fast_err)) [[likely]] {
    if (fast_err.has_value()) [[unlikely]] {
      if constexpr (rfl::internal::no_extra_fields_v<ReaderProcessors> &&
                    rfl::internal::fail_fast_v<ReaderProcessors>) {
        std::string syn_err;
        if (!validate_json_syntax_cold(sv, syn_err,
                                       _flag & allow_inf_and_nan)) {
          return error(std::move(syn_err));
        }
      }
      return error(std::move(*fast_err));
    }
    return Result<T>(std::move(*out));
  }
  return error(DirectJsonDiag<ReaderProcessors>::template diagnose_root<T>(
      _json_str, _flag));
}

}  // namespace internal

/// Parses an object from JSON using reflection (strict RFC 8259 default).
/// Separate 1-arg overload avoids instantiating `read_direct_with_flags<T>`
/// when no runtime read flags are passed.
/// @tparam T The type to parse into
/// @tparam Ps Processors to apply during parsing (transforms the data)
/// @param _json_str The JSON string to parse
/// @return Result containing either the parsed object (or array of objects) or
/// an error message
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const std::string_view _json_str) {
  const parsing::VariantProbeSuspendGuard suspend_probe;
  if constexpr (internal::use_direct_generic_reader_v<T, Ps...>) {
    Generic out;
    if (internal::try_read_generic_direct(_json_str, out)) [[likely]] {
      return Result<Generic>(std::move(out));
    }
    return internal::read_generic_direct_result(_json_str, 0);
  } else if constexpr (internal::use_direct_json_reader_v<T, Ps...>) {
    using ReaderProcessors =
        internal::direct_json_reader_processors_t<T, Ps...>;
    std::optional<T> out;
    std::optional<Error> fast_err;
    if (internal::DirectJsonReader<ReaderProcessors>::template try_read_str<T>(
            _json_str, out, fast_err)) [[likely]] {
      if (fast_err.has_value()) [[unlikely]] {
        return error(std::move(*fast_err));
      }
      return Result<T>(std::move(*out));
    }
    return error(
        internal::DirectJsonDiag<ReaderProcessors>::template diagnose_root<T>(
            _json_str, 0));
  } else {
    return internal::read_dom_fallback<T, Ps...>(_json_str, 0);
  }
}

/// Parses an object from JSON using reflection with explicit native JSON read
/// flags (e.g. `rfl::json::allow_comments`).
/// @tparam T The type to parse into
/// @tparam Ps Processors to apply during parsing (transforms the data)
/// @param _json_str The JSON string to parse
/// @param _flag Explicit native JSON read flags
/// @return Result containing either the parsed object (or array of objects) or
/// an error message
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const std::string_view _json_str, const ReadFlag _flag) {
  if (_flag == 0) [[likely]] {
    return read<T, Ps...>(_json_str);
  }
  const parsing::VariantProbeSuspendGuard suspend_probe;
  if constexpr (internal::use_direct_generic_reader_v<T, Ps...>) {
    return internal::read_generic_direct_result(_json_str, _flag);
  } else if constexpr (internal::use_direct_json_reader_v<T, Ps...>) {
    using ReaderProcessors =
        internal::direct_json_reader_processors_t<T, Ps...>;
    return internal::read_direct_with_flags<T, ReaderProcessors>(_json_str,
                                                                 _flag);
  } else {
    return internal::read_dom_fallback<T, Ps...>(_json_str, _flag);
  }
}

/// Parses an object from an input stream (strict RFC 8259 default).
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(std::istream& _stream) {
  return internal::read_from_istream_checked(_stream).and_then(
      [](const std::string& _str) { return read<T, Ps...>(_str); });
}

/// Parses an object from an input stream with explicit native JSON read flags.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(std::istream& _stream,
                                                   const ReadFlag _flag) {
  return internal::read_from_istream_checked(_stream).and_then(
      [_flag](const std::string& _str) { return read<T, Ps...>(_str, _flag); });
}

}  // namespace json
}  // namespace rfl

#endif
