#ifndef RFL_PARSING_PULLREADER_HPP_
#define RFL_PARSING_PULLREADER_HPP_

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../internal/float_checks.hpp"

#include "../Result.hpp"
#include "../Vectorstring.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/base64.hpp"
#include "../internal/cold.hpp"
#include "ReadOwnership.hpp"
#include "detail/DuplicateKeySet.hpp"
#include "to_single_error_message.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

struct Integer {
  std::uint64_t magnitude;
  bool negative;
  static Integer from_signed(std::int64_t n) {
    const auto bits = static_cast<std::uint64_t>(n);
    return {n < 0 ? 0 - bits : bits, n < 0};
  }
};

namespace pull_detail {

// Structural capability detection for sources exposing pre-classified token
// kinds + raw byte spans (e.g. JSON scanner Tokens) without coupling
// PullReader to any specific format header.
template <class V>
inline constexpr bool has_tagged_token_v = requires(const V& v) {
  { v.bytes } -> std::convertible_to<std::string_view>;
  decltype(v.kind)::CleanStr;
  decltype(v.kind)::BoolTrue;
  decltype(v.kind)::BoolFalse;
  decltype(v.kind)::IntPos;
  decltype(v.kind)::IntNeg;
};

template <class V>
RFL_ALWAYS_INLINE bool token_is_bounded_scanned(const V& v) noexcept {
  if constexpr (requires { v.is_bounded_scanned(); }) {
    return static_cast<bool>(v.is_bounded_scanned());
  } else if constexpr (requires { v.scanned; }) {
    return static_cast<bool>(v.scanned);
  } else {
    return true;
  }
}

template <class S>
struct SessionPtrHelper {
  struct Empty {};
  using type = Empty;
};

template <class S>
  requires requires { typename S::Session; }
struct SessionPtrHelper<S> {
  using type = typename S::Session*;
};

RFL_COLD inline Error make_pull_error(const char* msg) { return Error(msg); }

RFL_COLD inline bool set_pull_error(std::optional<Error>& err_out,
                                    const char* msg) {
  err_out.emplace(msg);
  return false;
}

// Parses 1..19 pre-validated ASCII decimal digits into `uint64_t` (10^19 - 1 <
// UINT64_MAX, so overflow is impossible) and checks exact target range.
template <class T>
RFL_ALWAYS_INLINE bool parse_small_digits_to_integral(
    const char* p, const char* const end, const bool negative,
    T& out) noexcept {
  std::uint64_t mag = 0U;
  for (; p != end; ++p) {
    mag = mag * 10U + static_cast<std::uint64_t>(*p - '0');
  }
  constexpr auto kMax =
      static_cast<std::uint64_t>((std::numeric_limits<T>::max)());
  if (!negative) {
    if (mag <= kMax) [[likely]] {
      out = static_cast<T>(mag);
      return true;
    }
    return false;
  }
  if constexpr (std::is_signed_v<T>) {
    if (mag <= kMax) [[likely]] {
      out = static_cast<T>(-static_cast<std::int64_t>(mag));
      return true;
    }
    if (mag == kMax + 1U) {
      out = (std::numeric_limits<T>::min)();
      return true;
    }
    return false;
  } else {
    if (mag == 0U) {
      out = T{0};
      return true;
    }
    return false;
  }
}

template <class T>
RFL_ALWAYS_INLINE bool convert_integer_to_target(const Integer n,
                                                 T& out) noexcept {
  constexpr auto kMax =
      static_cast<std::uint64_t>((std::numeric_limits<T>::max)());
  if (!n.negative && n.magnitude <= kMax) [[likely]] {
    out = static_cast<T>(n.magnitude);
    return true;
  }
  if constexpr (std::is_signed_v<T>) {
    if (n.negative) {
      if (n.magnitude <= kMax) [[likely]] {
        out = static_cast<T>(-static_cast<std::int64_t>(n.magnitude));
        return true;
      }
      if (n.magnitude == kMax + 1U) {
        out = (std::numeric_limits<T>::min)();
        return true;
      }
    }
  }
  return false;
}

template <class T>
RFL_ALWAYS_INLINE bool convert_integer_to_float(const Integer n,
                                                T& out) noexcept {
  const auto m = n.magnitude;
  if (m && std::bit_width(m) - std::countr_zero(m) >
               std::numeric_limits<T>::digits) [[unlikely]] {
    return false;
  }
  out = n.negative ? -static_cast<T>(m) : static_cast<T>(m);
  return true;
}

}  // namespace pull_detail

