#ifndef RFL_JSON_READ_HPP_
#define RFL_JSON_READ_HPP_

#include <iosfwd>
#include <new>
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

template <class T, class ProcessorsType>
consteval bool fail_fast_blocks_direct_reader() noexcept {
  if constexpr (rfl::internal::fail_fast_v<ProcessorsType>) {
    return rfl::internal::direct::fail_fast_has_user_reflection<T>();
  } else {
    return false;
  }
}

template <class T, class... Ps>
inline constexpr bool use_direct_json_reader_v =
    std::is_same_v<T, std::remove_cvref_t<T>> &&
    !rfl::internal::allow_raw_ptrs_v<Processors<Ps...>> &&
    !fail_fast_blocks_direct_reader<T, Processors<Ps...>>() &&
    is_direct_json_read_root_v<T, Processors<Ps...>> &&
    !DirectJsonLegacyHooks<>::template has_read_hook_v<T, Processors<Ps...>>;

template <class T, class CanonPs, class NoEnumPs,
          bool _has_enum_proc = !std::is_same_v<CanonPs, NoEnumPs>>
struct direct_json_reader_base_processors {
  using type = CanonPs;
};

template <class T, class CanonPs, class NoEnumPs>
struct direct_json_reader_base_processors<T, CanonPs, NoEnumPs, true> {
  using type =
      std::conditional_t<json_type_may_contain_enum<T>(), CanonPs, NoEnumPs>;
};

template <class T, class... Ps>
using direct_json_reader_base_processors_t =
    typename direct_json_reader_base_processors<
        T,
        rfl::internal::direct::canonical_direct_reader_processors_t<
            Processors<Ps...>>,
        rfl::internal::direct::canonical_direct_reader_processors_no_enum_t<
            Processors<Ps...>>>::type;

template <class T, class... Ps>
using direct_json_reader_processors_t = std::conditional_t<
    DirectJsonLegacyHooks<>::template has_read_hook_v<
        T, direct_json_reader_base_processors_t<T, Ps...>>,
    Processors<Ps...>, direct_json_reader_base_processors_t<T, Ps...>>;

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

#ifndef REFLECTCPP_USE_STD_EXPECTED
template <class T, class ReaderProcessors, bool _with_flags>
RFL_ALWAYS_INLINE Result<T> read_direct_root_struct(
    const std::string_view _sv, const std::string_view _raw_json,
    const ReadFlag _flag) {
  using Builder = rfl::internal::cpp20::ResultBuilderAccess;
  using ReaderT = DirectJsonReader<ReaderProcessors>;
  using DiagT = DirectJsonDiag<ReaderProcessors>;
  Result<T> res = Builder::make_uninit<T>();
  alignas(Error) unsigned char err_buf[sizeof(Error)];
  const DirectRootErrSink err_sink{
      err_buf,
      &DiagT::template fill_struct_diag_view<T>,
  };
  constexpr bool kInplace = rfl::internal::direct::is_default_init_safe<T>();
  constexpr std::uint8_t kBaseFlags = static_cast<std::uint8_t>(
      (ReaderT::kFailFast ? kDirectRootFlagFailFast : 0U) |
      (ReaderT::template kCanFastErr<T> ? kDirectRootFlagCanFastErr : 0U));
  bool ok = false;
  if constexpr (kInplace) {
    bool fresh_default = false;
    if constexpr (std::is_trivially_default_constructible_v<T>) {
      T* const obj = ::new (Builder::raw_storage(res)) T();
      Builder::mark_value(res);
      fresh_default = ReaderT::fresh_default_flag(*obj);
    } else {
      const char* p0 = _sv.data();
      const char* const end = p0 + _sv.size();
      while (p0 < end &&
             (*p0 == ' ' || *p0 == '\t' || *p0 == '\n' || *p0 == '\r')) {
        ++p0;
      }
      if (p0 < end && *p0 == '{') [[likely]] {
        T* const obj = ::new (Builder::raw_storage(res)) T();
        Builder::mark_value(res);
        fresh_default = ReaderT::fresh_default_flag(*obj);
      }
    }
    const std::uint8_t flags = static_cast<std::uint8_t>(
        kBaseFlags | (fresh_default ? kDirectRootFlagFreshDefault : 0U));
    if constexpr (_with_flags) {
      ok = read_direct_root_struct_flags_driver(
          &ReaderT::template read_struct_fields<true, T>,
          Builder::raw_storage(res), _sv, _raw_json, _flag, &err_sink, flags,
          ReaderT::kNoExtraFields);
    } else if constexpr (ReaderT::kNoExtraFields) {
      ok = read_direct_root_struct_no_extra_driver(
          &ReaderT::template read_struct_fields<true, T>,
          Builder::raw_storage(res), _sv.data(), _sv.size(), &err_sink, flags);
    } else {
      ok = read_direct_root_struct_driver(
          &ReaderT::template read_struct_fields<true, T>,
          Builder::raw_storage(res), _sv.data(), _sv.size(), &err_sink, flags);
    }
  } else {
    rfl::internal::direct::DirectRawSlotBase raw_slot{
        Builder::raw_storage(res), false};
    struct RawSlotAdoptGuard {
      Result<T>& res_ref;
      const rfl::internal::direct::DirectRawSlotBase& slot_ref;
      ~RawSlotAdoptGuard() noexcept {
        if (slot_ref.constructed) {
          Builder::mark_value(res_ref);
        }
      }
    } adopt_guard{res, raw_slot};
    if constexpr (_with_flags) {
      ok = read_direct_root_struct_flags_driver(
          &ReaderT::template read_struct_fields<false, T>,
          static_cast<void*>(&raw_slot), _sv, _raw_json, _flag, &err_sink,
          kBaseFlags, ReaderT::kNoExtraFields);
    } else if constexpr (ReaderT::kNoExtraFields) {
      ok = read_direct_root_struct_no_extra_driver(
          &ReaderT::template read_struct_fields<false, T>,
          static_cast<void*>(&raw_slot), _sv.data(), _sv.size(), &err_sink,
          kBaseFlags);
    } else {
      ok = read_direct_root_struct_driver(
          &ReaderT::template read_struct_fields<false, T>,
          static_cast<void*>(&raw_slot), _sv.data(), _sv.size(), &err_sink,
          kBaseFlags);
    }
  }
  if (ok) [[likely]] {
    return res;
  }
  Builder::destroy_value_to_uninit(res);
  move_and_destroy_error_into_cold(Builder::raw_storage(res), err_buf);
  Builder::mark_error(res);
  return res;
}
#endif

