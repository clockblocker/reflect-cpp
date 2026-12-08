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
#include <charconv>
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
    case FieldKind::VecVecTupleF64F64:
      destroy_at_ptr<std::vector<std::vector<std::tuple<double, double>>>>(
          _fdst);
      return;
    case FieldKind::SingleLiteral:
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
    case FieldKind::SingleLiteral: {
      const auto* lit = static_cast<const JsonSingleLiteralDesc*>(_fld.extra);
      const char* s = yyjson_get_str(_val);
      if (!s) [[unlikely]] {
        return fail_msg(_err_out, "Could not cast to string.");
      }
      const std::size_t len = yyjson_get_len(_val);
      if (len != lit->len ||
          (len > 0 && std::memcmp(s, lit->str, len) != 0)) [[unlikely]] {
        std::string msg = "String '";
        msg.append(s, len);
        msg += "' did not match expected literal '";
        msg.append(lit->str, lit->len);
        msg += "'.";
        return fail_err(_err_out, Error(std::move(msg)));
      }
      std::uint8_t zero = 0;
      std::memcpy(_fdst, &zero, 1);
      _is_set = true;
      return true;
    }
    case FieldKind::VecVecTupleF64F64: {
      using Outer = std::vector<std::vector<std::tuple<double, double>>>;
      if (!yyjson_is_arr(_val)) [[unlikely]] {
        return fail_msg(_err_out, "Could not cast to array!");
      }
      return read_container_inplace<Outer, _uninit>(
          _fdst, _is_set, [_val, &_err_out](Outer& _outer) -> bool {
            const std::size_t n0 = yyjson_arr_size(_val);
            _outer.reserve(n0);
            std::size_t i0 = 0, m0 = 0;
            yyjson_val* v0 = nullptr;
            yyjson_arr_foreach(_val, i0, m0, v0) {
              if (!yyjson_is_arr(v0)) [[unlikely]] {
                return fail_err(
                    _err_out,
                    parsing::wrap_error("", i0, Error("Could not cast to array!")));
              }
              auto& ring = _outer.emplace_back();
              const std::size_t n1 = yyjson_arr_size(v0);
              ring.reserve(n1);
              std::size_t i1 = 0, m1 = 0;
              yyjson_val* v1 = nullptr;
              yyjson_arr_foreach(v0, i1, m1, v1) {
                if (!yyjson_is_arr(v1) || yyjson_arr_size(v1) != 2) [[unlikely]] {
                  return fail_err(
                      _err_out,
                      parsing::wrap_error("", i0, Error("Could not cast to tuple!")));
                }
                yyjson_val* e0 = yyjson_arr_get_first(v1);
                yyjson_val* e1 = unsafe_yyjson_get_next(e0);
                double d0 = 0.0, d1 = 0.0;
                if (const char* em = parse_scalar(e0, d0)) [[unlikely]] {
                  return fail_err(_err_out, parsing::wrap_error("", i0, Error(em)));
                }
                if (const char* em = parse_scalar(e1, d1)) [[unlikely]] {
                  return fail_err(_err_out, parsing::wrap_error("", i0, Error(em)));
                }
                ring.emplace_back(d0, d1);
              }
            }
            return true;
          });
    }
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
// Direct-to-Buffer Fast JSON Writer (unified with rfl::json::Writer::DirectJsonBuf)
// Requires yyjson_write_number (yyjson >= 0.10.0).
// ---------------------------------------------------------------------------

#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00

RFL_ALWAYS_INLINE char* fastbuf_write_double_ptr(char* _p, const double _v) {
  if (_v >= -9007199254740991.0 && _v <= 9007199254740991.0) {
    const std::int64_t iv = static_cast<std::int64_t>(_v);
    if (static_cast<double>(iv) == _v) {
      std::uint64_t u;
      if (iv < 0) {
        *_p++ = '-';
        u = static_cast<std::uint64_t>(-iv);
      } else {
        if (iv == 0 && std::signbit(_v)) [[unlikely]] *_p++ = '-';
        u = static_cast<std::uint64_t>(iv);
      }
      _p = DirectJsonBuf::write_u64_raw(_p, u);
      *_p++ = '.';
      *_p++ = '0';
      return _p;
    }
  }
  if (!std::isfinite(_v)) [[unlikely]] {
    throw std::runtime_error(
        "An error occured while writing to JSON: nan or inf number is not "
        "allowed");
  }
  yyjson_val jv;
  jv.tag = static_cast<std::uint64_t>(YYJSON_TYPE_NUM) |
           static_cast<std::uint64_t>(YYJSON_SUBTYPE_REAL);
  jv.uni.f64 = _v;
  char* next = yyjson_write_number(&jv, _p);
  if (!next) [[unlikely]] {
    throw std::runtime_error(
        "An error occured while writing to JSON: failed to format number");
  }
  return next;
}

RFL_ALWAYS_INLINE void fastbuf_write_double_inline(DirectJsonBuf& _out,
                                                   const double _v) {
  _out.ensure(48);
  _out.ptr = fastbuf_write_double_ptr(_out.ptr, _v);
}

RFL_ALWAYS_INLINE char* fastbuf_write_num_ptr(char* _p, const char* _fsrc,
                                              const FieldKind _kind) {
  switch (_kind) {
    case FieldKind::Bool: {
      bool b = false;
      std::memcpy(&b, _fsrc, sizeof(b));
      if (b) {
        std::memcpy(_p, "true", 4);
        return _p + 4;
      }
      std::memcpy(_p, "false", 5);
      return _p + 5;
    }
    case FieldKind::I8:
    case FieldKind::I16:
    case FieldKind::I32:
    case FieldKind::I64: {
      std::int64_t v = 0;
      if (_kind == FieldKind::I64) {
        std::memcpy(&v, _fsrc, 8);
      } else if (_kind == FieldKind::I32) {
        std::int32_t t = 0;
        std::memcpy(&t, _fsrc, 4);
        v = t;
      } else if (_kind == FieldKind::I16) {
        std::int16_t t = 0;
        std::memcpy(&t, _fsrc, 2);
        v = t;
      } else {
        std::int8_t t = 0;
        std::memcpy(&t, _fsrc, 1);
        v = t;
      }
      std::uint64_t u;
      if (v < 0) {
        *_p++ = '-';
        u = static_cast<std::uint64_t>(-(v + 1)) + 1u;
      } else {
        u = static_cast<std::uint64_t>(v);
      }
      return DirectJsonBuf::write_u64_raw(_p, u);
    }
    case FieldKind::U8:
    case FieldKind::U16:
    case FieldKind::U32:
    case FieldKind::U64: {
      std::uint64_t u = 0;
      if (_kind == FieldKind::U64) {
        std::memcpy(&u, _fsrc, 8);
      } else if (_kind == FieldKind::U32) {
        std::uint32_t t = 0;
        std::memcpy(&t, _fsrc, 4);
        u = t;
      } else if (_kind == FieldKind::U16) {
        std::uint16_t t = 0;
        std::memcpy(&t, _fsrc, 2);
        u = t;
      } else {
        std::uint8_t t = 0;
        std::memcpy(&t, _fsrc, 1);
        u = t;
      }
      return DirectJsonBuf::write_u64_raw(_p, u);
    }
    case FieldKind::F32: {
      float f = 0.0f;
      std::memcpy(&f, _fsrc, 4);
      return fastbuf_write_double_ptr(_p, static_cast<double>(f));
    }
    case FieldKind::F64: {
      double d = 0.0;
      std::memcpy(&d, _fsrc, 8);
      return fastbuf_write_double_ptr(_p, d);
    }
    default:
      return _p;
  }
}

RFL_ALWAYS_INLINE void fastbuf_write_key(DirectJsonBuf& _out,
                                         const JsonFieldDesc& _fld,
                                         const bool _first) {
  if ((_fld.flags & VmFieldFlag::kNameSimple) != 0) [[likely]] {
    const std::size_t n = _fld.name_len;
    if (n > std::numeric_limits<std::size_t>::max() - 4) [[unlikely]] {
      throw std::bad_alloc();
    }
    _out.ensure(n + 4);
    char* p = _out.ptr;
    if (!_first) *p++ = ',';
    *p++ = '"';
    if (n > 0) {
      std::memcpy(p, _fld.name_data, n);
      p += n;
    }
    *p++ = '"';
    *p++ = ':';
    _out.ptr = p;
  } else {
    _out.write_key(std::string_view(_fld.name_data, _fld.name_len), !_first);
  }
}

template <class ElemT>
void fastbuf_write_vec_ref(DirectJsonBuf& _out, const std::vector<ElemT>& _vec);

template <class T>
RFL_ALWAYS_INLINE void fastbuf_write_value(DirectJsonBuf& _out, const T& _v) {
  if constexpr (std::is_same_v<T, bool>) {
    _out.write_bool(_v);
  } else if constexpr (std::is_same_v<T, std::string>) {
    _out.write_string(_v.data(), _v.size());
  } else if constexpr (std::is_same_v<T, std::vector<std::int64_t>>) {
    fastbuf_write_vec_ref(_out, _v);
  } else if constexpr (std::is_floating_point_v<T>) {
    fastbuf_write_double_inline(_out, static_cast<double>(_v));
  } else if constexpr (std::is_unsigned_v<T>) {
    _out.write_u64(static_cast<std::uint64_t>(_v));
  } else {
    _out.write_i64(static_cast<std::int64_t>(_v));
  }
}