// Input is structurally checked before entering a conversion. A cursor can
// only expose one item. A key need only survive until the next cursor step.
template <class Source>
struct PullReader {
  using PullSource = Source;
  using IndependentMapValues = void;
  static constexpr bool supports_no_duplicate_keys = []() constexpr {
    if constexpr (requires { Source::supports_no_duplicate_keys; }) {
      return static_cast<bool>(Source::supports_no_duplicate_keys);
    } else {
      return false;
    }
  }();
  ReadOwnership* ownership = nullptr;
  [[no_unique_address]] typename pull_detail::SessionPtrHelper<Source>::type
      session{};
  using InputVarType = typename Source::Value;
  using InputArrayType = typename Source::Array;
  using InputObjectType = typename Source::Object;

  RFL_ALWAYS_INLINE bool ensure_syntax_validated() const noexcept
    requires requires { typename Source::Session; }
  {
    return session == nullptr || session->ensure_syntax_validated();
  }

  RFL_ALWAYS_INLINE bool has_syntax_error() const noexcept
    requires requires { typename Source::Session; }
  {
    return session != nullptr && session->syntax_error;
  }

  RFL_ALWAYS_INLINE bool is_syntax_validated() const noexcept
    requires requires { typename Source::Session; }
  {
    return session == nullptr || session->syntax_validated;
  }

  RFL_ALWAYS_INLINE void invalidate_prefix_proof() const noexcept
    requires requires(typename Source::Session* s) {
      s->invalidate_prefix_proof();
    }
  {
    if (session != nullptr) session->invalidate_prefix_proof();
  }

  template <class VecType, class W, class ProcessorsType>
    requires requires(const PullReader& self, const InputVarType& v,
                      VecType& out, std::optional<Error>& err) {
      {
        Source::template try_read_vector_fast<VecType, W, ProcessorsType>(
            self, v, out, err)
      } -> std::same_as<FastReadStatus>;
    }
  RFL_ALWAYS_INLINE FastReadStatus try_read_vector_fast(
      const InputVarType& value, VecType& out,
      std::optional<Error>& err_out) const {
    return Source::template try_read_vector_fast<VecType, W, ProcessorsType>(
        *this, value, out, err_out);
  }
  template <class T>
  static constexpr bool has_custom_constructor = false;
  template <class T>
  Result<T> use_custom_constructor(const InputVarType&) const {
    static_assert(sizeof(T) == 0, "Use a one-value Reflector instead.");
  }

  std::uint8_t token_kind_mask(const InputVarType& v) const
      noexcept(requires(const InputVarType& x) {
                 { static_cast<std::uint8_t>(x.token_kind_mask()) } noexcept;
               } ||
               (!requires(const InputVarType& x) { x.token_kind_mask(); } &&
                pull_detail::has_tagged_token_v<InputVarType>))
    requires(pull_detail::has_tagged_token_v<InputVarType> ||
             requires(const InputVarType& x) {
               { x.token_kind_mask() } -> std::convertible_to<std::uint8_t>;
             })
  {
    if constexpr (requires(const InputVarType& x) {
                    { x.token_kind_mask() } -> std::convertible_to<std::uint8_t>;
                  }) {
      return static_cast<std::uint8_t>(v.token_kind_mask());
    } else {
      if (!pull_detail::token_is_bounded_scanned(v)) return 0x7FU;
      using K = decltype(v.kind);
      switch (v.kind) {
        case K::Null:
          return 1U << 0;
        case K::BoolTrue:
        case K::BoolFalse:
          return 1U << 1;
        case K::IntPos:
        case K::IntNeg:
          return 1U << 2;
        case K::Float:
          return 1U << 3;
        case K::CleanStr:
        case K::EscStr:
          return 1U << 4;
        case K::Array:
          return 1U << 5;
        case K::Object:
          return 1U << 6;
        default:
          return 0x7FU;
      }
    }
  }

