/*

MIT License

Copyright (c) 2023-2026 Code17 GmbH

*/

#define RFL_JSON_DIAG_IMPL_ONLY
#include "rfl/json/internal/DirectJsonDiag.hpp"
#undef RFL_JSON_DIAG_IMPL_ONLY

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "rfl/Size.hpp"
#include "rfl/Validator.hpp"
#include "rfl/comparisons.hpp"
#include "rfl/internal/base64.hpp"
#include "rfl/json/Raw.hpp"
#include "rfl/json/internal/DirectGeneric.hpp"
#include "rfl/json/internal/DirectJsonFastError.hpp"
#include "rfl/json/internal/DirectJsonPrimitives.hpp"
#include "rfl/parsing/cold_errors.hpp"
#include "rfl/parsing/to_single_error_message.hpp"
#include "rfl/parsing/variant_probe_state.hpp"
#include "rfl/parsing/wrap_error.hpp"

namespace rfl::json::internal {

namespace {

inline constexpr int kMaxDiagDepth = 512;

inline const char* fail_depth_exceeded(const char* _p, const char* _end,
                                       const int _depth,
                                       std::optional<Error>& _err_out) {
  _err_out.emplace("JSON nesting depth exceeds maximum supported depth.");
  return skip_json_value_cold(_p, _end, _depth);
}

inline bool bit_is_set(const std::uint64_t _lo, const std::uint64_t _hi,
                       const std::size_t _idx) noexcept {
  if (_idx < 64U) return (_lo & (std::uint64_t{1} << _idx)) != 0ULL;
  if (_idx < 128U) return (_hi & (std::uint64_t{1} << (_idx - 64U))) != 0ULL;
  return false;
}

inline void bit_set(std::uint64_t& _lo, std::uint64_t& _hi,
                    const std::size_t _idx) noexcept {
  if (_idx < 64U) {
    _lo |= (std::uint64_t{1} << _idx);
  } else if (_idx < 128U) {
    _hi |= (std::uint64_t{1} << (_idx - 64U));
  }
}

inline const char* fail_and_skip(const char* _p, const char* _end,
                                 const int _depth,
                                 std::optional<Error>& _err_out, Error _err) {
  _err_out.emplace(std::move(_err));
  return skip_json_value_cold(_p, _end, _depth);
}

inline Error make_default_construct_struct_error(
    const std::string_view _type_name, const bool _has_default_val,
    const std::string& _orig_what) {
  const std::string_view reason = _has_default_val
                                      ? "it contains rfl::DefaultVal"
                                      : "it is read with rfl::DefaultIfMissing";
  std::string msg = "Could not default-construct ";
  msg.append(_type_name);
  msg.append(", which is required because ");
  msg.append(reason);
  msg.append(". Give every field a valid default value. Original error: ");
  msg.append(_orig_what);
  return Error(std::move(msg));
}

}  // namespace

RFL_COLD Error diag_root_cold(const std::string_view _json_str,
                              const ReadFlag _flag, const bool _fail_fast,
                              const DirectDiagFn _root_fn) {
  std::string err_msg;
  std::string pre_storage;
  std::string_view sv = _json_str;
  if (_flag & (allow_bom | allow_comments | allow_trailing_commas)) {
    if (!preprocess_json_read_flags(_json_str, _flag, pre_storage, sv,
                                    err_msg)) {
      return Error(std::move(err_msg));
    }
  }
  const ReadFlag inf_flag = _flag & allow_inf_and_nan;
  if (!validate_json_syntax_cold(sv, err_msg, inf_flag)) {
    return Error(std::move(err_msg));
  }
  DirectAllowInfNanGuard inf_guard(inf_flag != 0U);
  const char* const end = sv.data() + sv.size();
  const char* const p = skip_ws_fast(sv.data(), end);
  DirectDiagCtx ctx{_fail_fast};
  std::optional<Error> err;
  (void)_root_fn(p, end, ctx, 0, err);
  if (err.has_value()) {
    return std::move(*err);
  }
  return Error("Could not parse document.");
}

namespace {

struct DecodedDiagBlob {
  std::uint64_t req_lo;
  std::uint64_t req_hi;
  std::uint16_t n;
  std::uint16_t table_mask;
  std::int16_t pos_extra;
  std::uint8_t flags;
  const char* field_kinds;
  const void* packed_names;
};

inline DecodedDiagBlob decode_diag_blob(const char* const _blob) noexcept {
  const std::uint64_t req_lo =
      rfl::internal::packed_names_detail::load_u64_le(_blob);
  const std::uint64_t req_hi =
      rfl::internal::packed_names_detail::load_u64_le(_blob + 8U);
  const std::uint16_t n =
      rfl::internal::packed_names_detail::load_u16_le(_blob + 16U);
  const std::uint16_t table_mask =
      rfl::internal::packed_names_detail::load_u16_le(_blob + 18U);
  const std::int16_t pos_extra = static_cast<std::int16_t>(
      rfl::internal::packed_names_detail::load_u16_le(_blob + 20U));
  const auto flags = static_cast<std::uint8_t>(_blob[22]);
  const bool has_packed = (_blob[23] != 0);
  const char* const kinds = _blob + kDirectDiagBlobHeaderBytes;
  const void* const packed =
      has_packed ? static_cast<const void*>(_blob + kDirectDiagBlobHeaderBytes +
                                            static_cast<std::size_t>(n))
                 : nullptr;
  return DecodedDiagBlob{req_lo, req_hi, n,     table_mask,
                         pos_extra, flags, kinds, packed};
}

RFL_COLD Error diag_root_struct_impl(const std::string_view _json_str,
                                     const ReadFlag _flag,
                                     const bool _fail_fast,
                                     const DirectDiagStructView& _view) {
  std::string err_msg;
  std::string pre_storage;
  std::string_view sv = _json_str;
  if (_flag & (allow_bom | allow_comments | allow_trailing_commas)) {
    if (!preprocess_json_read_flags(_json_str, _flag, pre_storage, sv,
                                    err_msg)) {
      return Error(std::move(err_msg));
    }
  }
  const ReadFlag inf_flag = _flag & allow_inf_and_nan;
  if (!validate_json_syntax_cold(sv, err_msg, inf_flag)) {
    return Error(std::move(err_msg));
  }
  DirectAllowInfNanGuard inf_guard(inf_flag != 0U);
  const char* const end = sv.data() + sv.size();
  const char* const p = skip_ws_fast(sv.data(), end);
  DirectDiagCtx ctx{_fail_fast};
  std::optional<Error> err;
  (void)diag_struct_cold(p, end, _view, nullptr, ctx, 0, err);
  if (err.has_value()) {
    return std::move(*err);
  }
  return Error("Could not parse document.");
}

RFL_COLD Error finish_direct_read_error_common_cold(
    const DirectDiagFn _diag_fn, const DirectDiagStructView* const _struct_view,
    const void* const _packed_names, const std::size_t _n_fields,
    const bool _fail_fast, const bool _no_extra_fields,
    const bool _has_default, const std::string_view _sv,
    const std::string_view _raw_json, const ReadFlag _flag,
    const char* const _start_p, const char* const _end_p,
    const std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* const _no_extra_err) {
  auto run_diag = [&]() -> Error {
    if (_struct_view != nullptr) {
      return diag_root_struct_impl(_raw_json, _flag, _fail_fast, *_struct_view);
    }
    return diag_root_cold(_raw_json, _flag, _fail_fast, _diag_fn);
  };
  auto& tls = direct_reader_tls();
  const char* const end = _sv.data() + _sv.size();
  if (!_end_p) {
    if (auto& def_err = tls.definitive_error; def_err.has_value()) {
      const char* const s = skip_json_value_cold(_start_p, end, 0);
      if (s && skip_ws_fast(s, end) == end) {
        Error res = std::move(*def_err);
        def_err.reset();
        return res;
      }
      def_err.reset();
    } else if (tls.depth_exceeded) {
      const char* const s = skip_json_value_cold(_start_p, end, 0);
      if (s && skip_ws_fast(s, end) == end) {
        return Error("JSON nesting depth exceeds maximum supported depth.");
      }
    }
    return run_diag();
  }
  if (_end_p != end) {
    return run_diag();
  }
  if (_flag != 0U && _no_extra_fields && _fail_fast) {
    std::string syn_err;
    if (!validate_json_syntax_cold(_sv, syn_err, _flag & allow_inf_and_nan)) {
      return Error(std::move(syn_err));
    }
  }
  if (_no_extra_fields && _no_extra_err && _no_extra_err->has_unused_key) {
    if (_fail_fast && !_has_default && !_no_extra_err->using_vec) {
      return Error::make_lazy_unused_field(_no_extra_err->inline_views[0]);
    }
    return finalize_no_extra_error_cold(*_no_extra_err, _packed_names,
                                        _n_fields, _has_default);
  }
  if (_missing_mask != 0ULL) {
    const std::uint64_t mask =
        _fail_fast ? (_missing_mask & (~_missing_mask + 1ULL)) : _missing_mask;
    return Error::make_lazy_missing_fields_packed(_packed_names, _n_fields,
                                                  mask);
  }
  return run_diag();
}

}  // namespace

RFL_COLD void DirectFastErrNoExtra::destroy_extra_keys_cold(
    std::vector<std::string>* const _p) noexcept {
  delete _p;
}

RFL_COLD void DirectFastErrNoExtra::ensure_extra_keys() {
  if (!extra_keys) {
    extra_keys = new std::vector<std::string>();
    extra_keys->reserve(static_cast<std::size_t>(view_count) + 4U);
    for (std::size_t i = 0; i < view_count; ++i) {
      extra_keys->emplace_back(inline_views[i]);
    }
    using_vec = true;
  }
  has_unused_key = true;
}

RFL_COLD void DirectFastErrNoExtra::spill_unused_view_cold(
    const std::string_view _sv) {
  ensure_extra_keys();
  extra_keys->emplace_back(_sv);
}

RFL_COLD void DirectFastErrNoExtra::record_unused_owned_cold(
    std::string&& _key) {
  ensure_extra_keys();
  extra_keys->push_back(std::move(_key));
}

RFL_COLD Error finalize_no_extra_error_cold(
    const DirectFastErrNoExtra& _fe, const void* const _packed_names,
    const std::size_t _n, const bool _with_default) {
  const std::size_t key_cnt = _fe.using_vec
                                  ? _fe.extra_keys->size()
                                  : static_cast<std::size_t>(_fe.view_count);
  const std::size_t miss_cnt =
      static_cast<std::size_t>(std::popcount(_fe.missing_mask));
  const std::size_t total = key_cnt + miss_cnt;
  if (total == 1U && key_cnt == 1U) {
    const std::string_view key = _fe.using_vec
                                     ? std::string_view((*_fe.extra_keys)[0])
                                     : _fe.inline_views[0];
    if (_with_default) {
      return parsing::make_unused_field_with_default_error(key);
    }
    return Error::make_lazy_unused_field(key);
  }

  constexpr std::size_t kErrLimit = 10U;
  std::string what;
  what.reserve(24U + (total < kErrLimit ? total : kErrLimit) *
                         (_with_default ? 128U : 48U));
  what.append("Found ");
  what.append(std::to_string(total));
  what.append(" errors:");

  std::vector<rfl::internal::ErrorDetail> details;
  details.reserve(total);

  std::size_t err_idx = 0U;
  auto append_one = [&](const std::string_view _seg, const std::string_view _p1,
                        const std::string_view _p2) {
    std::string msg;
    msg.reserve(_p1.size() + _seg.size() + _p2.size());
    msg.append(_p1);
    msg.append(_seg);
    msg.append(_p2);
    if (err_idx < kErrLimit) {
      what.push_back('\n');
      what.append(std::to_string(err_idx + 1U));
      what.append(") ");
      if (msg.find('\n') == std::string::npos) [[likely]] {
        what.append(msg);
      } else {
        for (const char ch : msg) {
          if (ch == '\n')
            what.append("\n    ");
          else
            what.push_back(ch);
        }
      }
    }
    ++err_idx;
    rfl::internal::ErrorDetail det;
    det.path.emplace_back(std::string(_seg));
    det.message = std::move(msg);
    details.push_back(std::move(det));
  };

  constexpr std::string_view kUnusedPrefix = "Value named '";
  const std::string_view unused_suffix =
      _with_default
          ? std::string_view(
                "' not used. Remove the rfl::NoExtraFields processor or add "
                "rfl::ExtraFields to avoid this error message.")
          : std::string_view("' not used.");
  if (_fe.using_vec) {
    for (const auto& k : *_fe.extra_keys) {
      append_one(k, kUnusedPrefix, unused_suffix);
    }
  } else {
    for (std::size_t i = 0; i < key_cnt; ++i) {
      append_one(_fe.inline_views[i], kUnusedPrefix, unused_suffix);
    }
  }

  std::uint64_t m = _fe.missing_mask;
  while (m != 0ULL) {
    const auto i = static_cast<std::size_t>(std::countr_zero(m));
    m &= (m - 1ULL);
    if (i < _n) {
      append_one(rfl::internal::packed_field_name(_packed_names, i),
                 "Field named '", "' not found.");
    }
  }

  if (total > kErrLimit) {
    what.append(
        "\n...\nMore than 10 errors occurred, but I am only showing "
        "the first 10.");
  }
  return Error(std::move(what), std::move(details));
}

RFL_COLD Error finish_direct_read_error_flags_cold(
    const DirectReadErrorMeta& _meta, const std::string_view _sv,
    const std::string_view _raw_json, const ReadFlag _flag,
    const char* const _start_p, const char* const _end_p,
    const std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* const _no_extra_err) {
  return finish_direct_read_error_common_cold(
      _meta.diag_fn, nullptr, _meta.packed_names, _meta.n_fields,
      _meta.fail_fast, _meta.no_extra_fields, _meta.has_default, _sv, _raw_json,
      _flag, _start_p, _end_p, _missing_mask, _no_extra_err);
}

RFL_COLD Error finish_direct_read_error_cold(
    const DirectReadErrorMeta& _meta, const std::string_view _sv,
    const char* const _start_p, const char* const _end_p,
    const std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* const _no_extra_err) {
  return finish_direct_read_error_common_cold(
      _meta.diag_fn, nullptr, _meta.packed_names, _meta.n_fields,
      _meta.fail_fast, _meta.no_extra_fields, _meta.has_default, _sv, _sv, 0U,
      _start_p, _end_p, _missing_mask, _no_extra_err);
}

RFL_COLD void finish_direct_read_error_flags_into_cold(
    void* const _err_storage, const DirectReadErrorMeta& _meta,
    const std::string_view _sv, const std::string_view _raw_json,
    const ReadFlag _flag, const char* const _start_p, const char* const _end_p,
    const std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* const _no_extra_err) {
  ::new (_err_storage) Error(finish_direct_read_error_common_cold(
      _meta.diag_fn, nullptr, _meta.packed_names, _meta.n_fields,
      _meta.fail_fast, _meta.no_extra_fields, _meta.has_default, _sv, _raw_json,
      _flag, _start_p, _end_p, _missing_mask, _no_extra_err));
}

RFL_COLD void finish_direct_read_error_into_cold(
    void* const _err_storage, const DirectReadErrorMeta& _meta,
    const std::string_view _sv, const char* const _start_p,
    const char* const _end_p, const std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* const _no_extra_err) {
  ::new (_err_storage) Error(finish_direct_read_error_common_cold(
      _meta.diag_fn, nullptr, _meta.packed_names, _meta.n_fields,
      _meta.fail_fast, _meta.no_extra_fields, _meta.has_default, _sv, _sv, 0U,
      _start_p, _end_p, _missing_mask, _no_extra_err));
}

RFL_COLD void finish_direct_read_error_struct_flags_into_cold(
    void* const _err_storage, const DirectFillDiagViewFn _fill_diag_view,
    const bool _fail_fast, const bool _can_fast_err, const std::string_view _sv,
    const std::string_view _raw_json, const ReadFlag _flag,
    const char* const _start_p, const char* const _end_p,
    const std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* const _no_extra_err) {
  DirectDiagStructView diag{};
  _fill_diag_view(diag);
  const DecodedDiagBlob b = decode_diag_blob(diag.diag_blob);
  const bool no_extra = (b.flags & kDirectDiagNoExtraFields) != 0U;
  const bool has_default =
      (b.flags & (kDirectDiagDefaultIfMissing | kDirectDiagHasDefaultVal)) != 0U;
  ::new (_err_storage) Error(finish_direct_read_error_common_cold(
      nullptr, &diag, _can_fast_err ? b.packed_names : nullptr,
      _can_fast_err ? static_cast<std::size_t>(b.n) : 0U, _fail_fast,
      _can_fast_err ? no_extra : false, _can_fast_err ? has_default : false,
      _sv, _raw_json, _flag, _start_p, _end_p, _missing_mask, _no_extra_err));
}

RFL_COLD void finish_direct_read_error_struct_into_cold(
    void* const _err_storage, const DirectFillDiagViewFn _fill_diag_view,
    const bool _fail_fast, const bool _can_fast_err, const std::string_view _sv,
    const char* const _start_p, const char* const _end_p,
    const std::uint64_t _missing_mask,
    const DirectFastErrNoExtra* const _no_extra_err) {
  finish_direct_read_error_struct_flags_into_cold(
      _err_storage, _fill_diag_view, _fail_fast, _can_fast_err, _sv, _sv, 0U,
      _start_p, _end_p, _missing_mask, _no_extra_err);
}

namespace {

using DirectNonEmptyStringValidator =
    rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
using DirectNonNegI64Validator =
    rfl::Validator<std::int64_t, rfl::Minimum<0>>;

template <bool _no_extra>
RFL_ALWAYS_INLINE bool read_direct_root_struct_driver_impl(
    const DirectStructReadFieldsFn _read_fields_fn, void* const _target,
    const std::string_view _sv, const DirectRootErrSink* const _err_sink,
    const std::uint8_t _flags) {
  const parsing::VariantProbeSuspendGuard suspend_probe;
  DirectRootStateGuard root_guard(true);
  const char* const end = _sv.data() + _sv.size();
  const char* const start_p = skip_ws_fast(_sv.data(), end);
  const bool can_fast_err = (_flags & kDirectRootFlagCanFastErr) != 0U;
  const bool fresh_default = (_flags & kDirectRootFlagFreshDefault) != 0U;

  const char* p = nullptr;
  std::uint64_t missing_mask = 0ULL;

  if constexpr (!_no_extra) {
    DirectFastErrBasic fast_err{};
    DirectFastErrBasic* const fast_err_ptr =
        can_fast_err ? &fast_err : nullptr;
    if (start_p < end && *start_p == '{') [[likely]] {
      const char* const body_p = skip_ws_fast(start_p + 1, end);
      p = _read_fields_fn(body_p, end, _target, 1, nullptr, fast_err_ptr,
                          fresh_default);
    }
    if (can_fast_err) {
      missing_mask = fast_err.missing_mask;
    }
    if (p) [[likely]] {
      p = skip_ws_fast(p, end);
      if (p == end && missing_mask == 0ULL) [[likely]] {
        return true;
      }
    }
    const bool fail_fast = (_flags & kDirectRootFlagFailFast) != 0U;
    finish_direct_read_error_struct_into_cold(
        _err_sink->err_storage, _err_sink->fill_diag_view, fail_fast,
        can_fast_err, _sv, start_p, p, missing_mask, nullptr);
    return false;
  } else {
    DirectFastErrNoExtra fast_err{};
    DirectFastErrBasic* const fast_err_ptr =
        can_fast_err ? static_cast<DirectFastErrBasic*>(&fast_err) : nullptr;
    if (start_p < end && *start_p == '{') [[likely]] {
      const char* const body_p = skip_ws_fast(start_p + 1, end);
      p = _read_fields_fn(body_p, end, _target, 1, nullptr, fast_err_ptr,
                          fresh_default);
    }
    bool has_unused = false;
    if (can_fast_err) {
      missing_mask = fast_err.missing_mask;
      has_unused = fast_err.has_unused_key;
    }
    if (p) [[likely]] {
      p = skip_ws_fast(p, end);
      if (p == end && !has_unused && missing_mask == 0ULL) [[likely]] {
        return true;
      }
    }
    const bool fail_fast = (_flags & kDirectRootFlagFailFast) != 0U;
    const DirectFastErrNoExtra* const no_extra_ptr =
        can_fast_err ? &fast_err : nullptr;
    finish_direct_read_error_struct_into_cold(
        _err_sink->err_storage, _err_sink->fill_diag_view, fail_fast,
        can_fast_err, _sv, start_p, p, missing_mask, no_extra_ptr);
    return false;
  }
}

}  // namespace

bool read_direct_root_struct_driver(
    const DirectStructReadFieldsFn _read_fields_fn, void* const _target,
    const char* const _data, const std::size_t _size,
    const DirectRootErrSink* const _err_sink, const std::uint8_t _flags) {
  return read_direct_root_struct_driver_impl<false>(
      _read_fields_fn, _target, std::string_view(_data, _size), _err_sink,
      _flags);
}

bool read_direct_root_struct_no_extra_driver(
    const DirectStructReadFieldsFn _read_fields_fn, void* const _target,
    const char* const _data, const std::size_t _size,
    const DirectRootErrSink* const _err_sink, const std::uint8_t _flags) {
  return read_direct_root_struct_driver_impl<true>(
      _read_fields_fn, _target, std::string_view(_data, _size), _err_sink,
      _flags);
}

RFL_COLD bool read_direct_root_struct_flags_driver(
    const DirectStructReadFieldsFn _read_fields_fn, void* const _target,
    const std::string_view _sv, const std::string_view _raw_json,
    const ReadFlag _flag, const DirectRootErrSink* const _err_sink,
    const std::uint8_t _flags, const bool _no_extra_fields) {
  const parsing::VariantProbeSuspendGuard suspend_probe;
  DirectRootStateGuard root_guard(false);
  const char* const end = _sv.data() + _sv.size();
  const char* const start_p = skip_ws_fast(_sv.data(), end);
  const bool can_fast_err = (_flags & kDirectRootFlagCanFastErr) != 0U;
  const bool fresh_default = (_flags & kDirectRootFlagFreshDefault) != 0U;

  DirectFastErrNoExtra fast_err{};
  DirectFastErrBasic* const fast_err_ptr =
      can_fast_err ? static_cast<DirectFastErrBasic*>(&fast_err) : nullptr;
  const char* p = nullptr;
  if (start_p < end && *start_p == '{') [[likely]] {
    const char* const body_p = skip_ws_fast(start_p + 1, end);
    p = _read_fields_fn(body_p, end, _target, 1, nullptr, fast_err_ptr,
                        fresh_default);
  }
  const std::uint64_t missing_mask = can_fast_err ? fast_err.missing_mask : 0ULL;
  const bool has_unused =
      (_no_extra_fields && can_fast_err) ? fast_err.has_unused_key : false;
  if (p) [[likely]] {
    p = skip_ws_fast(p, end);
    if (p == end && !has_unused && missing_mask == 0ULL) [[likely]] {
      return true;
    }
  }
  const bool fail_fast = (_flags & kDirectRootFlagFailFast) != 0U;
  const DirectFastErrNoExtra* const no_extra_ptr =
      (_no_extra_fields && can_fast_err) ? &fast_err : nullptr;
  finish_direct_read_error_struct_flags_into_cold(
      _err_sink->err_storage, _err_sink->fill_diag_view, fail_fast,
      can_fast_err, _sv, _raw_json, _flag, start_p, p, missing_mask,
      no_extra_ptr);
  return false;
}

RFL_COLD void move_and_destroy_error_into_cold(
    void* const _dst_storage, void* const _src_storage) noexcept {
  Error* const src = std::launder(static_cast<Error*>(_src_storage));
  ::new (_dst_storage) Error(std::move(*src));
  src->~Error();
}

RFL_COLD const char* diag_skip_val_cold(const char* _p, const char* _end,
                                        DirectDiagCtx&, const int _depth,
                                        std::optional<Error>&) {
  return skip_json_value_cold(_p, _end, _depth);
}

RFL_COLD const char* diag_i8_cold(const char* _p, const char* _end,
                                  DirectDiagCtx& _ctx, const int _depth,
                                  std::optional<Error>& _err_out) {
  return diag_signed_cold(_p, _end, (std::numeric_limits<std::int8_t>::min)(),
                          (std::numeric_limits<std::int8_t>::max)(), _ctx,
                          _depth, _err_out);
}
RFL_COLD const char* diag_i16_cold(const char* _p, const char* _end,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  return diag_signed_cold(_p, _end, (std::numeric_limits<std::int16_t>::min)(),
                          (std::numeric_limits<std::int16_t>::max)(), _ctx,
                          _depth, _err_out);
}
RFL_COLD const char* diag_i32_cold(const char* _p, const char* _end,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  return diag_signed_cold(_p, _end, (std::numeric_limits<std::int32_t>::min)(),
                          (std::numeric_limits<std::int32_t>::max)(), _ctx,
                          _depth, _err_out);
}
RFL_COLD const char* diag_i64_cold(const char* _p, const char* _end,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  return diag_signed_cold(_p, _end, (std::numeric_limits<std::int64_t>::min)(),
                          (std::numeric_limits<std::int64_t>::max)(), _ctx,
                          _depth, _err_out);
}
RFL_COLD const char* diag_u8_cold(const char* _p, const char* _end,
                                  DirectDiagCtx& _ctx, const int _depth,
                                  std::optional<Error>& _err_out) {
  return diag_unsigned_cold(_p, _end, (std::numeric_limits<std::uint8_t>::max)(),
                            _ctx, _depth, _err_out);
}
RFL_COLD const char* diag_u16_cold(const char* _p, const char* _end,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  return diag_unsigned_cold(_p, _end,
                            (std::numeric_limits<std::uint16_t>::max)(), _ctx,
                            _depth, _err_out);
}
RFL_COLD const char* diag_u32_cold(const char* _p, const char* _end,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  return diag_unsigned_cold(_p, _end,
                            (std::numeric_limits<std::uint32_t>::max)(), _ctx,
                            _depth, _err_out);
}
RFL_COLD const char* diag_u64_cold(const char* _p, const char* _end,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  return diag_unsigned_cold(_p, _end,
                            (std::numeric_limits<std::uint64_t>::max)(), _ctx,
                            _depth, _err_out);
}

namespace {

struct UnifiedKeyLookup {
  const DirectJsonReadFieldDesc* fields = nullptr;
  const char* key_blob = nullptr;
  const void* packed_names = nullptr;
  const rfl::internal::direct::StructKeyHashSlot* hash_slots = nullptr;
  std::uint16_t n = 0U;
  std::uint16_t table_mask = 0U;
  std::int16_t pos_extra = -1;
  bool use_word_hash = false;
};

RFL_ALWAYS_INLINE bool fast_key_bytes_eq_rt(const char* const _a,
                                            const char* const _b,
                                            const std::size_t _len) noexcept {
  if (_len >= 8U && _len <= 16U) [[likely]] {
    std::uint64_t a0, b0, a1, b1;
    std::memcpy(&a0, _a, 8);
    std::memcpy(&b0, _b, 8);
    std::memcpy(&a1, _a + _len - 8U, 8);
    std::memcpy(&b1, _b + _len - 8U, 8);
    return ((a0 ^ b0) | (a1 ^ b1)) == 0ULL;
  }
  return _len == 0U || std::memcmp(_a, _b, _len) == 0;
}

template <class GetName>
RFL_ALWAYS_INLINE int match_struct_key_hash_loop(
    const rfl::internal::direct::StructKeyHashSlot* const _hash_slots,
    const std::uint16_t _table_mask, const bool _use_word_hash,
    GetName&& _get_name, const std::string_view _ksv) noexcept {
  const std::uint32_t h = _use_word_hash
                              ? rfl::internal::direct::word_key_hash(_ksv)
                              : rfl::internal::direct::fnv1a_32(_ksv);
  const auto tag = static_cast<std::uint8_t>(h >> 24);
  std::size_t slot = static_cast<std::size_t>(h) & _table_mask;
  const char* const kdata = _ksv.data();
  const std::size_t klen = _ksv.size();
  for (;;) {
    const rfl::internal::direct::StructKeyHashSlot entry = _hash_slots[slot];
    if (entry.idx == 0xFFU) return -1;
    if (entry.tag == tag) [[likely]] {
      const std::string_view cand = _get_name(entry.idx);
      if (cand.size() == klen &&
          fast_key_bytes_eq_rt(kdata, cand.data(), klen)) {
        return static_cast<int>(entry.idx);
      }
    }
    slot = (slot + 1U) & _table_mask;
  }
}

RFL_NOINLINE int match_struct_key_embed(
    const DirectJsonReadStructPlan& _plan,
    const DirectJsonReadFieldDesc* const _fields, const char* const _key_blob,
    const char* const _kdata, const std::size_t _klen) noexcept {
  const auto& km = _plan.slow_desc.key_match;
  const std::uint16_t n = km.n;
  if (n == 0U) return -1;
  auto get_name = [_fields, _key_blob](const std::size_t _i) noexcept {
    const auto& fd = _fields[_i];
    return std::string_view(_key_blob + fd.key_off + 1U,
                            static_cast<std::size_t>(fd.key_len) - 3U);
  };
  if (km.hash_table != nullptr) {
    return match_struct_key_hash_loop(km.hash_table, km.table_mask,
                                      km.use_word_hash, get_name,
                                      std::string_view(_kdata, _klen));
  }
  for (std::size_t i = 0U; i < n; ++i) {
    const auto& fd = _fields[i];
    if (static_cast<std::size_t>(fd.key_len) - 3U == _klen &&
        fast_key_bytes_eq_rt(_kdata, _key_blob + fd.key_off + 1U, _klen)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

RFL_COLD RFL_NOINLINE int match_struct_key_packed_wide_cold(
    const rfl::internal::direct::StructKeyMatchDesc& _km,
    const void* const _packed_names,
    const rfl::internal::direct::StructKeyHashSlot* const _hash_slots,
    const char* const _kdata, const std::size_t _klen) noexcept {
  const std::string_view ksv(_kdata, _klen);
  const auto names = rfl::internal::PackedFieldNamesView::decode(_packed_names);
  auto get_name = [&names](const std::size_t _i) noexcept {
    return names.at_wide(_i);
  };
  if (_hash_slots != nullptr) {
    return match_struct_key_hash_loop(_hash_slots, _km.table_mask,
                                      _km.use_word_hash, get_name, ksv);
  }
  const std::uint16_t n = _km.n;
  const int pos_extra = static_cast<int>(_km.pos_extra);
  for (std::size_t i = 0U; i < n; ++i) {
    if (static_cast<int>(i) == pos_extra) continue;
    if (ksv == get_name(i)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

RFL_NOINLINE int match_struct_key_packed(
    const rfl::internal::direct::StructKeyMatchDesc& _km,
    const void* const _packed_names,
    const rfl::internal::direct::StructKeyHashSlot* const _hash_slots,
    const char* const _kdata, const std::size_t _klen) noexcept {
  const std::uint16_t n = _km.n;
  if (n == 0U || _packed_names == nullptr) return -1;
  const auto* const base = static_cast<const char*>(_packed_names);
  if (rfl::internal::packed_names_detail::load_u16_le(base + 2U) != 0U)
      [[unlikely]] {
    return match_struct_key_packed_wide_cold(_km, _packed_names, _hash_slots,
                                             _kdata, _klen);
  }
  const std::size_t count =
      rfl::internal::packed_names_detail::load_u16_le(base);
  const char* const offs = base + rfl::internal::kPackedNamesHeaderBytes;
  const char* const blob =
      base + rfl::internal::kPackedNamesHeaderBytes + (count + 1U) * 2U;
  if (_hash_slots != nullptr) {
    return match_struct_key_hash_loop(
        _hash_slots, _km.table_mask, _km.use_word_hash,
        [offs, blob](const std::size_t _i) noexcept {
          const std::size_t s =
              rfl::internal::packed_names_detail::load_u16_le(offs + _i * 2U);
          const std::size_t e = rfl::internal::packed_names_detail::load_u16_le(
              offs + (_i + 1U) * 2U);
          return std::string_view(blob + s, e - s);
        },
        std::string_view(_kdata, _klen));
  }
  const int pos_extra = static_cast<int>(_km.pos_extra);
  std::size_t prev_off =
      rfl::internal::packed_names_detail::load_u16_le(offs);
  for (std::size_t i = 0U; i < n; ++i) {
    const std::size_t next_off =
        rfl::internal::packed_names_detail::load_u16_le(offs + (i + 1U) * 2U);
    if (static_cast<int>(i) != pos_extra && next_off - prev_off == _klen &&
        fast_key_bytes_eq_rt(_kdata, blob + prev_off, _klen)) {
      return static_cast<int>(i);
    }
    prev_off = next_off;
  }
  return -1;
}

RFL_COLD RFL_NOINLINE int match_struct_key_cold(
    const UnifiedKeyLookup& _u, const std::string_view _ksv) noexcept {
  if (_u.n == 0U) return -1;
  if (_u.fields != nullptr) {
    auto get_name = [&_u](const std::size_t _i) noexcept {
      const auto& fd = _u.fields[_i];
      return std::string_view(_u.key_blob + fd.key_off + 1U,
                              static_cast<std::size_t>(fd.key_len) - 3U);
    };
    if (_u.hash_slots != nullptr) {
      return match_struct_key_hash_loop(_u.hash_slots, _u.table_mask,
                                        _u.use_word_hash, get_name, _ksv);
    }
    for (std::size_t i = 0U; i < _u.n; ++i) {
      if (_ksv == get_name(i)) return static_cast<int>(i);
    }
    return -1;
  }
  rfl::internal::direct::StructKeyMatchDesc km{};
  km.n = _u.n;
  km.table_mask = _u.table_mask;
  km.pos_extra = _u.pos_extra;
  km.use_word_hash = _u.use_word_hash;
  return match_struct_key_packed(km, _u.packed_names, _u.hash_slots,
                                 _ksv.data(), _ksv.size());
}

RFL_COLD const char* read_escaped_key_and_dispatch_cold(
    const DirectReadExtraFn _read_extra, const std::uint8_t _slow_flags,
    const UnifiedKeyLookup& _lookup, const char* const _ksp,
    const char* const _end, const char* const _kstart,
    DirectStructSlowArgs& _args, int& _idx_out, bool& _handled_out,
    bool& _early_abort_out) {
  std::string esc_key;
  const char* p = scan_string_slow(_ksp, _end, _kstart, esc_key);
  if (!p) [[unlikely]]
    return nullptr;
  p = skip_ws_fast(p, _end);
  if (p >= _end || *p != ':') [[unlikely]]
    return nullptr;
  p = skip_ws_fast(p + 1, _end);
  const int idx = match_struct_key_cold(_lookup, esc_key);
  _idx_out = idx;
  if (idx >= 0 &&
      !bit_is_set(_args.seen_lo, _args.seen_hi, static_cast<std::size_t>(idx))) {
    _handled_out = false;
    return p;
  }
  _handled_out = true;
  if (_args.ignore_key && !_args.ignored_key_seen &&
      esc_key == *_args.ignore_key) {
    _args.ignored_key_seen = true;
    return skip_json_value_fast(p, _end, _args.depth);
  }
  if (_read_extra) {
    return _read_extra(esc_key, p, _end, _args.storage, _args.depth);
  }
  if ((_slow_flags & kDirectSlowNoExtraFields) != 0U) {
    if (!_args.no_extra_out) return nullptr;
    _args.no_extra_out->record_unused_owned_cold(std::move(esc_key));
    if ((_slow_flags & kDirectSlowFailFast) != 0U) {
      _early_abort_out = true;
      return _end;
    }
    return skip_json_value_fast(p, _end, _args.depth);
  }
  return skip_json_value_fast(p, _end, _args.depth);
}

RFL_COLD RFL_NOINLINE DirectNextFieldResult resolve_key_slow_fallback_loop_cold(
    const DirectReadExtraFn _read_extra, const std::uint8_t _slow_flags,
    const UnifiedKeyLookup& _lookup, const char* p, const char* const _end,
    DirectStructSlowArgs& _args) {
  const bool no_extra = (_slow_flags & kDirectSlowNoExtraFields) != 0U;
  const bool fail_fast = (_slow_flags & kDirectSlowFailFast) != 0U;
  for (;;) {
    if (p >= _end || *p != '"') [[unlikely]]
      return {nullptr, -2};
    const char* const kstart = p + 1;
    const char* const ksp = find_json_str_special(kstart, _end);
    if (ksp >= _end) [[unlikely]]
      return {nullptr, -2};

    if (*ksp == '"') [[likely]] {
      const std::string_view ksv(kstart,
                                 static_cast<std::size_t>(ksp - kstart));
      p = skip_ws_fast(ksp + 1, _end);
      if (p >= _end || *p != ':') [[unlikely]]
        return {nullptr, -2};
      p = skip_ws_fast(p + 1, _end);
      const int idx = match_struct_key_cold(_lookup, ksv);
      if (idx >= 0 && !bit_is_set(_args.seen_lo, _args.seen_hi,
                                  static_cast<std::size_t>(idx))) {
        return {p, idx};
      }
      if (_args.ignore_key && !_args.ignored_key_seen &&
          ksv == *_args.ignore_key) {
        _args.ignored_key_seen = true;
        p = skip_json_value_fast(p, _end, _args.depth);
      } else if (_read_extra) {
        p = _read_extra(ksv, p, _end, _args.storage, _args.depth);
      } else if (no_extra) {
        if (!_args.no_extra_out) return {nullptr, -2};
        _args.no_extra_out->record_unused_view(ksv);
        if (fail_fast) return {_end, -3};
        p = skip_json_value_fast(p, _end, _args.depth);
      } else {
        p = skip_json_value_fast(p, _end, _args.depth);
      }
    } else {
      int esc_idx = -1;
      bool handled_escaped = false;
      bool early_abort = false;
      p = read_escaped_key_and_dispatch_cold(
          _read_extra, _slow_flags, _lookup, ksp, _end, kstart, _args, esc_idx,
          handled_escaped, early_abort);
      if (!p) [[unlikely]]
        return {nullptr, -2};
      if (early_abort) [[unlikely]]
        return {p, -3};
      if (!handled_escaped) {
        return {p, esc_idx};
      }
    }

    if (!p) [[unlikely]]
      return {nullptr, -2};
    p = skip_ws_fast(p, _end);
    if (p < _end && *p == ',') [[likely]] {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    if (p < _end && *p == '}') {
      ++p;
      return {p, -1};
    }
    return {nullptr, -2};
  }
}

RFL_COLD RFL_NOINLINE DirectNextFieldResult
resolve_struct_key_slow_fallback_cold(
    const DirectStructSlowDesc& _desc, const void* const _packed_names,
    const rfl::internal::direct::StructKeyHashSlot* const _hash_table,
    const char* const _p, const char* const _end, DirectStructSlowArgs& _args) {
  const UnifiedKeyLookup lookup{
      nullptr,
      nullptr,
      _packed_names,
      _hash_table,
      _desc.key_match.n,
      _desc.key_match.table_mask,
      _desc.key_match.pos_extra,
      _desc.key_match.use_word_hash,
  };
  return resolve_key_slow_fallback_loop_cold(_desc.read_extra, _desc.flags,
                                             lookup, _p, _end, _args);
}

}  // namespace

DirectNextFieldResult resolve_struct_key_slow(
    const DirectStructSlowDesc& _desc, const void* const _packed_names,
    const rfl::internal::direct::StructKeyHashSlot* const _hash_table,
    const char* const _p, const char* const _end, DirectStructSlowArgs& _args) {
  const void* const packed_names =
      _packed_names != nullptr ? _packed_names : _desc.key_match.packed_names;
  const rfl::internal::direct::StructKeyHashSlot* const hash_table =
      _hash_table != nullptr ? _hash_table : _desc.key_match.hash_table;
  if (_p < _end && *_p == '"') [[likely]] {
    const char* const kstart = _p + 1;
    const char* const ksp = find_json_str_special(kstart, _end);
    if (ksp < _end && *ksp == '"') [[likely]] {
      const std::size_t klen = static_cast<std::size_t>(ksp - kstart);
      const char* p = skip_ws_fast(ksp + 1, _end);
      if (p < _end && *p == ':') [[likely]] {
        p = skip_ws_fast(p + 1, _end);
        const int idx = match_struct_key_packed(_desc.key_match, packed_names,
                                                hash_table, kstart, klen);
        if (idx >= 0 && !bit_is_set(_args.seen_lo, _args.seen_hi,
                                    static_cast<std::size_t>(idx))) [[likely]] {
          return {p, idx};
        }
      }
    }
  }
  return resolve_struct_key_slow_fallback_cold(_desc, packed_names, hash_table,
                                               _p, _end, _args);
}

RFL_COLD void wrap_definitive_field_error_if_set_cold(
    const std::string_view _field_name) {
  if (direct_reader_tls().definitive_error.has_value()) [[unlikely]] {
    wrap_definitive_field_error(_field_name);
  }
}

RFL_COLD void wrap_definitive_field_error_packed_if_set_cold(
    const void* const _packed_names, const std::size_t _uidx) {
  if (direct_reader_tls().definitive_error.has_value()) [[unlikely]] {
    wrap_definitive_field_error(
        rfl::internal::packed_field_name(_packed_names, _uidx));
  }
}

RFL_API const char* read_raw_json_fast(const char* _p, const char* _end,
                                       int _depth, std::string& _out);

namespace {

RFL_ALWAYS_INLINE bool fast_key_colon_eq_rt(const char* const _a,
                                            const char* const _b,
                                            const std::size_t _len) noexcept {
  if (_len <= 16U) [[likely]] {
    if (_len >= 8U) [[likely]] {
      std::uint64_t a0, b0, a1, b1;
      std::memcpy(&a0, _a, 8);
      std::memcpy(&b0, _b, 8);
      std::memcpy(&a1, _a + _len - 8U, 8);
      std::memcpy(&b1, _b + _len - 8U, 8);
      return ((a0 ^ b0) | (a1 ^ b1)) == 0ULL;
    }
    if (_len >= 4U) [[likely]] {
      std::uint32_t a0, b0, a1, b1;
      std::memcpy(&a0, _a, 4);
      std::memcpy(&b0, _b, 4);
      std::memcpy(&a1, _a + _len - 4U, 4);
      std::memcpy(&b1, _b + _len - 4U, 4);
      return ((a0 ^ b0) | (a1 ^ b1)) == 0U;
    }
    return std::memcmp(_a, _b, _len) == 0;
  }
  if (_len <= 32U) [[likely]] {
    std::uint64_t a0, b0, a1, b1, a2, b2, a3, b3;
    std::memcpy(&a0, _a, 8);
    std::memcpy(&b0, _b, 8);
    std::memcpy(&a1, _a + 8, 8);
    std::memcpy(&b1, _b + 8, 8);
    std::memcpy(&a2, _a + _len - 16U, 8);
    std::memcpy(&b2, _b + _len - 16U, 8);
    std::memcpy(&a3, _a + _len - 8U, 8);
    std::memcpy(&b3, _b + _len - 8U, 8);
    return (((a0 ^ b0) | (a1 ^ b1)) | ((a2 ^ b2) | (a3 ^ b3))) == 0ULL;
  }
  return std::memcmp(_a, _b, _len) == 0;
}

RFL_COLD RFL_NOINLINE const char* match_escaped_literal_cold(
    const char* const _p, const char* const _end,
    const std::string_view _expected) {
  std::string_view sv;
  std::string scratch;
  const char* const q = scan_string_view_or_unescape(_p, _end, sv, scratch);
  return (q && sv == _expected) ? q : nullptr;
}

template <class T>
RFL_ALWAYS_INLINE void store_prim_mode(void* const _ptr,
                                       const std::uint8_t _mode,
                                       const T _val) noexcept {
  if (_mode == 0U) {
    std::memcpy(_ptr, &_val, sizeof(T));
  } else if (_mode != 3U) {
    static_cast<std::optional<T>*>(_ptr)->emplace(_val);
  } else {
    static_cast<std::optional<std::optional<T>>*>(_ptr)->emplace(_val);
  }
}

template <class T>
RFL_ALWAYS_INLINE void store_null_opt_typed(void* const _ptr,
                                            const std::uint8_t _mode) noexcept {
  if (_mode == 1U) {
    static_cast<std::optional<T>*>(_ptr)->reset();
  } else {
    static_cast<std::optional<std::optional<T>>*>(_ptr)->emplace(std::nullopt);
  }
}

void store_null_opt_by_base(void* const _ptr, const std::uint8_t _mode,
                            const std::uint8_t _base) noexcept {
  switch (_base) {
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseBool):
      store_null_opt_typed<bool>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI8):
      store_null_opt_typed<std::int8_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI16):
      store_null_opt_typed<std::int16_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI32):
      store_null_opt_typed<std::int32_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI64):
      store_null_opt_typed<std::int64_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU8):
      store_null_opt_typed<std::uint8_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU16):
      store_null_opt_typed<std::uint16_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU32):
      store_null_opt_typed<std::uint32_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU64):
      store_null_opt_typed<std::uint64_t>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseF32):
      store_null_opt_typed<float>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseF64):
      store_null_opt_typed<double>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseString):
      store_null_opt_typed<std::string>(_ptr, _mode);
      return;
    case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseRaw):
      store_null_opt_typed<rfl::json::Raw>(_ptr, _mode);
      return;
    default:
      return;
  }
}