template <class ElemT>
void fastbuf_write_vec_ref(DirectJsonBuf& _out, const std::vector<ElemT>& _vec) {
  const std::size_t n = _vec.size();
  if (n == 0) {
    _out.append("[]", 2);
    return;
  }
  if constexpr (std::is_same_v<ElemT, bool>) {
    _out.ensure(n * 6 + 2);
    char* p = _out.ptr;
    *p++ = '[';
    for (std::size_t j = 0; j < n; ++j) {
      if (j != 0) *p++ = ',';
      if (_vec[j]) {
        std::memcpy(p, "true", 4);
        p += 4;
      } else {
        std::memcpy(p, "false", 5);
        p += 5;
      }
    }
    *p++ = ']';
    _out.ptr = p;
  } else if constexpr (std::is_integral_v<ElemT>) {
    _out.put('[');
    const ElemT* src = _vec.data();
    std::size_t j = 0;
    while (j < n) {
      const std::size_t chunk = (n - j > 128) ? 128 : (n - j);
      _out.ensure(chunk * 22 + 2);
      char* p = _out.ptr;
      for (std::size_t k = 0; k < chunk; ++k, ++j) {
        if (j != 0) *p++ = ',';
        if constexpr (std::is_signed_v<ElemT>) {
          const std::int64_t v = static_cast<std::int64_t>(src[j]);
          std::uint64_t u;
          if (v < 0) {
            *p++ = '-';
            u = static_cast<std::uint64_t>(-(v + 1)) + 1u;
          } else {
            u = static_cast<std::uint64_t>(v);
          }
          p = DirectJsonBuf::write_u64_raw(p, u);
        } else {
          p = DirectJsonBuf::write_u64_raw(p, static_cast<std::uint64_t>(src[j]));
        }
      }
      _out.ptr = p;
    }
    _out.put(']');
  } else if constexpr (std::is_floating_point_v<ElemT>) {
    _out.put('[');
    const ElemT* src = _vec.data();
    std::size_t j = 0;
    while (j < n) {
      const std::size_t chunk = (n - j > 64) ? 64 : (n - j);
      _out.ensure(chunk * 36 + 2);
      char* p = _out.ptr;
      for (std::size_t k = 0; k < chunk; ++k, ++j) {
        if (j != 0) *p++ = ',';
        const double v = static_cast<double>(src[j]);
        if (!std::isfinite(v)) [[unlikely]] {
          _out.ptr = p;
          throw std::runtime_error(
              "An error occured while writing to JSON: nan or inf number is "
              "not allowed");
        }
        yyjson_val jv;
        jv.tag = static_cast<std::uint64_t>(YYJSON_TYPE_NUM) |
                 static_cast<std::uint64_t>(YYJSON_SUBTYPE_REAL);
        jv.uni.f64 = v;
        p = yyjson_write_number(&jv, p);
      }
      _out.ptr = p;
    }
    _out.put(']');
  } else {
    _out.put('[');
    const ElemT* p = _vec.data();
    for (std::size_t j = 0; j < n; ++j) {
      if (j != 0) _out.put(',');
      fastbuf_write_value(_out, p[j]);
    }
    _out.put(']');
  }
}

template <class T>
RFL_ALWAYS_INLINE void fastbuf_write_scalar_slot(DirectJsonBuf& _out,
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
RFL_ALWAYS_INLINE void fastbuf_write_opt(DirectJsonBuf& _out, const char* _fsrc,
                                         const JsonFieldDesc& _fld,
                                         const bool _omit_null,
                                         EmitPrefixFn&& _emit_prefix) {
  const auto& opt = *reinterpret_cast<const std::optional<T>*>(_fsrc);
  if (!opt.has_value()) {
    if (_omit_null) return;
    _emit_prefix(_fld);
    _out.write_null();
  } else {
    _emit_prefix(_fld);
    fastbuf_write_value(_out, *opt);
  }
}

template <class ValT>
void fastbuf_write_map(DirectJsonBuf& _out, const char* _fsrc) {
  _out.put('{');
  bool mfirst = true;
  for (const auto& [k, v] :
       *reinterpret_cast<const std::map<std::string, ValT>*>(_fsrc)) {
    _out.write_key(k, !mfirst);
    mfirst = false;
    fastbuf_write_value(_out, v);
  }
  _out.put('}');
}

void write_struct_fastbuf(DirectJsonBuf& _out, const Writer* _w,
                          const void* _src, const JsonStructDesc* _desc,
                          std::uint32_t _proc_flags);

struct FastBufMapEmitCtx {
  DirectJsonBuf* out;
  const Writer* w;
  const JsonStructDesc* sub_desc;
  std::uint32_t proc_flags;
  bool first;
};

void fastbuf_emit_map_struct_entry(void* _ctx_void, const char* _key,
                                   const std::size_t _key_len,
                                   const void* _val) {
  auto* ctx = static_cast<FastBufMapEmitCtx*>(_ctx_void);
  ctx->out->write_key(std::string_view(_key, _key_len), !ctx->first);
  ctx->first = false;
  write_struct_fastbuf(*ctx->out, ctx->w, _val, ctx->sub_desc, ctx->proc_flags);
}

void write_struct_fastbuf(DirectJsonBuf& _out, const Writer* _w,
                          const void* _src, const JsonStructDesc* _desc,
                          const std::uint32_t _proc_flags) {
  const bool no_field_names = (_proc_flags & VmProcFlag::kNoFieldNames) != 0;
  const bool omit_null_opt =
      !no_field_names && (_proc_flags & VmProcFlag::kAllRequired) == 0;
  const std::uint64_t opt_fb_mask =
      (omit_null_opt && _desc->opt_fallback_mask != nullptr)
          ? _desc->opt_fallback_mask(_src)
          : ~std::uint64_t{0};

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
      write_struct_fastbuf(_out, _w, fsrc,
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
      if (n > 0) {
        const JsonFieldDesc* const sub_fields = sub->fields;
        const std::uint32_t sub_nf = sub->num_fields;
        bool all_simple_nums = !no_field_names && sub_nf > 0;
        std::size_t est_per_elem = 3;
        std::size_t max_elem_bytes = 3;
        for (std::uint32_t fi = 0; fi < sub_nf; ++fi) {
          const JsonFieldDesc& sf = sub_fields[fi];
          const bool is_num = sf.kind <= FieldKind::F64;
          if (!is_num || (sf.flags & VmFieldFlag::kNameSimple) == 0) {
            all_simple_nums = false;
          }
          if ((sf.flags & VmFieldFlag::kOptional) == 0) {
            est_per_elem += sf.name_len + (no_field_names ? 5 : 9);
          }
          if (all_simple_nums) {
            max_elem_bytes += sf.name_len + 4 + 48;
          }
        }
        if (est_per_elem <= (std::size_t{1} << 27) / n) {
          _out.ensure(n * est_per_elem + 2);
        }
        if (all_simple_nums) {
          char* p = _out.ptr;
          char* end = _out.end;
          for (std::size_t j = 0; j < n; ++j) {
            if (static_cast<std::size_t>(end - p) < max_elem_bytes)
                [[unlikely]] {
              _out.ptr = p;
              _out.ensure(max_elem_bytes);
              p = _out.ptr;
              end = _out.end;
            }
            if (j != 0) *p++ = ',';
            *p++ = '{';
            const char* const elem = elem_base + j * stride;
            for (std::uint32_t fi = 0; fi < sub_nf; ++fi) {
              if (fi != 0) *p++ = ',';
              const JsonFieldDesc& sf = sub_fields[fi];
              *p++ = '"';
              if (sf.name_len > 0) {
                std::memcpy(p, sf.name_data, sf.name_len);
                p += sf.name_len;
              }
              *p++ = '"';
              *p++ = ':';
              p = fastbuf_write_num_ptr(p, elem + sf.offset, sf.kind);
            }
            *p++ = '}';
          }
          _out.ptr = p;
        } else {
          for (std::size_t j = 0; j < n; ++j) {
            if (j != 0) _out.put(',');
            write_struct_fastbuf(_out, _w, elem_base + j * stride, sub,
                                 _proc_flags);
          }
        }
      }
      _out.put(']');
    } else if (fld.kind == FieldKind::MapStrNestedStruct) {
      emit_prefix(fld);
      _out.put('{');
      const auto* ops = static_cast<const JsonMapStructOps*>(fld.extra);
      FastBufMapEmitCtx ctx{&_out, _w, ops->get_desc(), _proc_flags, true};
      ops->for_each(fsrc, &ctx, &fastbuf_emit_map_struct_entry);
      _out.put('}');
    } else if (fld.kind == FieldKind::SingleLiteral) {
      emit_prefix(fld);
      const auto* lit = static_cast<const JsonSingleLiteralDesc*>(fld.extra);
      if (lit->simple) [[likely]] {
        _out.ensure(lit->len + 2);
        char* p = _out.ptr;
        *p++ = '"';
        if (lit->len > 0) {
          std::memcpy(p, lit->str, lit->len);
          p += lit->len;
        }
        *p++ = '"';
        _out.ptr = p;
      } else {
        _out.write_string(lit->str, lit->len);
      }
    } else if (fld.kind == FieldKind::VecVecTupleF64F64) {
      emit_prefix(fld);
      const auto& outer =
          *reinterpret_cast<const std::vector<
              std::vector<std::tuple<double, double>>>*>(fsrc);
      _out.put('[');
      for (std::size_t r = 0; r < outer.size(); ++r) {
        if (r != 0) _out.put(',');
        const auto& ring = outer[r];
        const std::size_t rn = ring.size();
        _out.put('[');
        std::size_t k = 0;
        while (k < rn) {
          const std::size_t chunk = (rn - k > 32) ? 32 : (rn - k);
          _out.ensure(chunk * 68 + 2);
          char* p = _out.ptr;
          for (std::size_t c = 0; c < chunk; ++c, ++k) {
            if (k != 0) *p++ = ',';
            const double d0 = std::get<0>(ring[k]);
            const double d1 = std::get<1>(ring[k]);
            if (!std::isfinite(d0) || !std::isfinite(d1)) [[unlikely]] {
              _out.ptr = p;
              throw std::runtime_error(
                  "An error occured while writing to JSON: nan or inf number "
                  "is not allowed");
            }
            *p++ = '[';
            yyjson_val jv;
            jv.tag = static_cast<std::uint64_t>(YYJSON_TYPE_NUM) |
                     static_cast<std::uint64_t>(YYJSON_SUBTYPE_REAL);
            jv.uni.f64 = d0;
            p = yyjson_write_number(&jv, p);
            *p++ = ',';
            jv.uni.f64 = d1;
            p = yyjson_write_number(&jv, p);
            *p++ = ']';
          }
          _out.ptr = p;
        }
        _out.put(']');
      }
      _out.put(']');
    } else if (fld.kind == FieldKind::Fallback) {
      if ((fld.flags & VmFieldFlag::kOptFallback) != 0 && omit_null_opt &&
          (opt_fb_mask & (std::uint64_t{1} << i)) == 0) {
        continue;
      }
      if ((fld.flags & VmFieldFlag::kExtraFields) != 0) {
        Writer::OutputObjectType out_obj(nullptr);
        out_obj.has_elem_ = !first;
        _desc->extra_ops->write_obj(static_cast<const void*>(_w), fsrc,
                                    &out_obj);
        first = !out_obj.has_elem_;
      } else {
        const auto* ops = static_cast<const JsonFallbackOps*>(fld.extra);
        if (no_field_names) {
          Writer::OutputArrayType out_arr(nullptr);
          out_arr.has_elem_ = !first;
          ops->write_arr(static_cast<const void*>(_w), fsrc, &out_arr);
          first = !out_arr.has_elem_;
        } else {
          Writer::OutputObjectType out_obj(nullptr);
          out_obj.has_elem_ = !first;
          ops->write_obj(static_cast<const void*>(_w),
                         std::string_view(fld.name_data, fld.name_len), fsrc,
                         &out_obj);
          first = !out_obj.has_elem_;
        }
      }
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
  const std::uint64_t opt_fb_mask =
      (omit_null_opt && _desc->opt_fallback_mask != nullptr)
          ? _desc->opt_fallback_mask(_src)
          : ~std::uint64_t{0};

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
    } else if (fld.kind == FieldKind::SingleLiteral) {
      const auto* lit = static_cast<const JsonSingleLiteralDesc*>(fld.extra);
      dom_add_val(_doc, _container, no_field_names, fld,
                  yyjson_mut_strncpy(_doc, lit->str, lit->len));
    } else if (fld.kind == FieldKind::VecVecTupleF64F64) {
      const auto& outer =
          *reinterpret_cast<const std::vector<
              std::vector<std::tuple<double, double>>>*>(fsrc);
      yyjson_mut_val* a0 = yyjson_mut_arr(_doc);
      dom_add_val(_doc, _container, no_field_names, fld, a0);
      for (const auto& ring : outer) {
        yyjson_mut_val* a1 = yyjson_mut_arr(_doc);
        yyjson_mut_arr_add_val(a0, a1);
        for (const auto& pt : ring) {
          yyjson_mut_val* a2 = yyjson_mut_arr(_doc);
          yyjson_mut_arr_add_real(_doc, a2, std::get<0>(pt));
          yyjson_mut_arr_add_real(_doc, a2, std::get<1>(pt));
          yyjson_mut_arr_add_val(a1, a2);
        }
      }
    } else if (fld.kind == FieldKind::Fallback) {
      if ((fld.flags & VmFieldFlag::kOptFallback) != 0 && omit_null_opt &&
          (opt_fb_mask & (std::uint64_t{1} << i)) == 0) {
        continue;
      }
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

// ---------------------------------------------------------------------------
// Direct Zero-DOM Streaming JSON Reader (`DirectJsonScanner`)
// Speculative strict RFC 8259 single-pass reader bypassing yyjson_doc.
// Compact L1i-resident inner loop, register-local cursor, predicted
// declaration-order key match, and transparent fallback to yyjson + TableVm.
// ---------------------------------------------------------------------------

alignas(64) constexpr std::uint8_t kStreamWsLut[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0,  // 0x09 \t, 0x0A \n, 0x0D \r
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  // 0x20 ' '
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

RFL_ALWAYS_INLINE const char* stream_skip_ws(const char* p,
                                             const char* const _end) noexcept {
  if (p < _end && kStreamWsLut[static_cast<unsigned char>(*p)]) {
    ++p;
    // Skip 8-space indentation chunks right after '\n' in pretty-printed JSON.
    while (static_cast<std::size_t>(_end - p) >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8);
      if (w != 0x2020202020202020ULL) break;
      p += 8;
    }
    while (p < _end && kStreamWsLut[static_cast<unsigned char>(*p)]) {
      ++p;
    }
  }
  return p;
}

RFL_COLD std::size_t stream_validate_utf8(const char* _s, const std::size_t _i,
                                          const std::size_t _len) noexcept {
  const auto byte = [_s](const std::size_t _idx) noexcept {
    return static_cast<unsigned char>(_s[_idx]);
  };
  const unsigned char b0 = byte(_i);
  if (b0 >= 0xC2 && b0 <= 0xDF) {
    if (_i + 1 < _len && (byte(_i + 1) & 0xC0) == 0x80) return 2;
  } else if (b0 >= 0xE0 && b0 <= 0xEF) {
    if (_i + 2 < _len) {
      const unsigned char b1 = byte(_i + 1);
      const unsigned char b2 = byte(_i + 2);
      if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 &&
          !(b0 == 0xE0 && b1 < 0xA0) && !(b0 == 0xED && b1 >= 0xA0)) {
        return 3;
      }
    }
  } else if (b0 >= 0xF0 && b0 <= 0xF4) {
    if (_i + 3 < _len) {
      const unsigned char b1 = byte(_i + 1);
      const unsigned char b2 = byte(_i + 2);
      const unsigned char b3 = byte(_i + 3);
      if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80 &&
          !(b0 == 0xF0 && b1 < 0x90) && !(b0 == 0xF4 && b1 >= 0x90)) {
        return 4;
      }
    }
  }
  return 0;
}

/// Scans a clean printable-ASCII JSON string `"..."` without escapes.
/// Returns pointer right after closing `"` or `nullptr` on escapes/UTF-8/error.
RFL_ALWAYS_INLINE const char* stream_scan_simple_str(
    const char* p, const char* const _end, const char*& _out_ptr,
    std::size_t& _out_len) noexcept {
  if (p >= _end || *p != '"') [[unlikely]] return nullptr;
  ++p;
  const char* const start = p;
  if constexpr (std::endian::native == std::endian::little) {
    while (static_cast<std::size_t>(_end - p) >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8);
      const std::uint64_t m = DirectJsonBuf::swar_has_unsafe(w);
      if (m != 0) {
        p += static_cast<std::size_t>(std::countr_zero(m)) >> 3;
        if (*p == '"') [[likely]] {
          _out_ptr = start;
          _out_len = static_cast<std::size_t>(p - start);
          return p + 1;
        }
        return nullptr;
      }
      p += 8;
    }
  }
  while (p < _end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') {
      _out_ptr = start;
      _out_len = static_cast<std::size_t>(p - start);
      return p + 1;
    }
    if (c < 0x20 || c >= 0x80 || c == '\\') [[unlikely]] return nullptr;
    ++p;
  }
  return nullptr;
}

