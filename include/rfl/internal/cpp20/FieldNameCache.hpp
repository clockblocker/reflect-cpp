#ifndef RFL_INTERNAL_CPP20_FIELDNAMECACHE_HPP_
#define RFL_INTERNAL_CPP20_FIELDNAMECACHE_HPP_

#ifndef REFLECTCPP_USE_CPP26_REFLECTION

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#if !defined(__clang__) && !defined(__GNUC__)
#if __has_include(<source_location>)
#include <source_location>
#endif
#include "../../always_false.hpp"
#endif

#include "../is_flatten_field.hpp"
#include "../is_rename.hpp"
#include "bind_to_tuple.hpp"
#include "get_fake_object.hpp"
#if !defined(__clang__) && !defined(__GNUC__)
#include "get_ith_field_from_fake_object.hpp"
#endif
#include "num_fields.hpp"

#if __GNUC__
#ifndef __clang__
#pragma GCC system_header
#endif
#endif

namespace rfl::internal::cpp20 {

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wundefined-var-template"
#pragma clang diagnostic ignored "-Wundefined-inline"
#pragma clang diagnostic ignored "-Wundefined-internal"
#endif

template <class... Ts>
struct FieldTypeList {};

template <class T>
struct FieldNameCache;

template <class FieldT>
consteval std::size_t single_field_flattened_count() noexcept {
  if constexpr (is_flatten_field<FieldT>::value) {
    return FieldNameCache<std::remove_cvref_t<typename FieldT::Type>>::views
        .size();
  } else {
    return 1;
  }
}

template <class... Fs>
consteval std::size_t list_flattened_field_count(
    FieldTypeList<Fs...>) noexcept {
  if constexpr (!(false || ... || is_flatten_field<Fs>::value)) {
    return sizeof...(Fs);
  } else {
    return (std::size_t{0} + ... + single_field_flattened_count<Fs>());
  }
}

template <class FieldT>
consteval std::string_view resolve_direct_field_view(
    const std::string_view _raw) noexcept {
  if constexpr (is_rename<FieldT>::value) {
    return FieldT::name_.string_view();
  } else {
    return _raw;
  }
}

template <class FieldT>
consteval void append_flattened_field_views(std::string_view* _out,
                                            std::size_t& _pos,
                                            const std::string_view _raw) {
  if constexpr (is_flatten_field<FieldT>::value) {
    constexpr auto& sub =
        FieldNameCache<std::remove_cvref_t<typename FieldT::Type>>::views;
    for (const auto name : sub) {
      _out[_pos++] = name;
    }
  } else if constexpr (is_rename<FieldT>::value) {
    _out[_pos++] = FieldT::name_.string_view();
  } else {
    _out[_pos++] = _raw;
  }
}

template <class... Fs, std::size_t... _is>
consteval auto resolve_renamed_or_flattened_views(
    FieldTypeList<Fs...>, std::index_sequence<_is...>,
    const std::array<std::string_view, sizeof...(Fs)>& _raw) {
  constexpr bool kHasFlatten = (false || ... || is_flatten_field<Fs>::value);
  if constexpr (!kHasFlatten) {
    return std::array<std::string_view, sizeof...(Fs)>{
        resolve_direct_field_view<Fs>(_raw[_is])...};
  } else {
    constexpr std::size_t kTotal =
        list_flattened_field_count(FieldTypeList<Fs...>{});
    if constexpr (kTotal == 0) {
      return std::array<std::string_view, 0>{};
    } else {
      std::array<std::string_view, kTotal> out{};
      std::size_t pos = 0;
      (append_flattened_field_views<Fs>(out.data(), pos, _raw[_is]), ...);
      return out;
    }
  }
}

#if defined(__clang__) || defined(__GNUC__)

// Packs all N field addresses of get_fake_object<T>() into a single structural
// NTTP so Clang and GCC emit all N member expressions in one
// __PRETTY_FUNCTION__ string instead of instantiating N separate NTTP
// templates per struct.
//
// Strictly internal and consteval-only: the const void* pointers are never
// dereferenced, cast back, or ODR-used at runtime. Taking each address via
// __builtin_addressof preserves C-array objects (preventing decay to &arr[0])
// and avoids any user-overloaded operator&.
template <std::size_t _n>
struct VoidPtrArray {
  const volatile void* ptrs[_n];
};

// Captures both member-type flags/list and VoidPtrArray<N> in a single
// apply_to_fields_impl instantiation per struct.
template <class... Fs>
struct FieldMetaPack {
  static constexpr bool kHasFlatten =
      (false || ... || is_flatten_field<Fs>::value);
  static constexpr bool kHasRename = (false || ... || is_rename<Fs>::value);
  static constexpr bool kNeedsRawNames =
      (false || ... || (!is_rename<Fs>::value && !is_flatten_field<Fs>::value));
  using Types = FieldTypeList<Fs...>;
  VoidPtrArray<sizeof...(Fs)> ptrs;
};

struct MakeFieldMetaPack {
  template <class... Fs>
  constexpr auto operator()(const Fs&... _refs) const noexcept {
    return FieldMetaPack<std::remove_cvref_t<Fs>...>{
        VoidPtrArray<sizeof...(Fs)>{{static_cast<const volatile void*>(
            __builtin_addressof(_refs))...}}};
  }
};

template <auto _ptrs>
consteval std::string_view void_ptr_array_signature() noexcept {
  return __PRETTY_FUNCTION__;
}

constexpr std::size_t find_char(const std::string_view _sv, const char _ch,
                                const std::size_t _pos = 0) noexcept {
  if (_pos >= _sv.size()) {
    return std::string_view::npos;
  }
#if defined(__has_builtin)
#if __has_builtin(__builtin_char_memchr)
  const char* const found =
      __builtin_char_memchr(_sv.data() + _pos, _ch, _sv.size() - _pos);
  return found ? static_cast<std::size_t>(found - _sv.data())
               : std::string_view::npos;
#else
  for (std::size_t i = _pos; i < _sv.size(); ++i) {
    if (_sv[i] == _ch) {
      return i;
    }
  }
  return std::string_view::npos;
#endif
#else
  for (std::size_t i = _pos; i < _sv.size(); ++i) {
    if (_sv[i] == _ch) {
      return i;
    }
  }
  return std::string_view::npos;
#endif
}

constexpr bool starts_with_at(const std::string_view _sv,
                              const std::size_t _pos,
                              const std::string_view _prefix) noexcept {
  if (_prefix.size() > _sv.size() - _pos) {
    return false;
  }
  if (_prefix.empty()) {
    return true;
  }
#if defined(__has_builtin)
#if __has_builtin(__builtin_memcmp)
  return __builtin_memcmp(_sv.data() + _pos, _prefix.data(), _prefix.size()) ==
         0;
#else
  for (std::size_t i = 0; i < _prefix.size(); ++i) {
    if (_sv[_pos + i] != _prefix[i]) {
      return false;
    }
  }
  return true;
#endif
#else
  for (std::size_t i = 0; i < _prefix.size(); ++i) {
    if (_sv[_pos + i] != _prefix[i]) {
      return false;
    }
  }
  return true;
#endif
}

constexpr bool is_cpp_ident_start(const unsigned char _c) noexcept {
  return (_c >= 'a' && _c <= 'z') || (_c >= 'A' && _c <= 'Z') || _c == '_' ||
         _c == '$' || _c >= 0x80u;
}

constexpr bool is_cpp_ident_cont(const unsigned char _c) noexcept {
  return (_c >= 'a' && _c <= 'z') || (_c >= 'A' && _c <= 'Z') ||
         (_c >= '0' && _c <= '9') || _c == '_' || _c == '$' || _c >= 0x80u;
}

constexpr bool is_valid_cpp_ident(const std::string_view _name) noexcept {
  if (_name.empty()) {
    return false;
  }
  const char* const p = _name.data();
  const std::size_t n = _name.size();
  const unsigned char c0 = static_cast<unsigned char>(p[0]);
  if (!((c0 >= 'a' && c0 <= 'z') || (c0 >= 'A' && c0 <= 'Z') || c0 == '_' ||
        c0 == '$' || c0 >= 0x80u)) {
    return false;
  }
  for (std::size_t i = 1; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(p[i]);
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '$' || c >= 0x80u)) {
      return false;
    }
  }
  return true;
}