RFL_NOINLINE const char* read_known_validator_field(
    const char* const _p, const char* const _end, void* const _fptr,
    const std::uint8_t _tag) {
  if (_tag <
          static_cast<std::uint8_t>(
              DirectJsonKnownValidatorTag::NonEmptyStringInPlace) ||
      _tag > static_cast<std::uint8_t>(
                 DirectJsonKnownValidatorTag::NonNegI64SlotOpt)) [[unlikely]] {
    return nullptr;
  }
  const auto idx = static_cast<std::uint8_t>(
      _tag - static_cast<std::uint8_t>(
                 DirectJsonKnownValidatorTag::NonEmptyStringInPlace));
  const auto mode = static_cast<std::uint8_t>(idx & 0x03U);
  if (idx < 4U) [[likely]] {
    if ((mode & 1U) != 0U && _p < _end && *_p == 'n' &&
        static_cast<std::size_t>(_end - _p) >= 4U &&
        std::memcmp(_p, "null", 4U) == 0) [[unlikely]] {
      store_null_opt_typed<DirectNonEmptyStringValidator>(_fptr, mode);
      return _p + 4;
    }
    std::string tmp;
    const char* const next = scan_string_into_fast(_p, _end, tmp);
    if (!next || tmp.empty()) [[unlikely]] {
      return nullptr;
    }
    if (mode == 0U) {
      (void)DirectNonEmptyStringValidator::assign_validated_fast(
          *static_cast<DirectNonEmptyStringValidator*>(_fptr), std::move(tmp));
    } else if (mode != 3U) {
      (void)DirectNonEmptyStringValidator::emplace_validated_fast(
          *static_cast<std::optional<DirectNonEmptyStringValidator>*>(_fptr),
          std::move(tmp));
    } else {
      auto& inner =
          static_cast<
              std::optional<std::optional<DirectNonEmptyStringValidator>>*>(
              _fptr)
              ->emplace();
      (void)DirectNonEmptyStringValidator::emplace_validated_fast(
          inner, std::move(tmp));
    }
    return next;
  }
  if ((mode & 1U) != 0U && _p < _end && *_p == 'n' &&
      static_cast<std::size_t>(_end - _p) >= 4U &&
      std::memcmp(_p, "null", 4U) == 0) [[unlikely]] {
    store_null_opt_typed<DirectNonNegI64Validator>(_fptr, mode);
    return _p + 4;
  }
  std::int64_t iv = 0;
  const char* const next = read_int_direct_inline(_p, _end, iv);
  if (!next || iv < 0) [[unlikely]] {
    return nullptr;
  }
  if (mode == 0U) {
    (void)DirectNonNegI64Validator::assign_validated_fast(
        *static_cast<DirectNonNegI64Validator*>(_fptr), std::move(iv));
  } else if (mode != 3U) {
    (void)DirectNonNegI64Validator::emplace_validated_fast(
        *static_cast<std::optional<DirectNonNegI64Validator>*>(_fptr),
        std::move(iv));
  } else {
    auto& inner =
        static_cast<
            std::optional<std::optional<DirectNonNegI64Validator>>*>(_fptr)
            ->emplace();
    (void)DirectNonNegI64Validator::emplace_validated_fast(inner,
                                                           std::move(iv));
  }
  return next;
}