RFL_COLD RFL_NOINLINE const char* stream_scan_string_slow(
    const char* p, const char* const _end, const char* const _start,
    std::string& _out) {
  _out.assign(_start, static_cast<std::size_t>(p - _start));
  const char* chunk = p;
  while (p < _end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') {
      if (p > chunk) _out.append(chunk, static_cast<std::size_t>(p - chunk));
      return p + 1;
    }
    if (c >= 0x20 && c < 0x80 && c != '\\') [[likely]] {
      ++p;
      continue;
    }
    if (c >= 0x80) {
      const std::size_t rem = static_cast<std::size_t>(_end - p);
      const std::size_t step = stream_validate_utf8(p, 0, rem);
      if (step == 0) return nullptr;
      p += step;
      continue;
    }
    if (c == '\\') {
      if (p > chunk) _out.append(chunk, static_cast<std::size_t>(p - chunk));
      ++p;
      if (p >= _end) return nullptr;
      char unesc = 0;
      switch (*p) {
        case '"': unesc = '"'; break;
        case '\\': unesc = '\\'; break;
        case '/': unesc = '/'; break;
        case 'b': unesc = '\b'; break;
        case 'f': unesc = '\f'; break;
        case 'n': unesc = '\n'; break;
        case 'r': unesc = '\r'; break;
        case 't': unesc = '\t'; break;
        default: return nullptr;  // \uXXXX -> bail cleanly to yyjson
      }
      _out.push_back(unesc);
      ++p;
      chunk = p;
      continue;
    }
    return nullptr;
  }
  return nullptr;
}

template <bool _uninit>
RFL_ALWAYS_INLINE const char* stream_scan_string_into(const char* p,
                                                      const char* const _end,
                                                      void* _fdst) {
  if (p >= _end || *p != '"') [[unlikely]] return nullptr;
  ++p;
  const char* const start = p;
  if constexpr (std::endian::native == std::endian::little) {
    while (static_cast<std::size_t>(_end - p) >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8);
      const std::uint64_t m = DirectJsonBuf::swar_has_unsafe(w);
      if (m != 0) {
        p += static_cast<std::size_t>(std::countr_zero(m)) >> 3;
        if (*p == '"') [[likely]] {
          const std::size_t len = static_cast<std::size_t>(p - start);
          if constexpr (_uninit) {
            ::new (_fdst) std::string(start, len);
          } else {
            std::launder(reinterpret_cast<std::string*>(_fdst))
                ->assign(start, len);
          }
          return p + 1;
        }
        goto slow;
      }
      p += 8;
    }
  }
  while (p < _end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') {
      const std::size_t len = static_cast<std::size_t>(p - start);
      if constexpr (_uninit) {
        ::new (_fdst) std::string(start, len);
      } else {
        std::launder(reinterpret_cast<std::string*>(_fdst))->assign(start, len);
      }
      return p + 1;
    }
    if (c < 0x20 || c >= 0x80 || c == '\\') [[unlikely]] goto slow;
    ++p;
  }
  return nullptr;
slow:
  if constexpr (_uninit) {
    auto* sp = ::new (_fdst) std::string();
    const char* next = stream_scan_string_slow(p, _end, start, *sp);
    if (!next) {
      std::destroy_at(sp);
      return nullptr;
    }
    return next;
  } else {
    auto* sp = std::launder(reinterpret_cast<std::string*>(_fdst));
    return stream_scan_string_slow(p, _end, start, *sp);
  }
}

RFL_ALWAYS_INLINE const char* stream_scan_bool(const char* p,
                                               const char* const _end,
                                               bool& _out) noexcept {
  const std::size_t rem = static_cast<std::size_t>(_end - p);
  if (rem >= 4 && std::memcmp(p, "true", 4) == 0) {
    _out = true;
    return p + 4;
  }
  if (rem >= 5 && std::memcmp(p, "false", 5) == 0) {
    _out = false;
    return p + 5;
  }
  return nullptr;
}

/// Single shared strict RFC 8259 signed 64-bit integer scanner.
RFL_ALWAYS_INLINE const char* stream_scan_i64(const char* p,
                                              const char* const _end,
                                              std::int64_t& _out) noexcept {
  if (p >= _end) [[unlikely]] return nullptr;
  bool neg = false;
  if (*p == '-') {
    neg = true;
    ++p;
    if (p >= _end) [[unlikely]] return nullptr;
  }
  const unsigned char d0 = static_cast<unsigned char>(*p - '0');
  if (d0 > 9) [[unlikely]] return nullptr;
  ++p;
  std::uint64_t val = d0;
  if (d0 == 0) {
    if (p < _end && static_cast<unsigned char>(*p - '0') <= 9) [[unlikely]] {
      return nullptr;
    }
  } else {
    const char* const limit = (p + 17 < _end) ? (p + 17) : _end;
    while (p < limit) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9) break;
      val = val * 10u + d;
      ++p;
    }
    if (p < _end && static_cast<unsigned char>(*p - '0') <= 9) [[unlikely]] {
      return nullptr;  // 19+ digits -> bail to yyjson
    }
  }
  if (p < _end && (*p == '.' || *p == 'e' || *p == 'E')) [[unlikely]] {
    return nullptr;
  }
  _out = neg ? -static_cast<std::int64_t>(val)
             : static_cast<std::int64_t>(val);
  return p;
}