struct IdentBounds {
  std::size_t start = 0;
  std::size_t len = 0;
};

constexpr IdentBounds extract_member_ident_bounds(
    const std::string_view _item) noexcept {
  std::size_t end = _item.size();
  while (end > 0 && (_item[end - 1] == ' ' || _item[end - 1] == ')')) {
    --end;
  }
  std::size_t sep = end;
  while (sep > 0 && _item[sep - 1] != '.' && _item[sep - 1] != ':') {
    --sep;
  }
  if (sep == 0) {
    return {};
  }
  return {sep, end - sep};
}

constexpr std::string_view extract_member_ident(
    const std::string_view _item) noexcept {
  const auto bounds = extract_member_ident_bounds(_item);
  return _item.substr(bounds.start, bounds.len);
}

template <std::size_t _n>
consteval std::array<std::string_view, _n> parse_void_ptr_array_field_names(
    const std::string_view _sig) noexcept {
  std::array<std::string_view, _n> names{};
  // Both Clang ('[_ptrs = ...VoidPtrArray<N>{{&...}}]') and GCC
  // ('[with auto _ptrs = ...VoidPtrArray<N>{const void* [N]{((const void*)(&
  // ...))}}; ...]') emit only fixed internal tokens before the second '{'
  // after '=', so this anchor is unaffected by arbitrary user type names T.
  const std::size_t bracket = find_char(_sig, '[');
  if (bracket == std::string_view::npos) {
    return names;
  }
  const std::size_t eq = find_char(_sig, '=', bracket);
  if (eq == std::string_view::npos) {
    return names;
  }
  const std::size_t b1 = find_char(_sig, '{', eq);
  if (b1 == std::string_view::npos) {
    return names;
  }
  const std::size_t b2 = find_char(_sig, '{', b1 + 1);
  if (b2 == std::string_view::npos) {
    return names;
  }

  std::size_t pos = b2 + 1;
  std::string_view prefix{};
  std::string_view suffix{};

  for (std::size_t i = 0; i < _n; ++i) {
    while (pos < _sig.size() && _sig[pos] == ' ') {
      ++pos;
    }

    // Fast path: once entry 0 (or an earlier fallback entry) establishes the
    // common member-access prefix and trailing cast suffix (e.g.
    // '&...fake_object<T>.object_.' on Clang or
    // '((const volatile void*)(& ...::' + '))' on GCC), skip the repeated
    // prefix in O(1) via __builtin_memcmp and locate the delimiter via
    // __builtin_char_memchr. Any prefix/suffix mismatch or non-identifier
    // character (e.g. inherited base qualification or nested member) falls
    // back seamlessly to the full balanced-delimiter scanner below.
    if (!prefix.empty() && starts_with_at(_sig, pos, prefix)) {
      const std::size_t id_start = pos + prefix.size();
      const char delim = (i + 1 < _n) ? ',' : '}';
      const std::size_t end = find_char(_sig, delim, id_start);
      if (end != std::string_view::npos && end >= id_start + suffix.size() &&
          (suffix.empty() ||
           starts_with_at(_sig, end - suffix.size(), suffix))) {
        const std::string_view ident =
            _sig.substr(id_start, end - id_start - suffix.size());
        if (is_valid_cpp_ident(ident)) {
          names[i] = ident;
          pos = (delim == ',') ? (end + 1) : end;
          continue;
        }
      }
    }

    int p_depth = 0;
    int c_depth = 0;
    int s_depth = 0;
    int a_depth = 0;
    std::size_t cur = pos;
    while (cur < _sig.size()) {
      const char ch = _sig[cur];
      if (ch == '"' || ch == '\'') {
        const char quote = ch;
        ++cur;
        while (cur < _sig.size()) {
          if (_sig[cur] == '\\' && cur + 1 < _sig.size()) {
            cur += 2;
            continue;
          }
          if (_sig[cur] == quote) {
            ++cur;
            break;
          }
          ++cur;
        }
        continue;
      }
      // Recognize C++ operator tokens (operator<<, operator>>, operator->,
      // operator<=>, operator,, etc.) atomically so their < / > / , characters
      // never perturb template angle-bracket depth or split a field entry.
      if (ch == 'o' && _sig.size() - cur > 8 &&
          _sig.substr(cur, 8) == "operator" &&
          (cur == pos ||
           !is_cpp_ident_cont(static_cast<unsigned char>(_sig[cur - 1])))) {
        std::size_t op = cur + 8;
        while (op < _sig.size() && _sig[op] == ' ') {
          ++op;
        }
        if (op < _sig.size() &&
            !is_cpp_ident_cont(static_cast<unsigned char>(_sig[op]))) {
          const std::string_view rem = _sig.substr(op);
          std::size_t op_len = 0;
          if (rem.starts_with("<<=") || rem.starts_with(">>=") ||
              rem.starts_with("<=>") || rem.starts_with("->*")) {
            op_len = 3;
          } else if (rem.starts_with("<<")) {
            op_len = (rem.size() > 2 &&
                      (rem[2] == '(' || rem[2] == ' ' || rem[2] == '<'))
                         ? 2
                         : 1;
          } else if (rem.starts_with(">>") || rem.starts_with("<=") ||
                     rem.starts_with(">=") || rem.starts_with("->")) {
            op_len = 2;
          } else if (rem[0] == '<' || rem[0] == '>' || rem[0] == ',') {
            op_len = 1;
          }
          if (op_len > 0) {
            cur = op + op_len;
            continue;
          }
        }
      }
      if (ch == '(') {
        ++p_depth;
      } else if (ch == ')') {
        if (p_depth > 0) {
          --p_depth;
        }
      } else if (ch == '{') {
        ++c_depth;
      } else if (ch == '}') {
        if (p_depth == 0 && c_depth == 0 && s_depth == 0 && a_depth == 0) {
          break;
        }
        if (c_depth > 0) {
          --c_depth;
        }
      } else if (ch == '[') {
        ++s_depth;
      } else if (ch == ']') {
        if (s_depth > 0) {
          --s_depth;
        }
      } else if (ch == '<') {
        // Only track angle brackets at top level so operator< / operator> /
        // operator-> inside GCC's parenthesized ((const void*)(& ...)) never
        // unbalance the delimiter depth.
        if (p_depth == 0 && c_depth == 0 && s_depth == 0) {
          ++a_depth;
        }
      } else if (ch == '>') {
        if (p_depth == 0 && c_depth == 0 && s_depth == 0 && a_depth > 0) {
          --a_depth;
        }
      } else if (ch == ',' && p_depth == 0 && c_depth == 0 && s_depth == 0 &&
                 a_depth == 0) {
        break;
      }
      ++cur;
    }

    const std::string_view item = _sig.substr(pos, cur - pos);
    const auto bounds = extract_member_ident_bounds(item);
    names[i] = item.substr(bounds.start, bounds.len);
    if (bounds.len > 0) {
      prefix = item.substr(0, bounds.start);
      suffix = item.substr(bounds.start + bounds.len);
    }
    pos = (cur < _sig.size() && _sig[cur] == ',') ? (cur + 1) : cur;
  }
  return names;
}