  RFL_ALWAYS_INLINE bool is_empty(const InputVarType& value) const noexcept {
    return value.is_null();
  }
  RFL_ALWAYS_INLINE Result<InputArrayType> to_array(
      const InputVarType& value) const {
    if (!value.is_array()) [[unlikely]]
      return error(pull_detail::make_pull_error("Could not cast to array!"));
    return InputArrayType(value);
  }
  RFL_ALWAYS_INLINE Result<InputObjectType> to_object(
      const InputVarType& value) const {
    if (!value.is_object()) [[unlikely]]
      return error(pull_detail::make_pull_error("Could not cast to object!"));
    return InputObjectType(value);
  }

  template <class A>
  std::optional<Error> read_array_cursor(const A& items,
                                         InputArrayType& cursor) const {
    if constexpr (requires {
                    cursor.has_exact_size();
                    items.reserve(cursor.size());
                  }) {
      if (cursor.has_exact_size()) {
        if (auto err = items.reserve(cursor.size())) [[unlikely]] return err;
      } else if constexpr (requires {
                             { A::prefers_exact_stream_reserve }
                                 -> std::convertible_to<bool>;
                             cursor.try_count_stream_elements();
                           }) {
        if constexpr (A::prefers_exact_stream_reserve) {
          if (const auto exact_n = cursor.try_count_stream_elements()) {
            if (auto err = items.reserve(*exact_n)) [[unlikely]] return err;
          }
        } else if constexpr (requires {
                               cursor.stream_remaining_bytes();
                               cursor.stream_depth();
                               items.reserve_stream_hint(
                                   cursor.stream_remaining_bytes(),
                                   cursor.stream_depth());
                             }) {
          if (auto err = items.reserve_stream_hint(
                  cursor.stream_remaining_bytes(), cursor.stream_depth()))
              [[unlikely]] {
            return err;
          }
        }
      } else if constexpr (requires {
                             cursor.stream_remaining_bytes();
                             cursor.stream_depth();
                             items.reserve_stream_hint(
                                 cursor.stream_remaining_bytes(),
                                 cursor.stream_depth());
                           }) {
        if (auto err = items.reserve_stream_hint(
                cursor.stream_remaining_bytes(), cursor.stream_depth()))
            [[unlikely]] {
          return err;
        }
      }
    } else if constexpr (requires { items.reserve(cursor.size()); }) {
      if (auto err = items.reserve(cursor.size())) [[unlikely]] return err;
    }
    InputVarType item;
    while (cursor.next(item)) {
      if (auto err = items.read(item)) [[unlikely]] return err;
      if (reader_has_syntax_error(*this)) [[unlikely]] {
        return pull_detail::make_pull_error("Could not parse document.");
      }
    }
    if (reader_has_syntax_error(*this)) [[unlikely]] {
      return pull_detail::make_pull_error("Could not parse document.");
    }
    return {};
  }

  template <class A>
  std::optional<Error> read_array(const A& items,
                                  InputArrayType&& cursor) const {
    return read_array_cursor(items, cursor);
  }

  template <class A>
  std::optional<Error> read_array(const A& items,
                                  const InputArrayType& cursor) const {
    InputArrayType copy(cursor);
    return read_array_cursor(items, copy);
  }

  template <class A>
  RFL_ALWAYS_INLINE std::optional<Error> read_array_value(
      const A& items, const InputVarType& value) const {
    if (!value.is_array()) [[unlikely]] {
      return pull_detail::make_pull_error("Could not cast to array!");
    }
    InputArrayType cursor(value);
    return read_array_cursor(items, cursor);
  }

  template <class O>
  RFL_COLD std::optional<Error> read_object_cursor_fallback(
      const O& fields, InputObjectType& cursor) const {
    InputVarType item;
    std::string_view key;
    while (cursor.next(key, item)) {
      fields.read(key, item);
      if (reader_has_syntax_error(*this)) [[unlikely]] break;
      if constexpr (requires { fields.stopped(); }) {
        if (fields.stopped()) [[unlikely]] break;
      }
    }
    if (reader_has_syntax_error(*this)) [[unlikely]] {
      return pull_detail::make_pull_error("Could not parse document.");
    }
    return {};
  }

