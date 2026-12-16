/*

MIT License

Copyright (c) 2023-2026 Code17 GmbH

*/

#define RFL_JSON_DIAG_IMPL_ONLY
#include "rfl/json/internal/DirectJsonDiag.hpp"
#undef RFL_JSON_DIAG_IMPL_ONLY

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rfl/internal/base64.hpp"
#include "rfl/json/internal/DirectGeneric.hpp"
#include "rfl/json/internal/DirectJsonPrimitives.hpp"
#include "rfl/parsing/cold_errors.hpp"
#include "rfl/parsing/to_single_error_message.hpp"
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
  if (!validate_json_syntax_cold(_json_str, err_msg, _flag)) {
    return Error(std::move(err_msg));
  }
  std::string pre_storage;
  std::string_view sv = _json_str;
  if (_flag & (allow_bom | allow_comments | allow_trailing_commas)) {
    if (!preprocess_json_read_flags(_json_str, _flag, pre_storage, sv,
                                    err_msg)) {
      return Error(std::move(err_msg));
    }
  }
  DirectAllowInfNanGuard inf_guard((_flag & allow_inf_and_nan) != 0U);
  const char* const end = sv.data() + sv.size();
  const char* const p = skip_ws_fast(sv.data(), end);
  DirectDiagCtx ctx{_fail_fast, false};
  std::optional<Error> err;
  (void)_root_fn(p, end, ctx, 0, err);
  if (err.has_value()) {
    return std::move(*err);
  }
  return Error("Could not parse document.");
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

RFL_COLD const char* diag_signed_cold(const char* _p, const char* _end,
                                      const std::int64_t _min_v,
                                      const std::int64_t _max_v, DirectDiagCtx&,
                                      const int _depth,
                                      std::optional<Error>& _err_out) {
  if (_p >= _end) return nullptr;
  const char c = *_p;
  if (c != '-' && (c < '0' || c > '9')) {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to int."));
  }
  // Check whether the JSON token is a float/exp vs an integer (possibly out of
  // range).
  const char* const val_end = skip_json_value_cold(_p, _end, _depth);
  if (!val_end) return nullptr;
  for (const char* q = _p; q < val_end; ++q) {
    if (*q == '.' || *q == 'e' || *q == 'E') {
      _err_out.emplace("Could not cast to int.");
      return val_end;
    }
  }
  std::int64_t v = 0;
  const char* const nxt = read_int_direct(_p, _end, v);
  if (nxt && nxt == val_end) {
    if (v < _min_v || v > _max_v) {
      _err_out.emplace("Integer is out of range for the target type.");
    }
    return val_end;
  }
  if (c != '-') {
    std::uint64_t uv = 0;
    const char* const unxt = read_int_direct(_p, _end, uv);
    if (unxt && unxt == val_end) {
      _err_out.emplace("Integer is out of range for the target type.");
      return val_end;
    }
  }
  _err_out.emplace("Could not cast to int.");
  return val_end;
}

RFL_COLD const char* diag_unsigned_cold(const char* _p, const char* _end,
                                        const std::uint64_t _max_v,
                                        DirectDiagCtx&, const int _depth,
                                        std::optional<Error>& _err_out) {
  if (_p >= _end) return nullptr;
  const char c = *_p;
  if (c < '0' || c > '9') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to uint."));
  }
  const char* const val_end = skip_json_value_cold(_p, _end, _depth);
  if (!val_end) return nullptr;
  for (const char* q = _p; q < val_end; ++q) {
    if (*q == '.' || *q == 'e' || *q == 'E') {
      _err_out.emplace("Could not cast to uint.");
      return val_end;
    }
  }
  std::uint64_t v = 0;
  const char* const nxt = read_int_direct(_p, _end, v);
  if (!nxt || nxt != val_end) {
    _err_out.emplace("Could not cast to uint.");
  } else if (v > _max_v) {
    _err_out.emplace("Integer is out of range for the target type.");
  }
  return val_end;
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