/// Single shared strict RFC 8259 unsigned 64-bit integer scanner.
RFL_ALWAYS_INLINE const char* stream_scan_u64(const char* p,
                                              const char* const _end,
                                              std::uint64_t& _out) noexcept {
  if (p >= _end) [[unlikely]] return nullptr;
  const unsigned char d0 = static_cast<unsigned char>(*p - '0');
  if (d0 > 9) [[unlikely]] return nullptr;
  ++p;
  std::uint64_t val = d0;
  if (d0 == 0) {
    if (p < _end && static_cast<unsigned char>(*p - '0') <= 9) [[unlikely]] {
      return nullptr;
    }
  } else {
    const char* const limit = (p + 17 < _end) ? (p + 17) : _end;
    while (p < limit) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9) break;
      val = val * 10u + d;
      ++p;
    }
    if (p < _end && static_cast<unsigned char>(*p - '0') <= 9) [[unlikely]] {
      return nullptr;  // 19+ digits -> bail to yyjson
    }
  }
  if (p < _end && (*p == '.' || *p == 'e' || *p == 'E')) [[unlikely]] {
    return nullptr;
  }
  _out = val;
  return p;
}

#if defined(__SIZEOF_INT128__)
struct EiselLemirePow10 {
  std::uint64_t hi;
  std::uint64_t lo;
  std::int16_t e2;
};

constexpr EiselLemirePow10 kEiselLemirePow10[65] = {
    {0xcfb11ead453994baULL, 0x67de18eda5814af3ULL, -107},
    {0x81ceb32c4b43fcf4ULL, 0x80eacf948770ced8ULL, -103},
    {0xa2425ff75e14fc31ULL, 0xa1258379a94d028eULL, -100},
    {0xcad2f7f5359a3b3eULL, 0x096ee45813a04331ULL, -97},
    {0xfd87b5f28300ca0dULL, 0x8bca9d6e188853fdULL, -94},
    {0x9e74d1b791e07e48ULL, 0x775ea264cf55347eULL, -90},
    {0xc612062576589ddaULL, 0x95364afe032a819eULL, -87},
    {0xf79687aed3eec551ULL, 0x3a83ddbd83f52205ULL, -84},
    {0x9abe14cd44753b52ULL, 0xc4926a9672793543ULL, -80},
    {0xc16d9a0095928a27ULL, 0x75b7053c0f178294ULL, -77},
    {0xf1c90080baf72cb1ULL, 0x5324c68b12dd6339ULL, -74},
    {0x971da05074da7beeULL, 0xd3f6fc16ebca5e04ULL, -70},
    {0xbce5086492111aeaULL, 0x88f4bb1ca6bcf585ULL, -67},
    {0xec1e4a7db69561a5ULL, 0x2b31e9e3d06c32e6ULL, -64},
    {0x9392ee8e921d5d07ULL, 0x3aff322e62439fd0ULL, -60},
    {0xb877aa3236a4b449ULL, 0x09befeb9fad487c3ULL, -57},
    {0xe69594bec44de15bULL, 0x4c2ebe687989a9b4ULL, -54},
    {0x901d7cf73ab0acd9ULL, 0x0f9d37014bf60a11ULL, -50},
    {0xb424dc35095cd80fULL, 0x538484c19ef38c95ULL, -47},
    {0xe12e13424bb40e13ULL, 0x2865a5f206b06fbaULL, -44},
    {0x8cbccc096f5088cbULL, 0xf93f87b7442e45d4ULL, -40},
    {0xafebff0bcb24aafeULL, 0xf78f69a51539d749ULL, -37},
    {0xdbe6fecebdedd5beULL, 0xb573440e5a884d1cULL, -34},
    {0x89705f4136b4a597ULL, 0x31680a88f8953031ULL, -30},
    {0xabcc77118461cefcULL, 0xfdc20d2b36ba7c3eULL, -27},
    {0xd6bf94d5e57a42bcULL, 0x3d32907604691b4dULL, -24},
    {0x8637bd05af6c69b5ULL, 0xa63f9a49c2c1b110ULL, -20},
    {0xa7c5ac471b478423ULL, 0x0fcf80dc33721d54ULL, -17},
    {0xd1b71758e219652bULL, 0xd3c36113404ea4a9ULL, -14},
    {0x83126e978d4fdf3bULL, 0x645a1cac083126eaULL, -10},
    {0xa3d70a3d70a3d70aULL, 0x3d70a3d70a3d70a4ULL, -7},
    {0xccccccccccccccccULL, 0xcccccccccccccccdULL, -4},
    {0x8000000000000000ULL, 0x0000000000000000ULL, 0},
    {0xa000000000000000ULL, 0x0000000000000000ULL, 3},
    {0xc800000000000000ULL, 0x0000000000000000ULL, 6},
    {0xfa00000000000000ULL, 0x0000000000000000ULL, 9},
    {0x9c40000000000000ULL, 0x0000000000000000ULL, 13},
    {0xc350000000000000ULL, 0x0000000000000000ULL, 16},
    {0xf424000000000000ULL, 0x0000000000000000ULL, 19},
    {0x9896800000000000ULL, 0x0000000000000000ULL, 23},
    {0xbebc200000000000ULL, 0x0000000000000000ULL, 26},
    {0xee6b280000000000ULL, 0x0000000000000000ULL, 29},
    {0x9502f90000000000ULL, 0x0000000000000000ULL, 33},
    {0xba43b74000000000ULL, 0x0000000000000000ULL, 36},
    {0xe8d4a51000000000ULL, 0x0000000000000000ULL, 39},
    {0x9184e72a00000000ULL, 0x0000000000000000ULL, 43},
    {0xb5e620f480000000ULL, 0x0000000000000000ULL, 46},
    {0xe35fa931a0000000ULL, 0x0000000000000000ULL, 49},
    {0x8e1bc9bf04000000ULL, 0x0000000000000000ULL, 53},
    {0xb1a2bc2ec5000000ULL, 0x0000000000000000ULL, 56},
    {0xde0b6b3a76400000ULL, 0x0000000000000000ULL, 59},
    {0x8ac7230489e80000ULL, 0x0000000000000000ULL, 63},
    {0xad78ebc5ac620000ULL, 0x0000000000000000ULL, 66},
    {0xd8d726b7177a8000ULL, 0x0000000000000000ULL, 69},
    {0x878678326eac9000ULL, 0x0000000000000000ULL, 73},
    {0xa968163f0a57b400ULL, 0x0000000000000000ULL, 76},
    {0xd3c21bcecceda100ULL, 0x0000000000000000ULL, 79},
    {0x84595161401484a0ULL, 0x0000000000000000ULL, 83},
    {0xa56fa5b99019a5c8ULL, 0x0000000000000000ULL, 86},
    {0xcecb8f27f4200f3aULL, 0x0000000000000000ULL, 89},
    {0x813f3978f8940984ULL, 0x4000000000000000ULL, 93},
    {0xa18f07d736b90be5ULL, 0x5000000000000000ULL, 96},
    {0xc9f2c9cd04674edeULL, 0xa400000000000000ULL, 99},
    {0xfc6f7c4045812296ULL, 0x4d00000000000000ULL, 102},
    {0x9dc5ada82b70b59dULL, 0xf020000000000000ULL, 106},
};

RFL_ALWAYS_INLINE bool stream_eisel_lemire_f64(const std::uint64_t _mant,
                                               const int _exp10,
                                               const bool _neg,
                                               double& _out) noexcept {
  if (_mant == 0) {
    _out = _neg ? -0.0 : 0.0;
    return true;
  }
  if (_exp10 < -32 || _exp10 > 32) [[unlikely]] return false;
  const int lz = std::countl_zero(_mant);
  const std::uint64_t sig = _mant << lz;
  const auto& pw = kEiselLemirePow10[_exp10 + 32];
  const unsigned __int128 p1 = static_cast<unsigned __int128>(sig) * pw.hi;
  std::uint64_t upper = static_cast<std::uint64_t>(p1 >> 64);
  std::uint64_t lower = static_cast<std::uint64_t>(p1);
  if ((upper & 0x1FFULL) == 0x1FFULL) [[unlikely]] {
    const unsigned __int128 p2 = static_cast<unsigned __int128>(sig) * pw.lo;
    const std::uint64_t p2_hi = static_cast<std::uint64_t>(p2 >> 64);
    const std::uint64_t sum = lower + p2_hi;
    if (sum < lower) ++upper;
    lower = sum;
    if (lower + 2u < 2u && (upper & 0x1FFULL) == 0x1FFULL) return false;
  }
  const int upperbit = static_cast<int>(upper >> 63);
  const int shift = 10 + upperbit;
  const std::uint64_t round_mask = (std::uint64_t{1} << shift) - 1u;
  const std::uint64_t half = std::uint64_t{1} << (shift - 1);
  const std::uint64_t rem = upper & round_mask;
  if (rem == half) [[unlikely]] return false;
  std::uint64_t mant53 = upper >> shift;
  int carry = 0;
  if (rem > half) {
    ++mant53;
    if (mant53 == (std::uint64_t{1} << 53)) [[unlikely]] {
      mant53 >>= 1;
      carry = 1;
    }
  }
  const int biased = (63 - lz) + pw.e2 + upperbit + carry + 1023;
  if (biased <= 0 || biased >= 2047) [[unlikely]] return false;
  const std::uint64_t bits =
      (static_cast<std::uint64_t>(_neg) << 63) |
      (static_cast<std::uint64_t>(biased) << 52) |
      (mant53 & ((std::uint64_t{1} << 52) - 1u));
  _out = std::bit_cast<double>(bits);
  return true;
}
#endif

template <class FloatT>
RFL_COLD RFL_NOINLINE bool stream_scan_float_fallback(const char* _start,
                                                      const char* _end_num,
                                                      FloatT& _out) noexcept {
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
  FloatT v{};
  const auto res = std::from_chars(_start, _end_num, v);
  if (res.ec == std::errc{} && res.ptr == _end_num && std::isfinite(v))
      [[likely]] {
    _out = v;
    return true;
  }
#endif
  return false;
}