RFL_COLD RFL_NOINLINE DirectNextFieldResult resolve_plan_key_slow_fallback_cold(
    const DirectJsonReadStructPlan& _plan,
    const DirectJsonReadFieldDesc* const _fields, const char* const _key_blob,
    const char* const _p, const char* const _end, const std::uint64_t _seen,
    const std::string_view* const _ignore_key,
    DirectFastErrBasic* const _fast_err_out, const int _depth,
    bool& _ignored_key_seen) {
  const bool no_extra = (_plan.flags & kDirectPlanNoExtraFields) != 0U;
  const bool embed_names = (_plan.flags & kDirectPlanEmbedNames) != 0U;
  DirectStructSlowArgs slow_args{
      nullptr,
      _seen,
      0ULL,
      _ignore_key,
      no_extra ? static_cast<DirectFastErrNoExtra*>(_fast_err_out) : nullptr,
      _depth,
      _ignored_key_seen,
  };
  const auto& km = _plan.slow_desc.key_match;
  const UnifiedKeyLookup lookup{
      embed_names ? _fields : nullptr,
      embed_names ? _key_blob : nullptr,
      embed_names ? nullptr : km.packed_names,
      km.hash_table,
      km.n,
      km.table_mask,
      km.pos_extra,
      km.use_word_hash,
  };
  const auto res = resolve_key_slow_fallback_loop_cold(
      nullptr, _plan.slow_desc.flags, lookup, _p, _end, slow_args);
  _ignored_key_seen = slow_args.ignored_key_seen;
  return res;
}

