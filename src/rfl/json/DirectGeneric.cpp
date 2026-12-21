/*
MIT License
*/

#include "rfl/json/internal/DirectGeneric.hpp"
#include "rfl/internal/exceptions.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "rfl/json/internal/DirectJsonBuf.hpp"
#include "rfl/json/internal/DirectJsonPrimitives.hpp"

namespace rfl::json::internal {

namespace {

inline constexpr int kGenericMaxDepth = 256;

/// Reusable flat staging stacks so every Generic::Object and Generic::Array
/// reserves its exact final element count once (eliminating both 4-element
/// over-allocation on 1-2 entry containers and repeated vector-growth moves on
/// 50-100+ key objects).
struct DirectGenericCtx {
  std::vector<std::pair<std::string, Generic>> obj_stack;
  std::vector<Generic> arr_stack;
};

/// Fused JSON number scanner for rfl::Generic: produces `int64_t` for exact
/// integers in [INT64_MIN, INT64_MAX] (including bare `-0` -> `int64_t{0}`)
/// and `double` for fractional/exponential/out-of-i64-range numbers.
RFL_ALWAYS_INLINE const char* scan_generic_number(const char* p,
                                                  const char* const _end,
                                                  Generic& _out) noexcept {
  const char* const start = p;
  if (p >= _end) [[unlikely]]
    return nullptr;
  bool neg = false;
  if (*p == '-') {
    neg = true;
    ++p;
    if (p >= _end) [[unlikely]]
      return nullptr;
  }
  const unsigned d0 =
      static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
  if (d0 > 9U) [[unlikely]] {
    if (direct_reader_allow_inf_nan_flag()) {
      double dv = 0.0;
      const char* nxt = finish_scan_f64_fail_cold(start, _end, false, dv);
      if (nxt) {
        _out.get().emplace<double>(dv);
        return nxt;
      }
    }
    return nullptr;
  }
  ++p;

  if (d0 == 0U) {
    if (p < _end) {
      const unsigned char nxt = static_cast<unsigned char>(*p);
      if (nxt == '.' || nxt == 'e' || nxt == 'E') {
        double dv = 0.0;
        const char* next = scan_f64_hot(start, _end, dv);
        if (!next) return nullptr;
        _out.get().emplace<double>(dv);
        return next;
      }
      if (static_cast<unsigned>(nxt - '0') <= 9U) [[unlikely]] {
        return nullptr;
      }
    }
    _out.get().emplace<std::int64_t>(0);
    return p;
  }

  std::uint64_t val = d0;
  bool overflow = false;
  const std::uint64_t limit =
      neg ? 9223372036854775808ULL : 9223372036854775807ULL;

  if constexpr (std::endian::native == std::endian::little) {
    if (static_cast<std::size_t>(_end - p) >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8);
      if (is_8_digits_swar(w)) {
        val = val * 100000000ULL + parse_8_digits_swar(w);
        p += 8;
        if (static_cast<std::size_t>(_end - p) >= 8) {
          std::memcpy(&w, p, 8);
          if (is_8_digits_swar(w)) {
            val = val * 100000000ULL + parse_8_digits_swar(w);
            p += 8;
          }
        }
      }
    }
  }
  while (p < _end) {
    const unsigned d =
        static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
    if (d > 9U) break;
    if (val > 922337203685477580ULL) {
      overflow = true;
      break;
    }
    const std::uint64_t next = val * 10ULL + d;
    if (next > limit) {
      overflow = true;
      break;
    }
    val = next;
    ++p;
  }

  if (overflow || (p < _end && (*p == '.' || *p == 'e' || *p == 'E'))) {
    double dv = 0.0;
    const char* next = scan_f64_hot(start, _end, dv);
    if (!next) return nullptr;
    _out.get().emplace<double>(dv);
    return next;
  }