  template <class O>
  inline std::optional<Error> read_object_cursor(
      const O& fields, InputObjectType& cursor) const {
    if constexpr (requires {
                    cursor.has_exact_size();
                    fields.reserve(cursor.size());
                  }) {
      if (cursor.has_exact_size()) {
        if (auto err = fields.reserve(cursor.size())) [[unlikely]] return err;
      }
    } else if constexpr (requires { fields.reserve(cursor.size()); }) {
      if (auto err = fields.reserve(cursor.size())) [[unlikely]] return err;
    }
    constexpr bool check_dups = []() constexpr {
      if constexpr (requires { O::no_duplicate_keys; }) {
        return static_cast<bool>(O::no_duplicate_keys);
      } else {
        return false;
      }
    }();
    constexpr bool reader_handles_dups = []() constexpr {
      if constexpr (requires { O::handles_duplicate_keys; }) {
        return static_cast<bool>(O::handles_duplicate_keys);
      } else {
        return false;
      }
    }();
    if constexpr (check_dups && !reader_handles_dups) {
      InputVarType item;
      std::string_view key;
      detail::DuplicateKeySet seen_keys;
      std::vector<Error> dup_errors;
      while (cursor.next(key, item)) {
        if (!seen_keys.insert(key)) {
          std::string key_copy(key);
          auto dup_err = make_nested_error(
              key_copy, "Duplicate key '" + key_copy + "'.");
          if constexpr (requires { fields.add_error(std::move(dup_err)); }) {
            fields.add_error(std::move(dup_err));
            if constexpr (requires { fields.stopped(); }) {
              if (fields.stopped()) [[unlikely]] break;
            }
          } else {
            dup_errors.emplace_back(std::move(dup_err));
          }
          continue;
        }
        fields.read(key, item);
        if (reader_has_syntax_error(*this)) [[unlikely]] break;
        if constexpr (requires { fields.stopped(); }) {
          if (fields.stopped()) [[unlikely]] break;
        }
      }
      if (reader_has_syntax_error(*this)) [[unlikely]] {
        return pull_detail::make_pull_error("Could not parse document.");
      }
      if (!dup_errors.empty()) {
        return to_single_error(std::move(dup_errors));
      }
      return {};
    } else {
      if constexpr (requires(InputObjectType& c, const O& f) {
                      { c.can_stream_fast() } -> std::convertible_to<bool>;
                      f.read_object_direct(c);
                    }) {
        if (cursor.can_stream_fast()) [[likely]] {
          fields.read_object_direct(cursor);
          if (reader_has_syntax_error(*this)) [[unlikely]] {
            return pull_detail::make_pull_error("Could not parse document.");
          }
          return {};
        }
        return read_object_cursor_fallback(fields, cursor);
      } else {
        InputVarType item;
        std::string_view key;
        while (cursor.next(key, item)) {
          fields.read(key, item);
          if (reader_has_syntax_error(*this)) [[unlikely]] break;
          if constexpr (requires { fields.stopped(); }) {
            if (fields.stopped()) [[unlikely]] break;
          }
        }
        if (reader_has_syntax_error(*this)) [[unlikely]] {
          return pull_detail::make_pull_error("Could not parse document.");
        }
        return {};
      }
    }
  }

  template <class O>
  RFL_ALWAYS_INLINE std::optional<Error> read_object(
      const O& fields, InputObjectType&& cursor) const {
    return read_object_cursor(fields, cursor);
  }

  template <class O>
  RFL_ALWAYS_INLINE std::optional<Error> read_object(
      const O& fields, const InputObjectType& cursor) const {
    InputObjectType copy(cursor);
    return read_object_cursor(fields, copy);
  }

  template <class O>
  RFL_ALWAYS_INLINE std::optional<Error> read_object_value(
      const O& fields, const InputVarType& value) const {
    if (!value.is_object()) [[unlikely]] {
      return pull_detail::make_pull_error("Could not cast to object!");
    }
    InputObjectType cursor(value);
    return read_object_cursor(fields, cursor);
  }