RFL_NOINLINE DirectNextFieldResult resolve_plan_key_slow(
    const DirectJsonReadStructPlan& _plan,
    const DirectJsonReadFieldDesc* const _fields, const char* const _key_blob,
    const char* const _p, const char* const _end, const std::uint64_t _seen,
    const std::string_view* const _ignore_key,
    DirectFastErrBasic* const _fast_err_out, const int _depth,
    bool& _ignored_key_seen) {
  if ((_plan.flags & kDirectPlanEmbedNames) != 0U && _p < _end && *_p == '"')
      [[likely]] {
    const char* const kstart = _p + 1;
    const char* const ksp = find_json_str_special(kstart, _end);
    if (ksp < _end && *ksp == '"') [[likely]] {
      const std::size_t klen = static_cast<std::size_t>(ksp - kstart);
      const char* p = skip_ws_fast(ksp + 1, _end);
      if (p < _end && *p == ':') [[likely]] {
        p = skip_ws_fast(p + 1, _end);
        const int idx =
            match_struct_key_embed(_plan, _fields, _key_blob, kstart, klen);
        if (idx >= 0 &&
            ((_seen >> static_cast<std::size_t>(idx)) & 1ULL) == 0ULL)
            [[likely]] {
          return {p, idx};
        }
      }
    }
  }
  return resolve_plan_key_slow_fallback_cold(
      _plan, _fields, _key_blob, _p, _end, _seen, _ignore_key, _fast_err_out,
      _depth, _ignored_key_seen);
}