  const std::int64_t iv =
      neg ? static_cast<std::int64_t>(std::uint64_t{0} - val)
          : static_cast<std::int64_t>(val);
  _out.get().emplace<std::int64_t>(iv);
  return p;
}

const char* read_generic_object(const char* p, const char* const _end,
                                Generic::Object& _obj, const int _depth,
                                DirectGenericCtx& _ctx);
const char* read_generic_array(const char* p, const char* const _end,
                               Generic::Array& _arr, const int _depth,
                               DirectGenericCtx& _ctx);

/// Iterative arbitrary-depth fallback for `rfl::Generic` when nesting reaches
/// `kGenericMaxDepth` (prevents stack overflow while supporting arbitrary
/// valid RFC 8259 depth without any secondary parser).
RFL_COLD const char* read_generic_iterative(const char* p,
                                            const char* const _end,
                                            Generic& _root) {
  struct Frame {
    bool is_obj;
    std::string pending_key;
    std::vector<std::pair<std::string, Generic>> obj_items;
    Generic::Array arr_items;
  };
  std::vector<Frame> stack;
  stack.reserve(64);

  auto attach = [&](Generic&& _v) {
    if (stack.empty()) {
      _root = std::move(_v);
    } else if (stack.back().is_obj) {
      stack.back().obj_items.emplace_back(std::move(stack.back().pending_key),
                                          std::move(_v));
      stack.back().pending_key.clear();
    } else {
      stack.back().arr_items.push_back(std::move(_v));
    }
  };

  auto read_key = [&](std::string& _key) -> bool {
    if (p >= _end || *p != '"') return false;
    p = scan_string_into_fast(p, _end, _key);
    if (!p) return false;
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ':') return false;
    ++p;
    return true;
  };

  for (;;) {
    p = skip_ws_fast(p, _end);
    if (p >= _end) return nullptr;
    const char c = *p;
    if (c == '{') {
      p = skip_ws_fast(p + 1, _end);
      if (p >= _end) return nullptr;
      if (*p == '}') {
        ++p;
        Generic empty_obj;
        empty_obj.get().emplace<Generic::Object>();
        attach(std::move(empty_obj));
      } else {
        stack.push_back(Frame{true, {}, {}, {}});
        if (!read_key(stack.back().pending_key)) return nullptr;
        continue;
      }
    } else if (c == '[') {
      p = skip_ws_fast(p + 1, _end);
      if (p >= _end) return nullptr;
      if (*p == ']') {
        ++p;
        Generic empty_arr;
        empty_arr.get().emplace<Generic::Array>();
        attach(std::move(empty_arr));
      } else {
        stack.push_back(Frame{false, {}, {}, {}});
        continue;
      }
    } else {
      Generic val;
      if (c == '"') {
        auto& s = val.get().emplace<std::string>();
        p = scan_string_into_fast(p, _end, s);
      } else if (c == 't' && static_cast<std::size_t>(_end - p) >= 4 &&
                 std::memcmp(p, "true", 4) == 0) {
        val.get().emplace<bool>(true);
        p += 4;
      } else if (c == 'f' && static_cast<std::size_t>(_end - p) >= 5 &&
                 std::memcmp(p, "false", 5) == 0) {
        val.get().emplace<bool>(false);
        p += 5;
      } else if (c == 'n' && static_cast<std::size_t>(_end - p) >= 4 &&
                 std::memcmp(p, "null", 4) == 0) {
        val.get().emplace<std::nullopt_t>(std::nullopt);
        p += 4;
      } else {
        p = scan_generic_number(p, _end, val);
      }
      if (!p) return nullptr;
      attach(std::move(val));
    }

    while (!stack.empty()) {
      p = skip_ws_fast(p, _end);
      if (p >= _end) return nullptr;
      if (stack.back().is_obj) {
        if (*p == '}') {
          ++p;
          Generic done;
          auto& obj = done.get().emplace<Generic::Object>();
          auto& items = stack.back().obj_items;
          obj.assign_moved(items.begin(), items.end());
          stack.pop_back();
          attach(std::move(done));
          continue;
        }
        if (*p != ',') return nullptr;
        p = skip_ws_fast(p + 1, _end);
        if (!read_key(stack.back().pending_key)) return nullptr;
        break;
      } else {
        if (*p == ']') {
          ++p;
          Generic done;
          done.get().emplace<Generic::Array>(std::move(stack.back().arr_items));
          stack.pop_back();
          attach(std::move(done));
          continue;
        }
        if (*p != ',') return nullptr;
        ++p;
        break;
      }
    }
    if (stack.empty()) return p;
  }
}