  template <class O>
  RFL_ALWAYS_INLINE bool read_object_value_into(
      const O& fields, const InputVarType& value,
      std::optional<Error>& err_out) const {
    if (!value.is_object()) [[unlikely]] {
      return pull_detail::set_pull_error(err_out, "Could not cast to object!");
    }
    InputObjectType cursor(value);
    constexpr bool check_dups = []() constexpr {
      if constexpr (requires { O::no_duplicate_keys; }) {
        return static_cast<bool>(O::no_duplicate_keys);
      } else {
        return false;
      }
    }();
    constexpr bool reader_handles_dups = []() constexpr {
      if constexpr (requires { O::handles_duplicate_keys; }) {
        return static_cast<bool>(O::handles_duplicate_keys);
      } else {
        return false;
      }
    }();
    if constexpr ((!check_dups || reader_handles_dups) &&
                  requires(InputObjectType& c, const O& f) {
                    { c.can_stream_fast() } -> std::convertible_to<bool>;
                    f.read_object_direct(c);
                  } && !requires(const O& f) { f.reserve(std::size_t{0}); }) {
      if (cursor.can_stream_fast()) [[likely]] {
        fields.read_object_direct(cursor);
        if (reader_has_syntax_error(*this)) [[unlikely]] {
          return pull_detail::set_pull_error(err_out,
                                             "Could not parse document.");
        }
        return true;
      }
      if (auto err = read_object_cursor_fallback(fields, cursor)) [[unlikely]] {
        err_out.emplace(std::move(*err));
        return false;
      }
      return true;
    } else {
      if (auto err = read_object_cursor(fields, cursor)) [[unlikely]] {
        err_out.emplace(std::move(*err));
        return false;
      }
      return true;
    }
  }

  Result<InputVarType> get_field_from_array(size_t index,
                                            InputArrayType cursor) const {
    InputVarType item;
    for (size_t i = 0; cursor.next(item); ++i)
      if (i == index) return item;
    if (reader_has_syntax_error(*this)) [[unlikely]] {
      return error("Could not parse document.");
    }
    return error("Index " + std::to_string(index) + " out of bounds.");
  }
  Result<InputVarType> get_field_from_object(const std::string_view name,
                                             InputObjectType cursor) const {
    InputVarType item;
    std::string_view key;
    while (cursor.next(key, item))
      if (key == name) return item;
    if (reader_has_syntax_error(*this)) [[unlikely]] {
      return error("Could not parse document.");
    }
    return error("Object contains no field named '" + std::string(name) + "'.");
  }

  template <class T>
  RFL_COLD bool read_basic_into_slow(const InputVarType& value, T& out,
                                     std::optional<Error>& err_out) const {
    return read_basic_into_generic(value, out, err_out);
  }

  template <class T>
  bool read_basic_into_generic(const InputVarType& value, T& out,
                               std::optional<Error>& err_out) const {
    if constexpr (std::is_same_v<T, std::string>) {
      auto s = value.string();
      if (!s) [[unlikely]] {
        err_out.emplace(std::move(s).error());
        return false;
      }
      out = std::move(*s);
      return true;
    } else if constexpr (std::is_same_v<T, bool>) {
      auto b = value.boolean();
      if (!b) [[unlikely]] {
        err_out.emplace(std::move(b).error());
        return false;
      }
      out = *b;
      return true;
    } else if constexpr (std::is_floating_point_v<T>) {
      if (value.is_integer()) {
        auto n = value.integer();
        if (!n) [[unlikely]] {
          err_out.emplace(std::move(n).error());
          return false;
        }
        if (!pull_detail::convert_integer_to_float(*n, out)) [[unlikely]] {
          return pull_detail::set_pull_error(
              err_out, "Integer loses precision in the target type.");
        }
        return true;
      }
      if constexpr (std::is_same_v<T, float> &&
                    requires { value.real_float(); }) {
        auto n = value.real_float();
        if (!n) [[unlikely]] {
          err_out.emplace(std::move(n).error());
          return false;
        }
        out = *n;
        return true;
      } else {
        auto n = value.real();
        if (!n) [[unlikely]] {
          err_out.emplace(std::move(n).error());
          return false;
        }
        if constexpr (std::numeric_limits<T>::max_exponent <
                      std::numeric_limits<double>::max_exponent) {
          if (internal::is_finite_fp(*n) &&
              internal::fabs_fp(*n) >
                  static_cast<double>((std::numeric_limits<T>::max)()))
              [[unlikely]] {
            return pull_detail::set_pull_error(
                err_out, "Number is out of range for the target type.");
          }
        }
        out = static_cast<T>(*n);
        return true;
      }
    } else {
      static_assert(std::is_integral_v<T>);
      auto n = value.integer();
      if (!n) [[unlikely]] {
        err_out.emplace(std::move(n).error());
        return false;
      }
      if (pull_detail::convert_integer_to_target(*n, out)) [[likely]] {
        return true;
      }
      return pull_detail::set_pull_error(
          err_out, "Integer is out of range for the target type.");
    }
  }