template <std::size_t _n>
consteval bool all_field_names_valid(
    const std::array<std::string_view, _n>& _names) noexcept {
  for (const auto name : _names) {
    if (!is_valid_cpp_ident(name)) {
      return false;
    }
  }
  return true;
}

template <class Type, std::size_t _n>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval std::string_view compute_void_ptr_array_signature() noexcept {
  constexpr auto kMeta = apply_to_fields_impl<const Type, _n>(
      get_fake_object<Type>(), MakeFieldMetaPack{});
  return void_ptr_array_signature<kMeta.ptrs>();
}

// Evaluates and validates field names once per struct as a class-template
// static constexpr member instead of inside a consteval function body, so
// Clang evaluates parse_void_ptr_array_field_names once (not once during
// instantiation and again during EvaluateAsConstantExpr) and canonicalizes
// VoidPtrArray<N> as an NTTP only once (inside void_ptr_array_signature).
template <class Type, std::size_t _n>
struct ParsedFieldNames {
  static constexpr std::array<std::string_view, _n> kNames =
      parse_void_ptr_array_field_names<_n>(
          compute_void_ptr_array_signature<Type, _n>());
  static_assert(all_field_names_valid(kNames),
                "Failed to extract C++20 struct field names from compiler "
                "signature. Please use GCC, Clang, or MSVC or switch to the "
                "rfl::Field-syntax.");
};