RFL_ALWAYS_INLINE const char* read_generic_value_inline(
    const char* p, const char* const _end, Generic& _out, const int _depth,
    DirectGenericCtx& _ctx) {
  if (p >= _end) [[unlikely]]
    return nullptr;
  const char c = *p;
  if (c == '"') {
    const char* const start = p + 1;
    const char* const sp = find_json_str_special(start, _end);
    if (sp < _end && *sp == '"') [[likely]] {
      _out.get().emplace<std::string>(start,
                                      static_cast<std::size_t>(sp - start));
      return sp + 1;
    }
    if (sp >= _end) [[unlikely]]
      return nullptr;
    auto& s = _out.get().emplace<std::string>();
    return scan_string_slow(sp, _end, start, s);
  }
  if (c == '{') {
    if (_depth >= kGenericMaxDepth) [[unlikely]] {
      return read_generic_iterative(p, _end, _out);
    }
    auto& obj = _out.get().emplace<Generic::Object>();
    return read_generic_object(p + 1, _end, obj, _depth + 1, _ctx);
  }
  if (c == '[') {
    if (_depth >= kGenericMaxDepth) [[unlikely]] {
      return read_generic_iterative(p, _end, _out);
    }
    auto& arr = _out.get().emplace<Generic::Array>();
    return read_generic_array(p + 1, _end, arr, _depth + 1, _ctx);
  }
  if (c == 't') {
    if (static_cast<std::size_t>(_end - p) >= 4 &&
        std::memcmp(p, "true", 4) == 0) {
      _out.get().emplace<bool>(true);
      return p + 4;
    }
    return nullptr;
  }
  if (c == 'f') {
    if (static_cast<std::size_t>(_end - p) >= 5 &&
        std::memcmp(p, "false", 5) == 0) {
      _out.get().emplace<bool>(false);
      return p + 5;
    }
    return nullptr;
  }
  if (c == 'n') {
    if (static_cast<std::size_t>(_end - p) >= 4 &&
        std::memcmp(p, "null", 4) == 0) {
      _out.get().emplace<std::nullopt_t>(std::nullopt);
      return p + 4;
    }
    return direct_reader_allow_inf_nan_flag()
               ? scan_generic_number(p, _end, _out)
               : nullptr;
  }
  return scan_generic_number(p, _end, _out);
}

template <class Vec>
struct StackResizeGuard {
  Vec& v;
  std::size_t base;
  StackResizeGuard(Vec& _v, const std::size_t _base) noexcept
      : v(_v), base(_base) {}
  ~StackResizeGuard() noexcept { v.resize(base); }
};