template <class FloatT>
RFL_ALWAYS_INLINE const char* stream_scan_float(const char* p,
                                                const char* const _end,
                                                FloatT& _out) noexcept {
  const char* const num_start = p;
  if (p >= _end) [[unlikely]] return nullptr;
  bool neg = false;
  if (*p == '-') {
    neg = true;
    ++p;
    if (p >= _end) [[unlikely]] return nullptr;
  }
  const unsigned char d0 = static_cast<unsigned char>(*p - '0');
  if (d0 > 9) [[unlikely]] return nullptr;
  ++p;
  std::uint64_t mant = d0;
  int sig_digits = (d0 != 0) ? 1 : 0;
  int exp10 = 0;
  bool exact_ok = true;
  if (d0 == 0) {
    if (p < _end && static_cast<unsigned char>(*p - '0') <= 9) [[unlikely]] {
      return nullptr;
    }
  } else {
    while (p < _end) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9) break;
      if (sig_digits < 19) [[likely]] {
        mant = mant * 10u + d;
        ++sig_digits;
      } else {
        exact_ok = false;
        ++exp10;
      }
      ++p;
    }
  }
  if (p < _end && *p == '.') {
    ++p;
    if (p >= _end || static_cast<unsigned char>(*p - '0') > 9) [[unlikely]] {
      return nullptr;
    }
    while (p < _end) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9) break;
      if (sig_digits == 0 && d == 0) {
        --exp10;
      } else if (sig_digits < 19) [[likely]] {
        mant = mant * 10u + d;
        ++sig_digits;
        --exp10;
      } else {
        exact_ok = false;
      }
      ++p;
    }
  }
  if (p < _end && (*p == 'e' || *p == 'E')) [[unlikely]] {
    ++p;
    bool exp_neg = false;
    if (p < _end && (*p == '+' || *p == '-')) {
      exp_neg = (*p == '-');
      ++p;
    }
    if (p >= _end || static_cast<unsigned char>(*p - '0') > 9) [[unlikely]] {
      return nullptr;
    }
    int e = 0;
    while (p < _end) {
      const unsigned char d = static_cast<unsigned char>(*p - '0');
      if (d > 9) break;
      if (e < 10000) e = e * 10 + static_cast<int>(d);
      ++p;
    }
    exp10 += exp_neg ? -e : e;
  }

  if constexpr (std::is_same_v<FloatT, double>) {
    static constexpr double kPow10[23] = {
        1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
        1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    if (exact_ok && mant <= ((std::uint64_t{1} << 53) - 1u) && exp10 >= -22 &&
        exp10 <= 22) [[likely]] {
      double v = static_cast<double>(mant);
      if (exp10 > 0) v *= kPow10[exp10];
      else if (exp10 < 0) v /= kPow10[-exp10];
      _out = neg ? -v : v;
      return p;
    }
#if defined(__SIZEOF_INT128__)
    if (exact_ok && stream_eisel_lemire_f64(mant, exp10, neg, _out)) [[likely]] {
      return p;
    }
#endif
  } else {
    static constexpr float kPow10f[11] = {1e0f, 1e1f, 1e2f, 1e3f, 1e4f, 1e5f,
                                          1e6f, 1e7f, 1e8f, 1e9f, 1e10f};
    if (exact_ok && mant <= ((std::uint64_t{1} << 24) - 1u) && exp10 >= -10 &&
        exp10 <= 10) [[likely]] {
      float v = static_cast<float>(mant);
      if (exp10 > 0) v *= kPow10f[exp10];
      else if (exp10 < 0) v /= kPow10f[-exp10];
      _out = neg ? -v : v;
      return p;
    }
  }
  return stream_scan_float_fallback(num_start, p, _out) ? p : nullptr;
}

template <class T>
RFL_ALWAYS_INLINE void store_opt_val(void* _fdst, const bool _uninit_flag,
                                     const T _v) noexcept {
  if (_uninit_flag) {
    ::new (_fdst) std::optional<T>(_v);
  } else {
    std::launder(reinterpret_cast<std::optional<T>*>(_fdst))->emplace(_v);
  }
}

/// Out-of-line handler for non-null scalar optionals (OptBool..OptF64) to keep
/// `stream_read_struct` tiny and L1i-resident.
template <bool _uninit>
RFL_NOINLINE const char* stream_scan_opt_scalar_nonnull(
    const char* p, const char* const _end, void* _fdst,
    const FieldKind _kind) noexcept {
  switch (_kind) {
    case FieldKind::OptBool: {
      bool b = false;
      p = stream_scan_bool(p, _end, b);
      if (!p) return nullptr;
      store_opt_val<bool>(_fdst, _uninit, b);
      return p;
    }
    case FieldKind::OptI8:
    case FieldKind::OptI16:
    case FieldKind::OptI32:
    case FieldKind::OptI64: {
      std::int64_t sv = 0;
      p = stream_scan_i64(p, _end, sv);
      if (!p) return nullptr;
      if (_kind == FieldKind::OptI64) {
        store_opt_val<std::int64_t>(_fdst, _uninit, sv);
      } else if (_kind == FieldKind::OptI32) {
        if (sv < std::numeric_limits<std::int32_t>::min() ||
            sv > std::numeric_limits<std::int32_t>::max()) return nullptr;
        store_opt_val<std::int32_t>(_fdst, _uninit, static_cast<std::int32_t>(sv));
      } else if (_kind == FieldKind::OptI16) {
        if (sv < std::numeric_limits<std::int16_t>::min() ||
            sv > std::numeric_limits<std::int16_t>::max()) return nullptr;
        store_opt_val<std::int16_t>(_fdst, _uninit, static_cast<std::int16_t>(sv));
      } else {
        if (sv < std::numeric_limits<std::int8_t>::min() ||
            sv > std::numeric_limits<std::int8_t>::max()) return nullptr;
        store_opt_val<std::int8_t>(_fdst, _uninit, static_cast<std::int8_t>(sv));
      }
      return p;
    }
    case FieldKind::OptU8:
    case FieldKind::OptU16:
    case FieldKind::OptU32:
    case FieldKind::OptU64: {
      std::uint64_t uv = 0;
      p = stream_scan_u64(p, _end, uv);
      if (!p) return nullptr;
      if (_kind == FieldKind::OptU64) {
        store_opt_val<std::uint64_t>(_fdst, _uninit, uv);
      } else if (_kind == FieldKind::OptU32) {
        if (uv > std::numeric_limits<std::uint32_t>::max()) return nullptr;
        store_opt_val<std::uint32_t>(_fdst, _uninit, static_cast<std::uint32_t>(uv));
      } else if (_kind == FieldKind::OptU16) {
        if (uv > std::numeric_limits<std::uint16_t>::max()) return nullptr;
        store_opt_val<std::uint16_t>(_fdst, _uninit, static_cast<std::uint16_t>(uv));
      } else {
        if (uv > std::numeric_limits<std::uint8_t>::max()) return nullptr;
        store_opt_val<std::uint8_t>(_fdst, _uninit, static_cast<std::uint8_t>(uv));
      }
      return p;
    }
    case FieldKind::OptF32: {
      float f = 0.0f;
      p = stream_scan_float(p, _end, f);
      if (!p) return nullptr;
      store_opt_val<float>(_fdst, _uninit, f);
      return p;
    }
    case FieldKind::OptF64: {
      double d = 0.0;
      p = stream_scan_float(p, _end, d);
      if (!p) return nullptr;
      store_opt_val<double>(_fdst, _uninit, d);
      return p;
    }
    default:
      return nullptr;
  }
}

RFL_NOINLINE const char* stream_skip_value(const char* p,
                                           const char* const _end,
                                           const std::uint32_t _depth) noexcept {
  if (_depth > kVmMaxDepth) return nullptr;
  p = stream_skip_ws(p, _end);
  if (p >= _end) return nullptr;
  const char c = *p;
  if (c == '"') {
    const char* kp = nullptr;
    std::size_t kl = 0;
    return stream_scan_simple_str(p, _end, kp, kl);
  }
  if (c == '{') {
    ++p;
    p = stream_skip_ws(p, _end);
    if (p < _end && *p == '}') return p + 1;
    for (;;) {
      const char* kp = nullptr;
      std::size_t kl = 0;
      p = stream_scan_simple_str(p, _end, kp, kl);
      if (!p) return nullptr;
      p = stream_skip_ws(p, _end);
      if (p >= _end || *p != ':') return nullptr;
      p = stream_skip_value(p + 1, _end, _depth + 1);
      if (!p) return nullptr;
      p = stream_skip_ws(p, _end);
      if (p >= _end) return nullptr;
      if (*p == ',') {
        p = stream_skip_ws(p + 1, _end);
        continue;
      }
      if (*p == '}') return p + 1;
      return nullptr;
    }
  }
  if (c == '[') {
    ++p;
    p = stream_skip_ws(p, _end);
    if (p < _end && *p == ']') return p + 1;
    for (;;) {
      p = stream_skip_value(p, _end, _depth + 1);
      if (!p) return nullptr;
      p = stream_skip_ws(p, _end);
      if (p >= _end) return nullptr;
      if (*p == ',') {
        ++p;
        continue;
      }
      if (*p == ']') return p + 1;
      return nullptr;
    }
  }
  if (c == 't' && static_cast<std::size_t>(_end - p) >= 4 &&
      std::memcmp(p, "true", 4) == 0) {
    return p + 4;
  }
  if (c == 'f' && static_cast<std::size_t>(_end - p) >= 5 &&
      std::memcmp(p, "false", 5) == 0) {
    return p + 5;
  }
  if (c == 'n' && static_cast<std::size_t>(_end - p) >= 4 &&
      std::memcmp(p, "null", 4) == 0) {
    return p + 4;
  }
  if (c == '-' || (c >= '0' && c <= '9')) {
    double dummy = 0.0;
    return stream_scan_float(p, _end, dummy);
  }
  return nullptr;
}