// Preserves the direct <_ptrs, _n> NTTP entry point used by opt-in callers
// such as <rfl/members.hpp>, backed by a class-template static constexpr
// member so parsing and validation still execute strictly once.
template <auto _ptrs, std::size_t _n>
struct ParsedFieldNamesFromPtrs {
  static constexpr std::array<std::string_view, _n> kNames =
      parse_void_ptr_array_field_names<_n>(void_ptr_array_signature<_ptrs>());
  static_assert(all_field_names_valid(kNames),
                "Failed to extract C++20 struct field names from compiler "
                "signature. Please use GCC, Clang, or MSVC or switch to the "
                "rfl::Field-syntax.");
};

template <auto _ptrs, std::size_t _n>
consteval std::array<std::string_view, _n> extract_and_validate_field_names() {
  return ParsedFieldNamesFromPtrs<_ptrs, _n>::kNames;
}

template <class Type>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval auto compute_field_name_views_impl() {
  if constexpr (num_fields<Type> == 0) {
    return std::array<std::string_view, 0>{};
  } else {
    constexpr std::size_t kNumFields = num_fields<Type>;
    using Meta = decltype(apply_to_fields_impl<const Type, kNumFields>(
        std::declval<const Type&>(), MakeFieldMetaPack{}));
    if constexpr (!Meta::kHasFlatten && !Meta::kHasRename) {
      return ParsedFieldNames<Type, kNumFields>::kNames;
    } else if constexpr (Meta::kNeedsRawNames) {
      return resolve_renamed_or_flattened_views(
          typename Meta::Types{}, std::make_index_sequence<kNumFields>(),
          ParsedFieldNames<Type, kNumFields>::kNames);
    } else {
      constexpr std::array<std::string_view, kNumFields> kEmptyRaw{};
      return resolve_renamed_or_flattened_views(
          typename Meta::Types{}, std::make_index_sequence<kNumFields>(),
          kEmptyRaw);
    }
  }
}

