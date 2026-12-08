/*

MIT License

Copyright (c) 2023-2024 Code17 GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "rfl/json/internal/table_vm.hpp"

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "rfl/thirdparty/yyjson.h"
#endif

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "rfl/internal/always_inline.hpp"
#include "rfl/internal/cold.hpp"
#include "rfl/internal/noinline.hpp"
#include "rfl/json/Writer.hpp"
#include "rfl/parsing/to_single_error_message.hpp"
#include "rfl/parsing/wrap_error.hpp"

namespace rfl::json::internal {

namespace {

constexpr std::uint32_t kVmMaxDepth = 512;
constexpr std::size_t kSmallStackPoolBytes = 8192;
constexpr std::size_t kMedStackPoolBytes = 32768;

static_assert(static_cast<std::uint8_t>(FieldKind::OptString) -
                  static_cast<std::uint8_t>(FieldKind::OptBool) ==
              static_cast<std::uint8_t>(FieldKind::String) -
                  static_cast<std::uint8_t>(FieldKind::Bool));

constexpr bool is_scalar_kind(const FieldKind _k) noexcept {
  return _k >= FieldKind::Bool && _k <= FieldKind::String;
}

constexpr bool is_opt_kind(const FieldKind _k) noexcept {
  return _k >= FieldKind::OptBool && _k <= FieldKind::OptString;
}

constexpr bool is_vec_kind(const FieldKind _k) noexcept {
  return _k >= FieldKind::VecBool && _k <= FieldKind::VecString;
}

constexpr bool is_map_kind(const FieldKind _k) noexcept {
  return _k >= FieldKind::MapStrStr && _k <= FieldKind::MapStrVecI64;
}

template <class Fn>
RFL_ALWAYS_INLINE decltype(auto) dispatch_scalar_kind(const FieldKind _k,
                                                      Fn&& _fn) {
  switch (_k) {
    case FieldKind::Bool: return _fn(static_cast<bool*>(nullptr));
    case FieldKind::I8: return _fn(static_cast<std::int8_t*>(nullptr));
    case FieldKind::I16: return _fn(static_cast<std::int16_t*>(nullptr));
    case FieldKind::I32: return _fn(static_cast<std::int32_t*>(nullptr));
    case FieldKind::I64: return _fn(static_cast<std::int64_t*>(nullptr));
    case FieldKind::U8: return _fn(static_cast<std::uint8_t*>(nullptr));
    case FieldKind::U16: return _fn(static_cast<std::uint16_t*>(nullptr));
    case FieldKind::U32: return _fn(static_cast<std::uint32_t*>(nullptr));
    case FieldKind::U64: return _fn(static_cast<std::uint64_t*>(nullptr));
    case FieldKind::F32: return _fn(static_cast<float*>(nullptr));
    case FieldKind::F64: return _fn(static_cast<double*>(nullptr));
    default: return _fn(static_cast<std::string*>(nullptr));
  }
}

template <class Fn>
RFL_ALWAYS_INLINE decltype(auto) dispatch_opt_kind(const FieldKind _k,
                                                   Fn&& _fn) {
  const auto scalar = static_cast<FieldKind>(
      static_cast<std::uint8_t>(_k) -
      static_cast<std::uint8_t>(FieldKind::OptBool) +
      static_cast<std::uint8_t>(FieldKind::Bool));
  return dispatch_scalar_kind(scalar, std::forward<Fn>(_fn));
}

template <class Fn>
RFL_ALWAYS_INLINE decltype(auto) dispatch_vec_kind(const FieldKind _k,
                                                   Fn&& _fn) {
  switch (_k) {
    case FieldKind::VecBool: return _fn(static_cast<bool*>(nullptr));
    case FieldKind::VecI32: return _fn(static_cast<std::int32_t*>(nullptr));
    case FieldKind::VecI64: return _fn(static_cast<std::int64_t*>(nullptr));
    case FieldKind::VecU32: return _fn(static_cast<std::uint32_t*>(nullptr));
    case FieldKind::VecU64: return _fn(static_cast<std::uint64_t*>(nullptr));
    case FieldKind::VecF32: return _fn(static_cast<float*>(nullptr));
    case FieldKind::VecF64: return _fn(static_cast<double*>(nullptr));
    default: return _fn(static_cast<std::string*>(nullptr));
  }
}

template <class Fn>
RFL_ALWAYS_INLINE decltype(auto) dispatch_map_kind(const FieldKind _k,
                                                   Fn&& _fn) {
  switch (_k) {
    case FieldKind::MapStrStr: return _fn(static_cast<std::string*>(nullptr));
    case FieldKind::MapStrI32: return _fn(static_cast<std::int32_t*>(nullptr));
    case FieldKind::MapStrI64: return _fn(static_cast<std::int64_t*>(nullptr));
    case FieldKind::MapStrF64: return _fn(static_cast<double*>(nullptr));
    default: return _fn(static_cast<std::vector<std::int64_t>*>(nullptr));
  }
}

template <class Fn>
struct ScopeGuard {
  Fn fn;
  bool active = true;
  ~ScopeGuard() noexcept {
    if (active) fn();
  }
};

struct AlignedTempBuf {
  alignas(16) unsigned char stack_[512];
  void* ptr = nullptr;
  std::size_t align_ = 0;
  bool heap_ = false;

  AlignedTempBuf(const std::uint32_t _size, const std::uint32_t _align) {
    const std::size_t sz = _size ? static_cast<std::size_t>(_size) : 1;
    align_ = _align ? static_cast<std::size_t>(_align) : 1;
    if (sz <= sizeof(stack_) && align_ <= alignof(decltype(stack_))) {
      ptr = stack_;
    } else {
      ptr = ::operator new(sz, std::align_val_t{align_});
      heap_ = true;
    }
  }

  ~AlignedTempBuf() noexcept {
    if (heap_) ::operator delete(ptr, std::align_val_t{align_});
  }

  AlignedTempBuf(const AlignedTempBuf&) = delete;
  AlignedTempBuf& operator=(const AlignedTempBuf&) = delete;
};

struct FieldStateBuf {
  std::uint8_t stack_[256];
  std::unique_ptr<std::uint8_t[]> heap_;
  std::uint8_t* data = stack_;

  explicit FieldStateBuf(const std::uint32_t _nf) {
    if (_nf <= 16) [[likely]] {
      const std::uint64_t zeros[2]{0, 0};
      std::memcpy(stack_, zeros, sizeof(zeros));
    } else if (_nf <= sizeof(stack_)) [[likely]] {
      std::memset(stack_, 0, _nf);
    } else {
      heap_ = std::make_unique<std::uint8_t[]>(_nf);
      data = heap_.get();
      std::memset(data, 0, _nf);
    }
  }
};

struct ErrorSink {
  bool fail_fast = false;
  std::optional<Error> first;
  std::vector<Error> all;

  RFL_ALWAYS_INLINE bool should_stop() const noexcept {
    return fail_fast && first.has_value();
  }

  RFL_ALWAYS_INLINE bool has_errors() const noexcept {
    return first.has_value() || !all.empty();
  }

  RFL_COLD void push(Error _err) {
    if (fail_fast) {
      if (!first.has_value()) first.emplace(std::move(_err));
      return;
    }
    if (all.empty()) {
      if (!first.has_value()) {
        first.emplace(std::move(_err));
        return;
      }
      all.reserve(4);
      all.emplace_back(std::move(*first));
      first.reset();
    }
    all.emplace_back(std::move(_err));
  }

  std::optional<Error> finalize() {
    return !all.empty() ? std::optional<Error>(parsing::to_single_error(std::move(all)))
                        : std::move(first);
  }
};

struct LazyErrorSink {
  ErrorSink* ptr = nullptr;
  bool fail_fast = false;

  explicit LazyErrorSink(const bool _fail_fast) noexcept
      : fail_fast(_fail_fast) {}
  ~LazyErrorSink() noexcept {
    if (ptr) [[unlikely]] delete ptr;
  }

  LazyErrorSink(const LazyErrorSink&) = delete;
  LazyErrorSink& operator=(const LazyErrorSink&) = delete;

  RFL_ALWAYS_INLINE bool has_errors() const noexcept { return ptr != nullptr; }
  RFL_ALWAYS_INLINE bool should_stop() const noexcept {
    return ptr != nullptr && fail_fast;
  }

  RFL_COLD void push(Error _err) {
    if (!ptr) ptr = new ErrorSink{fail_fast, std::nullopt, {}};
    ptr->push(std::move(_err));
  }

  RFL_COLD RFL_NOINLINE void push_field_msg(const JsonFieldDesc& _fld,
                                            const char* _msg) {
    push(parsing::wrap_field_error(
        std::string_view(_fld.name_data, _fld.name_len), Error(_msg)));
  }

  RFL_COLD RFL_NOINLINE void push_field_taken_err(
      const JsonFieldDesc& _fld, std::optional<Error>& _err_out) {
    Error e = std::move(*_err_out);
    _err_out.reset();
    push(parsing::wrap_field_error(
        std::string_view(_fld.name_data, _fld.name_len), std::move(e)));
  }

  RFL_COLD RFL_NOINLINE void finalize_into(std::optional<Error>& _out) {
    if (ptr) _out = ptr->finalize();
  }
};

RFL_COLD bool fail_msg(std::optional<Error>& _err_out, const char* _msg) {
  _err_out.emplace(_msg);
  return false;
}

RFL_COLD bool fail_err(std::optional<Error>& _err_out, Error _err) {
  _err_out.emplace(std::move(_err));
  return false;
}

RFL_COLD Error take_err(std::optional<Error>& _err_out) {
  Error e = std::move(*_err_out);
  _err_out.reset();
  return e;
}

RFL_COLD Error make_missing_field_error(const std::string_view _name) {
  std::string msg;
  msg.reserve(26 + _name.size());
  msg += "Field named '";
  msg += _name;
  msg += "' not found.";
  return parsing::make_nested_error(std::string(_name), std::move(msg));
}

RFL_COLD Error make_unused_field_error(const std::string_view _name,
                                       const bool _default_mode) {
  std::string msg;
  msg.reserve((_default_mode ? 115 : 24) + _name.size());
  msg += "Value named '";
  msg += _name;
  msg += _default_mode
             ? "' not used. Remove the rfl::NoExtraFields processor or add "
               "rfl::ExtraFields to avoid this error message."
             : "' not used.";
  return parsing::make_nested_error(std::string(_name), std::move(msg));
}

RFL_COLD Error make_too_many_fields_error(const std::uint32_t _size) {
  return Error("Expected a maximum of " + std::to_string(_size) +
               " fields, but got at least one more.");
}

// ---------------------------------------------------------------------------
// Field lookup & scalar parsing
// ---------------------------------------------------------------------------

RFL_ALWAYS_INLINE bool str_eq_same_len(const char* _a, const char* _b,
                                       const std::size_t _n) noexcept {
  if (_n - std::size_t{4} <= std::size_t{4}) [[likely]] {
    std::uint32_t a0, b0, a1, b1;
    std::memcpy(&a0, _a, 4);
    std::memcpy(&b0, _b, 4);
    std::memcpy(&a1, _a + _n - 4, 4);
    std::memcpy(&b1, _b + _n - 4, 4);
    return ((a0 ^ b0) | (a1 ^ b1)) == 0;
  }
  if (_n > 8) {
    if (_n <= 16) {
      std::uint64_t a0, b0, a1, b1;
      std::memcpy(&a0, _a, 8);
      std::memcpy(&b0, _b, 8);
      std::memcpy(&a1, _a + _n - 8, 8);
      std::memcpy(&b1, _b + _n - 8, 8);
      return ((a0 ^ b0) | (a1 ^ b1)) == 0;
    }
    return std::memcmp(_a, _b, _n) == 0;
  }
  if (_n == 0) return true;
  return _a[0] == _b[0] && _a[_n >> 1] == _b[_n >> 1] && _a[_n - 1] == _b[_n - 1];
}

RFL_NOINLINE std::uint32_t find_field_index_miss(
    const JsonFieldDesc* _fields, const std::uint32_t* _sorted,
    const std::uint32_t _nf, const std::int32_t _pos_extra, const char* _ks,
    const std::size_t _kl, std::uint32_t& _cursor) noexcept {
  if (_nf <= 8 || _sorted == nullptr) {
    for (std::uint32_t i = 0; i < _nf; ++i) {
      if (static_cast<std::int32_t>(i) == _pos_extra) continue;
      const JsonFieldDesc& cf = _fields[i];
      if (static_cast<std::size_t>(cf.name_len) == _kl &&
          str_eq_same_len(cf.name_data, _ks, _kl)) {
        _cursor = i + 1;
        return i;
      }
    }
    return _nf;
  }
  std::uint32_t lo = 0;
  std::uint32_t hi = _nf;
  while (lo < hi) {
    const std::uint32_t mid = lo + ((hi - lo) >> 1);
    const std::uint32_t cand = _sorted[mid];
    const JsonFieldDesc& cf = _fields[cand];
    const std::size_t fl = static_cast<std::size_t>(cf.name_len);
    const int cmp = (fl != _kl)
                        ? ((fl < _kl) ? -1 : 1)
                        : std::memcmp(cf.name_data, _ks, _kl);
    if (cmp < 0) {
      lo = mid + 1;
    } else if (cmp > 0) {
      hi = mid;
    } else {
      if (static_cast<std::int32_t>(cand) == _pos_extra) return _nf;
      _cursor = cand + 1;
      return cand;
    }
  }
  return _nf;
}

RFL_ALWAYS_INLINE std::uint32_t find_field_index_no_extra(
    const JsonFieldDesc* _fields, const std::uint32_t* _sorted,
    const std::uint32_t _nf, const char* _ks, const std::size_t _kl,
    std::uint32_t& _cursor) noexcept {
  if (_cursor < _nf) [[likely]] {
    const JsonFieldDesc& cf = _fields[_cursor];
    if (static_cast<std::size_t>(cf.name_len) == _kl &&
        str_eq_same_len(cf.name_data, _ks, _kl)) [[likely]] {
      return _cursor++;
    }
  }
  return find_field_index_miss(_fields, _sorted, _nf, -1, _ks, _kl, _cursor);
}

RFL_ALWAYS_INLINE std::uint32_t find_field_index(
    const JsonFieldDesc* _fields, const std::uint32_t* _sorted,
    const std::uint32_t _nf, const std::int32_t _pos_extra,
    const char* _ks, const std::size_t _kl,
    std::uint32_t& _cursor) noexcept {
  if (_cursor < _nf && static_cast<std::int32_t>(_cursor) != _pos_extra)
      [[likely]] {
    const JsonFieldDesc& cf = _fields[_cursor];
    if (static_cast<std::size_t>(cf.name_len) == _kl &&
        str_eq_same_len(cf.name_data, _ks, _kl)) [[likely]] {
      return _cursor++;
    }
  }
  return find_field_index_miss(_fields, _sorted, _nf, _pos_extra, _ks, _kl,
                               _cursor);
}

template <class T>
RFL_ALWAYS_INLINE const char* parse_scalar(yyjson_val* _v, T& _out) noexcept {
  if constexpr (std::is_same_v<T, bool>) {
    if (!yyjson_is_bool(_v)) [[unlikely]] return "Could not cast to boolean.";
    _out = yyjson_get_bool(_v);
    return nullptr;
  } else if constexpr (std::is_floating_point_v<T>) {
    if (!yyjson_is_num(_v)) [[unlikely]] return "Could not cast to double.";
    _out = static_cast<T>(yyjson_get_num(_v));
    return nullptr;
  } else if constexpr (std::is_unsigned_v<T>) {
    if (!yyjson_is_uint(_v)) [[unlikely]] return "Could not cast to uint.";
    const std::uint64_t u = yyjson_get_uint(_v);
    if (u > static_cast<std::uint64_t>(std::numeric_limits<T>::max())) [[unlikely]] {
      return "Integer is out of range for the target type.";
    }
    _out = static_cast<T>(u);
    return nullptr;
  } else {
    if (yyjson_is_uint(_v)) {
      const std::uint64_t u = yyjson_get_uint(_v);
      if (u > static_cast<std::uint64_t>(std::numeric_limits<T>::max())) [[unlikely]] {
        return "Integer is out of range for the target type.";
      }
      _out = static_cast<T>(u);
      return nullptr;
    }
    if (!yyjson_is_sint(_v)) [[unlikely]] return "Could not cast to int.";
    const std::int64_t x = yyjson_get_sint(_v);
    if (x < static_cast<std::int64_t>(std::numeric_limits<T>::min()) ||
        x > static_cast<std::int64_t>(std::numeric_limits<T>::max())) [[unlikely]] {
      return "Integer is out of range for the target type.";
    }
    _out = static_cast<T>(x);
    return nullptr;
  }
}

// ---------------------------------------------------------------------------
// Subobject destruction & builtin optional lifecycle helpers
// ---------------------------------------------------------------------------

template <class T>
RFL_ALWAYS_INLINE void destroy_at_ptr(void* _p) noexcept {
  std::destroy_at(std::launder(reinterpret_cast<T*>(_p)));
}

void destroy_constructed_struct(void* _dst,
                                const JsonStructDesc* _desc) noexcept;

void destroy_field(void* _fdst, const JsonFieldDesc& _fld) noexcept {
  const FieldKind k = _fld.kind;
  if (is_scalar_kind(k)) {
    if (k == FieldKind::String) destroy_at_ptr<std::string>(_fdst);
    return;
  }
  if (is_opt_kind(k)) {
    if (k == FieldKind::OptString) destroy_at_ptr<std::optional<std::string>>(_fdst);
    return;
  }
  if (is_vec_kind(k)) {
    dispatch_vec_kind(k, [_fdst]<class E>(E*) noexcept {
      destroy_at_ptr<std::vector<E>>(_fdst);
    });
    return;
  }
  if (is_map_kind(k)) {
    dispatch_map_kind(k, [_fdst]<class V>(V*) noexcept {
      destroy_at_ptr<std::map<std::string, V>>(_fdst);
    });
    return;
  }
  switch (k) {
    case FieldKind::NestedStruct:
      destroy_constructed_struct(_fdst,
                                 static_cast<const JsonStructDesc*>(_fld.extra));
      return;
    case FieldKind::VecNestedStruct:
      static_cast<const JsonVecStructOps*>(_fld.extra)->destroy(_fdst);
      return;
    case FieldKind::MapStrNestedStruct:
      static_cast<const JsonMapStructOps*>(_fld.extra)->destroy(_fdst);
      return;
    case FieldKind::Fallback:
      if (const auto* ops = static_cast<const JsonFallbackOps*>(_fld.extra);
          ops && ops->destroy) {
        ops->destroy(_fdst);
      }
      return;
    default:
      return;
  }
}

void destroy_constructed_struct(void* _dst,
                                const JsonStructDesc* _desc) noexcept {
  if (!_desc || !_desc->has_non_trivial_dtor) return;
  if (_desc->destroy_struct) {
    _desc->destroy_struct(_dst);
    return;
  }
  char* const base = static_cast<char*>(_dst);
  for (std::uint32_t i = _desc->num_fields; i-- > 0;) {
    destroy_field(base + _desc->fields[i].offset, _desc->fields[i]);
  }
}

void destroy_partial_fields(const JsonStructDesc* _desc, char* const _base,
                            const std::uint8_t* const _state) noexcept {
  if (!_desc->has_non_trivial_dtor) return;
  for (std::uint32_t i = _desc->num_fields; i-- > 0;) {
    if (_state[i] == 2) {
      destroy_field(_base + _desc->fields[i].offset, _desc->fields[i]);
    }
  }
}

RFL_COLD void destroy_partial_fields_mask(
    const JsonStructDesc* _desc, char* const _base, std::uint64_t _set_mask,
    const std::uint8_t _extra_slot) noexcept {
  if (!_desc->has_non_trivial_dtor) return;
  if (_extra_slot == 2 && _desc->pos_extra_fields >= 0) {
    _set_mask |= (std::uint64_t{1}
                  << static_cast<std::uint32_t>(_desc->pos_extra_fields));
  }
  while (_set_mask != 0) {
    const std::uint32_t i =
        63u - static_cast<std::uint32_t>(std::countl_zero(_set_mask));
    _set_mask &= ~(std::uint64_t{1} << i);
    destroy_field(_base + _desc->fields[i].offset, _desc->fields[i]);
  }
}

template <bool _uninit>
struct UninitMaskGuard {
  constexpr void disarm() noexcept {}
};

template <>
struct UninitMaskGuard<true> {
  const JsonStructDesc* desc;
  char* base;
  std::uint64_t* set_mask;
  std::uint8_t* extra_slot;
  bool active;

  ~UninitMaskGuard() noexcept {
    if (active) [[unlikely]] {
      destroy_partial_fields_mask(desc, base, *set_mask, *extra_slot);
    }
  }

  RFL_ALWAYS_INLINE void disarm() noexcept { active = false; }
};

void default_construct_builtin_opt(void* _fdst, const FieldKind _kind) noexcept {
  if (!is_opt_kind(_kind)) return;
  dispatch_opt_kind(_kind, [_fdst]<class T>(T*) noexcept {
    ::new (_fdst) std::optional<T>();
  });
}

void reset_builtin_opt(void* _fdst, const FieldKind _kind) noexcept {
  if (!is_opt_kind(_kind)) return;
  dispatch_opt_kind(_kind, [_fdst]<class T>(T*) noexcept {
    auto* p = std::launder(reinterpret_cast<std::optional<T>*>(_fdst));
    if (p->has_value()) p->reset();
  });
}

bool builtin_opt_has_value(const void* _fdst, const FieldKind _kind) noexcept {
  if (!is_opt_kind(_kind)) return false;
  return dispatch_opt_kind(_kind, [_fdst]<class T>(T*) noexcept {
    return std::launder(reinterpret_cast<const std::optional<T>*>(_fdst))
        ->has_value();
  });
}

void analyze_default_elem_layout(const JsonStructDesc* _sub,
                                 const void* _sample_elem,
                                 const std::uint32_t _proc_flags,
                                 std::uint64_t& _req_mask,
                                 bool& _need_reset_opt) noexcept {
  const bool all_req = (_proc_flags & VmProcFlag::kAllRequired) != 0;
  const std::uint32_t nf = _sub->num_fields;
  const char* const base = static_cast<const char*>(_sample_elem);
  std::uint64_t rmask = 0;
  bool need_reset = false;
  for (std::uint32_t i = 0; i < nf; ++i) {
    const JsonFieldDesc& fld = _sub->fields[i];
    const bool is_extra = (fld.flags & VmFieldFlag::kExtraFields) != 0;
    const bool is_default_val = (fld.flags & VmFieldFlag::kDefaultVal) != 0;
    const bool is_optional = (fld.flags & VmFieldFlag::kOptional) != 0;
    const bool is_req =
        !is_default_val && !is_extra && (all_req || !is_optional);
    if (is_req) {
      rmask |= (std::uint64_t{1} << i);
    } else if (is_optional && !is_extra && !is_default_val &&
               builtin_opt_has_value(base + fld.offset, fld.kind)) {
      need_reset = true;
    }
    if (fld.kind == FieldKind::NestedStruct) {
      const auto* nested = static_cast<const JsonStructDesc*>(fld.extra);
      if (nested && nested->num_fields <= 64) {
        std::uint64_t nested_req = 0;
        bool nested_reset = false;
        analyze_default_elem_layout(nested, base + fld.offset, _proc_flags,
                                    nested_req, nested_reset);
        if (nested_reset) need_reset = true;
      } else {
        need_reset = true;
      }
    }
  }
  _req_mask = rmask;
  _need_reset_opt = need_reset;
}

// ---------------------------------------------------------------------------
// Compiled JSON Reader VM
// ---------------------------------------------------------------------------

template <bool _uninit>
bool read_struct_impl(yyjson_val* _root, void* _dst,
                      const JsonStructDesc* _desc, std::uint32_t _proc_flags,
                      bool _check_required, std::uint32_t _depth,
                      bool _reset_missing_opt, std::optional<Error>& _err_out,
                      bool _use_req_mask = false,
                      std::uint64_t _req_mask = 0);

RFL_NOINLINE bool read_vec_inplace_fast(
    yyjson_val* _arr, char* _elem_base, const JsonStructDesc* _sub,
    std::uint32_t _proc_flags, std::uint32_t _depth, std::uint64_t _req_mask,
    std::optional<Error>& _err_out);

template <class T, bool _uninit>
RFL_ALWAYS_INLINE const char* read_scalar_fast(yyjson_val* _val,
                                               void* _fdst) {
  if constexpr (std::is_same_v<T, std::string>) {
    const char* s = yyjson_get_str(_val);
    if (!s) [[unlikely]] return "Could not cast to string.";
    const std::size_t len = yyjson_get_len(_val);
    if constexpr (_uninit) {
      ::new (_fdst) std::string(s, len);
    } else {
      std::launder(reinterpret_cast<std::string*>(_fdst))->assign(s, len);
    }
  } else {
    T x{};
    if (const char* e = parse_scalar(_val, x)) [[unlikely]] return e;
    std::memcpy(_fdst, &x, sizeof(x));
  }
  return nullptr;
}

RFL_COLD RFL_NOINLINE void assign_str_cold(std::string& _dst, const char* _s,
                                           const std::size_t _len) {
  _dst.assign(_s, _len);
}

template <class T, bool _uninit>
RFL_ALWAYS_INLINE const char* read_opt_fast(yyjson_val* _val, void* _fdst) {
  using OptT = std::optional<T>;
  if (yyjson_is_null(_val)) {
    if constexpr (_uninit) {
      ::new (_fdst) OptT();
    } else if (auto* p = std::launder(reinterpret_cast<OptT*>(_fdst));
               p->has_value()) [[unlikely]] {
      p->reset();
    }
    return nullptr;
  }
  if constexpr (std::is_same_v<T, std::string>) {
    const char* s = yyjson_get_str(_val);
    if (!s) [[unlikely]] return "Could not cast to string.";
    const std::size_t len = yyjson_get_len(_val);
    if constexpr (_uninit) {
      ::new (_fdst) OptT(std::in_place, s, len);
    } else if (auto* p = std::launder(reinterpret_cast<OptT*>(_fdst));
               !p->has_value()) [[likely]] {
      p->emplace(s, len);
    } else [[unlikely]] {
      assign_str_cold(p->value(), s, len);
    }
  } else {
    T x{};
    if (const char* e = parse_scalar(_val, x)) [[unlikely]] return e;
    if constexpr (_uninit) {
      ::new (_fdst) OptT(x);
    } else {
      std::launder(reinterpret_cast<OptT*>(_fdst))->emplace(x);
    }
  }
  return nullptr;
}

template <class ElemT>
bool read_vec_into(yyjson_val* _val, std::vector<ElemT>& _vec,
                   std::optional<Error>& _err_out) {
  if (!yyjson_is_arr(_val)) [[unlikely]] {
    return fail_msg(_err_out, "Could not cast to array!");
  }
  const std::size_t n = yyjson_arr_size(_val);
  if (n == 0) return true;
  std::size_t idx = 0, max = 0;
  yyjson_val* elem = nullptr;
  if constexpr (std::is_same_v<ElemT, bool>) {
    _vec.reserve(n);
    yyjson_arr_foreach(_val, idx, max, elem) {
      if (!yyjson_is_bool(elem)) [[unlikely]] {
        return fail_err(
            _err_out,
            parsing::wrap_error("", idx, Error("Could not cast to boolean.")));
      }
      _vec.push_back(yyjson_get_bool(elem));
    }
  } else if constexpr (std::is_same_v<ElemT, std::string>) {
    _vec.reserve(n);
    yyjson_arr_foreach(_val, idx, max, elem) {
      const char* s = yyjson_get_str(elem);
      if (!s) [[unlikely]] {
        return fail_err(
            _err_out,
            parsing::wrap_error("", idx, Error("Could not cast to string.")));
      }
      _vec.emplace_back(s, yyjson_get_len(elem));
    }
  } else {
    _vec.resize(n);
    ElemT* const out = _vec.data();
    yyjson_arr_foreach(_val, idx, max, elem) {
      if (const char* em = parse_scalar(elem, out[idx])) [[unlikely]] {
        return fail_err(_err_out, parsing::wrap_error("", idx, Error(em)));
      }
    }
  }
  return true;
}

template <class ContainerT, bool _uninit, class FillFn>
bool read_container_inplace(void* _fdst, bool& _is_set, FillFn&& _fill) {
  if constexpr (_uninit) {
    auto* p = ::new (_fdst) ContainerT();
    ScopeGuard g{[p]() noexcept { std::destroy_at(p); }};
    if (!_fill(*p)) [[unlikely]] return false;
    g.active = false;
  } else {
    auto* p = std::launder(reinterpret_cast<ContainerT*>(_fdst));
    p->clear();
    if (!_fill(*p)) [[unlikely]] return false;
  }
  _is_set = true;
  return true;
}

template <class ValT, bool _uninit>
bool read_map_field(yyjson_val* _val, void* _fdst, bool& _is_set,
                    std::optional<Error>& _err_out) {
  if (!yyjson_is_obj(_val)) [[unlikely]] {
    return fail_msg(_err_out, "Could not cast to object!");
  }
  using MapT = std::map<std::string, ValT>;
  return read_container_inplace<MapT, _uninit>(
      _fdst, _is_set, [_val, &_err_out](MapT& _mp) -> bool {
        std::vector<Error> map_errors;
        std::size_t idx = 0, max = 0;
        yyjson_val* k = nullptr;
        yyjson_val* v = nullptr;
        yyjson_obj_foreach(_val, idx, max, k, v) {
          const char* const ks = yyjson_get_str(k);
          const std::size_t kl = yyjson_get_len(k);
          const std::string_view ksv(ks, kl);
          if constexpr (std::is_same_v<ValT, std::string>) {
            const char* const vs = yyjson_get_str(v);
            if (!vs) [[unlikely]] {
              map_errors.emplace_back(
                  parsing::wrap_field_error(ksv, Error("Could not cast to string.")));
              continue;
            }
            _mp.emplace_hint(_mp.end(), std::piecewise_construct,
                             std::forward_as_tuple(ks, kl),
                             std::forward_as_tuple(vs, yyjson_get_len(v)));
          } else if constexpr (std::is_same_v<ValT, std::vector<std::int64_t>>) {
            if (!yyjson_is_arr(v)) [[unlikely]] {
              map_errors.emplace_back(
                  parsing::wrap_field_error(ksv, Error("Could not cast to array!")));
              continue;
            }
            const std::size_t before = _mp.size();
            auto it = _mp.emplace_hint(_mp.end(), std::piecewise_construct,
                                       std::forward_as_tuple(ks, kl),
                                       std::forward_as_tuple());
            if (_mp.size() != before) [[likely]] {
              if (!read_vec_into(v, it->second, _err_out)) [[unlikely]] {
                map_errors.emplace_back(
                    parsing::wrap_field_error(ksv, take_err(_err_out)));
              }
            } else {
              std::vector<std::int64_t> dup_tmp;
              if (!read_vec_into(v, dup_tmp, _err_out)) [[unlikely]] {
                map_errors.emplace_back(
                    parsing::wrap_field_error(ksv, take_err(_err_out)));
              }
            }
          } else {
            ValT x{};
            if (const char* em = parse_scalar(v, x)) [[unlikely]] {
              map_errors.emplace_back(parsing::wrap_field_error(ksv, Error(em)));
              continue;
            }
            _mp.emplace_hint(_mp.end(), std::piecewise_construct,
                             std::forward_as_tuple(ks, kl),
                             std::forward_as_tuple(x));
          }
        }
        if (!map_errors.empty()) [[unlikely]] {
          return fail_err(_err_out,
                          parsing::to_single_error(std::move(map_errors)));
        }
        return true;
      });
}

template <bool _uninit>
bool read_vec_nested_struct(yyjson_val* _val, void* _fdst,
                            const JsonVecStructOps* _ops,
                            const std::uint32_t _proc_flags,
                            const std::uint32_t _depth, bool& _is_set,
                            std::optional<Error>& _err_out) {
  if (!yyjson_is_arr(_val)) [[unlikely]] {
    return fail_msg(_err_out, "Could not cast to array!");
  }
  const JsonStructDesc* sub = _ops->get_desc();
  const std::size_t n = yyjson_arr_size(_val);
  const bool use_inplace = (_ops->resize_default != nullptr) &&
                           ((_proc_flags & VmProcFlag::kDefaultIfMissing) == 0);
  auto fill = [&]() -> bool {
    if (n == 0) {
      if constexpr (!_uninit) _ops->clear_and_reserve(_fdst, 0);
      return true;
    }
    std::size_t idx = 0, max = 0;
    yyjson_val* elem = nullptr;
    if (use_inplace) [[likely]] {
      char* const elem_base = static_cast<char*>(_ops->resize_default(_fdst, n));
      const std::size_t stride = static_cast<std::size_t>(sub->struct_size);
      bool need_reset_opt = true;
      std::uint64_t req_mask = 0;
      if (sub->num_fields <= 64 && sub->pos_extra_fields < 0 &&
          (_proc_flags & VmProcFlag::kNoFieldNames) == 0 &&
          _depth < kVmMaxDepth) [[likely]] {
        analyze_default_elem_layout(sub, elem_base, _proc_flags, req_mask,
                                    need_reset_opt);
        if (!need_reset_opt) [[likely]] {
          return read_vec_inplace_fast(_val, elem_base, sub, _proc_flags,
                                       _depth + 1, req_mask, _err_out);
        }
      }
      yyjson_arr_foreach(_val, idx, max, elem) {
        if (!read_struct_impl<false>(elem, elem_base + idx * stride, sub,
                                     _proc_flags, true, _depth + 1,
                                     need_reset_opt, _err_out, false, 0))
            [[unlikely]] {
          return fail_err(_err_out,
                          parsing::wrap_error("", idx, take_err(_err_out)));
        }
      }
      return true;
    }
    _ops->clear_and_reserve(_fdst, n);
    AlignedTempBuf tmp(sub->struct_size, sub->struct_align);
    yyjson_arr_foreach(_val, idx, max, elem) {
      if (!read_struct_impl<true>(elem, tmp.ptr, sub, _proc_flags, true,
                                  _depth + 1, false, _err_out)) [[unlikely]] {
        return fail_err(_err_out,
                        parsing::wrap_error("", idx, take_err(_err_out)));
      }
      ScopeGuard eg{[&]() noexcept { destroy_constructed_struct(tmp.ptr, sub); }};
      _ops->push_move(_fdst, tmp.ptr);
    }
    return true;
  };
  if constexpr (_uninit) {
    _ops->construct_empty(_fdst);
    ScopeGuard vg{[&]() noexcept { _ops->destroy(_fdst); }};
    if (!fill()) [[unlikely]] return false;
    vg.active = false;
  } else {
    if (!fill()) [[unlikely]] return false;
  }
  _is_set = true;
  return true;
}

template <bool _uninit>
bool read_map_nested_struct(yyjson_val* _val, void* _fdst,
                            const JsonMapStructOps* _ops,
                            const std::uint32_t _proc_flags,
                            const std::uint32_t _depth, bool& _is_set,
                            std::optional<Error>& _err_out) {
  if (!yyjson_is_obj(_val)) [[unlikely]] {
    return fail_msg(_err_out, "Could not cast to object!");
  }
  const JsonStructDesc* sub = _ops->get_desc();
  const bool use_inplace = (_ops->emplace_default_hint != nullptr) &&
                           ((_proc_flags & VmProcFlag::kDefaultIfMissing) == 0);
  auto fill = [&]() -> bool {
    std::vector<Error> map_errors;
    std::size_t idx = 0, max = 0;
    yyjson_val* k = nullptr;
    yyjson_val* v = nullptr;
    if (use_inplace) [[likely]] {
      bool checked_layout = false;
      bool need_reset_opt = true;
      bool use_req_mask = false;
      std::uint64_t req_mask = 0;
      const bool can_analyze = sub->num_fields <= 64 &&
                               (_proc_flags & VmProcFlag::kNoFieldNames) == 0;
      yyjson_obj_foreach(_val, idx, max, k, v) {
        const char* const ks = unsafe_yyjson_get_str(k);
        const std::size_t kl = unsafe_yyjson_get_len(k);
        bool inserted = false;
        void* slot = _ops->emplace_default_hint(_fdst, ks, kl, &inserted);
        if (inserted) [[likely]] {
          if (!checked_layout && can_analyze) [[unlikely]] {
            analyze_default_elem_layout(sub, slot, _proc_flags, req_mask,
                                        need_reset_opt);
            use_req_mask = !need_reset_opt;
            checked_layout = true;
          }
          if (!read_struct_impl<false>(v, slot, sub, _proc_flags, true,
                                       _depth + 1, need_reset_opt, _err_out,
                                       use_req_mask, req_mask)) [[unlikely]] {
            map_errors.emplace_back(parsing::wrap_field_error(
                std::string_view(ks, kl), take_err(_err_out)));
          }
        } else {
          AlignedTempBuf dup_tmp(sub->struct_size, sub->struct_align);
          if (!read_struct_impl<true>(v, dup_tmp.ptr, sub, _proc_flags, true,
                                      _depth + 1, false, _err_out))
              [[unlikely]] {
            map_errors.emplace_back(parsing::wrap_field_error(
                std::string_view(ks, kl), take_err(_err_out)));
          } else {
            destroy_constructed_struct(dup_tmp.ptr, sub);
          }
        }
      }
    } else {
      AlignedTempBuf tmp(sub->struct_size, sub->struct_align);
      yyjson_obj_foreach(_val, idx, max, k, v) {
        const char* const ks = yyjson_get_str(k);
        const std::size_t kl = yyjson_get_len(k);
        if (!read_struct_impl<true>(v, tmp.ptr, sub, _proc_flags, true,
                                    _depth + 1, false, _err_out)) [[unlikely]] {
          map_errors.emplace_back(parsing::wrap_field_error(
              std::string_view(ks, kl), take_err(_err_out)));
          continue;
        }
        ScopeGuard eg{[&]() noexcept { destroy_constructed_struct(tmp.ptr, sub); }};
        _ops->emplace_hint_move(_fdst, ks, kl, tmp.ptr);
      }
    }
    if (!map_errors.empty()) [[unlikely]] {
      return fail_err(_err_out,
                      parsing::to_single_error(std::move(map_errors)));
    }
    return true;
  };
  if constexpr (_uninit) {
    _ops->construct_empty(_fdst);
    ScopeGuard mg{[&]() noexcept { _ops->destroy(_fdst); }};
    if (!fill()) [[unlikely]] return false;
    mg.active = false;
  } else {
    _ops->clear(_fdst);
    if (!fill()) [[unlikely]] return false;
  }
  _is_set = true;
  return true;
}

template <bool _uninit>
RFL_NOINLINE bool read_complex_field_value(
    yyjson_val* _val, void* _fdst, const JsonFieldDesc& _fld,
    const std::uint32_t _proc_flags, const std::uint32_t _depth, bool& _is_set,
    std::optional<Error>& _err_out) {
  if (is_vec_kind(_fld.kind)) {
    return dispatch_vec_kind(_fld.kind, [&]<class E>(E*) {
      return read_container_inplace<std::vector<E>, _uninit>(
          _fdst, _is_set, [_val, &_err_out](std::vector<E>& _v) {
            return read_vec_into(_val, _v, _err_out);
          });
    });
  }
  if (is_map_kind(_fld.kind)) {
    return dispatch_map_kind(_fld.kind, [&]<class V>(V*) {
      return read_map_field<V, _uninit>(_val, _fdst, _is_set, _err_out);
    });
  }
  switch (_fld.kind) {
    case FieldKind::VecNestedStruct:
      return read_vec_nested_struct<_uninit>(
          _val, _fdst, static_cast<const JsonVecStructOps*>(_fld.extra),
          _proc_flags, _depth, _is_set, _err_out);
    case FieldKind::MapStrNestedStruct:
      return read_map_nested_struct<_uninit>(
          _val, _fdst, static_cast<const JsonMapStructOps*>(_fld.extra),
          _proc_flags, _depth, _is_set, _err_out);
    case FieldKind::Fallback: {
      const auto* ops = static_cast<const JsonFallbackOps*>(_fld.extra);
      std::optional<Error> err;
      if constexpr (_uninit) {
        err = ops->read_uninit(static_cast<const void*>(_val), _fdst, &_is_set);
      } else {
        _is_set = true;
        err = ops->read_default(static_cast<const void*>(_val), _fdst);
      }
      if (err) [[unlikely]] {
        _err_out = std::move(err);
        return false;
      }
      return true;
    }
    default:
      return fail_msg(_err_out, "Unknown field kind.");
  }
}

template <bool _uninit>
RFL_ALWAYS_INLINE bool read_matched_field_slot(
    yyjson_val* _val, char* const _base, const JsonFieldDesc& _fld,
    bool& _is_constructed, const std::uint32_t _proc_flags,
    const bool _check_required, const std::uint32_t _depth,
    const bool _reset_missing_opt, LazyErrorSink& _errors,
    std::optional<Error>& _err_out) {
  void* const fdst = _base + _fld.offset;
  const char* scalar_err = nullptr;
  switch (_fld.kind) {
    case FieldKind::Bool:   scalar_err = read_scalar_fast<bool, _uninit>(_val, fdst); break;
    case FieldKind::I8:     scalar_err = read_scalar_fast<std::int8_t, _uninit>(_val, fdst); break;
    case FieldKind::I16:    scalar_err = read_scalar_fast<std::int16_t, _uninit>(_val, fdst); break;
    case FieldKind::I32:    scalar_err = read_scalar_fast<std::int32_t, _uninit>(_val, fdst); break;
    case FieldKind::I64:    scalar_err = read_scalar_fast<std::int64_t, _uninit>(_val, fdst); break;
    case FieldKind::U8:     scalar_err = read_scalar_fast<std::uint8_t, _uninit>(_val, fdst); break;
    case FieldKind::U16:    scalar_err = read_scalar_fast<std::uint16_t, _uninit>(_val, fdst); break;
    case FieldKind::U32:    scalar_err = read_scalar_fast<std::uint32_t, _uninit>(_val, fdst); break;
    case FieldKind::U64:    scalar_err = read_scalar_fast<std::uint64_t, _uninit>(_val, fdst); break;
    case FieldKind::F32:    scalar_err = read_scalar_fast<float, _uninit>(_val, fdst); break;
    case FieldKind::F64:    scalar_err = read_scalar_fast<double, _uninit>(_val, fdst); break;
    case FieldKind::String: scalar_err = read_scalar_fast<std::string, _uninit>(_val, fdst); break;
    case FieldKind::OptBool:   scalar_err = read_opt_fast<bool, _uninit>(_val, fdst); break;
    case FieldKind::OptI8:     scalar_err = read_opt_fast<std::int8_t, _uninit>(_val, fdst); break;
    case FieldKind::OptI16:    scalar_err = read_opt_fast<std::int16_t, _uninit>(_val, fdst); break;
    case FieldKind::OptI32:    scalar_err = read_opt_fast<std::int32_t, _uninit>(_val, fdst); break;
    case FieldKind::OptI64:    scalar_err = read_opt_fast<std::int64_t, _uninit>(_val, fdst); break;
    case FieldKind::OptU8:     scalar_err = read_opt_fast<std::uint8_t, _uninit>(_val, fdst); break;
    case FieldKind::OptU16:    scalar_err = read_opt_fast<std::uint16_t, _uninit>(_val, fdst); break;
    case FieldKind::OptU32:    scalar_err = read_opt_fast<std::uint32_t, _uninit>(_val, fdst); break;
    case FieldKind::OptU64:    scalar_err = read_opt_fast<std::uint64_t, _uninit>(_val, fdst); break;
    case FieldKind::OptF32:    scalar_err = read_opt_fast<float, _uninit>(_val, fdst); break;
    case FieldKind::OptF64:    scalar_err = read_opt_fast<double, _uninit>(_val, fdst); break;
    case FieldKind::OptString: scalar_err = read_opt_fast<std::string, _uninit>(_val, fdst); break;
    case FieldKind::NestedStruct: {
      const auto* sub = static_cast<const JsonStructDesc*>(_fld.extra);
      const bool ok = read_struct_impl<_uninit>(
          _val, fdst, sub, _proc_flags, _uninit ? true : _check_required,
          _depth + 1, _uninit ? false : _reset_missing_opt, _err_out);
      if (ok) [[likely]] {
        _is_constructed = true;
        return true;
      }
      _errors.push_field_taken_err(_fld, _err_out);
      return !_errors.should_stop();
    }
    default: {
      bool is_set = false;
      const bool ok = read_complex_field_value<_uninit>(
          _val, fdst, _fld, _proc_flags, _depth, is_set, _err_out);
      if constexpr (_uninit) {
        _is_constructed = is_set;
      }
      if (!ok) [[unlikely]] {
        _errors.push_field_taken_err(_fld, _err_out);
        return !_errors.should_stop();
      }
      return true;
    }
  }
  if (!scalar_err) [[likely]] {
    if constexpr (_uninit) _is_constructed = true;
    return true;
  }
  _errors.push_field_msg(_fld, scalar_err);
  return !_errors.should_stop();
}

template <bool _uninit>
RFL_ALWAYS_INLINE void finish_missing_one_field(
    char* const _base, const JsonFieldDesc& _fld, const bool _all_required,
    const bool _check_required, const bool _reset_missing_opt,
    LazyErrorSink& _errors, bool& _constructed) {
  const std::string_view name_sv(_fld.name_data, _fld.name_len);
  const bool is_extra = (_fld.flags & VmFieldFlag::kExtraFields) != 0;
  const bool is_default_val = (_fld.flags & VmFieldFlag::kDefaultVal) != 0;
  const bool is_optional = (_fld.flags & VmFieldFlag::kOptional) != 0;
  const bool is_req =
      !is_default_val && !is_extra && (_all_required || !is_optional);
  if constexpr (_uninit) {
    if (is_req || is_default_val) {
      _errors.push(make_missing_field_error(name_sv));
    } else if (_fld.kind == FieldKind::Fallback) {
      const auto* ops = static_cast<const JsonFallbackOps*>(_fld.extra);
      if (ops && ops->missing_uninit) {
        auto err =
            ops->missing_uninit(name_sv, _base + _fld.offset, &_constructed);
        if (err) [[unlikely]] _errors.push(std::move(*err));
      }
    } else {
      default_construct_builtin_opt(_base + _fld.offset, _fld.kind);
      _constructed = true;
    }
  } else {
    if (_check_required && is_req) {
      _errors.push(make_missing_field_error(name_sv));
    } else if (_reset_missing_opt && is_optional && !is_extra &&
               !is_default_val) {
      reset_builtin_opt(_base + _fld.offset, _fld.kind);
    }
  }
}

template <bool _uninit>
RFL_NOINLINE bool read_struct_array_impl(
    yyjson_val* _root, void* _dst, const JsonStructDesc* _desc,
    const std::uint32_t _proc_flags, const bool _check_required,
    const std::uint32_t _depth, const bool _reset_missing_opt,
    std::optional<Error>& _err_out) {
  if (!yyjson_is_arr(_root)) [[unlikely]] {
    return fail_msg(_err_out, "Could not cast to array!");
  }
  const std::uint32_t nf = _desc->num_fields;
  const JsonFieldDesc* const fields = _desc->fields;
  char* const base = static_cast<char*>(_dst);
  FieldStateBuf state_buf(nf);
  std::uint8_t* const state = state_buf.data;

  ScopeGuard cleanup{[&]() noexcept {
    if constexpr (_uninit) destroy_partial_fields(_desc, base, state);
  }};

  LazyErrorSink errors{(_proc_flags & VmProcFlag::kFailFast) != 0};
  std::uint32_t found_count = 0;
  std::size_t idx = 0, max = 0;
  yyjson_val* elem = nullptr;
  yyjson_arr_foreach(_root, idx, max, elem) {
    if (idx == nf) [[unlikely]] {
      return fail_err(_err_out, make_too_many_fields_error(nf));
    }
    const std::uint32_t fi = static_cast<std::uint32_t>(idx);
    state[fi] = 1;
    ++found_count;
    bool is_set = false;
    const bool keep_going = read_matched_field_slot<_uninit>(
        elem, base, fields[fi], is_set, _proc_flags, _check_required, _depth,
        _reset_missing_opt, errors, _err_out);
    if constexpr (_uninit) {
      if (is_set) state[fi] = 2;
    }
    if (!keep_going) break;
  }

  if (found_count < nf && !errors.should_stop() &&
      (_uninit || _check_required || _reset_missing_opt)) {
    const bool all_req = (_proc_flags & VmProcFlag::kAllRequired) != 0;
    for (std::uint32_t i = 0; i < nf; ++i) {
      if (state[i] != 0) continue;
      if (errors.should_stop()) break;
      bool constructed = false;
      finish_missing_one_field<_uninit>(base, fields[i], all_req,
                                        _check_required, _reset_missing_opt,
                                        errors, constructed);
      if constexpr (_uninit) {
        if (constructed) state[i] = 2;
      }
    }
  }
  if (errors.has_errors()) [[unlikely]] {
    errors.finalize_into(_err_out);
    return false;
  }
  cleanup.active = false;
  return true;
}

template <bool _uninit>
RFL_NOINLINE bool read_struct_large_impl(
    yyjson_val* _root, void* _dst, const JsonStructDesc* _desc,
    const std::uint32_t _proc_flags, const bool _check_required,
    const std::uint32_t _depth, const bool _reset_missing_opt,
    std::optional<Error>& _err_out) {
  const bool no_extra_fields = (_proc_flags & VmProcFlag::kNoExtraFields) != 0;
  const std::uint32_t nf = _desc->num_fields;
  const JsonFieldDesc* const fields = _desc->fields;
  const std::uint32_t* const sorted = _desc->sorted_indices;
  const std::int32_t pos_extra = _desc->pos_extra_fields;
  char* const base = static_cast<char*>(_dst);

  FieldStateBuf state_buf(nf);
  std::uint8_t* const state = state_buf.data;

  ScopeGuard cleanup{[&]() noexcept {
    if constexpr (_uninit) destroy_partial_fields(_desc, base, state);
  }};

  LazyErrorSink errors{(_proc_flags & VmProcFlag::kFailFast) != 0};
  std::uint32_t found_count = 0;
  std::uint32_t cursor = 0;
  std::size_t idx = 0, max = 0;
  yyjson_val* key = nullptr;
  yyjson_val* val = nullptr;
  yyjson_obj_foreach(_root, idx, max, key, val) {
    const char* const ks = yyjson_get_str(key);
    const std::size_t kl = yyjson_get_len(key);
    const std::uint32_t fi =
        find_field_index(fields, sorted, nf, pos_extra, ks, kl, cursor);
    if (fi < nf && state[fi] == 0) [[likely]] {
      state[fi] = 1;
      ++found_count;
      bool is_set = false;
      const bool keep_going = read_matched_field_slot<_uninit>(
          val, base, fields[fi], is_set, _proc_flags, _check_required, _depth,
          _reset_missing_opt, errors, _err_out);
      if constexpr (_uninit) {
        if (is_set) state[fi] = 2;
      }
      if (!keep_going) break;
    } else [[unlikely]] {
      if (pos_extra >= 0) {
        const std::uint32_t ep = static_cast<std::uint32_t>(pos_extra);
        std::optional<Error> err;
        if constexpr (_uninit) {
          const bool was_found = (state[ep] != 0);
          err = _desc->extra_ops->read_uninit(
              std::string_view(ks, kl), static_cast<const void*>(val),
              base + fields[ep].offset, &state[ep]);
          if (!was_found && state[ep] != 0) ++found_count;
        } else {
          err = _desc->extra_ops->read_default(
              std::string_view(ks, kl), static_cast<const void*>(val),
              base + fields[ep].offset);
        }
        if (err) [[unlikely]] {
          errors.push(parsing::wrap_field_error(std::string_view(ks, kl),
                                                std::move(*err)));
          if (errors.should_stop()) break;
        }
      } else if (no_extra_fields) {
        errors.push(make_unused_field_error(std::string_view(ks, kl),
                                            !_uninit && !_reset_missing_opt));
        if (errors.should_stop()) break;
      }
    }
  }

  if (found_count < nf && !errors.should_stop() &&
      (_uninit || _check_required || _reset_missing_opt)) {
    const bool all_req = (_proc_flags & VmProcFlag::kAllRequired) != 0;
    for (std::uint32_t i = 0; i < nf; ++i) {
      if (state[i] != 0) continue;
      if (errors.should_stop()) break;
      bool constructed = false;
      finish_missing_one_field<_uninit>(base, fields[i], all_req,
                                        _check_required, _reset_missing_opt,
                                        errors, constructed);
      if constexpr (_uninit) {
        if (constructed) state[i] = 2;
      }
    }
  }
  if (errors.has_errors()) [[unlikely]] {
    errors.finalize_into(_err_out);
    return false;
  }
  cleanup.active = false;
  return true;
}

template <bool _uninit>
RFL_NOINLINE bool handle_unmatched_key(
    const JsonStructDesc* _desc, char* const _base, const char* _ks,
    const std::size_t _kl, yyjson_val* _val, const std::uint32_t _proc_flags,
    const bool _default_unused_msg, std::uint64_t& _found_mask,
    std::uint64_t& _set_mask, std::uint8_t& _extra_slot,
    LazyErrorSink& _errors) {
  const std::int32_t pos_extra = _desc->pos_extra_fields;
  if (pos_extra >= 0) {
    const std::uint32_t ep = static_cast<std::uint32_t>(pos_extra);
    const std::uint64_t ebit = std::uint64_t{1} << ep;
    std::optional<Error> err;
    if constexpr (_uninit) {
      err = _desc->extra_ops->read_uninit(
          std::string_view(_ks, _kl), static_cast<const void*>(_val),
          _base + _desc->fields[ep].offset, &_extra_slot);
      if (_extra_slot == 2) _set_mask |= ebit;
      if (_extra_slot != 0) _found_mask |= ebit;
    } else {
      err = _desc->extra_ops->read_default(
          std::string_view(_ks, _kl), static_cast<const void*>(_val),
          _base + _desc->fields[ep].offset);
    }
    if (err) [[unlikely]] {
      _errors.push(parsing::wrap_field_error(std::string_view(_ks, _kl),
                                             std::move(*err)));
      return !_errors.should_stop();
    }
  } else if ((_proc_flags & VmProcFlag::kNoExtraFields) != 0) {
    _errors.push(make_unused_field_error(std::string_view(_ks, _kl),
                                         _default_unused_msg));
    return !_errors.should_stop();
  }
  return true;
}

template <bool _uninit>
RFL_NOINLINE void finish_missing_fields_mask(
    char* const _base, const JsonFieldDesc* const _fields,
    std::uint64_t _missing, const bool _all_required,
    const bool _check_required, const bool _reset_missing_opt,
    std::uint64_t& _set_mask, LazyErrorSink& _errors) {
  while (_missing != 0) {
    const std::uint32_t i =
        static_cast<std::uint32_t>(std::countr_zero(_missing));
    _missing &= (_missing - 1u);
    if (_errors.should_stop()) break;
    bool constructed = false;
    finish_missing_one_field<_uninit>(_base, _fields[i], _all_required,
                                      _check_required, _reset_missing_opt,
                                      _errors, constructed);
    if constexpr (_uninit) {
      if (constructed) _set_mask |= (std::uint64_t{1} << i);
    }
  }
}

RFL_COLD RFL_NOINLINE bool fail_vec_elem_err(
    const std::size_t _idx, LazyErrorSink& _errors,
    std::optional<Error>& _err_out) {
  _errors.finalize_into(_err_out);
  return fail_err(_err_out, parsing::wrap_error("", _idx, take_err(_err_out)));
}

RFL_COLD RFL_NOINLINE bool fail_vec_elem_not_obj(
    const std::size_t _idx, std::optional<Error>& _err_out) {
  return fail_err(
      _err_out,
      parsing::wrap_error("", _idx, Error("Could not cast to object!")));
}

RFL_COLD RFL_NOINLINE bool push_vec_unused_key(const char* _ks,
                                               const std::size_t _kl,
                                               LazyErrorSink& _errors) {
  _errors.push(make_unused_field_error(std::string_view(_ks, _kl), false));
  return !_errors.should_stop();
}

RFL_NOINLINE bool read_vec_inplace_fast(
    yyjson_val* _arr, char* _elem_base, const JsonStructDesc* _sub,
    const std::uint32_t _proc_flags, const std::uint32_t _elem_depth,
    const std::uint64_t _req_mask, std::optional<Error>& _err_out) {
  const JsonFieldDesc* const fields = _sub->fields;
  const std::uint32_t* const sorted = _sub->sorted_indices;
  const std::uint32_t nf = _sub->num_fields;
  const std::size_t stride = static_cast<std::size_t>(_sub->struct_size);
  const bool no_extra = (_proc_flags & VmProcFlag::kNoExtraFields) != 0;
  const bool all_req = (_proc_flags & VmProcFlag::kAllRequired) != 0;

  LazyErrorSink errors{(_proc_flags & VmProcFlag::kFailFast) != 0};
  std::size_t idx = 0, max = 0;
  yyjson_val* elem = nullptr;
  char* cur = _elem_base;
  yyjson_arr_foreach(_arr, idx, max, elem) {
    if (!yyjson_is_obj(elem)) [[unlikely]] {
      return fail_vec_elem_not_obj(idx, _err_out);
    }
    std::uint64_t found_mask = 0;
    std::uint32_t cursor = 0;
    std::size_t kidx = 0, kmax = 0;
    yyjson_val* key = nullptr;
    yyjson_val* val = nullptr;
    yyjson_obj_foreach(elem, kidx, kmax, key, val) {
      const char* const ks = unsafe_yyjson_get_str(key);
      const std::size_t kl = unsafe_yyjson_get_len(key);
      const std::uint32_t fi =
          find_field_index_no_extra(fields, sorted, nf, ks, kl, cursor);
      if (fi < nf && (found_mask & (std::uint64_t{1} << fi)) == 0) [[likely]] {
        found_mask |= (std::uint64_t{1} << fi);
        bool dummy_set = false;
        if (!read_matched_field_slot<false>(val, cur, fields[fi], dummy_set,
                                            _proc_flags, true, _elem_depth,
                                            false, errors, _err_out))
            [[unlikely]] {
          break;
        }
      } else if (no_extra) [[unlikely]] {
        if (!push_vec_unused_key(ks, kl, errors)) break;
      }
    }
    if ((found_mask & _req_mask) != _req_mask && !errors.should_stop())
        [[unlikely]] {
      std::uint64_t dummy_mask = 0;
      finish_missing_fields_mask<false>(cur, fields, _req_mask & ~found_mask,
                                        all_req, true, false, dummy_mask,
                                        errors);
    }
    if (errors.has_errors()) [[unlikely]] {
      return fail_vec_elem_err(idx, errors, _err_out);
    }
    cur += stride;
  }
  return true;
}

template <bool _uninit>
bool read_struct_impl(yyjson_val* _root, void* _dst,
                      const JsonStructDesc* _desc,
                      const std::uint32_t _proc_flags,
                      const bool _check_required, const std::uint32_t _depth,
                      const bool _reset_missing_opt,
                      std::optional<Error>& _err_out,
                      const bool _use_req_mask, const std::uint64_t _req_mask) {
  if (_depth > kVmMaxDepth) [[unlikely]] {
    return fail_msg(_err_out, "Maximum JSON nesting depth exceeded.");
  }
  if ((_proc_flags & VmProcFlag::kNoFieldNames) != 0) [[unlikely]] {
    return read_struct_array_impl<_uninit>(_root, _dst, _desc, _proc_flags,
                                           _check_required, _depth,
                                           _reset_missing_opt, _err_out);
  }
  if (!yyjson_is_obj(_root)) [[unlikely]] {
    return fail_msg(_err_out, "Could not cast to object!");
  }

  const std::uint32_t nf = _desc->num_fields;
  if (nf > 64) [[unlikely]] {
    return read_struct_large_impl<_uninit>(_root, _dst, _desc, _proc_flags,
                                           _check_required, _depth,
                                           _reset_missing_opt, _err_out);
  }

  const JsonFieldDesc* const fields = _desc->fields;
  const std::uint32_t* const sorted = _desc->sorted_indices;
  const std::int32_t pos_extra = _desc->pos_extra_fields;
  char* const base = static_cast<char*>(_dst);

  std::uint64_t found_mask = 0;
  std::uint64_t set_mask = 0;
  std::uint8_t extra_slot = 0;

  UninitMaskGuard<_uninit> cleanup = [&]() noexcept {
    if constexpr (_uninit) {
      return UninitMaskGuard<true>{_desc, base, &set_mask, &extra_slot,
                                   _desc->has_non_trivial_dtor};
    } else {
      return UninitMaskGuard<false>{};
    }
  }();

  LazyErrorSink errors{(_proc_flags & VmProcFlag::kFailFast) != 0};
  std::uint32_t cursor = 0;
  std::size_t idx = 0, max = 0;
  yyjson_val* key = nullptr;
  yyjson_val* val = nullptr;
  yyjson_obj_foreach(_root, idx, max, key, val) {
    const char* const ks = unsafe_yyjson_get_str(key);
    const std::size_t kl = unsafe_yyjson_get_len(key);
    const std::uint32_t fi =
        find_field_index(fields, sorted, nf, pos_extra, ks, kl, cursor);
    if (fi < nf && (found_mask & (std::uint64_t{1} << fi)) == 0) [[likely]] {
      const std::uint64_t bit = std::uint64_t{1} << fi;
      found_mask |= bit;
      bool is_set = false;
      const bool keep_going = read_matched_field_slot<_uninit>(
          val, base, fields[fi], is_set, _proc_flags, _check_required, _depth,
          _reset_missing_opt, errors, _err_out);
      if constexpr (_uninit) {
        if (is_set) set_mask |= bit;
      }
      if (!keep_going) break;
    } else [[unlikely]] {
      if (!handle_unmatched_key<_uninit>(
              _desc, base, ks, kl, val, _proc_flags,
              !_uninit && !_reset_missing_opt && !_use_req_mask, found_mask,
              set_mask, extra_slot, errors)) {
        break;
      }
    }
  }

  if constexpr (!_uninit) {
    if (_use_req_mask) [[likely]] {
      if ((found_mask & _req_mask) != _req_mask && !errors.should_stop())
          [[unlikely]] {
        finish_missing_fields_mask<false>(
            base, fields, _req_mask & ~found_mask,
            (_proc_flags & VmProcFlag::kAllRequired) != 0, _check_required,
            false, set_mask, errors);
      }
    } else {
      const std::uint64_t all_mask =
          (nf == 64) ? ~std::uint64_t{0} : ((std::uint64_t{1} << nf) - 1u);
      const std::uint64_t missing = all_mask & ~found_mask;
      if (missing != 0 && !errors.should_stop() &&
          (_check_required || _reset_missing_opt)) {
        finish_missing_fields_mask<false>(
            base, fields, missing,
            (_proc_flags & VmProcFlag::kAllRequired) != 0, _check_required,
            _reset_missing_opt, set_mask, errors);
      }
    }
  } else {
    const std::uint64_t all_mask =
        (nf == 64) ? ~std::uint64_t{0} : ((std::uint64_t{1} << nf) - 1u);
    const std::uint64_t missing = all_mask & ~found_mask;
    if (missing != 0 && !errors.should_stop()) {
      finish_missing_fields_mask<true>(
          base, fields, missing, (_proc_flags & VmProcFlag::kAllRequired) != 0,
          true, false, set_mask, errors);
    }
  }
  if (errors.has_errors()) [[unlikely]] {
    errors.finalize_into(_err_out);
    return false;
  }
  cleanup.disarm();
  return true;
}

// ---------------------------------------------------------------------------
// Direct-to-Buffer Fast JSON Writer (`VmFastBuf`, zero yyjson_mut_doc DOM)
// Requires yyjson_write_number (yyjson >= 0.10.0).
// ---------------------------------------------------------------------------

#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00

struct VmFastBuf {
  char stack_[4096];
  char* data = stack_;
  char* ptr = stack_;
  char* end = stack_ + sizeof(stack_);
  bool on_heap = false;

  VmFastBuf() noexcept = default;
  ~VmFastBuf() noexcept {
    if (on_heap) std::free(data);
  }

  VmFastBuf(const VmFastBuf&) = delete;
  VmFastBuf& operator=(const VmFastBuf&) = delete;

  RFL_COLD void grow(const std::size_t _need) {
    const std::size_t cur_len = static_cast<std::size_t>(ptr - data);
    const std::size_t cur_cap = static_cast<std::size_t>(end - data);
    constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
    if (_need > kMax - cur_len) [[unlikely]] throw std::bad_alloc();
    const std::size_t min_cap = cur_len + _need;
    std::size_t new_cap = (cur_cap <= kMax / 2) ? (cur_cap * 2) : kMax;
    if (new_cap < min_cap) {
      new_cap = (min_cap <= kMax - 256) ? (min_cap + 256) : min_cap;
    }
    char* next = static_cast<char*>(on_heap ? std::realloc(data, new_cap)
                                            : std::malloc(new_cap));
    if (!next) throw std::bad_alloc();
    if (!on_heap) {
      std::memcpy(next, data, cur_len);
      on_heap = true;
    }
    data = next;
    ptr = next + cur_len;
    end = next + new_cap;
  }

  RFL_ALWAYS_INLINE void ensure(const std::size_t _n) {
    if (static_cast<std::size_t>(end - ptr) < _n) [[unlikely]] grow(_n);
  }

  RFL_ALWAYS_INLINE void put(const char _c) {
    ensure(1);
    *ptr++ = _c;
  }

  RFL_ALWAYS_INLINE void append(const char* _s, const std::size_t _n) {
    ensure(_n);
    std::memcpy(ptr, _s, _n);
    ptr += _n;
  }

  RFL_ALWAYS_INLINE std::size_t size() const noexcept {
    return static_cast<std::size_t>(ptr - data);
  }
};

constexpr char kDigits200[201] =
    "0001020304050607080910111213141516171819"
    "2021222324252627282930313233343536373839"
    "4041424344454647484950515253545556575859"
    "6061626364656667686970717273747576777879"
    "8081828384858687888990919293949596979899";

RFL_ALWAYS_INLINE void fastbuf_write_u64(VmFastBuf& _out, std::uint64_t _v) {
  _out.ensure(24);
  if (_v < 10) {
    *_out.ptr++ = static_cast<char>('0' + _v);
    return;
  }
  char tmp[24];
  char* p = tmp + sizeof(tmp);
  while (_v >= 100) {
    const std::uint64_t q = _v / 100;
    const std::size_t r = static_cast<std::size_t>((_v - q * 100) * 2);
    _v = q;
    *--p = kDigits200[r + 1];
    *--p = kDigits200[r];
  }
  if (_v < 10) {
    *--p = static_cast<char>('0' + _v);
  } else {
    const std::size_t r = static_cast<std::size_t>(_v * 2);
    *--p = kDigits200[r + 1];
    *--p = kDigits200[r];
  }
  const std::size_t len = static_cast<std::size_t>((tmp + sizeof(tmp)) - p);
  std::memcpy(_out.ptr, p, len);
  _out.ptr += len;
}

RFL_ALWAYS_INLINE void fastbuf_write_i64(VmFastBuf& _out,
                                         const std::int64_t _v) {
  if (_v < 0) {
    _out.ensure(24);
    *_out.ptr++ = '-';
    fastbuf_write_u64(_out, static_cast<std::uint64_t>(-(_v + 1)) + 1u);
  } else {
    fastbuf_write_u64(_out, static_cast<std::uint64_t>(_v));
  }
}

RFL_ALWAYS_INLINE void fastbuf_write_double(VmFastBuf& _out, const double _v) {
  if (!std::isfinite(_v)) [[unlikely]] {
    throw std::runtime_error(
        "An error occured while writing to JSON: nan or inf number is not "
        "allowed");
  }
  _out.ensure(48);
  yyjson_val jv;
  jv.tag = static_cast<std::uint64_t>(YYJSON_TYPE_NUM) |
           static_cast<std::uint64_t>(YYJSON_SUBTYPE_REAL);
  jv.uni.f64 = _v;
  char* next = yyjson_write_number(&jv, _out.ptr);
  if (!next) [[unlikely]] {
    throw std::runtime_error(
        "An error occured while writing to JSON: failed to format number");
  }
  _out.ptr = next;
}

[[noreturn]] RFL_COLD void throw_invalid_utf8() {
  throw std::runtime_error(
      "An error occured while writing to JSON: invalid UTF-8 encoding in "
      "string");
}

RFL_COLD std::size_t validate_utf8_sequence(const char* _s,
                                            const std::size_t _i,
                                            const std::size_t _len) {
  const auto byte = [_s](const std::size_t _idx) noexcept {
    return static_cast<unsigned char>(_s[_idx]);
  };
  const unsigned char b0 = byte(_i);
  if (b0 >= 0xC2 && b0 <= 0xDF) {
    if (_i + 1 < _len && (byte(_i + 1) & 0xC0) == 0x80) return 2;
  } else if (b0 >= 0xE0 && b0 <= 0xEF) {
    if (_i + 2 < _len) {
      const unsigned char b1 = byte(_i + 1), b2 = byte(_i + 2);
      if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 &&
          !(b0 == 0xE0 && b1 < 0xA0) && !(b0 == 0xED && b1 >= 0xA0)) {
        return 3;
      }
    }
  } else if (b0 >= 0xF0 && b0 <= 0xF4) {
    if (_i + 3 < _len) {
      const unsigned char b1 = byte(_i + 1), b2 = byte(_i + 2),
                          b3 = byte(_i + 3);
      if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80 &&
          !(b0 == 0xF0 && b1 < 0x90) && !(b0 == 0xF4 && b1 >= 0x90)) {
        return 4;
      }
    }
  }
  throw_invalid_utf8();
}

RFL_ALWAYS_INLINE void fastbuf_write_json_string(VmFastBuf& _out,
                                                 const char* _s,
                                                 const std::size_t _len) {
  if (_len > std::numeric_limits<std::size_t>::max() - 8) [[unlikely]] {
    throw std::bad_alloc();
  }
  _out.ensure(_len + 2);
  *_out.ptr++ = '"';
  std::size_t chunk_start = 0;
  for (std::size_t i = 0; i < _len; ++i) {
    const unsigned char c = static_cast<unsigned char>(_s[i]);
    if (c >= 0x20 && c < 0x80 && c != '"' && c != '\\') [[likely]] continue;
    if (c >= 0x80) [[unlikely]] {
      i += validate_utf8_sequence(_s, i, _len) - 1;
      continue;
    }
    const std::size_t n = i - chunk_start;
    _out.ensure(n + 8);
    if (n > 0) {
      std::memcpy(_out.ptr, _s + chunk_start, n);
      _out.ptr += n;
    }
    char esc = 0;
    switch (c) {
      case '"': esc = '"'; break;
      case '\\': esc = '\\'; break;
      case '\b': esc = 'b'; break;
      case '\f': esc = 'f'; break;
      case '\n': esc = 'n'; break;
      case '\r': esc = 'r'; break;
      case '\t': esc = 't'; break;
      default: break;
    }
    if (esc) {
      *_out.ptr++ = '\\';
      *_out.ptr++ = esc;
    } else {
      static constexpr char kHex[] = "0123456789ABCDEF";
      *_out.ptr++ = '\\';
      *_out.ptr++ = 'u';
      *_out.ptr++ = '0';
      *_out.ptr++ = '0';
      *_out.ptr++ = kHex[c >> 4];
      *_out.ptr++ = kHex[c & 0x0F];
    }
    chunk_start = i + 1;
  }
  const std::size_t tail = _len - chunk_start;
  _out.ensure(tail + 1);
  if (tail > 0) {
    std::memcpy(_out.ptr, _s + chunk_start, tail);
    _out.ptr += tail;
  }
  *_out.ptr++ = '"';
}

RFL_ALWAYS_INLINE void fastbuf_write_key(VmFastBuf& _out,
                                         const JsonFieldDesc& _fld,
                                         const bool _first) {
  if ((_fld.flags & VmFieldFlag::kNameSimple) != 0) [[likely]] {
    const std::size_t n = _fld.name_len;
    if (n > std::numeric_limits<std::size_t>::max() - 4) [[unlikely]] {
      throw std::bad_alloc();
    }
    _out.ensure(n + 4);
    if (!_first) *_out.ptr++ = ',';
    *_out.ptr++ = '"';
    std::memcpy(_out.ptr, _fld.name_data, n);
    _out.ptr += n;
    *_out.ptr++ = '"';
    *_out.ptr++ = ':';
  } else {
    if (!_first) _out.put(',');
    fastbuf_write_json_string(_out, _fld.name_data, _fld.name_len);
    _out.put(':');
  }
}

template <class ElemT>
void fastbuf_write_vec_ref(VmFastBuf& _out, const std::vector<ElemT>& _vec);

template <class T>
RFL_ALWAYS_INLINE void fastbuf_write_value(VmFastBuf& _out, const T& _v) {
  if constexpr (std::is_same_v<T, bool>) {
    _out.append(_v ? "true" : "false", _v ? 4 : 5);
  } else if constexpr (std::is_same_v<T, std::string>) {
    fastbuf_write_json_string(_out, _v.data(), _v.size());
  } else if constexpr (std::is_same_v<T, std::vector<std::int64_t>>) {
    fastbuf_write_vec_ref(_out, _v);
  } else if constexpr (std::is_floating_point_v<T>) {
    fastbuf_write_double(_out, static_cast<double>(_v));
  } else if constexpr (std::is_unsigned_v<T>) {
    fastbuf_write_u64(_out, static_cast<std::uint64_t>(_v));
  } else {
    fastbuf_write_i64(_out, static_cast<std::int64_t>(_v));
  }
}

template <class ElemT>
void fastbuf_write_vec_ref(VmFastBuf& _out, const std::vector<ElemT>& _vec) {
  _out.put('[');
  if constexpr (std::is_same_v<ElemT, bool>) {
    for (std::size_t j = 0, n = _vec.size(); j < n; ++j) {
      if (j != 0) _out.put(',');
      fastbuf_write_value(_out, static_cast<bool>(_vec[j]));
    }
  } else {
    const ElemT* p = _vec.data();
    for (std::size_t j = 0, n = _vec.size(); j < n; ++j) {
      if (j != 0) _out.put(',');
      fastbuf_write_value(_out, p[j]);
    }
  }
  _out.put(']');
}

template <class T>
RFL_ALWAYS_INLINE void fastbuf_write_scalar_slot(VmFastBuf& _out,
                                                 const char* _fsrc) {
  if constexpr (std::is_same_v<T, std::string>) {
    fastbuf_write_value(_out, *reinterpret_cast<const std::string*>(_fsrc));
  } else {
    T v{};
    std::memcpy(&v, _fsrc, sizeof(v));
    fastbuf_write_value(_out, v);
  }
}

template <class T, class EmitPrefixFn>
RFL_ALWAYS_INLINE void fastbuf_write_opt(VmFastBuf& _out, const char* _fsrc,
                                         const JsonFieldDesc& _fld,
                                         const bool _omit_null,
                                         EmitPrefixFn&& _emit_prefix) {
  const auto& opt = *reinterpret_cast<const std::optional<T>*>(_fsrc);
  if (!opt.has_value()) {
    if (_omit_null) return;
    _emit_prefix(_fld);
    _out.append("null", 4);
  } else {
    _emit_prefix(_fld);
    fastbuf_write_value(_out, *opt);
  }
}

template <class ValT>
void fastbuf_write_map(VmFastBuf& _out, const char* _fsrc) {
  _out.put('{');
  bool mfirst = true;
  for (const auto& [k, v] :
       *reinterpret_cast<const std::map<std::string, ValT>*>(_fsrc)) {
    if (!mfirst) _out.put(',');
    mfirst = false;
    fastbuf_write_json_string(_out, k.data(), k.size());
    _out.put(':');
    fastbuf_write_value(_out, v);
  }
  _out.put('}');
}

bool can_fastbuf_recursive_impl(const JsonStructDesc* _desc,
                                const JsonStructDesc** _visited,
                                std::size_t& _visited_count) noexcept {
  if (_desc->fastbuf_mode == FastBufMode::Direct) return true;
  if (_desc->fastbuf_mode == FastBufMode::Disabled) return false;
  for (std::size_t i = 0; i < _visited_count; ++i) {
    if (_visited[i] == _desc) return true;
  }
  if (_visited_count >= 32) return false;
  _visited[_visited_count++] = _desc;
  for (std::uint32_t i = 0; i < _desc->num_fields; ++i) {
    const JsonFieldDesc& fld = _desc->fields[i];
    const JsonStructDesc* sub = nullptr;
    if (fld.kind == FieldKind::NestedStruct) {
      sub = static_cast<const JsonStructDesc*>(fld.extra);
    } else if (fld.kind == FieldKind::VecNestedStruct) {
      sub = static_cast<const JsonVecStructOps*>(fld.extra)->get_desc();
    } else if (fld.kind == FieldKind::MapStrNestedStruct) {
      sub = static_cast<const JsonMapStructOps*>(fld.extra)->get_desc();
    } else if (fld.kind == FieldKind::Fallback) {
      return false;
    }
    if (sub && !can_fastbuf_recursive_impl(sub, _visited, _visited_count)) {
      return false;
    }
  }
  return true;
}

RFL_ALWAYS_INLINE bool can_use_fastbuf(const JsonStructDesc* _desc) noexcept {
  if (_desc->fastbuf_mode == FastBufMode::Direct) [[likely]] return true;
  if (_desc->fastbuf_mode == FastBufMode::Disabled) return false;
  const JsonStructDesc* visited[32];
  std::size_t visited_count = 0;
  return can_fastbuf_recursive_impl(_desc, visited, visited_count);
}

void write_struct_fastbuf(VmFastBuf& _out, const void* _src,
                          const JsonStructDesc* _desc,
                          std::uint32_t _proc_flags);

struct FastBufMapEmitCtx {
  VmFastBuf* out;
  const JsonStructDesc* sub_desc;
  std::uint32_t proc_flags;
  bool first;
};

void fastbuf_emit_map_struct_entry(void* _ctx_void, const char* _key,
                                   const std::size_t _key_len,
                                   const void* _val) {
  auto* ctx = static_cast<FastBufMapEmitCtx*>(_ctx_void);
  if (!ctx->first) ctx->out->put(',');
  ctx->first = false;
  fastbuf_write_json_string(*ctx->out, _key, _key_len);
  ctx->out->put(':');
  write_struct_fastbuf(*ctx->out, _val, ctx->sub_desc, ctx->proc_flags);
}

void write_struct_fastbuf(VmFastBuf& _out, const void* _src,
                          const JsonStructDesc* _desc,
                          const std::uint32_t _proc_flags) {
  const bool no_field_names = (_proc_flags & VmProcFlag::kNoFieldNames) != 0;
  const bool omit_null_opt =
      !no_field_names && (_proc_flags & VmProcFlag::kAllRequired) == 0;

  _out.put(no_field_names ? '[' : '{');
  const char* const base = static_cast<const char*>(_src);
  const JsonFieldDesc* const fields = _desc->fields;
  const std::uint32_t nf = _desc->num_fields;
  bool first = true;

  auto emit_prefix = [&](const JsonFieldDesc& _fld) {
    if (no_field_names) {
      if (!first) _out.put(',');
    } else {
      fastbuf_write_key(_out, _fld, first);
    }
    first = false;
  };

  for (std::uint32_t i = 0; i < nf; ++i) {
    const JsonFieldDesc& fld = fields[i];
    const char* const fsrc = base + fld.offset;
    if (is_scalar_kind(fld.kind)) [[likely]] {
      emit_prefix(fld);
      dispatch_scalar_kind(fld.kind, [&]<class T>(T*) {
        fastbuf_write_scalar_slot<T>(_out, fsrc);
      });
    } else if (is_opt_kind(fld.kind)) {
      dispatch_opt_kind(fld.kind, [&]<class T>(T*) {
        fastbuf_write_opt<T>(_out, fsrc, fld, omit_null_opt, emit_prefix);
      });
    } else if (is_vec_kind(fld.kind)) {
      emit_prefix(fld);
      dispatch_vec_kind(fld.kind, [&]<class E>(E*) {
        fastbuf_write_vec_ref(
            _out, *reinterpret_cast<const std::vector<E>*>(fsrc));
      });
    } else if (is_map_kind(fld.kind)) {
      emit_prefix(fld);
      dispatch_map_kind(fld.kind, [&]<class V>(V*) {
        fastbuf_write_map<V>(_out, fsrc);
      });
    } else if (fld.kind == FieldKind::NestedStruct) {
      emit_prefix(fld);
      write_struct_fastbuf(_out, fsrc,
                           static_cast<const JsonStructDesc*>(fld.extra),
                           _proc_flags);
    } else if (fld.kind == FieldKind::VecNestedStruct) {
      emit_prefix(fld);
      _out.put('[');
      const auto* ops = static_cast<const JsonVecStructOps*>(fld.extra);
      const JsonStructDesc* sub = ops->get_desc();
      std::size_t n = 0;
      const char* elem_base =
          static_cast<const char*>(ops->data_and_size(fsrc, &n));
      const std::size_t stride = static_cast<std::size_t>(sub->struct_size);
      for (std::size_t j = 0; j < n; ++j) {
        if (j != 0) _out.put(',');
        write_struct_fastbuf(_out, elem_base + j * stride, sub, _proc_flags);
      }
      _out.put(']');
    } else if (fld.kind == FieldKind::MapStrNestedStruct) {
      emit_prefix(fld);
      _out.put('{');
      const auto* ops = static_cast<const JsonMapStructOps*>(fld.extra);
      FastBufMapEmitCtx ctx{&_out, ops->get_desc(), _proc_flags, true};
      ops->for_each(fsrc, &ctx, &fastbuf_emit_map_struct_entry);
      _out.put('}');
    }
  }
  _out.put(no_field_names ? ']' : '}');
}

#endif  // YYJSON_VERSION_HEX >= 0x000A00

// ---------------------------------------------------------------------------
// Compiled yyjson_mut_doc DOM Writer (for flags != 0 or hybrid Fallback structs)
// ---------------------------------------------------------------------------

void dom_add_val(yyjson_mut_doc* _doc, yyjson_mut_val* _container,
                 const bool _is_arr, const JsonFieldDesc& _fld,
                 yyjson_mut_val* _val) {
  // Field names live in static constexpr DirectFieldNames::buffer_.
  const bool ok = _is_arr
                      ? yyjson_mut_arr_add_val(_container, _val)
                      : yyjson_mut_obj_add(
                            _container,
                            yyjson_mut_strn(_doc, _fld.name_data, _fld.name_len),
                            _val);
  if (!ok) [[unlikely]] {
    throw std::runtime_error("Could not add field to JSON output.");
  }
}

template <class ElemT>
yyjson_mut_val* dom_make_vec(yyjson_mut_doc* _doc,
                             const std::vector<ElemT>& _vec);

template <class T>
RFL_ALWAYS_INLINE yyjson_mut_val* dom_make_value(yyjson_mut_doc* _doc,
                                                 const T& _v) noexcept {
  if constexpr (std::is_same_v<T, bool>) {
    return yyjson_mut_bool(_doc, _v);
  } else if constexpr (std::is_same_v<T, std::string>) {
    return yyjson_mut_strncpy(_doc, _v.data(), _v.size());
  } else if constexpr (std::is_same_v<T, std::vector<std::int64_t>>) {
    return dom_make_vec(_doc, _v);
  } else if constexpr (std::is_floating_point_v<T>) {
    return yyjson_mut_real(_doc, static_cast<double>(_v));
  } else if constexpr (std::is_unsigned_v<T>) {
    return yyjson_mut_uint(_doc, static_cast<std::uint64_t>(_v));
  } else {
    return yyjson_mut_sint(_doc, static_cast<std::int64_t>(_v));
  }
}

template <class ElemT>
yyjson_mut_val* dom_make_vec(yyjson_mut_doc* _doc,
                             const std::vector<ElemT>& _vec) {
  yyjson_mut_val* arr = yyjson_mut_arr(_doc);
  if constexpr (std::is_same_v<ElemT, bool>) {
    for (std::size_t j = 0, n = _vec.size(); j < n; ++j) {
      yyjson_mut_arr_add_bool(_doc, arr, _vec[j]);
    }
  } else {
    for (const auto& v : _vec) {
      yyjson_mut_arr_add_val(arr, dom_make_value(_doc, v));
    }
  }
  return arr;
}

template <class T>
RFL_ALWAYS_INLINE void dom_write_scalar(yyjson_mut_doc* _doc,
                                        yyjson_mut_val* _container,
                                        const bool _is_arr,
                                        const JsonFieldDesc& _fld,
                                        const char* _fsrc) {
  if constexpr (std::is_same_v<T, std::string>) {
    dom_add_val(
        _doc, _container, _is_arr, _fld,
        dom_make_value(_doc, *reinterpret_cast<const std::string*>(_fsrc)));
  } else {
    T v{};
    std::memcpy(&v, _fsrc, sizeof(v));
    dom_add_val(_doc, _container, _is_arr, _fld, dom_make_value(_doc, v));
  }
}

template <class T>
RFL_ALWAYS_INLINE void dom_write_opt(yyjson_mut_doc* _doc,
                                     yyjson_mut_val* _container,
                                     const bool _is_arr, const bool _omit_null,
                                     const JsonFieldDesc& _fld,
                                     const char* _fsrc) {
  const auto& opt = *reinterpret_cast<const std::optional<T>*>(_fsrc);
  if (!opt.has_value()) {
    if (!_omit_null) {
      dom_add_val(_doc, _container, _is_arr, _fld, yyjson_mut_null(_doc));
    }
  } else {
    dom_add_val(_doc, _container, _is_arr, _fld, dom_make_value(_doc, *opt));
  }
}

template <class ValT>
void dom_write_map(yyjson_mut_doc* _doc, yyjson_mut_val* _container,
                   const bool _is_arr, const JsonFieldDesc& _fld,
                   const char* _fsrc) {
  yyjson_mut_val* obj = yyjson_mut_obj(_doc);
  dom_add_val(_doc, _container, _is_arr, _fld, obj);
  for (const auto& [k, v] :
       *reinterpret_cast<const std::map<std::string, ValT>*>(_fsrc)) {
    yyjson_mut_obj_add(obj, yyjson_mut_strncpy(_doc, k.data(), k.size()),
                       dom_make_value(_doc, v));
  }
}

void write_struct_dom_into(const Writer* _w, yyjson_mut_doc* _doc,
                           yyjson_mut_val* _container, const void* _src,
                           const JsonStructDesc* _desc,
                           std::uint32_t _proc_flags);

struct DomMapEmitCtx {
  const Writer* w;
  yyjson_mut_doc* doc;
  yyjson_mut_val* map_obj;
  const JsonStructDesc* sub_desc;
  std::uint32_t proc_flags;
};

void dom_emit_map_struct_entry(void* _ctx_void, const char* _key,
                               const std::size_t _key_len, const void* _val) {
  auto* ctx = static_cast<DomMapEmitCtx*>(_ctx_void);
  const bool sub_arr = (ctx->proc_flags & VmProcFlag::kNoFieldNames) != 0;
  yyjson_mut_val* child =
      sub_arr ? yyjson_mut_arr(ctx->doc) : yyjson_mut_obj(ctx->doc);
  if (!yyjson_mut_obj_add(ctx->map_obj,
                          yyjson_mut_strncpy(ctx->doc, _key, _key_len), child))
      [[unlikely]] {
    throw std::runtime_error("Could not add map entry to JSON object.");
  }
  write_struct_dom_into(ctx->w, ctx->doc, child, _val, ctx->sub_desc,
                        ctx->proc_flags);
}

void write_struct_dom_into(const Writer* _w, yyjson_mut_doc* _doc,
                           yyjson_mut_val* _container, const void* _src,
                           const JsonStructDesc* _desc,
                           const std::uint32_t _proc_flags) {
  const bool no_field_names = (_proc_flags & VmProcFlag::kNoFieldNames) != 0;
  const bool omit_null_opt =
      !no_field_names && (_proc_flags & VmProcFlag::kAllRequired) == 0;

  const char* const base = static_cast<const char*>(_src);
  const JsonFieldDesc* const fields = _desc->fields;
  const std::uint32_t nf = _desc->num_fields;

  for (std::uint32_t i = 0; i < nf; ++i) {
    const JsonFieldDesc& fld = fields[i];
    const char* const fsrc = base + fld.offset;
    if (is_scalar_kind(fld.kind)) [[likely]] {
      dispatch_scalar_kind(fld.kind, [&]<class T>(T*) {
        dom_write_scalar<T>(_doc, _container, no_field_names, fld, fsrc);
      });
    } else if (is_opt_kind(fld.kind)) {
      dispatch_opt_kind(fld.kind, [&]<class T>(T*) {
        dom_write_opt<T>(_doc, _container, no_field_names, omit_null_opt, fld,
                         fsrc);
      });
    } else if (is_vec_kind(fld.kind)) {
      dispatch_vec_kind(fld.kind, [&]<class E>(E*) {
        dom_add_val(
            _doc, _container, no_field_names, fld,
            dom_make_vec(_doc, *reinterpret_cast<const std::vector<E>*>(fsrc)));
      });
    } else if (is_map_kind(fld.kind)) {
      dispatch_map_kind(fld.kind, [&]<class V>(V*) {
        dom_write_map<V>(_doc, _container, no_field_names, fld, fsrc);
      });
    } else if (fld.kind == FieldKind::NestedStruct) {
      yyjson_mut_val* child =
          no_field_names ? yyjson_mut_arr(_doc) : yyjson_mut_obj(_doc);
      dom_add_val(_doc, _container, no_field_names, fld, child);
      write_struct_dom_into(_w, _doc, child, fsrc,
                            static_cast<const JsonStructDesc*>(fld.extra),
                            _proc_flags);
    } else if (fld.kind == FieldKind::VecNestedStruct) {
      yyjson_mut_val* arr = yyjson_mut_arr(_doc);
      dom_add_val(_doc, _container, no_field_names, fld, arr);
      const auto* ops = static_cast<const JsonVecStructOps*>(fld.extra);
      const JsonStructDesc* sub = ops->get_desc();
      std::size_t n = 0;
      const char* elem_base =
          static_cast<const char*>(ops->data_and_size(fsrc, &n));
      const std::size_t stride = static_cast<std::size_t>(sub->struct_size);
      for (std::size_t j = 0; j < n; ++j) {
        yyjson_mut_val* child =
            no_field_names ? yyjson_mut_arr(_doc) : yyjson_mut_obj(_doc);
        yyjson_mut_arr_add_val(arr, child);
        write_struct_dom_into(_w, _doc, child, elem_base + j * stride, sub,
                              _proc_flags);
      }
    } else if (fld.kind == FieldKind::MapStrNestedStruct) {
      yyjson_mut_val* obj = yyjson_mut_obj(_doc);
      dom_add_val(_doc, _container, no_field_names, fld, obj);
      const auto* ops = static_cast<const JsonMapStructOps*>(fld.extra);
      DomMapEmitCtx ctx{_w, _doc, obj, ops->get_desc(), _proc_flags};
      ops->for_each(fsrc, &ctx, &dom_emit_map_struct_entry);
    } else if (fld.kind == FieldKind::Fallback) {
      if ((fld.flags & VmFieldFlag::kExtraFields) != 0) {
        Writer::OutputObjectType out_obj(_container);
        _desc->extra_ops->write_obj(static_cast<const void*>(_w), fsrc,
                                    &out_obj);
      } else {
        const auto* ops = static_cast<const JsonFallbackOps*>(fld.extra);
        if (no_field_names) {
          Writer::OutputArrayType out_arr(_container);
          ops->write_arr(static_cast<const void*>(_w), fsrc, &out_arr);
        } else {
          Writer::OutputObjectType out_obj(_container);
          ops->write_obj(static_cast<const void*>(_w),
                         std::string_view(fld.name_data, fld.name_len), fsrc,
                         &out_obj);
        }
      }
    }
  }
}

struct StackBumpAlc {
  char* cur;
  char* end;
  char* last_ptr;
  std::size_t last_size;

  static void* alloc_fn(void* _ctx, std::size_t _size) noexcept {
    auto* self = static_cast<StackBumpAlc*>(_ctx);
    const std::size_t aligned = (_size + 15u) & ~std::size_t{15};
    if (aligned < _size ||
        static_cast<std::size_t>(self->end - self->cur) < aligned) [[unlikely]] {
      return nullptr;
    }
    char* p = self->cur;
    self->cur = p + aligned;
    self->last_ptr = p;
    self->last_size = aligned;
    return p;
  }

  static void* realloc_fn(void* _ctx, void* _ptr, std::size_t _old_size,
                          std::size_t _size) noexcept {
    if (!_ptr) return alloc_fn(_ctx, _size);
    auto* self = static_cast<StackBumpAlc*>(_ctx);
    const std::size_t aligned = (_size + 15u) & ~std::size_t{15};
    if (aligned < _size) [[unlikely]] return nullptr;
    if (_ptr == self->last_ptr) {
      if (aligned <= self->last_size) {
        self->cur = self->last_ptr + aligned;
        self->last_size = aligned;
        return _ptr;
      }
      const std::size_t extra = aligned - self->last_size;
      if (static_cast<std::size_t>(self->end - self->cur) >= extra) {
        self->cur += extra;
        self->last_size = aligned;
        return _ptr;
      }
      return nullptr;
    }
    void* next = alloc_fn(_ctx, _size);
    if (!next) [[unlikely]] return nullptr;
    const std::size_t copy_n = _old_size < _size ? _old_size : _size;
    if (copy_n > 0) std::memcpy(next, _ptr, copy_n);
    return next;
  }

  static void free_fn(void*, void*) noexcept {}
};

template <bool _uninit, std::size_t _PoolBytes>
RFL_NOINLINE std::optional<Error> read_vm_json_str_pooled(
    const std::string_view _json_str, const std::uint32_t _yyjson_flags,
    void* _dst, const JsonStructDesc* _desc, const std::uint32_t _proc_flags,
    const bool _check_required) {
  alignas(16) char stack_pool[_PoolBytes];
  StackBumpAlc bump{stack_pool, stack_pool + _PoolBytes, nullptr, 0};
  const yyjson_alc alc{&StackBumpAlc::alloc_fn, &StackBumpAlc::realloc_fn,
                       &StackBumpAlc::free_fn, &bump};
  yyjson_read_err err{};
  yyjson_doc* doc = yyjson_read_opts(const_cast<char*>(_json_str.data()),
                                     _json_str.size(), _yyjson_flags, &alc,
                                     &err);
  if (doc) [[likely]] {
    std::optional<Error> out_err;
    read_struct_impl<_uninit>(yyjson_doc_get_root(doc), _dst, _desc,
                              _proc_flags, _check_required, 0, false, out_err);
    return out_err;
  }
  if (err.code == YYJSON_READ_ERROR_MEMORY_ALLOCATION) [[unlikely]] {
    doc = yyjson_read_opts(const_cast<char*>(_json_str.data()),
                           _json_str.size(), _yyjson_flags, nullptr, &err);
    if (doc) {
      ScopeGuard free_doc{[doc]() noexcept { yyjson_doc_free(doc); }};
      std::optional<Error> out_err;
      read_struct_impl<_uninit>(yyjson_doc_get_root(doc), _dst, _desc,
                                _proc_flags, _check_required, 0, false,
                                out_err);
      return out_err;
    }
  }
  return Error("Could not parse document: " +
               std::string(err.msg ? err.msg : "invalid JSON"));
}

template <bool _uninit>
std::optional<Error> read_vm_json_str_impl(
    const std::string_view _json_str, const std::uint32_t _yyjson_flags,
    void* _dst, const JsonStructDesc* _desc, const std::uint32_t _proc_flags,
    const bool _check_required) {
  if ((_yyjson_flags & YYJSON_READ_INSITU) != 0) [[unlikely]] {
    return Error("YYJSON_READ_INSITU is not supported");
  }
  const std::size_t max_mem =
      yyjson_read_max_memory_usage(_json_str.size(), _yyjson_flags);
  if (max_mem <= kSmallStackPoolBytes) {
    return read_vm_json_str_pooled<_uninit, kSmallStackPoolBytes>(
        _json_str, _yyjson_flags, _dst, _desc, _proc_flags, _check_required);
  }
  if (max_mem <= kMedStackPoolBytes) {
    return read_vm_json_str_pooled<_uninit, kMedStackPoolBytes>(
        _json_str, _yyjson_flags, _dst, _desc, _proc_flags, _check_required);
  }
  yyjson_read_err err{};
  yyjson_doc* doc = yyjson_read_opts(const_cast<char*>(_json_str.data()),
                                     _json_str.size(), _yyjson_flags, nullptr,
                                     &err);
  if (!doc) [[unlikely]] {
    return Error("Could not parse document: " +
                 std::string(err.msg ? err.msg : "invalid JSON"));
  }
  ScopeGuard free_doc{[doc]() noexcept { yyjson_doc_free(doc); }};
  std::optional<Error> out_err;
  read_struct_impl<_uninit>(yyjson_doc_get_root(doc), _dst, _desc, _proc_flags,
                            _check_required, 0, false, out_err);
  return out_err;
}

template <class SinkFn>
auto write_vm_json_to(const void* _src, const JsonStructDesc* _desc,
                      const std::uint32_t _proc_flags,
                      const std::uint32_t _yyjson_flags, SinkFn&& _sink) {
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00
  if (_yyjson_flags == 0 && can_use_fastbuf(_desc)) [[likely]] {
    VmFastBuf buf;
    write_struct_fastbuf(buf, _src, _desc, _proc_flags);
    return _sink(buf.data, buf.size());
  }
#endif
  Writer w;
  write_vm_json_dom(&w, _src, _desc, _proc_flags, VmDomParentKind::Root, {},
                    nullptr);
  std::size_t len = 0;
  yyjson_write_err err{};
  char* json_c_str =
      yyjson_mut_write_opts(w.doc(), _yyjson_flags, nullptr, &len, &err);
  if (!json_c_str) [[unlikely]] {
    throw std::runtime_error("An error occured while writing to JSON: " +
                             std::string(err.msg ? err.msg : "unknown error"));
  }
  ScopeGuard free_str{[json_c_str]() noexcept { std::free(json_c_str); }};
  return _sink(json_c_str, len);
}

}  // namespace

std::optional<Error> read_vm_json_str_uninit(
    const std::string_view _json_str, const std::uint32_t _yyjson_flags,
    void* _dst, const JsonStructDesc* _desc, const std::uint32_t _proc_flags) {
  return read_vm_json_str_impl<true>(_json_str, _yyjson_flags, _dst, _desc,
                                     _proc_flags, true);
}

std::optional<Error> read_vm_json_str_default(
    const std::string_view _json_str, const std::uint32_t _yyjson_flags,
    void* _dst, const JsonStructDesc* _desc, const std::uint32_t _proc_flags,
    const bool _check_required) {
  return read_vm_json_str_impl<false>(_json_str, _yyjson_flags, _dst, _desc,
                                      _proc_flags, _check_required);
}

std::optional<Error> read_vm_json_val_uninit(const void* _yyval, void* _dst,
                                             const JsonStructDesc* _desc,
                                             const std::uint32_t _proc_flags) {
  std::optional<Error> out_err;
  read_struct_impl<true>(
      const_cast<yyjson_val*>(static_cast<const yyjson_val*>(_yyval)), _dst,
      _desc, _proc_flags, true, 0, false, out_err);
  return out_err;
}

std::optional<Error> read_vm_json_val_default(
    const void* _yyval, void* _dst, const JsonStructDesc* _desc,
    const std::uint32_t _proc_flags, const bool _check_required) {
  std::optional<Error> out_err;
  read_struct_impl<false>(
      const_cast<yyjson_val*>(static_cast<const yyjson_val*>(_yyval)), _dst,
      _desc, _proc_flags, _check_required, 0, false, out_err);
  return out_err;
}

std::string write_vm_json_str(const void* _src, const JsonStructDesc* _desc,
                              const std::uint32_t _proc_flags,
                              const std::uint32_t _yyjson_flags) {
  return write_vm_json_to(
      _src, _desc, _proc_flags, _yyjson_flags,
      [](const char* _data, const std::size_t _len) {
        return std::string(_data, _len);
      });
}

void write_vm_json_stream(const void* _src, const JsonStructDesc* _desc,
                          const std::uint32_t _proc_flags,
                          const std::uint32_t _yyjson_flags,
                          std::ostream& _stream) {
  write_vm_json_to(_src, _desc, _proc_flags, _yyjson_flags,
                   [&_stream](const char* _data, const std::size_t _len) {
                     _stream.write(_data, static_cast<std::streamsize>(_len));
                   });
}

void write_vm_json_dom(const void* _writer, const void* _src,
                       const JsonStructDesc* _desc,
                       const std::uint32_t _proc_flags,
                       const VmDomParentKind _parent_kind,
                       const std::string_view _parent_key, void* _parent_val) {
  const auto* w = static_cast<const Writer*>(_writer);
  yyjson_mut_doc* const doc = w->doc();
  const bool no_field_names = (_proc_flags & VmProcFlag::kNoFieldNames) != 0;
  yyjson_mut_val* container =
      no_field_names ? yyjson_mut_arr(doc) : yyjson_mut_obj(doc);
  if (_parent_kind == VmDomParentKind::Root) {
    yyjson_mut_doc_set_root(doc, container);
  } else if (_parent_kind == VmDomParentKind::Object) {
    if (!yyjson_mut_obj_add(
            static_cast<yyjson_mut_val*>(_parent_val),
            yyjson_mut_strncpy(doc, _parent_key.data(), _parent_key.size()),
            container)) [[unlikely]] {
      throw std::runtime_error("Could not add field '" +
                               std::string(_parent_key) + "' to object.");
    }
  } else {
    if (!yyjson_mut_arr_add_val(static_cast<yyjson_mut_val*>(_parent_val),
                                container)) [[unlikely]] {
      throw std::runtime_error("Adding nested container to array failed.");
    }
  }
  write_struct_dom_into(w, doc, container, _src, _desc, _proc_flags);
}

}  // namespace rfl::json::internal