template <class ElemT>
RFL_NOINLINE const char* stream_read_vec_into(const char* p,
                                              const char* const _end,
                                              std::vector<ElemT>& _vec) {
  if (p >= _end || *p != '[') [[unlikely]] return nullptr;
  p = stream_skip_ws(p + 1, _end);
  if (p < _end && *p == ']') return p + 1;
  for (;;) {
    if constexpr (std::is_same_v<ElemT, bool>) {
      bool b = false;
      p = stream_scan_bool(p, _end, b);
      if (!p) [[unlikely]] return nullptr;
      _vec.push_back(b);
    } else if constexpr (std::is_same_v<ElemT, std::string>) {
      auto& s = _vec.emplace_back();
      p = stream_scan_string_into<false>(p, _end, &s);
      if (!p) [[unlikely]] return nullptr;
    } else if constexpr (std::is_floating_point_v<ElemT>) {
      ElemT v{};
      p = stream_scan_float(p, _end, v);
      if (!p) [[unlikely]] return nullptr;
      _vec.push_back(v);
    } else if constexpr (std::is_signed_v<ElemT>) {
      std::int64_t sv = 0;
      p = stream_scan_i64(p, _end, sv);
      if (!p) [[unlikely]] return nullptr;
      if constexpr (sizeof(ElemT) < 8) {
        if (sv < std::numeric_limits<ElemT>::min() ||
            sv > std::numeric_limits<ElemT>::max()) [[unlikely]] {
          return nullptr;
        }
      }
      _vec.push_back(static_cast<ElemT>(sv));
    } else {
      std::uint64_t uv = 0;
      p = stream_scan_u64(p, _end, uv);
      if (!p) [[unlikely]] return nullptr;
      if constexpr (sizeof(ElemT) < 8) {
        if (uv > std::numeric_limits<ElemT>::max()) [[unlikely]] return nullptr;
      }
      _vec.push_back(static_cast<ElemT>(uv));
    }
    p = stream_skip_ws(p, _end);
    if (p >= _end) [[unlikely]] return nullptr;
    if (*p == ',') {
      p = stream_skip_ws(p + 1, _end);
      continue;
    }
    if (*p == ']') return p + 1;
    return nullptr;
  }
}

template <class ValT, bool _uninit>
RFL_NOINLINE const char* stream_read_map_field(const char* p,
                                               const char* const _end,
                                               void* _fdst, bool& _is_set) {
  if (p >= _end || *p != '{') [[unlikely]] return nullptr;
  ++p;
  using MapT = std::map<std::string, ValT>;
  const char* res = nullptr;
  const bool ok = read_container_inplace<MapT, _uninit>(
      _fdst, _is_set, [&](MapT& _mp) -> bool {
        p = stream_skip_ws(p, _end);
        if (p < _end && *p == '}') {
          res = p + 1;
          return true;
        }
        for (;;) {
          const char* kp = nullptr;
          std::size_t kl = 0;
          p = stream_scan_simple_str(p, _end, kp, kl);
          if (!p) [[unlikely]] return false;
          if (p < _end && *p == ':') [[likely]] {
            ++p;
          } else {
            p = stream_skip_ws(p, _end);
            if (p >= _end || *p != ':') [[unlikely]] return false;
            ++p;
          }
          p = stream_skip_ws(p, _end);
          const std::size_t before = _mp.size();
          if constexpr (std::is_same_v<ValT, std::string>) {
            auto it = _mp.emplace_hint(_mp.end(), std::piecewise_construct,
                                       std::forward_as_tuple(kp, kl),
                                       std::forward_as_tuple());
            if (_mp.size() == before) [[unlikely]] return false;
            p = stream_scan_string_into<false>(p, _end, &it->second);
            if (!p) [[unlikely]] return false;
          } else if constexpr (std::is_same_v<ValT, std::vector<std::int64_t>>) {
            auto it = _mp.emplace_hint(_mp.end(), std::piecewise_construct,
                                       std::forward_as_tuple(kp, kl),
                                       std::forward_as_tuple());
            if (_mp.size() == before) [[unlikely]] return false;
            p = stream_read_vec_into(p, _end, it->second);
            if (!p) [[unlikely]] return false;
          } else if constexpr (std::is_same_v<ValT, double>) {
            double v = 0.0;
            p = stream_scan_float(p, _end, v);
            if (!p) [[unlikely]] return false;
            _mp.emplace_hint(_mp.end(), std::piecewise_construct,
                             std::forward_as_tuple(kp, kl),
                             std::forward_as_tuple(v));
            if (_mp.size() == before) [[unlikely]] return false;
          } else {
            std::int64_t sv = 0;
            p = stream_scan_i64(p, _end, sv);
            if (!p) [[unlikely]] return false;
            if constexpr (sizeof(ValT) < 8) {
              if (sv < std::numeric_limits<ValT>::min() ||
                  sv > std::numeric_limits<ValT>::max()) return false;
            }
            _mp.emplace_hint(_mp.end(), std::piecewise_construct,
                             std::forward_as_tuple(kp, kl),
                             std::forward_as_tuple(static_cast<ValT>(sv)));
            if (_mp.size() == before) [[unlikely]] return false;
          }
          p = stream_skip_ws(p, _end);
          if (p >= _end) [[unlikely]] return false;
          if (*p == ',') {
            p = stream_skip_ws(p + 1, _end);
            continue;
          }
          if (*p == '}') {
            res = p + 1;
            return true;
          }
          return false;
        }
      });
  return ok ? res : nullptr;
}

bool can_stream_read_recursive(const JsonStructDesc* _desc,
                               const JsonStructDesc** _visited,
                               std::size_t& _visited_count) noexcept {
  if (!_desc || _desc->num_fields > 64 || _desc->pos_extra_fields >= 0 ||
      _desc->has_default_val) {
    return false;
  }
  for (std::size_t i = 0; i < _visited_count; ++i) {
    if (_visited[i] == _desc) return true;
  }
  if (_visited_count >= 32) return false;
  _visited[_visited_count++] = _desc;
  for (std::uint32_t i = 0; i < _desc->num_fields; ++i) {
    const JsonFieldDesc& fld = _desc->fields[i];
    if (fld.kind == FieldKind::Fallback) return false;
    if ((fld.flags & VmFieldFlag::kDefaultVal) != 0) return false;
    if (fld.kind == FieldKind::NestedStruct) {
      if (!can_stream_read_recursive(
              static_cast<const JsonStructDesc*>(fld.extra), _visited,
              _visited_count)) {
        return false;
      }
    } else if (fld.kind == FieldKind::VecNestedStruct) {
      const auto* ops = static_cast<const JsonVecStructOps*>(fld.extra);
      if (!ops || !ops->emplace_default) return false;
      if (!can_stream_read_recursive(ops->get_desc(), _visited,
                                     _visited_count)) {
        return false;
      }
    } else if (fld.kind == FieldKind::MapStrNestedStruct) {
      const auto* ops = static_cast<const JsonMapStructOps*>(fld.extra);
      if (!ops || !ops->emplace_default_hint) return false;
      if (!can_stream_read_recursive(ops->get_desc(), _visited,
                                     _visited_count)) {
        return false;
      }
    }
  }
  return true;
}

RFL_NOINLINE bool can_use_direct_stream_read_slow(
    const JsonStructDesc* _desc) noexcept {
  struct CacheEntry {
    const JsonStructDesc* desc;
    bool ok;
  };
  thread_local CacheEntry cache[4] = {{nullptr, false}, {nullptr, false},
                                      {nullptr, false}, {nullptr, false}};
  thread_local std::uint8_t next_slot = 0;
  for (const auto& e : cache) {
    if (e.desc == _desc) return e.ok;
  }
  const JsonStructDesc* visited[32];
  std::size_t visited_count = 0;
  const bool ok = can_stream_read_recursive(_desc, visited, visited_count);
  cache[next_slot & 3u] = {_desc, ok};
  ++next_slot;
  return ok;
}

RFL_ALWAYS_INLINE bool can_use_direct_stream_read(
    const JsonStructDesc* _desc) noexcept {
  if (!_desc || _desc->num_fields > 64 || _desc->pos_extra_fields >= 0 ||
      _desc->has_default_val) {
    return false;
  }
  if (_desc->fastbuf_mode == FastBufMode::Direct) return true;
  if (_desc->fastbuf_mode == FastBufMode::Disabled) return false;
  return can_use_direct_stream_read_slow(_desc);
}

RFL_ALWAYS_INLINE std::uint64_t compute_req_mask(
    const JsonStructDesc* _desc, const std::uint32_t _proc_flags) noexcept {
  const bool all_req = (_proc_flags & VmProcFlag::kAllRequired) != 0;
  std::uint64_t rmask = 0;
  for (std::uint32_t i = 0; i < _desc->num_fields; ++i) {
    const JsonFieldDesc& fld = _desc->fields[i];
    const bool is_opt = (fld.flags & VmFieldFlag::kOptional) != 0;
    if (all_req || !is_opt) {
      rmask |= (std::uint64_t{1} << i);
    }
  }
  return rmask;
}

template <bool _uninit>
const char* stream_read_struct(const char* p, const char* const _end,
                               void* _dst, const JsonStructDesc* _desc,
                               std::uint32_t _proc_flags, std::uint32_t _depth,
                               std::uint64_t _req_mask,
                               bool _reset_missing_opt);

template <bool _uninit>
RFL_NOINLINE const char* stream_read_vec_nested_struct(
    const char* p, const char* const _end, void* _fdst,
    const JsonVecStructOps* _ops, const std::uint32_t _proc_flags,
    const std::uint32_t _depth, bool& _is_set) {
  if (p >= _end || *p != '[') [[unlikely]] return nullptr;
  ++p;
  const JsonStructDesc* sub = _ops->get_desc();
  const char* res = nullptr;
  auto fill = [&]() -> bool {
    p = stream_skip_ws(p, _end);
    if (p < _end && *p == ']') {
      res = p + 1;
      return true;
    }
    bool analyzed = false;
    std::uint64_t sub_req_mask = 0;
    bool sub_reset_opt = false;
    for (;;) {
      void* elem = _ops->emplace_default(_fdst);
      if (!analyzed) [[unlikely]] {
        analyze_default_elem_layout(sub, elem, _proc_flags, sub_req_mask,
                                    sub_reset_opt);
        analyzed = true;
      }
      p = stream_read_struct<false>(p, _end, elem, sub, _proc_flags, _depth + 1,
                                    sub_req_mask, sub_reset_opt);
      if (!p) [[unlikely]] return false;
      if (p < _end && *p == ',') [[likely]] {
        p = stream_skip_ws(p + 1, _end);
        continue;
      }
      p = stream_skip_ws(p, _end);
      if (p >= _end) [[unlikely]] return false;
      if (*p == ',') {
        p = stream_skip_ws(p + 1, _end);
        continue;
      }
      if (*p == ']') {
        res = p + 1;
        return true;
      }
      return false;
    }
  };
  if constexpr (_uninit) {
    _ops->construct_empty(_fdst);
    ScopeGuard vg{[&]() noexcept { _ops->destroy(_fdst); }};
    if (!fill()) [[unlikely]] return nullptr;
    vg.active = false;
  } else {
    _ops->clear_and_reserve(_fdst, 0);
    if (!fill()) [[unlikely]] return nullptr;
  }
  _is_set = true;
  return res;
}