RFL_COLD RFL_NOINLINE void wrap_plan_field_error_cold(
    const DirectJsonReadStructPlan& _plan,
    const DirectJsonReadFieldDesc* const _fields, const char* const _key_blob,
    const std::size_t _uidx) {
  if (!direct_reader_tls().definitive_error.has_value()) [[likely]] {
    return;
  }
  const std::string_view fname =
      (_plan.flags & kDirectPlanEmbedNames) != 0U
          ? std::string_view(_key_blob + _fields[_uidx].key_off + 1U,
                             static_cast<std::size_t>(_fields[_uidx].key_len) -
                                 3U)
          : rfl::internal::packed_field_name(
                _plan.slow_desc.key_match.packed_names, _uidx);
  wrap_definitive_field_error(fname);
}

}  // namespace

DirectJsonTableReadResult read_json_struct_table_ext(
    const char* p, const char* const _end, const void* const _plan_bundle,
    void* const* const _field_ptrs, const int _depth,
    DirectFastErrBasic* const _fast_err_out,
    const DirectJsonTableExt* const _ext) {
  const std::string_view* ignore_key = nullptr;
  std::uint64_t seen = 0ULL;
  std::size_t next_idx = 0U;
  bool finished_obj = false;
  if (_ext) [[unlikely]] {
    ignore_key = _ext->ignore_key;
    if (_ext->has_resume) {
      seen = _ext->init_seen;
      next_idx = _ext->init_next_idx;
      finished_obj = _ext->init_finished;
      if (!finished_obj && p >= _end) [[unlikely]] {
        return {nullptr, seen};
      }
    }
  }
  if (!(_ext && _ext->has_resume)) [[likely]] {
    if (p >= _end) [[unlikely]] {
      return {nullptr, 0ULL};
    }
    if (*p == '}') {
      ++p;
      finished_obj = true;
    }
  }

  const auto* const bundle_bytes =
      static_cast<const unsigned char*>(_plan_bundle);
  const auto& plan =
      *reinterpret_cast<const DirectJsonReadStructPlan*>(bundle_bytes);
  const std::size_t n = plan.n_fields;
  const auto* const fields = reinterpret_cast<const DirectJsonReadFieldDesc*>(
      bundle_bytes + sizeof(DirectJsonReadStructPlan));
  const char* const key_blob = reinterpret_cast<const char*>(
      bundle_bytes + sizeof(DirectJsonReadStructPlan) +
      n * sizeof(DirectJsonReadFieldDesc));
  const std::uint8_t flags = plan.flags;
  const bool use_cursor = (flags & kDirectPlanUseCursor) != 0U;
  const bool has_opt = (flags & kDirectPlanHasOptional) != 0U;
  const bool no_extra = (flags & kDirectPlanNoExtraFields) != 0U;
  const std::uint64_t req_mask = plan.required_mask;

  if (!finished_obj) {
    bool ignored_key_seen = false;
    for (;;) {
      int idx = -1;
      if (use_cursor) [[likely]] {
        if (next_idx < n) [[likely]] {
          if (fields[next_idx].key_len == 0U) [[unlikely]] {
            do {
              ++next_idx;
            } while (next_idx < n && fields[next_idx].key_len == 0U);
          }
          if (next_idx < n) [[likely]] {
            const std::size_t cand = next_idx;
            const DirectJsonReadFieldDesc& cf = fields[cand];
            const std::size_t klen = cf.key_len;
            const std::size_t rem = static_cast<std::size_t>(_end - p);
            if (rem >= klen && ((seen >> cand) & 1ULL) == 0ULL &&
                fast_key_colon_eq_rt(p, key_blob + cf.key_off, klen))
                [[likely]] {
              idx = static_cast<int>(cand);
              p += klen;
              if (p < _end && static_cast<unsigned char>(*p) <= 0x20U)
                  [[unlikely]] {
                p = skip_ws_slow(p, _end);
              }
              next_idx = cand + 1U;
            } else if (has_opt) {
              const std::size_t skip_cand = cand + 1U;
              if (skip_cand < n) {
                const DirectJsonReadFieldDesc& sf = fields[skip_cand];
                const std::size_t sklen = sf.key_len;
                if (sklen != 0U && ((seen >> skip_cand) & 1ULL) == 0ULL &&
                    ((req_mask >> cand) & 1ULL) == 0ULL && rem >= sklen &&
                    fast_key_colon_eq_rt(p, key_blob + sf.key_off, sklen)) {
                  idx = static_cast<int>(skip_cand);
                  p += sklen;
                  if (p < _end && static_cast<unsigned char>(*p) <= 0x20U)
                      [[unlikely]] {
                    p = skip_ws_slow(p, _end);
                  }
                  next_idx = skip_cand + 1U;
                }
              }
            }
          }
        }
      }

      if (idx < 0) [[unlikely]] {
        const auto res = resolve_plan_key_slow(
            plan, fields, key_blob, p, _end, seen, ignore_key, _fast_err_out,
            _depth, ignored_key_seen);
        p = res.p;
        if (res.idx < 0) {
          if (res.idx == -1) break;
          if (res.idx == -3) return {p, seen};
          return {nullptr, seen};
        }
        idx = res.idx;
        if (use_cursor) {
          next_idx = static_cast<std::size_t>(idx) + 1U;
        }
      }

      const auto uidx = static_cast<std::size_t>(idx);
      seen |= (std::uint64_t{1} << uidx);
      const DirectJsonReadFieldDesc& desc = fields[uidx];
      const auto raw_kind = static_cast<std::uint8_t>(desc.kind);
      void* const fptr = _field_ptrs[uidx];

      if (raw_kind == static_cast<std::uint8_t>(DirectJsonFieldKind::Custom)) {
        if (desc.custom_fn) [[likely]] {
          p = desc.custom_fn(p, _end, fptr, _depth);
        } else {
          p = read_known_validator_field(p, _end, fptr, desc.lit_len);
        }
      } else if (raw_kind == static_cast<std::uint8_t>(
                                 DirectJsonFieldKind::SingleLiteral)) {
        const std::size_t llen = desc.lit_len;
        const char* const lptr = key_blob + desc.lit_off;
        const std::size_t rem = static_cast<std::size_t>(_end - p);
        if (rem >= llen && fast_key_colon_eq_rt(p, lptr, llen)) [[likely]] {
          p += llen;
        } else if (p < _end && *p == '"') {
          p = match_escaped_literal_cold(
              p, _end, std::string_view(lptr + 1, llen - 2U));
        } else {
          p = nullptr;
        }
      } else if (raw_kind ==
                 static_cast<std::uint8_t>(DirectJsonFieldKind::Skip)) {
        p = skip_json_value_fast(p, _end, _depth);
      } else {
        const std::uint8_t mode = raw_kind >> 4;
        const std::uint8_t base = raw_kind & 0x0FU;
        if ((mode & 1U) != 0U && p < _end && *p == 'n' &&
            static_cast<std::size_t>(_end - p) >= 4U &&
            std::memcmp(p, "null", 4U) == 0) [[unlikely]] {
          store_null_opt_by_base(fptr, mode, base);
          p += 4;
        } else {
          switch (base) {
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseString): {
              std::string* dst = nullptr;
              if (mode == 0U) [[likely]] {
                dst = static_cast<std::string*>(fptr);
              } else if (mode != 3U) {
                dst = std::addressof(
                    static_cast<std::optional<std::string>*>(fptr)->emplace());
              } else {
                dst = std::addressof(
                    *static_cast<std::optional<std::optional<std::string>>*>(
                         fptr)
                         ->emplace(std::in_place));
              }
              p = scan_string_into_fast(p, _end, *dst);
              if (!p) [[unlikely]] {
                if (mode == 1U || mode == 2U) {
                  static_cast<std::optional<std::string>*>(fptr)->reset();
                } else if (mode == 3U) {
                  static_cast<std::optional<std::optional<std::string>>*>(fptr)
                      ->reset();
                }
              }
              break;
            }
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseBool): {
              bool bv = false;
              p = scan_bool_fast(p, _end, bv);
              if (p) [[likely]] {
                store_prim_mode<bool>(fptr, mode, bv);
              }
              break;
            }
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI8):
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI16):
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI32):
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseI64): {
              std::int64_t iv = 0;
              p = read_int_direct_inline(p, _end, iv);
              if (p) [[likely]] {
                if (base == static_cast<std::uint8_t>(
                                DirectJsonFieldKind::BaseI64)) [[likely]] {
                  store_prim_mode<std::int64_t>(fptr, mode, iv);
                } else if (base == static_cast<std::uint8_t>(
                                       DirectJsonFieldKind::BaseI32)) {
                  if (iv < std::numeric_limits<std::int32_t>::min() ||
                      iv > std::numeric_limits<std::int32_t>::max())
                      [[unlikely]] {
                    p = nullptr;
                  } else {
                    store_prim_mode<std::int32_t>(
                        fptr, mode, static_cast<std::int32_t>(iv));
                  }
                } else if (base == static_cast<std::uint8_t>(
                                       DirectJsonFieldKind::BaseI16)) {
                  if (iv < std::numeric_limits<std::int16_t>::min() ||
                      iv > std::numeric_limits<std::int16_t>::max())
                      [[unlikely]] {
                    p = nullptr;
                  } else {
                    store_prim_mode<std::int16_t>(
                        fptr, mode, static_cast<std::int16_t>(iv));
                  }
                } else {
                  if (iv < std::numeric_limits<std::int8_t>::min() ||
                      iv > std::numeric_limits<std::int8_t>::max())
                      [[unlikely]] {
                    p = nullptr;
                  } else {
                    store_prim_mode<std::int8_t>(fptr, mode,
                                                 static_cast<std::int8_t>(iv));
                  }
                }
              }
              break;
            }
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU8):
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU16):
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU32):
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseU64): {
              std::uint64_t uv = 0;
              p = read_int_direct_inline(p, _end, uv);
              if (p) [[likely]] {
                if (base == static_cast<std::uint8_t>(
                                DirectJsonFieldKind::BaseU64)) [[likely]] {
                  store_prim_mode<std::uint64_t>(fptr, mode, uv);
                } else if (base == static_cast<std::uint8_t>(
                                       DirectJsonFieldKind::BaseU32)) {
                  if (uv > std::numeric_limits<std::uint32_t>::max())
                      [[unlikely]] {
                    p = nullptr;
                  } else {
                    store_prim_mode<std::uint32_t>(
                        fptr, mode, static_cast<std::uint32_t>(uv));
                  }
                } else if (base == static_cast<std::uint8_t>(
                                       DirectJsonFieldKind::BaseU16)) {
                  if (uv > std::numeric_limits<std::uint16_t>::max())
                      [[unlikely]] {
                    p = nullptr;
                  } else {
                    store_prim_mode<std::uint16_t>(
                        fptr, mode, static_cast<std::uint16_t>(uv));
                  }
                } else {
                  if (uv > std::numeric_limits<std::uint8_t>::max())
                      [[unlikely]] {
                    p = nullptr;
                  } else {
                    store_prim_mode<std::uint8_t>(
                        fptr, mode, static_cast<std::uint8_t>(uv));
                  }
                }
              }
              break;
            }
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseF64):
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseF32): {
              double dv = 0.0;
              p = scan_f64_hot(p, _end, dv);
              if (p) [[likely]] {
                if (base == static_cast<std::uint8_t>(
                                DirectJsonFieldKind::BaseF64)) [[likely]] {
                  store_prim_mode<double>(fptr, mode, dv);
                } else {
                  store_prim_mode<float>(fptr, mode, static_cast<float>(dv));
                }
              }
              break;
            }
            case static_cast<std::uint8_t>(DirectJsonFieldKind::BaseRaw): {
              std::string raw_out;
              p = read_raw_json_fast(p, _end, _depth, raw_out);
              if (p) [[likely]] {
                rfl::json::Raw raw_val =
                    rfl::json::Raw::from_trusted_string(std::move(raw_out));
                if (mode == 0U) {
                  *static_cast<rfl::json::Raw*>(fptr) = std::move(raw_val);
                } else if (mode != 3U) {
                  static_cast<std::optional<rfl::json::Raw>*>(fptr)->emplace(
                      std::move(raw_val));
                } else {
                  static_cast<std::optional<std::optional<rfl::json::Raw>>*>(
                      fptr)
                      ->emplace(std::move(raw_val));
                }
              }
              break;
            }
            default:
              p = nullptr;
              break;
          }
        }
      }

      if (!p) [[unlikely]] {
        wrap_plan_field_error_cold(plan, fields, key_blob, uidx);
        return {nullptr, seen};
      }

      if (p < _end && *p == ',') [[likely]] {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (p < _end && *p == '}') {
        ++p;
        break;
      }
      p = skip_ws_fast(p, _end);
      if (p < _end && *p == ',') [[likely]] {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (p < _end && *p == '}') {
        ++p;
        break;
      }
      return {nullptr, seen};
    }
  }

  const std::uint64_t missing = req_mask & ~seen;
  if (no_extra) {
    if (_fast_err_out &&
        static_cast<DirectFastErrNoExtra*>(_fast_err_out)->has_unused_key)
        [[unlikely]] {
      if (missing != 0ULL) {
        _fast_err_out->missing_mask = missing;
      }
      return {p, seen};
    }
  }
  if (missing != 0ULL) [[unlikely]] {
    if (_fast_err_out) {
      _fast_err_out->missing_mask = missing;
      return {p, seen};
    }
    return {nullptr, seen};
  }
  return {p, seen};
}