#else  // MSVC and other compilers: per-field fallback

template <class... Fs>
struct FieldTypeInfo {
  static constexpr bool kHasFlatten =
      (false || ... || is_flatten_field<Fs>::value);
  static constexpr bool kHasRename = (false || ... || is_rename<Fs>::value);
  static constexpr bool kNeedsRawNames =
      (false || ... || (!is_rename<Fs>::value && !is_flatten_field<Fs>::value));
  using Types = FieldTypeList<Fs...>;
};

struct MakeFieldTypeInfo {
  template <class... Fs>
  constexpr auto operator()(const Fs&...) const noexcept {
    return FieldTypeInfo<std::remove_cvref_t<Fs>...>{};
  }
};

template <class T, auto ptr>
consteval std::string_view get_field_name_str_view() {
#if __cpp_lib_source_location >= 201907L
  const auto func_name =
      std::string_view{std::source_location::current().function_name()};
#elif defined(_MSC_VER)
  // Officially, we only support MSVC versions that are modern enough to
  // contain <source_location>, but inofficially, this might work.
  const auto func_name = std::string_view{__FUNCSIG__};
#else
  static_assert(rfl::always_false_v<T>,
                "You are using an unsupported compiler. Please use GCC, Clang "
                "or MSVC or switch to the rfl::Field-syntax.");
#endif
#if defined(_MSC_VER)
  const auto split = func_name.substr(0, func_name.size() - 7);
  return split.substr(split.rfind("->") + 2);
#else
  static_assert(rfl::always_false_v<T>,
                "You are using an unsupported compiler. Please use GCC, Clang "
                "or MSVC or switch to the rfl::Field-syntax.");
#endif
}