template <bool _uninit>
RFL_NOINLINE const char* stream_read_map_nested_struct(
    const char* p, const char* const _end, void* _fdst,
    const JsonMapStructOps* _ops, const std::uint32_t _proc_flags,
    const std::uint32_t _depth, bool& _is_set) {
  if (p >= _end || *p != '{') [[unlikely]] return nullptr;
  ++p;
  const JsonStructDesc* sub = _ops->get_desc();
  const char* res = nullptr;
  auto fill = [&]() -> bool {
    p = stream_skip_ws(p, _end);
    if (p < _end && *p == '}') {
      res = p + 1;
      return true;
    }
    bool analyzed = false;
    std::uint64_t sub_req_mask = 0;
    bool sub_reset_opt = false;
    for (;;) {
      const char* kp = nullptr;
      std::size_t kl = 0;
      p = stream_scan_simple_str(p, _end, kp, kl);
      if (!p) [[unlikely]] return false;
      if (p < _end && *p == ':') [[likely]] {
        ++p;
      } else {
        p = stream_skip_ws(p, _end);
        if (p >= _end || *p != ':') [[unlikely]] return false;
        ++p;
      }
      p = stream_skip_ws(p, _end);
      bool inserted = false;
      void* slot = _ops->emplace_default_hint(_fdst, kp, kl, &inserted);
      if (!inserted) [[unlikely]] return false;
      if (!analyzed) [[unlikely]] {
        analyze_default_elem_layout(sub, slot, _proc_flags, sub_req_mask,
                                    sub_reset_opt);
        analyzed = true;
      }
      p = stream_read_struct<false>(p, _end, slot, sub, _proc_flags, _depth + 1,
                                    sub_req_mask, sub_reset_opt);
      if (!p) [[unlikely]] return false;
      p = stream_skip_ws(p, _end);
      if (p >= _end) [[unlikely]] return false;
      if (*p == ',') {
        p = stream_skip_ws(p + 1, _end);
        continue;
      }
      if (*p == '}') {
        res = p + 1;
        return true;
      }
      return false;
    }
  };
  if constexpr (_uninit) {
    _ops->construct_empty(_fdst);
    ScopeGuard mg{[&]() noexcept { _ops->destroy(_fdst); }};
    if (!fill()) [[unlikely]] return nullptr;
    mg.active = false;
  } else {
    _ops->clear(_fdst);
    if (!fill()) [[unlikely]] return nullptr;
  }
  _is_set = true;
  return res;
}

template <bool _uninit>
RFL_NOINLINE const char* stream_read_vec_vec_tuple_f64(
    const char* p, const char* const _end, void* _fdst, bool& _is_set) {
  if (p >= _end || *p != '[') [[unlikely]] return nullptr;
  ++p;
  using Outer = std::vector<std::vector<std::tuple<double, double>>>;
  const char* res = nullptr;
  const bool ok = read_container_inplace<Outer, _uninit>(
      _fdst, _is_set, [&](Outer& _outer) -> bool {
        p = stream_skip_ws(p, _end);
        if (p < _end && *p == ']') {
          res = p + 1;
          return true;
        }
        for (;;) {
          if (p >= _end || *p != '[') [[unlikely]] return false;
          p = stream_skip_ws(p + 1, _end);
          auto& ring = _outer.emplace_back();
          if (p < _end && *p == ']') {
            ++p;
          } else {
            for (;;) {
              if (p >= _end || *p != '[') [[unlikely]] return false;
              p = stream_skip_ws(p + 1, _end);
              double d0 = 0.0;
              p = stream_scan_float(p, _end, d0);
              if (!p) [[unlikely]] return false;
              if (p < _end && *p == ',') [[likely]] {
                ++p;
              } else {
                p = stream_skip_ws(p, _end);
                if (p >= _end || *p != ',') [[unlikely]] return false;
                ++p;
              }
              p = stream_skip_ws(p, _end);
              double d1 = 0.0;
              p = stream_scan_float(p, _end, d1);
              if (!p) [[unlikely]] return false;
              if (p < _end && *p == ']') [[likely]] {
                ++p;
              } else {
                p = stream_skip_ws(p, _end);
                if (p >= _end || *p != ']') [[unlikely]] return false;
                ++p;
              }
              ring.emplace_back(d0, d1);
              p = stream_skip_ws(p, _end);
              if (p >= _end) [[unlikely]] return false;
              if (*p == ',') {
                p = stream_skip_ws(p + 1, _end);
                continue;
              }
              if (*p == ']') {
                ++p;
                break;
              }
              return false;
            }
          }
          p = stream_skip_ws(p, _end);
          if (p >= _end) [[unlikely]] return false;
          if (*p == ',') {
            p = stream_skip_ws(p + 1, _end);
            continue;
          }
          if (*p == ']') {
            res = p + 1;
            return true;
          }
          return false;
        }
      });
  return ok ? res : nullptr;
}

template <bool _uninit>
RFL_NOINLINE const char* stream_read_complex_field(
    const char* p, const char* const _end, void* _fdst,
    const JsonFieldDesc& _fld, bool& _is_constructed,
    const std::uint32_t _proc_flags, const std::uint32_t _depth,
    const bool _reset_missing_opt) {
  switch (_fld.kind) {
    case FieldKind::SingleLiteral: {
      const auto* lit = static_cast<const JsonSingleLiteralDesc*>(_fld.extra);
      const char* sp = nullptr;
      std::size_t sl = 0;
      p = stream_scan_simple_str(p, _end, sp, sl);
      if (!p || sl != lit->len ||
          (sl > 0 && std::memcmp(sp, lit->str, sl) != 0)) [[unlikely]] {
        return nullptr;
      }
      std::uint8_t zero = 0;
      std::memcpy(_fdst, &zero, 1);
      if constexpr (_uninit) _is_constructed = true;
      return p;
    }
    case FieldKind::NestedStruct: {
      const auto* sub = static_cast<const JsonStructDesc*>(_fld.extra);
      const std::uint64_t sub_req = compute_req_mask(sub, _proc_flags);
      p = stream_read_struct<_uninit>(p, _end, _fdst, sub, _proc_flags,
                                      _depth + 1, sub_req,
                                      _uninit ? false : _reset_missing_opt);
      if (p && _uninit) _is_constructed = true;
      return p;
    }
    case FieldKind::VecNestedStruct:
      return stream_read_vec_nested_struct<_uninit>(
          p, _end, _fdst, static_cast<const JsonVecStructOps*>(_fld.extra),
          _proc_flags, _depth, _is_constructed);
    case FieldKind::MapStrNestedStruct:
      return stream_read_map_nested_struct<_uninit>(
          p, _end, _fdst, static_cast<const JsonMapStructOps*>(_fld.extra),
          _proc_flags, _depth, _is_constructed);
    case FieldKind::VecVecTupleF64F64:
      return stream_read_vec_vec_tuple_f64<_uninit>(p, _end, _fdst,
                                                    _is_constructed);
    default: {
      if (is_vec_kind(_fld.kind)) {
        const char* res = nullptr;
        const bool ok = dispatch_vec_kind(_fld.kind, [&]<class E>(E*) {
          return read_container_inplace<std::vector<E>, _uninit>(
              _fdst, _is_constructed, [&](std::vector<E>& _v) {
                res = stream_read_vec_into(p, _end, _v);
                return res != nullptr;
              });
        });
        return ok ? res : nullptr;
      }
      if (is_map_kind(_fld.kind)) {
        return dispatch_map_kind(_fld.kind, [&]<class V>(V*) {
          return stream_read_map_field<V, _uninit>(p, _end, _fdst,
                                                   _is_constructed);
        });
      }
      return nullptr;
    }
  }
}