DirectJsonTableReadResult read_json_struct_table(
    const char* p, const char* const _end, const void* const _plan_bundle,
    void* const* const _field_ptrs, const int _depth,
    DirectFastErrBasic* const _fast_err_out) {
  return read_json_struct_table_ext(p, _end, _plan_bundle, _field_ptrs, _depth,
                                    _fast_err_out, nullptr);
}

RFL_COLD const char* diag_bool_cold(const char* _p, const char* _end,
                                    DirectDiagCtx&, const int _depth,
                                    std::optional<Error>& _err_out) {
  bool b = false;
  if (const char* nxt = scan_bool_fast(_p, _end, b)) {
    return nxt;
  }
  return fail_and_skip(_p, _end, _depth, _err_out,
                       Error("Could not cast to boolean."));
}

RFL_COLD const char* diag_double_cold(const char* _p, const char* _end,
                                      DirectDiagCtx&, const int _depth,
                                      std::optional<Error>& _err_out) {
  double d = 0.0;
  if (const char* nxt = scan_f64_hot(_p, _end, d)) {
    return nxt;
  }
  return fail_and_skip(_p, _end, _depth, _err_out,
                       Error("Could not cast to double."));
}

namespace {

template <class IntT>
RFL_COLD const char* diag_int_cold(const char* _p, const char* _end,
                                   const IntT _min_v, const IntT _max_v,
                                   const int _depth,
                                   std::optional<Error>& _err_out) {
  constexpr bool kSigned = std::is_signed_v<IntT>;
  constexpr const char* kCastErr =
      kSigned ? "Could not cast to int." : "Could not cast to uint.";
  if (_p >= _end) return nullptr;
  const char c = *_p;
  if ((c < '0' || c > '9') && (!kSigned || c != '-')) {
    return fail_and_skip(_p, _end, _depth, _err_out, Error(kCastErr));
  }
  const char* const val_end = skip_json_value_cold(_p, _end, _depth);
  if (!val_end) return nullptr;
  for (const char* q = _p; q < val_end; ++q) {
    if (*q == '.' || *q == 'e' || *q == 'E') {
      _err_out.emplace(kCastErr);
      return val_end;
    }
  }
  IntT v = 0;
  const char* const nxt = read_int_direct(_p, _end, v);
  if (nxt && nxt == val_end) {
    if (v < _min_v || v > _max_v) {
      _err_out.emplace("Integer is out of range for the target type.");
    }
    return val_end;
  }
  if constexpr (kSigned) {
    if (c != '-') {
      std::uint64_t uv = 0;
      const char* const unxt = read_int_direct(_p, _end, uv);
      if (unxt && unxt == val_end) {
        _err_out.emplace("Integer is out of range for the target type.");
        return val_end;
      }
    }
  }
  _err_out.emplace(kCastErr);
  return val_end;
}

}  // namespace

RFL_COLD const char* diag_signed_cold(const char* _p, const char* _end,
                                      const std::int64_t _min_v,
                                      const std::int64_t _max_v, DirectDiagCtx&,
                                      const int _depth,
                                      std::optional<Error>& _err_out) {
  return diag_int_cold<std::int64_t>(_p, _end, _min_v, _max_v, _depth,
                                     _err_out);
}

RFL_COLD const char* diag_unsigned_cold(const char* _p, const char* _end,
                                        const std::uint64_t _max_v,
                                        DirectDiagCtx&, const int _depth,
                                        std::optional<Error>& _err_out) {
  return diag_int_cold<std::uint64_t>(_p, _end, 0ULL, _max_v, _depth, _err_out);
}

RFL_COLD const char* diag_string_cold(const char* _p, const char* _end,
                                      DirectDiagCtx&, const int _depth,
                                      std::optional<Error>& _err_out) {
  if (_p < _end && *_p == '"') {
    return skip_json_value_cold(_p, _end, _depth);
  }
  return fail_and_skip(_p, _end, _depth, _err_out,
                       Error("Could not cast to string."));
}