const char* read_generic_object(const char* p, const char* const _end,
                                Generic::Object& _obj, const int _depth,
                                DirectGenericCtx& _ctx) {
  p = skip_ws_fast(p, _end);
  if (p >= _end) [[unlikely]]
    return nullptr;
  if (*p == '}') return p + 1;

  const std::size_t base = _ctx.obj_stack.size();
  StackResizeGuard guard{_ctx.obj_stack, base};
  for (;;) {
    if (p >= _end || *p != '"') [[unlikely]]
      return nullptr;
    const char* const kstart = p + 1;
    const char* const ksp = find_json_str_special(kstart, _end);
    if (ksp >= _end) [[unlikely]]
      return nullptr;
    std::string kstr;
    if (*ksp == '"') [[likely]] {
      kstr.assign(kstart, static_cast<std::size_t>(ksp - kstart));
      p = ksp + 1;
    } else {
      p = scan_string_slow(ksp, _end, kstart, kstr);
      if (!p) [[unlikely]]
        return nullptr;
    }
    if (p < _end && *p == ':') [[likely]] {
      ++p;
    } else {
      p = skip_ws_fast(p, _end);
      if (p >= _end || *p != ':') [[unlikely]]
        return nullptr;
      ++p;
    }
    p = skip_ws_fast(p, _end);
    Generic val;
    p = read_generic_value_inline(p, _end, val, _depth, _ctx);
    if (!p) [[unlikely]]
      return nullptr;
    _ctx.obj_stack.emplace_back(std::move(kstr), std::move(val));

    if (p < _end && *p == ',') [[likely]] {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    p = skip_ws_fast(p, _end);
    if (p >= _end) [[unlikely]]
      return nullptr;
    if (*p == ',') {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    if (*p == '}') {
      _obj.assign_moved(
          _ctx.obj_stack.begin() + static_cast<std::ptrdiff_t>(base),
          _ctx.obj_stack.end());
      return p + 1;
    }
    return nullptr;
  }
}

const char* read_generic_array(const char* p, const char* const _end,
                               Generic::Array& _arr, const int _depth,
                               DirectGenericCtx& _ctx) {
  p = skip_ws_fast(p, _end);
  if (p >= _end) [[unlikely]]
    return nullptr;
  if (*p == ']') return p + 1;

  const std::size_t base = _ctx.arr_stack.size();
  StackResizeGuard guard{_ctx.arr_stack, base};
  for (;;) {
    Generic val;
    p = read_generic_value_inline(p, _end, val, _depth, _ctx);
    if (!p) [[unlikely]]
      return nullptr;
    _ctx.arr_stack.push_back(std::move(val));
    if (p < _end && *p == ',') [[likely]] {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    p = skip_ws_fast(p, _end);
    if (p >= _end) [[unlikely]]
      return nullptr;
    if (*p == ',') {
      p = skip_ws_fast(p + 1, _end);
      continue;
    }
    if (*p == ']') {
      const std::size_t count = _ctx.arr_stack.size() - base;
      _arr.reserve(count);
      for (std::size_t i = base; i < base + count; ++i) {
        _arr.push_back(std::move(_ctx.arr_stack[i]));
      }
      return p + 1;
    }
    return nullptr;
  }
}

thread_local bool g_direct_generic_ctx_destroyed = false;

struct DirectGenericThreadCtxHolder {
  DirectGenericCtx* ctx = nullptr;

  DirectGenericCtx* get_or_create() {
    if (!ctx) [[unlikely]] {
      auto fresh = std::make_unique<DirectGenericCtx>();
      fresh->obj_stack.reserve(256);
      fresh->arr_stack.reserve(256);
      ctx = fresh.release();
    }
    return ctx;
  }

  ~DirectGenericThreadCtxHolder() noexcept {
    g_direct_generic_ctx_destroyed = true;
    delete ctx;
    ctx = nullptr;
  }
};

DirectGenericCtx* try_thread_generic_ctx() {
  if (g_direct_generic_ctx_destroyed) [[unlikely]] {
    return nullptr;
  }
  thread_local DirectGenericThreadCtxHolder holder;
  return holder.get_or_create();
}

RFL_ALWAYS_INLINE bool try_write_generic_scalar(
    DirectJsonBuf& _buf, const Generic::VariantType& _v) {
  switch (_v.index()) {
    case 0:
      _buf.write_bool(std::get<0>(_v));
      return true;
    case 1:
      _buf.write_i64(std::get<1>(_v));
      return true;
    case 2:
      _buf.write_double(std::get<2>(_v));
      return true;
    case 3: {
      const auto& s = std::get<3>(_v);
      _buf.write_string(s.data(), s.size());
      return true;
    }
    case 6:
      _buf.write_null();
      return true;
    default:
      return false;
  }
}

RFL_COLD void write_generic_iterative(DirectJsonBuf& _buf,
                                      const Generic& _root) {
  struct Frame {
    const Generic* node;
    std::size_t idx;
  };
  std::vector<Frame> stack;
  stack.reserve(64);
  stack.push_back(Frame{&_root, 0});

  while (!stack.empty()) {
    Frame& f = stack.back();
    const auto& v = f.node->get();
    if (try_write_generic_scalar(_buf, v)) {
      stack.pop_back();
      continue;
    }
    switch (v.index()) {
      case 4: {
        const auto& obj = std::get<4>(v);
        if (f.idx == 0) _buf.put('{');
        if (f.idx < obj.size()) {
          const auto& kv = *(obj.begin() + static_cast<std::ptrdiff_t>(f.idx));
          _buf.write_key(kv.first, f.idx > 0);
          ++f.idx;
          stack.push_back(Frame{&kv.second, 0});
        } else {
          _buf.put('}');
          stack.pop_back();
        }
        break;
      }
      case 5: {
        const auto& arr = std::get<5>(v);
        if (f.idx == 0) _buf.put('[');
        if (f.idx < arr.size()) {
          if (f.idx > 0) _buf.put(',');
          const Generic* child = &arr[f.idx];
          ++f.idx;
          stack.push_back(Frame{child, 0});
        } else {
          _buf.put(']');
          stack.pop_back();
        }
        break;
      }
      default:
        RFL_THROW_OR_ABORT(std::bad_variant_access());
    }
  }
}

void write_generic_impl(DirectJsonBuf& _buf, const Generic& _val,
                        const int _depth = 0) {
  if (_depth >= kGenericMaxDepth) [[unlikely]] {
    write_generic_iterative(_buf, _val);
    return;
  }
  const auto& v = _val.get();
  if (try_write_generic_scalar(_buf, v)) return;
  switch (v.index()) {
    case 4: {  // Generic::Object
      const auto& obj = std::get<4>(v);
      _buf.put('{');
      bool comma = false;
      for (const auto& [k, elem] : obj) {
        _buf.write_key(k, comma);
        comma = true;
        write_generic_impl(_buf, elem, _depth + 1);
      }
      _buf.put('}');
      return;
    }
    case 5: {  // Generic::Array
      const auto& arr = std::get<5>(v);
      _buf.put('[');
      bool comma = false;
      for (const auto& elem : arr) {
        if (comma) _buf.put(',');
        comma = true;
        write_generic_impl(_buf, elem, _depth + 1);
      }
      _buf.put(']');
      return;
    }
    default:
      RFL_THROW_OR_ABORT(std::bad_variant_access());
  }
}

struct DirectGenericScopeGuard {
  DirectGenericCtx& ctx;
  std::size_t obj_base;
  std::size_t arr_base;
  ~DirectGenericScopeGuard() noexcept {
    ctx.obj_stack.resize(obj_base);
    ctx.arr_stack.resize(arr_base);
    if (obj_base == 0 && ctx.obj_stack.capacity() > 4096) [[unlikely]] {
      std::vector<std::pair<std::string, Generic>>{}.swap(ctx.obj_stack);
    }
    if (arr_base == 0 && ctx.arr_stack.capacity() > 4096) [[unlikely]] {
      std::vector<Generic>{}.swap(ctx.arr_stack);
    }
  }
};

}  // namespace

const char* stream_read_generic_value(const char* _p, const char* _end,
                                      Generic& _out, const int _depth) {
  std::optional<DirectGenericCtx> local_ctx;
  DirectGenericCtx* ctx_ptr = try_thread_generic_ctx();
  if (!ctx_ptr) [[unlikely]] {
    ctx_ptr = &local_ctx.emplace();
  }
  DirectGenericCtx& ctx = *ctx_ptr;
  DirectGenericScopeGuard guard{ctx, ctx.obj_stack.size(),
                                ctx.arr_stack.size()};
  _p = skip_ws_fast(_p, _end);
  return read_generic_value_inline(_p, _end, _out, _depth, ctx);
}

namespace {

bool try_read_generic_direct_impl(const std::string_view _json_str,
                                  Generic& _out, const bool _strict_inf_nan) {
  DirectRootStateGuard root_guard(_strict_inf_nan);
  const char* const end = _json_str.data() + _json_str.size();
  const char* p = stream_read_generic_value(_json_str.data(), end, _out, 0);
  if (!p) [[unlikely]] {
    return false;
  }
  p = skip_ws_fast(p, end);
  return p == end;
}

}  // namespace

bool try_read_generic_direct(const std::string_view _json_str, Generic& _out) {
  return try_read_generic_direct_impl(_json_str, _out,
                                      /*_strict_inf_nan=*/true);
}

Result<Generic> read_generic_direct_result(const std::string_view _json_str,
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
  Generic out;
  if (try_read_generic_direct_impl(sv, out, /*_strict_inf_nan=*/false))
      [[likely]] {
    return Result<Generic>(std::move(out));
  }
  if (!validate_json_syntax_cold(sv, err_msg, _flag & allow_inf_and_nan)) {
    return error(std::move(err_msg));
  }
  return error("Could not parse document: invalid JSON value");
}

void write_generic_into_buf(DirectJsonBuf& _buf, const Generic& _val) {
  write_generic_impl(_buf, _val);
}

std::string write_generic_direct_str(const Generic& _val) {
  DirectJsonBuf buf;
  write_generic_impl(buf, _val);
  return buf.to_string();
}

std::string write_generic_direct_flags_str(const Generic& _val,
                                           const WriteFlag _flag) {
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_generic_impl(buf, _val);
  return buf.finish_flags_str(_flag);
}

void write_generic_direct_into(const Generic& _val, std::string& _out) {
  DirectJsonBuf buf;
  const auto val_addr = reinterpret_cast<std::uintptr_t>(std::addressof(_val));
  const auto out_addr = reinterpret_cast<std::uintptr_t>(std::addressof(_out));
  const bool may_alias =
      out_addr >= val_addr && out_addr < val_addr + sizeof(Generic);
  const bool direct = _out.capacity() >= sizeof(buf.stack_) && !may_alias;
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
  if (direct && _out.size() < _out.capacity()) {
    const std::size_t out_cap = _out.capacity();
    _out.clear();
    bool in_place = false;
#if RFL_HAS_EXCEPTIONS
    std::exception_ptr ex;
#endif
    _out.resize_and_overwrite(
        out_cap,
        [&](char* const _dst, const std::size_t _cap) noexcept -> std::size_t {
#if RFL_HAS_EXCEPTIONS
          try {
#endif
            buf.bind_raw_output(_dst, _cap);
            write_generic_impl(buf, _val);
            if (buf.raw_out_) [[likely]] {
              buf.raw_out_ = false;
              in_place = true;
              return buf.size();
            }
            return 0U;
#if RFL_HAS_EXCEPTIONS
          } catch (...) {
            buf.raw_out_ = false;
            ex = std::current_exception();
            return 0U;
          }
#endif
        });
#if RFL_HAS_EXCEPTIONS
    if (ex) [[unlikely]] {
      std::rethrow_exception(ex);
    }
#endif
    if (!in_place) [[unlikely]] {
      buf.to_string_into(_out);
    }
    return;
  }
#endif
  if (direct) {
    buf.bind_output(_out);
  }
  write_generic_impl(buf, _val);
  if (direct) {
    buf.finish_into();
  } else {
    buf.to_string_into(_out);
  }
}

void write_generic_direct_flags_into(const Generic& _val, std::string& _out,
                                     const WriteFlag _flag) {
  if (_flag == 0U) [[likely]] {
    write_generic_direct_into(_val, _out);
    return;
  }
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_generic_impl(buf, _val);
  buf.finish_flags_into(_flag, _out);
}

void write_generic_direct_stream(const Generic& _val, std::ostream& _stream) {
  DirectJsonBuf buf;
  write_generic_impl(buf, _val);
  buf.write_to_ostream(_stream);
}

void write_generic_direct_flags_stream(const Generic& _val,
                                       std::ostream& _stream,
                                       const WriteFlag _flag) {
  if (_flag == 0U) [[likely]] {
    write_generic_direct_stream(_val, _stream);
    return;
  }
  DirectJsonBuf buf;
  buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
  write_generic_impl(buf, _val);
  buf.finish_flags_stream(_stream, _flag);
}

}  // namespace rfl::json::internal