template <bool _uninit>
RFL_NOINLINE const char* stream_read_struct(
    const char* p, const char* const _end, void* _dst,
    const JsonStructDesc* _desc, const std::uint32_t _proc_flags,
    const std::uint32_t _depth, const std::uint64_t _req_mask,
    const bool _reset_missing_opt) {
  if (_depth > kVmMaxDepth) [[unlikely]] return nullptr;
  if (p >= _end || *p != '{') [[unlikely]] return nullptr;
  ++p;

  const JsonFieldDesc* const fields = _desc->fields;
  const std::uint32_t* const sorted = _desc->sorted_indices;
  const std::uint32_t nf = _desc->num_fields;
  const bool no_extra = (_proc_flags & VmProcFlag::kNoExtraFields) != 0;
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

  p = stream_skip_ws(p, _end);
  if (p < _end && *p == '}') {
    ++p;
  } else {
    std::uint32_t cursor = 0;
    for (;;) {
      std::uint32_t fi = nf;
      // Fast predicted declaration-order key match: avoids SWAR scan + lookup.
      if (cursor < nf) [[likely]] {
        const JsonFieldDesc& exp = fields[cursor];
        const std::size_t kl = exp.name_len;
        if (static_cast<std::size_t>(_end - p) > kl + 2 && p[0] == '"' &&
            p[kl + 1] == '"' && std::memcmp(p + 1, exp.name_data, kl) == 0)
            [[likely]] {
          p += kl + 2;
          fi = cursor++;
        }
      }
      if (fi == nf) [[unlikely]] {
        const char* ks = nullptr;
        std::size_t kl = 0;
        p = stream_scan_simple_str(p, _end, ks, kl);
        if (!p) [[unlikely]] return nullptr;
        fi = find_field_index_no_extra(fields, sorted, nf, ks, kl, cursor);
      }
      if (p < _end && *p == ':') [[likely]] {
        ++p;
      } else {
        p = stream_skip_ws(p, _end);
        if (p >= _end || *p != ':') [[unlikely]] return nullptr;
        ++p;
      }
      p = stream_skip_ws(p, _end);

      if (fi < nf) [[likely]] {
        const std::uint64_t bit = std::uint64_t{1} << fi;
        if ((found_mask & bit) != 0) [[unlikely]] return nullptr;
        found_mask |= bit;
        const JsonFieldDesc& fld = fields[fi];
        void* const fdst = base + fld.offset;
        const FieldKind k = fld.kind;

        if (k <= FieldKind::String) [[likely]] {
          switch (k) {
            case FieldKind::Bool: {
              bool b = false;
              p = stream_scan_bool(p, _end, b);
              if (!p) [[unlikely]] return nullptr;
              std::memcpy(fdst, &b, sizeof(b));
              break;
            }
            case FieldKind::I8:
            case FieldKind::I16:
            case FieldKind::I32:
            case FieldKind::I64: {
              std::int64_t sv = 0;
              p = stream_scan_i64(p, _end, sv);
              if (!p) [[unlikely]] return nullptr;
              if (k == FieldKind::I64) {
                std::memcpy(fdst, &sv, 8);
              } else if (k == FieldKind::I32) {
                if (sv < std::numeric_limits<std::int32_t>::min() ||
                    sv > std::numeric_limits<std::int32_t>::max())
                    [[unlikely]] return nullptr;
                const auto v = static_cast<std::int32_t>(sv);
                std::memcpy(fdst, &v, 4);
              } else if (k == FieldKind::I16) {
                if (sv < std::numeric_limits<std::int16_t>::min() ||
                    sv > std::numeric_limits<std::int16_t>::max())
                    [[unlikely]] return nullptr;
                const auto v = static_cast<std::int16_t>(sv);
                std::memcpy(fdst, &v, 2);
              } else {
                if (sv < std::numeric_limits<std::int8_t>::min() ||
                    sv > std::numeric_limits<std::int8_t>::max())
                    [[unlikely]] return nullptr;
                const auto v = static_cast<std::int8_t>(sv);
                std::memcpy(fdst, &v, 1);
              }
              break;
            }
            case FieldKind::U8:
            case FieldKind::U16:
            case FieldKind::U32:
            case FieldKind::U64: {
              std::uint64_t uv = 0;
              p = stream_scan_u64(p, _end, uv);
              if (!p) [[unlikely]] return nullptr;
              if (k == FieldKind::U64) {
                std::memcpy(fdst, &uv, 8);
              } else if (k == FieldKind::U32) {
                if (uv > std::numeric_limits<std::uint32_t>::max())
                    [[unlikely]] return nullptr;
                const auto v = static_cast<std::uint32_t>(uv);
                std::memcpy(fdst, &v, 4);
              } else if (k == FieldKind::U16) {
                if (uv > std::numeric_limits<std::uint16_t>::max())
                    [[unlikely]] return nullptr;
                const auto v = static_cast<std::uint16_t>(uv);
                std::memcpy(fdst, &v, 2);
              } else {
                if (uv > std::numeric_limits<std::uint8_t>::max())
                    [[unlikely]] return nullptr;
                const auto v = static_cast<std::uint8_t>(uv);
                std::memcpy(fdst, &v, 1);
              }
              break;
            }
            case FieldKind::F32: {
              float f = 0.0f;
              p = stream_scan_float(p, _end, f);
              if (!p) [[unlikely]] return nullptr;
              std::memcpy(fdst, &f, 4);
              break;
            }
            case FieldKind::F64: {
              double d = 0.0;
              p = stream_scan_float(p, _end, d);
              if (!p) [[unlikely]] return nullptr;
              std::memcpy(fdst, &d, 8);
              break;
            }
            case FieldKind::String: {
              p = stream_scan_string_into<_uninit>(p, _end, fdst);
              if (!p) [[unlikely]] return nullptr;
              break;
            }
            default:
              return nullptr;
          }
          if constexpr (_uninit) set_mask |= bit;
        } else if (k <= FieldKind::OptString) {
          if (static_cast<std::size_t>(_end - p) >= 4 &&
              std::memcmp(p, "null", 4) == 0) {
            p += 4;
            if constexpr (_uninit) {
              default_construct_builtin_opt(fdst, k);
              set_mask |= bit;
            } else if (_reset_missing_opt) {
              reset_builtin_opt(fdst, k);
            }
          } else if (k == FieldKind::OptString) {
            using OptS = std::optional<std::string>;
            if constexpr (_uninit) {
              auto* op = ::new (fdst) OptS(std::in_place);
              p = stream_scan_string_into<false>(p, _end, &op->value());
              if (!p) [[unlikely]] {
                std::destroy_at(op);
                return nullptr;
              }
              set_mask |= bit;
            } else {
              auto* op = std::launder(reinterpret_cast<OptS*>(fdst));
              if (!op->has_value()) op->emplace();
              p = stream_scan_string_into<false>(p, _end, &op->value());
              if (!p) [[unlikely]] return nullptr;
            }
          } else {
            p = stream_scan_opt_scalar_nonnull<_uninit>(p, _end, fdst, k);
            if (!p) [[unlikely]] return nullptr;
            if constexpr (_uninit) set_mask |= bit;
          }
        } else {
          bool is_set = false;
          p = stream_read_complex_field<_uninit>(
              p, _end, fdst, fld, is_set, _proc_flags, _depth,
              _reset_missing_opt);
          if (!p) [[unlikely]] return nullptr;
          if constexpr (_uninit) {
            if (is_set) set_mask |= bit;
          }
        }
      } else {
        if (no_extra) [[unlikely]] return nullptr;
        p = stream_skip_value(p, _end, _depth + 1);
        if (!p) [[unlikely]] return nullptr;
      }

      if (p < _end && *p == ',') [[likely]] {
        p = stream_skip_ws(p + 1, _end);
        continue;
      }
      if (p < _end && *p == '}') {
        ++p;
        break;
      }
      p = stream_skip_ws(p, _end);
      if (p >= _end) [[unlikely]] return nullptr;
      if (*p == ',') {
        p = stream_skip_ws(p + 1, _end);
        continue;
      }
      if (*p == '}') {
        ++p;
        break;
      }
      return nullptr;
    }
  }

  if ((found_mask & _req_mask) != _req_mask) [[unlikely]] return nullptr;

  const std::uint64_t all_mask =
      (nf == 64) ? ~std::uint64_t{0} : ((std::uint64_t{1} << nf) - 1u);
  std::uint64_t missing = all_mask & ~found_mask;
  if constexpr (_uninit) {
    while (missing != 0) {
      const std::uint32_t i =
          static_cast<std::uint32_t>(std::countr_zero(missing));
      missing &= (missing - 1u);
      default_construct_builtin_opt(base + fields[i].offset, fields[i].kind);
      set_mask |= (std::uint64_t{1} << i);
    }
  } else if (_reset_missing_opt && missing != 0) {
    while (missing != 0) {
      const std::uint32_t i =
          static_cast<std::uint32_t>(std::countr_zero(missing));
      missing &= (missing - 1u);
      reset_builtin_opt(base + fields[i].offset, fields[i].kind);
    }
  }

  cleanup.disarm();
  return p;
}

bool try_stream_read_root(const std::string_view _json_str, void* _dst,
                          const JsonStructDesc* _desc,
                          const std::uint32_t _proc_flags) {
  const char* p = _json_str.data();
  const char* const end = p + _json_str.size();
  p = stream_skip_ws(p, end);
  const std::uint64_t req_mask = compute_req_mask(_desc, _proc_flags);
  p = stream_read_struct<true>(p, end, _dst, _desc, _proc_flags, 0, req_mask,
                               false);
  if (!p) [[unlikely]] return false;
  p = stream_skip_ws(p, end);
  if (p != end) [[unlikely]] {
    destroy_constructed_struct(_dst, _desc);
    return false;
  }
  return true;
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
  if constexpr (_uninit) {
    if (_yyjson_flags == 0 && _check_required &&
        (_proc_flags & VmProcFlag::kNoFieldNames) == 0 &&
        can_use_direct_stream_read(_desc)) [[likely]] {
      if (try_stream_read_root(_json_str, _dst, _desc, _proc_flags)) [[likely]] {
        return std::nullopt;
      }
    }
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
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00
  if (_yyjson_flags == 0) [[likely]] {
    DirectJsonBuf buf;
    Writer w(&buf);
    write_struct_fastbuf(buf, &w, _src, _desc, _proc_flags);
    return buf.to_string();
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
  return std::string(json_c_str, len);
}

void write_vm_json_stream(const void* _src, const JsonStructDesc* _desc,
                          const std::uint32_t _proc_flags,
                          const std::uint32_t _yyjson_flags,
                          std::ostream& _stream) {
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00
  if (_yyjson_flags == 0) [[likely]] {
    DirectJsonBuf buf;
    Writer w(&buf);
    write_struct_fastbuf(buf, &w, _src, _desc, _proc_flags);
    buf.write_to_ostream(_stream);
    return;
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
  _stream.write(json_c_str, static_cast<std::streamsize>(len));
}

void write_vm_json_dom(const void* _writer, const void* _src,
                       const JsonStructDesc* _desc,
                       const std::uint32_t _proc_flags,
                       const VmDomParentKind _parent_kind,
                       const std::string_view _parent_key, void* _parent_val) {
  const auto* w = static_cast<const Writer*>(_writer);
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00
  if (auto* db = w->direct_buf()) [[likely]] {
    if (_parent_kind == VmDomParentKind::Object) {
      auto* pobj = static_cast<Writer::OutputObjectType*>(_parent_val);
      db->write_key(_parent_key, pobj->has_elem_);
      pobj->has_elem_ = true;
    } else if (_parent_kind == VmDomParentKind::Array) {
      auto* parr = static_cast<Writer::OutputArrayType*>(_parent_val);
      if (parr->has_elem_) {
        db->put(',');
      } else {
        parr->has_elem_ = true;
      }
    }
    write_struct_fastbuf(*db, w, _src, _desc, _proc_flags);
    return;
  }
#endif
  yyjson_mut_doc* const doc = w->doc();
  const bool no_field_names = (_proc_flags & VmProcFlag::kNoFieldNames) != 0;
  yyjson_mut_val* container =
      no_field_names ? yyjson_mut_arr(doc) : yyjson_mut_obj(doc);
  if (_parent_kind == VmDomParentKind::Root) {
    yyjson_mut_doc_set_root(doc, container);
  } else if (_parent_kind == VmDomParentKind::Object) {
    auto* pobj = static_cast<Writer::OutputObjectType*>(_parent_val);
    if (!yyjson_mut_obj_add(
            pobj->val_,
            yyjson_mut_strncpy(doc, _parent_key.data(), _parent_key.size()),
            container)) [[unlikely]] {
      throw std::runtime_error("Could not add field '" +
                               std::string(_parent_key) + "' to object.");
    }
  } else {
    auto* parr = static_cast<Writer::OutputArrayType*>(_parent_val);
    if (!yyjson_mut_arr_add_val(parr->val_, container)) [[unlikely]] {
      throw std::runtime_error("Adding nested container to array failed.");
    }
  }
  write_struct_dom_into(w, doc, container, _src, _desc, _proc_flags);
}

}  // namespace rfl::json::internal