RFL_COLD const char* diag_enum_names_only_cold(
    const char* _p, const char* _end, const void* const _packed_names,
    const std::size_t _n, DirectDiagCtx& _ctx, const int _depth,
    std::optional<Error>& _err_out) {
  std::string s;
  const char* const next = scan_string_into_fast(_p, _end, s);
  if (!next) {
    return diag_string_cold(_p, _end, _ctx, _depth, _err_out);
  }
  for (std::size_t i = 0U; i < _n; ++i) {
    if (rfl::internal::packed_field_name(_packed_names, i) == s) {
      return next;
    }
  }
  std::string msg = "Invalid enum value: '";
  msg += s;
  msg += "'. Must be one of [";
  for (std::size_t i = 0U; i < _n; ++i) {
    if (i > 0U) msg += ", ";
    msg += rfl::internal::packed_field_name(_packed_names, i);
  }
  msg += "].";
  _err_out.emplace(std::move(msg));
  return next;
}

RFL_COLD const char* diag_bytestring_cold(const char* _p, const char* _end,
                                          DirectDiagCtx&, const int _depth,
                                          std::optional<Error>& _err_out) {
  if (_p >= _end || *_p != '"') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to a Base64 string."));
  }
  std::string s;
  const char* const nxt = scan_string_into_fast(_p, _end, s);
  if (!nxt) return nullptr;
  auto dec = rfl::internal::decode_base64(s);
  if (!dec) {
    _err_out.emplace(std::move(dec).error());
  }
  return nxt;
}

RFL_COLD const char* diag_generic_cold(const char* _p, const char* _end,
                                       DirectDiagCtx&, const int _depth,
                                       std::optional<Error>& _err_out) {
  Generic g;
  if (const char* nxt = stream_read_generic_value(_p, _end, g, _depth)) {
    return nxt;
  }
  return fail_and_skip(_p, _end, _depth, _err_out,
                       Error("Could not parse Generic JSON value."));
}

RFL_COLD const char* diag_nullable_cold(const char* _p, const char* _end,
                                        const DirectDiagFn _inner_fn,
                                        DirectDiagCtx& _ctx, const int _depth,
                                        std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (static_cast<std::size_t>(_end - _p) >= 4U &&
      std::memcmp(_p, "null", 4U) == 0) {
    return _p + 4;
  }
  return _inner_fn(_p, _end, _ctx, _depth + 1, _err_out);
}

#define RFL_DEFINE_DIAG_OPT_FN(NAME, INNER)                                \
  RFL_COLD const char* NAME(const char* _p, const char* _end,              \
                            DirectDiagCtx& _ctx, const int _depth,         \
                            std::optional<Error>& _err_out) {              \
    return diag_nullable_cold(_p, _end, &(INNER), _ctx, _depth, _err_out); \
  }
RFL_DEFINE_DIAG_OPT_FN(diag_opt_raw_cold, diag_raw_cold)
RFL_DEFINE_DIAG_OPT_FN(diag_opt_string_cold, diag_string_cold)
RFL_DEFINE_DIAG_OPT_FN(diag_opt_bool_cold, diag_bool_cold)
RFL_DEFINE_DIAG_OPT_FN(diag_opt_double_cold, diag_double_cold)
RFL_DEFINE_DIAG_OPT_FN(diag_opt_i32_cold, diag_i32_cold)
RFL_DEFINE_DIAG_OPT_FN(diag_opt_i64_cold, diag_i64_cold)
RFL_DEFINE_DIAG_OPT_FN(diag_opt_u32_cold, diag_u32_cold)
RFL_DEFINE_DIAG_OPT_FN(diag_opt_u64_cold, diag_u64_cold)
#undef RFL_DEFINE_DIAG_OPT_FN

RFL_COLD const char* diag_seq_cold(const char* _p, const char* _end,
                                   const DirectDiagFn _elem_fn,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (_p >= _end || *_p != '[') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to array!"));
  }
  const char* p = skip_ws_fast(_p + 1, _end);
  if (p >= _end) return nullptr;
  if (*p == ']') return p + 1;
  std::size_t idx = 0U;
  for (;;) {
    std::optional<Error> elem_err;
    p = _elem_fn(p, _end, _ctx, _depth + 1, elem_err);
    if (!p) return nullptr;
    if (elem_err.has_value()) {
      _err_out.emplace(parsing::wrap_error("", idx, std::move(*elem_err)));
      return skip_json_value_cold(_p, _end, _depth);
    }
    ++idx;
    p = skip_ws_fast(p, _end);
    if (p >= _end) return nullptr;
    if (*p == ',') {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    if (*p == ']') return p + 1;
    return nullptr;
  }
}

RFL_COLD const char* diag_fixed_array_cold(const char* _p, const char* _end,
                                           const DirectDiagFn _elem_fn,
                                           const std::size_t _n,
                                           DirectDiagCtx& _ctx,
                                           const int _depth,
                                           std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (_p >= _end || *_p != '[') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to array!"));
  }
  const char* p = skip_ws_fast(_p + 1, _end);
  if (p >= _end) return nullptr;
  std::size_t idx = 0U;
  if (*p == ']') {
    ++p;
  } else {
    for (;;) {
      if (idx == _n) {
        _err_out.emplace("Expected " + std::to_string(_n) +
                         " elements, got at least " + std::to_string(_n + 1U) +
                         ".");
        return skip_json_value_cold(_p, _end, _depth);
      }
      std::optional<Error> elem_err;
      p = _elem_fn(p, _end, _ctx, _depth + 1, elem_err);
      if (!p) return nullptr;
      if (elem_err.has_value()) {
        _err_out.emplace(parsing::wrap_error(
            "Failed to parse element " + std::to_string(idx) + ": ", idx,
            std::move(*elem_err)));
        return skip_json_value_cold(_p, _end, _depth);
      }
      ++idx;
      p = skip_ws_fast(p, _end);
      if (p >= _end) return nullptr;
      if (*p == ',') {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (*p == ']') {
        ++p;
        break;
      }
      return nullptr;
    }
  }
  if (idx != _n) {
    _err_out.emplace("Expected " + std::to_string(_n) + " elements, got " +
                     std::to_string(idx) + ".");
  }
  return p;
}

RFL_COLD const char* diag_map_cold(const char* _p, const char* _end,
                                   const DirectDiagFn _val_fn,
                                   DirectDiagCtx& _ctx, const int _depth,
                                   std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (_p >= _end || *_p != '{') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to object!"));
  }
  const char* p = skip_ws_fast(_p + 1, _end);
  if (p >= _end) return nullptr;
  if (*p == '}') return p + 1;
  std::vector<Error> errors;
  std::string key;
  for (;;) {
    p = scan_string_into_fast(p, _end, key);
    if (!p) return nullptr;
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ':') return nullptr;
    p = skip_ws_fast(p + 1, _end);
    std::optional<Error> val_err;
    p = _val_fn(p, _end, _ctx, _depth + 1, val_err);
    if (!p) return nullptr;
    if (val_err.has_value()) {
      errors.push_back(parsing::wrap_field_error(key, std::move(*val_err)));
      if (_ctx.fail_fast) {
        _err_out.emplace(std::move(errors[0]));
        return skip_json_value_cold(_p, _end, _depth);
      }
    }
    p = skip_ws_fast(p, _end);
    if (p >= _end) return nullptr;
    if (*p == ',') {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    if (*p == '}') {
      ++p;
      break;
    }
    return nullptr;
  }
  if (!errors.empty()) {
    _err_out.emplace(parsing::to_single_error(std::move(errors)));
  }
  return p;
}

RFL_COLD const char* diag_tuple_cold(
    const char* _p, const char* _end, const DirectDiagFn* const _elem_fns,
    const DirectDefaultCheckFn* const _default_fns, const std::uint64_t _req_lo,
    const std::uint64_t _req_hi, const std::size_t _n, DirectDiagCtx& _ctx,
    const int _depth, std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (_p >= _end || *_p != '[') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to array!"));
  }
  const char* p = skip_ws_fast(_p + 1, _end);
  if (p >= _end) return nullptr;
  std::size_t idx = 0U;
  if (*p == ']') {
    ++p;
  } else {
    for (;;) {
      if (idx >= _n) {
        _err_out.emplace(parsing::make_tuple_too_many_fields_error(_n));
        return skip_json_value_cold(_p, _end, _depth);
      }
      std::optional<Error> elem_err;
      p = _elem_fns[idx](p, _end, _ctx, _depth + 1, elem_err);
      if (!p) return nullptr;
      if (elem_err.has_value()) {
        _err_out.emplace(
            parsing::make_tuple_element_parse_error(idx, std::move(*elem_err)));
        return skip_json_value_cold(_p, _end, _depth);
      }
      ++idx;
      p = skip_ws_fast(p, _end);
      if (p >= _end) return nullptr;
      if (*p == ',') {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (*p == ']') {
        ++p;
        break;
      }
      return nullptr;
    }
  }
  for (std::size_t i = idx; i < _n; ++i) {
    if (bit_is_set(_req_lo, _req_hi, i)) {
      _err_out.emplace(parsing::make_tuple_missing_required_error(i));
      return p;
    }
    if (_default_fns && _default_fns[i]) {
      std::string what;
      if (!_default_fns[i](what)) {
        _err_out.emplace(
            parsing::make_tuple_default_ctor_error(i, what.c_str()));
        return p;
      }
    }
  }
  return p;
}

namespace {

RFL_COLD const char* diag_non_empty_string_cold(
    const char* const _p, const char* const _end, DirectDiagCtx& _ctx,
    const int _depth, std::optional<Error>& _err_out) {
  std::string s;
  const char* const next = scan_string_into_fast(_p, _end, s);
  if (!next) {
    return diag_string_cold(_p, _end, _ctx, _depth, _err_out);
  }
  if (s.empty()) {
    _err_out.emplace(Error(
        "Size validation failed: Value expected to be greater than or equal to "
        "1, but got 0."));
  }
  return next;
}

RFL_COLD const char* diag_opt_non_empty_string_cold(
    const char* const _p, const char* const _end, DirectDiagCtx& _ctx,
    const int _depth, std::optional<Error>& _err_out) {
  return diag_nullable_cold(_p, _end, &diag_non_empty_string_cold, _ctx, _depth,
                            _err_out);
}

RFL_COLD const char* diag_non_neg_i64_cold(const char* const _p,
                                           const char* const _end,
                                           DirectDiagCtx& _ctx,
                                           const int _depth,
                                           std::optional<Error>& _err_out) {
  const char* const next = diag_i64_cold(_p, _end, _ctx, _depth, _err_out);
  if (!next || _err_out.has_value()) {
    return next;
  }
  std::int64_t iv = 0;
  if (_p < _end && *_p == '-' && read_int_direct(_p, _end, iv) == next &&
      iv < 0) {
    std::string msg =
        "Value expected to be greater than or equal to 0, but got ";
    msg += std::to_string(iv);
    msg.push_back('.');
    _err_out.emplace(std::move(msg));
  }
  return next;
}

RFL_COLD const char* diag_opt_non_neg_i64_cold(
    const char* const _p, const char* const _end, DirectDiagCtx& _ctx,
    const int _depth, std::optional<Error>& _err_out) {
  return diag_nullable_cold(_p, _end, &diag_non_neg_i64_cold, _ctx, _depth,
                            _err_out);
}

RFL_COLD DirectDiagFn resolve_diag_field_fn(
    const char* const _field_kinds, const DirectDiagFn* const _custom_fns,
    const std::size_t _uidx) noexcept {
  const auto k = static_cast<std::uint8_t>(_field_kinds[_uidx]);
  if ((k & static_cast<std::uint8_t>(DirectDiagFieldKind::CustomBase)) != 0U) {
    return _custom_fns[k & 0x7FU];
  }
  switch (static_cast<DirectDiagFieldKind>(k)) {
    case DirectDiagFieldKind::Skip:
      return &diag_skip_val_cold;
    case DirectDiagFieldKind::Raw:
      return &diag_raw_cold;
    case DirectDiagFieldKind::Bool:
      return &diag_bool_cold;
    case DirectDiagFieldKind::Double:
      return &diag_double_cold;
    case DirectDiagFieldKind::I8:
      return &diag_i8_cold;
    case DirectDiagFieldKind::I16:
      return &diag_i16_cold;
    case DirectDiagFieldKind::I32:
      return &diag_i32_cold;
    case DirectDiagFieldKind::I64:
      return &diag_i64_cold;
    case DirectDiagFieldKind::U8:
      return &diag_u8_cold;
    case DirectDiagFieldKind::U16:
      return &diag_u16_cold;
    case DirectDiagFieldKind::U32:
      return &diag_u32_cold;
    case DirectDiagFieldKind::U64:
      return &diag_u64_cold;
    case DirectDiagFieldKind::String:
      return &diag_string_cold;
    case DirectDiagFieldKind::Bytestring:
      return &diag_bytestring_cold;
    case DirectDiagFieldKind::Generic:
      return &diag_generic_cold;
    case DirectDiagFieldKind::OptRaw:
      return &diag_opt_raw_cold;
    case DirectDiagFieldKind::OptString:
      return &diag_opt_string_cold;
    case DirectDiagFieldKind::OptBool:
      return &diag_opt_bool_cold;
    case DirectDiagFieldKind::OptDouble:
      return &diag_opt_double_cold;
    case DirectDiagFieldKind::OptI32:
      return &diag_opt_i32_cold;
    case DirectDiagFieldKind::OptI64:
      return &diag_opt_i64_cold;
    case DirectDiagFieldKind::OptU32:
      return &diag_opt_u32_cold;
    case DirectDiagFieldKind::OptU64:
      return &diag_opt_u64_cold;
    case DirectDiagFieldKind::NonEmptyString:
      return &diag_non_empty_string_cold;
    case DirectDiagFieldKind::OptNonEmptyString:
      return &diag_opt_non_empty_string_cold;
    case DirectDiagFieldKind::NonNegI64:
      return &diag_non_neg_i64_cold;
    case DirectDiagFieldKind::OptNonNegI64:
      return &diag_opt_non_neg_i64_cold;
    default:
      return nullptr;
  }
}

}  // namespace