RFL_COLD const char* diag_struct_cold(const char* _p, const char* _end,
                                      const DirectDiagStructDesc& _desc,
                                      const std::string_view* const _ignore_key,
                                      DirectDiagCtx& _ctx, const int _depth,
                                      std::optional<Error>& _err_out) {
  if (_depth >= kMaxDiagDepth) {
    return fail_depth_exceeded(_p, _end, _depth, _err_out);
  }
  if (_p >= _end || *_p != '{') {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         Error("Could not cast to object!"));
  }
  if (_desc.struct_default_ctor_check) {
    std::string what;
    if (!_desc.struct_default_ctor_check(what)) {
      _err_out.emplace(make_default_construct_struct_error(
          _desc.type_name, _desc.has_default_val, what));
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

  if (*p == '}') {
    ++p;
  } else {
    for (;;) {
      p = scan_string_into_fast(p, _end, key);
      if (!p) return nullptr;
      p = skip_ws_fast(p, _end);
      if (p >= _end || *p != ':') return nullptr;
      p = skip_ws_fast(p + 1, _end);

      const int idx = _desc.match_key(key);
      if (idx >= 0 &&
          !bit_is_set(seen_lo, seen_hi, static_cast<std::size_t>(idx))) {
        const auto uidx = static_cast<std::size_t>(idx);
        bit_set(seen_lo, seen_hi, uidx);
        std::optional<Error> field_err;
        p = _desc.field_fns[uidx](p, _end, _ctx, _depth + 1, field_err);
        if (!p) return nullptr;
        if (field_err.has_value()) {
          errors.push_back(parsing::wrap_field_error(_desc.names[uidx],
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
      } else if (_desc.pos_extra >= 0 && _desc.extra_val_fn) {
        std::optional<Error> extra_err;
        p = _desc.extra_val_fn(p, _end, _ctx, _depth + 1, extra_err);
        if (!p) return nullptr;
        if (extra_err.has_value()) {
          errors.push_back(
              parsing::wrap_field_error(key, std::move(*extra_err)));
          if (_ctx.fail_fast) {
            _err_out.emplace(std::move(errors[0]));
            return skip_json_value_cold(_p, _end, _depth);
          }
        }
      } else if (_desc.no_extra_fields) {
        errors.push_back(
            (_desc.default_if_missing || _desc.has_default_val)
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

  for (std::size_t i = 0U; i < _desc.n; ++i) {
    if (static_cast<int>(i) == _desc.pos_extra) continue;
    if (bit_is_set(seen_lo, seen_hi, i)) continue;
    if (bit_is_set(_desc.req_lo, _desc.req_hi, i)) {
      errors.push_back(parsing::make_field_not_found_error(_desc.names[i]));
      if (_ctx.fail_fast) break;
    } else if (!_desc.default_if_missing && !_desc.has_default_val &&
               _desc.default_fns && _desc.default_fns[i]) {
      std::string what;
      if (!_desc.default_fns[i](what)) {
        errors.push_back(parsing::make_field_default_ctor_error(_desc.names[i],
                                                                what.c_str()));
        if (_ctx.fail_fast) break;
      }
    }
  }

  if (!errors.empty()) {
    _err_out.emplace(parsing::to_single_error(std::move(errors)));
  }
  return p;
}

RFL_COLD const char* diag_empty_struct_cold(
    const char* _p, const char* _end, const bool _no_extra,
    const bool _with_default, const std::string_view* const _ignore_key,
    DirectDiagCtx& _ctx, const int _depth, std::optional<Error>& _err_out) {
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
  bool ignored_seen = false;
  std::string key;
  for (;;) {
    p = scan_string_into_fast(p, _end, key);
    if (!p) return nullptr;
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ':') return nullptr;
    p = skip_ws_fast(p + 1, _end);
    if (_ignore_key && !ignored_seen && key == *_ignore_key) {
      ignored_seen = true;
    } else if (_no_extra) {
      errors.push_back(_with_default
                           ? parsing::make_unused_field_with_default_error(key)
                           : parsing::make_unused_field_error(key));
      if (_ctx.fail_fast) {
        _err_out.emplace(std::move(errors[0]));
        return skip_json_value_cold(_p, _end, _depth);
      }
    }
    p = skip_json_value_cold(p, _end, _depth + 1);
    if (!p) return nullptr;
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
  const char* const found =
      (inner_p < _end && *inner_p != '}')
          ? peek_discriminator_in_object(inner_p, _end, _desc.disc, tag_sv,
                                         tag_scratch, _depth + 1)
          : nullptr;
  if (!found) {
    return fail_and_skip(_p, _end, _depth, _err_out,
                         parsing::make_tagged_union_missing_discriminator_error(
                             _desc.disc, false));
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
  } else if (_desc.alt_struct_descs[uidx]) {
    next = diag_struct_cold(_p, _end, *_desc.alt_struct_descs[uidx],
                            &_desc.disc, _ctx, _depth + 1, alt_err);
  } else if (_desc.alt_is_empty_struct[uidx]) {
    next = diag_empty_struct_cold(_p, _end, _desc.no_extra_fields,
                                  _desc.with_default, &_desc.disc, _ctx,
                                  _depth + 1, alt_err);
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