template <class T, class ReaderProcessors, bool _with_flags = false>
Result<T> read_direct_root(const std::string_view _sv,
                           const std::string_view _raw_json = {},
                           const ReadFlag _flag = 0) {
  using ReaderT = DirectJsonReader<ReaderProcessors>;
  using DiagT = DirectJsonDiag<ReaderProcessors>;
#ifndef REFLECTCPP_USE_STD_EXPECTED
  using Builder = rfl::internal::cpp20::ResultBuilderAccess;
  if constexpr (is_direct_struct_v<T, ReaderProcessors>) {
    return read_direct_root_struct<T, ReaderProcessors, _with_flags>(
        _sv, _raw_json, _flag);
  }
  const parsing::VariantProbeSuspendGuard suspend_probe;
  DirectRootStateGuard root_guard(!_with_flags);
  const char* const end = _sv.data() + _sv.size();
  const char* const start_p = skip_ws_fast(_sv.data(), end);
  Result<T> res = Builder::make_uninit<T>();
  if constexpr (rfl::internal::direct::is_default_init_safe<T>()) {
    ::new (Builder::raw_storage(res)) T();
    Builder::mark_value(res);
    const char* p = ReaderT::read_val_fresh(start_p, end, *res, 0);
    if (p) [[likely]] {
      p = skip_ws_fast(p, end);
      if (p == end) [[likely]] {
        return res;
      }
    }
    Builder::destroy_value_to_uninit(res);
    static constexpr DirectReadErrorMeta kErrMeta{
        DiagT::template diag_fn_for<T>(),
        nullptr,
        0U,
        ReaderT::kFailFast,
        false,
        false,
    };
    if constexpr (_with_flags) {
      finish_direct_read_error_flags_into_cold(
          Builder::raw_storage(res), kErrMeta, _sv, _raw_json, _flag, start_p,
          p, 0ULL, nullptr);
    } else {
      finish_direct_read_error_into_cold(Builder::raw_storage(res), kErrMeta,
                                         _sv, start_p, p, 0ULL, nullptr);
    }
    Builder::mark_error(res);
    return res;
  } else {
    std::optional<T> out;
    const char* p = ReaderT::read_val_opt(start_p, end, out, 0);
    if (p) [[likely]] {
      p = skip_ws_fast(p, end);
      if (p == end) [[likely]] {
        ::new (Builder::raw_storage(res)) T(std::move(*out));
        Builder::mark_value(res);
        return res;
      }
    }
    static constexpr DirectReadErrorMeta kErrMeta{
        DiagT::template diag_fn_for<T>(),
        nullptr,
        0U,
        ReaderT::kFailFast,
        false,
        false,
    };
    if constexpr (_with_flags) {
      finish_direct_read_error_flags_into_cold(
          Builder::raw_storage(res), kErrMeta, _sv, _raw_json, _flag, start_p,
          p, 0ULL, nullptr);
    } else {
      finish_direct_read_error_into_cold(Builder::raw_storage(res), kErrMeta,
                                         _sv, start_p, p, 0ULL, nullptr);
    }
    Builder::mark_error(res);
    return res;
  }
#else
  const parsing::VariantProbeSuspendGuard suspend_probe;
  DirectRootStateGuard root_guard(!_with_flags);
  const char* const end = _sv.data() + _sv.size();
  const char* const start_p = skip_ws_fast(_sv.data(), end);
  std::optional<T> out;
  if constexpr (ReaderT::template kCanFastErr<T>) {
    typename ReaderT::DirectFastErr fast_err{};
    const char* p = nullptr;
    if (start_p < end && *start_p == '{') [[likely]] {
      if constexpr (rfl::internal::direct::is_default_init_safe<T>()) {
        out.emplace();
        p = ReaderT::template read_struct<true, T>(
            start_p, end, *out, 0, nullptr, &fast_err,
            ReaderT::fresh_default_flag(*out));
      } else {
        rfl::internal::direct::ScopedDirectRawSlot<T> raw_tmp;
        p = ReaderT::template read_struct<false, T>(start_p, end, raw_tmp.raw,
                                                    0, nullptr, &fast_err);
        if (p && raw_tmp.raw.constructed) {
          out.emplace(std::move(*raw_tmp));
        }
      }
    }
    if (p) [[likely]] {
      p = skip_ws_fast(p, end);
      bool has_unused = false;
      if constexpr (ReaderT::kNoExtraFields) {
        has_unused = fast_err.has_unused_key;
      }
      if (p == end && !has_unused && fast_err.missing_mask == 0ULL) [[likely]] {
        return Result<T>(std::move(*out));
      }
    }
    using M = typename ReaderT::template StructMeta<T>;
    static constexpr DirectReadErrorMeta kErrMeta{
        DiagT::template diag_fn_for<T>(),
        rfl::internal::DirectPackedFieldNames<typename M::Names>::kData.raw(),
        M::kN,
        ReaderT::kFailFast,
        ReaderT::kNoExtraFields,
        M::kDefaultIfMissing || M::kHasDefaultVal,
    };
    const DirectFastErrNoExtra* no_extra_ptr = nullptr;
    if constexpr (ReaderT::kNoExtraFields) {
      no_extra_ptr = &fast_err;
    }
    if constexpr (_with_flags) {
      return error(finish_direct_read_error_flags_cold(
          kErrMeta, _sv, _raw_json, _flag, start_p, p, fast_err.missing_mask,
          no_extra_ptr));
    } else {
      return error(finish_direct_read_error_cold(
          kErrMeta, _sv, start_p, p, fast_err.missing_mask, no_extra_ptr));
    }
  } else {
    const char* p = ReaderT::read_val_opt(start_p, end, out, 0);
    if (p) [[likely]] {
      p = skip_ws_fast(p, end);
      if (p == end) [[likely]] {
        return Result<T>(std::move(*out));
      }
    }
    static constexpr DirectReadErrorMeta kErrMeta{
        DiagT::template diag_fn_for<T>(),
        nullptr,
        0U,
        ReaderT::kFailFast,
        false,
        false,
    };
    if constexpr (_with_flags) {
      return error(finish_direct_read_error_flags_cold(
          kErrMeta, _sv, _raw_json, _flag, start_p, p, 0ULL, nullptr));
    } else {
      return error(finish_direct_read_error_cold(kErrMeta, _sv, start_p, p,
                                                 0ULL, nullptr));
    }
  }
#endif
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
  return read_direct_root<T, ReaderProcessors, true>(sv, _json_str, _flag);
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
  if constexpr (internal::use_direct_generic_reader_v<T, Ps...>) {
    const parsing::VariantProbeSuspendGuard suspend_probe;
    Generic out;
    if (internal::try_read_generic_direct(_json_str, out)) [[likely]] {
      return Result<Generic>(std::move(out));
    }
    return internal::read_generic_direct_result(_json_str, 0);
  } else if constexpr (internal::use_direct_json_reader_v<T, Ps...>) {
    using ReaderProcessors =
        internal::direct_json_reader_processors_t<T, Ps...>;
#ifndef REFLECTCPP_USE_STD_EXPECTED
    if constexpr (internal::is_direct_struct_v<T, ReaderProcessors>) {
      return internal::read_direct_root_struct<T, ReaderProcessors, false>(
          _json_str, _json_str, 0);
    }
#endif
    return internal::read_direct_root<T, ReaderProcessors, false>(_json_str);
  } else {
    const parsing::VariantProbeSuspendGuard suspend_probe;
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