RFL_COLD const char* diag_struct_cold(const char* _p, const char* _end,
                                      const DirectDiagStructView& _view,
                                      const std::string_view* const _ignore_key,
                                      DirectDiagCtx& _ctx, const int _depth,
                                      std::optional<Error>& _err_out) {
  const DecodedDiagBlob b = decode_diag_blob(_view.diag_blob);
  const DirectDiagStructRareExt* const ext = _view.rare_ext;
  const bool no_extra_fields = (b.flags & kDirectDiagNoExtraFields) != 0U;
  const bool default_if_missing = (b.flags & kDirectDiagDefaultIfMissing) != 0U;
  const bool has_default_val = (b.flags & kDirectDiagHasDefaultVal) != 0U;
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (_p >= _end || *_p != '{') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to object!"));
  }
  if (ext && ext->struct_default_ctor_check) {
    std::string what;
    if (!ext->struct_default_ctor_check(what)) {
      _err_out.emplace(make_default_construct_struct_error(
          ext->type_name, has_default_val, what));
      return skip_json_value_cold(_p, _end, _depth);
    }
  }

  const char* p = skip_ws_fast(_p + 1, _end);
  if (p >= _end) return nullptr;

  std::uint64_t seen_lo = 0ULL;
  std::uint64_t seen_hi = 0ULL;
  std::vector<Error> errors;
  bool ignored_seen = false;
  std::string key;

  const void* const packed_names = b.packed_names;
  const UnifiedKeyLookup lookup{
      nullptr,
      nullptr,
      packed_names,
      ext ? ext->hash_table : nullptr,
      b.n,
      b.table_mask,
      b.pos_extra,
      (b.flags & kDirectDiagUseWordHash) != 0U,
  };
  const std::size_t n_fields = static_cast<std::size_t>(b.n);
  const int pos_extra = static_cast<int>(b.pos_extra);
  const DirectDiagFn extra_val_fn = ext ? ext->extra_val_fn : nullptr;
  const DirectDefaultCheckFn* const default_fns =
      ext ? ext->default_fns : nullptr;

  if (*p == '}') {
    ++p;
  } else {
    for (;;) {
      p = scan_string_into_fast(p, _end, key);
      if (!p) return nullptr;
      p = skip_ws_fast(p, _end);
      if (p >= _end || *p != ':') return nullptr;
      p = skip_ws_fast(p + 1, _end);

      const int idx = match_struct_key_cold(lookup, key);
      if (idx >= 0 &&
          !bit_is_set(seen_lo, seen_hi, static_cast<std::size_t>(idx))) {
        const auto uidx = static_cast<std::size_t>(idx);
        bit_set(seen_lo, seen_hi, uidx);
        std::optional<Error> field_err;
        const DirectDiagFn fn =
            resolve_diag_field_fn(b.field_kinds, _view.custom_fns, uidx);
        p = fn(p, _end, _ctx, _depth + 1, field_err);
        if (!p) return nullptr;
        if (field_err.has_value()) {
          errors.push_back(parsing::wrap_field_error(
              rfl::internal::packed_field_name(packed_names, uidx),
              std::move(*field_err)));
          if (_ctx.fail_fast) {
            _err_out.emplace(std::move(errors[0]));
            return skip_json_value_cold(_p, _end, _depth);
          }
        }
      } else if (_ignore_key && !ignored_seen && key == *_ignore_key) {
        ignored_seen = true;
        p = skip_json_value_cold(p, _end, _depth + 1);
        if (!p) return nullptr;
      } else if (pos_extra >= 0 && extra_val_fn) {
        std::optional<Error> extra_err;
        p = extra_val_fn(p, _end, _ctx, _depth + 1, extra_err);
        if (!p) return nullptr;
        if (extra_err.has_value()) {
          errors.push_back(
              parsing::wrap_field_error(key, std::move(*extra_err)));
          if (_ctx.fail_fast) {
            _err_out.emplace(std::move(errors[0]));
            return skip_json_value_cold(_p, _end, _depth);
          }
        }
      } else if (no_extra_fields) {
        errors.push_back(
            (default_if_missing || has_default_val)
                ? parsing::make_unused_field_with_default_error(key)
                : parsing::make_unused_field_error(key));
        if (_ctx.fail_fast) {
          _err_out.emplace(std::move(errors[0]));
          return skip_json_value_cold(_p, _end, _depth);
        }
        p = skip_json_value_cold(p, _end, _depth + 1);
        if (!p) return nullptr;
      } else {
        p = skip_json_value_cold(p, _end, _depth + 1);
        if (!p) return nullptr;
      }

      p = skip_ws_fast(p, _end);
      if (p >= _end) return nullptr;
      if (*p == ',') {
        p = skip_ws_fast(p + 1, _end);
        continue;
      }
      if (*p == '}') {
        ++p;
        break;
      }
      return nullptr;
    }
  }

  for (std::size_t i = 0U; i < n_fields; ++i) {
    if (static_cast<int>(i) == pos_extra) continue;
    if (bit_is_set(seen_lo, seen_hi, i)) continue;
    if (bit_is_set(b.req_lo, b.req_hi, i)) {
      errors.push_back(parsing::make_field_not_found_error(
          rfl::internal::packed_field_name(packed_names, i)));
      if (_ctx.fail_fast) break;
    } else if (!default_if_missing && !has_default_val && default_fns &&
               default_fns[i]) {
      std::string what;
      if (!default_fns[i](what)) {
        errors.push_back(parsing::make_field_default_ctor_error(
            rfl::internal::packed_field_name(packed_names, i), what.c_str()));
        if (_ctx.fail_fast) break;
      }
    }
  }

  if (!errors.empty()) {
    _err_out.emplace(parsing::to_single_error(std::move(errors)));
  }
  return p;
}

RFL_COLD const char* diag_tagged_union_cold(
    const char* _p, const char* _end, const DirectDiagTaggedUnionDesc& _desc,
    DirectDiagCtx& _ctx, const int _depth, std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (_p >= _end || *_p != '{') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to object!"));
  }
  const char* const inner_p = skip_ws_fast(_p + 1, _end);
  std::string_view tag_sv;
  std::string tag_scratch;
  bool key_missing = false;
  const char* const found =
      (inner_p < _end && *inner_p != '}')
          ? peek_discriminator_in_object(inner_p, _end, _desc.disc, tag_sv,
                                         tag_scratch, _depth + 1, &key_missing)
          : (key_missing = (inner_p < _end && *inner_p == '}'), nullptr);
  bool defaulted = false;
  if (!found) {
    if (key_missing && !_desc.default_tag.empty()) {
      tag_sv = _desc.default_tag;
      defaulted = true;
    } else {
      return fail_and_skip(
          _p, _end, _depth, _err_out,
          parsing::make_tagged_union_missing_discriminator_error(_desc.disc,
                                                                 false));
    }
  }
  const int alt_idx = _desc.lookup_tag(tag_sv);
  if (alt_idx < 0 || static_cast<std::size_t>(alt_idx) >= _desc.n_alts) {
    std::vector<std::string> allowed;
    allowed.reserve(_desc.n_allowed_tags);
    for (std::size_t i = 0U; i < _desc.n_allowed_tags; ++i) {
      allowed.emplace_back(_desc.allowed_tags[i]);
    }
    return fail_and_skip(_p, _end, _depth, _err_out,
                         parsing::make_tagged_union_unknown_tag_error(
                             _desc.disc, tag_sv, false, allowed));
  }
  const auto uidx = static_cast<std::size_t>(alt_idx);
  std::optional<Error> alt_err;
  const char* next = nullptr;
  if (_desc.alt_owns_disc[uidx]) {
    next = _desc.alt_fns[uidx](_p, _end, _ctx, _depth + 1, alt_err);
  } else if (_desc.alt_struct_views[uidx].diag_blob != nullptr) {
    next = diag_struct_cold(_p, _end, _desc.alt_struct_views[uidx],
                            defaulted ? nullptr : &_desc.disc, _ctx, _depth + 1,
                            alt_err);
  } else {
    return _desc.fallback_tu_fn(_p, _end, _ctx, _depth + 1, _err_out);
  }
  if (alt_err.has_value()) {
    _err_out.emplace(parsing::make_tagged_union_alternative_error(
        _desc.disc, tag_sv, std::move(*alt_err)));
  }
  return next;
}

RFL_COLD const char* diag_variant_cold(const char* _p, const char* _end,
                                       const DirectDiagFn* const _alt_fns,
                                       const std::size_t _n_alts,
                                       DirectDiagCtx& _ctx, const int _depth,
                                       std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  std::vector<std::string> errors;
  errors.reserve(_n_alts);
  const char* val_end = nullptr;
  for (std::size_t i = 0U; i < _n_alts; ++i) {
    std::optional<Error> alt_err;
    const char* const nxt = _alt_fns[i](_p, _end, _ctx, _depth + 1, alt_err);
    if (!alt_err.has_value() && nxt) {
      return nxt;
    }
    if (nxt) val_end = nxt;
    if (alt_err.has_value()) {
      errors.push_back(alt_err->what());
    } else {
      errors.emplace_back("Alternative failed to parse.");
    }
  }
  constexpr std::size_t kVariantErrorLimit = 32U;
  _err_out.emplace(parsing::to_single_error_message(
      std::move(errors),
      "Could not parse the variant. Each of the possible alternatives failed "
      "for the following reasons: ",
      kVariantErrorLimit));
  return val_end ? val_end : skip_json_value_cold(_p, _end, _depth);
}

}  // namespace rfl::json::internal