template <class FieldT, std::size_t _i, class PtrPack>
consteval auto select_msvc_field_ptr(const PtrPack& _ptrs) noexcept {
  if constexpr (is_rename<FieldT>::value || is_flatten_field<FieldT>::value) {
    return nullptr;
  } else {
    return rfl::internal::cpp20::select_field_ptr<_i>(_ptrs);
  }
}

template <class T, class FieldT, auto _ptr>
consteval std::string_view get_raw_field_name_view_msvc_one() {
  if constexpr (is_rename<FieldT>::value || is_flatten_field<FieldT>::value) {
    return {};
  } else {
    return get_field_name_str_view<T, _ptr>();
  }
}

template <class T, class... Fs, std::size_t... _is>
consteval std::array<std::string_view, sizeof...(_is)>
get_raw_field_name_views_msvc(FieldTypeList<Fs...>,
                              std::index_sequence<_is...>) {
  constexpr auto ptrs = get_field_ptrs_from_fake_object<T>();
  return {get_raw_field_name_view_msvc_one<
      T, Fs, select_msvc_field_ptr<Fs, _is>(ptrs)>()...};
}

template <class Type>
consteval auto compute_field_name_views_impl() {
  if constexpr (num_fields<Type> == 0) {
    return std::array<std::string_view, 0>{};
  } else {
    constexpr std::size_t kNumFields = num_fields<Type>;
    using Info = decltype(apply_to_fields_impl<const Type, kNumFields>(
        std::declval<const Type&>(), MakeFieldTypeInfo{}));
    if constexpr (!Info::kHasFlatten && !Info::kHasRename) {
      return get_raw_field_name_views_msvc<Type>(
          typename Info::Types{}, std::make_index_sequence<kNumFields>());
    } else if constexpr (Info::kNeedsRawNames) {
      constexpr auto kRaw = get_raw_field_name_views_msvc<Type>(
          typename Info::Types{}, std::make_index_sequence<kNumFields>());
      return resolve_renamed_or_flattened_views(
          typename Info::Types{}, std::make_index_sequence<kNumFields>(), kRaw);
    } else {
      constexpr std::array<std::string_view, kNumFields> kEmptyRaw{};
      return resolve_renamed_or_flattened_views(
          typename Info::Types{}, std::make_index_sequence<kNumFields>(),
          kEmptyRaw);
    }
  }
}

#endif

template <class T>
struct FieldNameCache {
  using Type = std::remove_cvref_t<T>;
#if defined(__GNUC__) && !defined(__clang__)
  [[gnu::no_sanitize_undefined]]
#endif
  static constexpr auto compute() {
    if constexpr (std::is_pointer_v<Type>) {
      return FieldNameCache<std::remove_pointer_t<Type>>::views;
    } else {
      return compute_field_name_views_impl<Type>();
    }
  }

  static constexpr auto views = compute();
};

#ifdef __clang__
#pragma clang diagnostic pop
#endif

}  // namespace rfl::internal::cpp20

#endif
#endif