  /// Direct in-place basic-type read into a live `T&` without constructing a
  /// `Result<T>` temporary on the happy path.
  template <class T>
  RFL_ALWAYS_INLINE bool read_basic_into(const InputVarType& value, T& out,
                                         std::optional<Error>& err_out) const {
    if constexpr (requires(const InputVarType& v, T& o,
                           std::optional<Error>& e) {
                    { v.is_streaming() } -> std::convertible_to<bool>;
                    {
                      v.template read_streaming_basic<T>(o, e)
                    } -> std::convertible_to<bool>;
                  }) {
      if (value.is_streaming()) [[likely]] {
        return value.template read_streaming_basic<T>(out, err_out);
      }
    }
    if constexpr (!pull_detail::has_tagged_token_v<InputVarType>) {
      return read_basic_into_generic(value, out, err_out);
    } else if constexpr (std::is_same_v<T, std::string>) {
      std::string_view sv;
      if (try_clean_string_view_impl(value, sv)) [[likely]] {
        out.assign(sv.data(), sv.size());
        return true;
      }
      return read_basic_into_slow(value, out, err_out);
    } else if constexpr (std::is_same_v<T, bool>) {
      if (pull_detail::token_is_bounded_scanned(value)) [[likely]] {
        if (value.kind == decltype(value.kind)::BoolTrue) {
          out = true;
          return true;
        }
        if (value.kind == decltype(value.kind)::BoolFalse) {
          out = false;
          return true;
        }
      }
      return read_basic_into_slow(value, out, err_out);
    } else if constexpr (std::is_floating_point_v<T>) {
      if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double>) {
        if constexpr (requires(T& x) { value.try_real_fast(x); }) {
          if (value.try_real_fast(out)) [[likely]] {
            return true;
          }
        }
      }
      if (pull_detail::token_is_bounded_scanned(value) &&
          (value.kind == decltype(value.kind)::IntPos ||
           value.kind == decltype(value.kind)::IntNeg)) {
        const bool neg = (value.kind == decltype(value.kind)::IntNeg);
        const char* p = value.bytes.data() + (neg ? 1U : 0U);
        const char* const end = value.bytes.data() + value.bytes.size();
        if (static_cast<std::size_t>(end - p) <= 19U) [[likely]] {
          std::uint64_t mag = 0U;
          for (; p != end; ++p) {
            mag = mag * 10U + static_cast<std::uint64_t>(*p - '0');
          }
          if (!pull_detail::convert_integer_to_float(
                  Integer{mag, neg && mag != 0U}, out)) [[unlikely]] {
            return pull_detail::set_pull_error(
                err_out, "Integer loses precision in the target type.");
          }
          return true;
        }
        return read_basic_into_slow(value, out, err_out);
      }
      if constexpr (std::is_same_v<T, float> &&
                    requires { value.real_float_slow(); }) {
        if (!value.is_integer()) {
          auto n = value.real_float_slow();
          if (!n) [[unlikely]] {
            err_out.emplace(std::move(n).error());
            return false;
          }
          out = *n;
          return true;
        }
      } else if constexpr (std::is_same_v<T, double> &&
                           requires { value.real_slow(); }) {
        if (!value.is_integer()) {
          auto n = value.real_slow();
          if (!n) [[unlikely]] {
            err_out.emplace(std::move(n).error());
            return false;
          }
          out = *n;
          return true;
        }
      }
      return read_basic_into_generic(value, out, err_out);
    } else {
      static_assert(std::is_integral_v<T>);
      if constexpr (sizeof(T) <= sizeof(std::uint64_t)) {
        if (pull_detail::token_is_bounded_scanned(value) &&
            (value.kind == decltype(value.kind)::IntPos ||
             value.kind == decltype(value.kind)::IntNeg)) [[likely]] {
          const bool neg = (value.kind == decltype(value.kind)::IntNeg);
          const char* const p = value.bytes.data() + (neg ? 1U : 0U);
          const char* const end = value.bytes.data() + value.bytes.size();
          if (static_cast<std::size_t>(end - p) <= 19U) [[likely]] {
            if (pull_detail::parse_small_digits_to_integral(p, end, neg, out))
                [[likely]] {
              return true;
            }
            return pull_detail::set_pull_error(
                err_out, "Integer is out of range for the target type.");
          }
        }
      }
      return read_basic_into_slow(value, out, err_out);
    }
  }

  /// Direct in-place construction into raw uninitialized storage `T*` without
  /// a temporary `std::string` or `Result<T>` on the happy path.
  template <class T>
  RFL_ALWAYS_INLINE bool construct_basic_at(
      const InputVarType& value, T* out, std::optional<Error>& err_out) const {
    if constexpr (std::is_same_v<T, std::string>) {
      std::string_view sv;
      if (try_clean_string_view_impl(value, sv)) [[likely]] {
        std::construct_at(out, sv.data(), sv.size());
        return true;
      }
      auto s = value.string();
      if (!s) [[unlikely]] {
        err_out.emplace(std::move(s).error());
        return false;
      }
      std::construct_at(out, std::move(*s));
      return true;
    } else {
      T tmp{};
      if (!read_basic_into(value, tmp, err_out)) [[unlikely]] return false;
      std::construct_at(out, tmp);
      return true;
    }
  }

  template <class T>
  RFL_ALWAYS_INLINE Result<T> to_basic_type(const InputVarType& value) const {
    if constexpr (std::is_same_v<T, std::string>) {
      std::string_view sv;
      if (try_clean_string_view_impl(value, sv)) [[likely]] {
        return std::string(sv.data(), sv.size());
      }
      return value.string();
    } else if constexpr (std::is_same_v<T, Bytestring>) {
      std::string_view sv;
      if (try_clean_string_view_impl(value, sv)) [[likely]] {
        return internal::decode_base64(sv);
      }
      return value.string().and_then(
          [](const std::string& s) { return internal::decode_base64(s); });
    } else if constexpr (std::is_same_v<T, Vectorstring>) {
      std::string_view sv;
      if (try_clean_string_view_impl(value, sv)) [[likely]] {
        return Vectorstring(sv.data(), sv.data() + sv.size());
      }
      return value.string().transform([](const std::string& s) {
        return Vectorstring(s.begin(), s.end());
      });
    } else if constexpr (std::is_same_v<T, bool>) {
      return value.boolean();
    } else {
      T out{};
      std::optional<Error> err;
      if (!read_basic_into(value, out, err)) [[unlikely]] {
        return error(std::move(*err));
      }
      return out;
    }
  }

 private:
  RFL_ALWAYS_INLINE static bool try_clean_string_view_impl(
      const InputVarType& value, std::string_view& out) noexcept {
    if constexpr (requires(std::string_view& sv) {
                    value.try_clean_string_view(sv);
                  }) {
      return value.try_clean_string_view(out);
    } else if constexpr (pull_detail::has_tagged_token_v<InputVarType>) {
      if (pull_detail::token_is_bounded_scanned(value) &&
          value.kind == decltype(value.kind)::CleanStr &&
          value.bytes.size() >= 2U) [[likely]] {
        out = std::string_view(value.bytes.data() + 1U,
                               value.bytes.size() - 2U);
        return true;
      }
    }
    return false;
  }
};
}  // namespace rfl::parsing
#endif
