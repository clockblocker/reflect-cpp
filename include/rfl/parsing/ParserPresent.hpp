#ifndef RFL_PARSING_PARSER_PRESENT_HPP_
#define RFL_PARSING_PARSER_PRESENT_HPP_

#include <cstdint>
#include <exception>
#include <map>
#include <string>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "detail/untagged_variant.hpp"

namespace rfl {
template <class T>
struct Present;
}  // namespace rfl

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

namespace present_detail {

template <class Base>
consteval bool is_default_dispatch() noexcept {
  if constexpr (requires { typename Base::DefaultDispatch; }) {
    return std::is_same_v<typename Base::DefaultDispatch, Base>;
  } else {
    return false;
  }
}

}  // namespace present_detail

template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, Present<T>>
struct Parser<R, W, Present<T>, ProcessorsType> {
  using DefaultDispatch = Parser;
  using InputVarType = typename R::InputVarType;
  using Inner = std::remove_cvref_t<T>;

  template <int Depth = 0>
  static consteval std::uint8_t expected_tok_mask() noexcept {
    return detail::variant_expected_tok_mask<R, W, Inner, ProcessorsType,
                                             Depth + 1>();
  }

  static Result<Present<T>> read(const R& _r, const InputVarType& _var) {
    static_assert(!internal::no_duplicate_keys_v<ProcessorsType> ||
                      internal::reader_supports_no_duplicate_keys_v<R>,
                  "rfl::NoDuplicateKeys is not supported by this reader.");
    auto parsed = Parser<R, W, Inner, ProcessorsType>::read(_r, _var);
    if (!parsed) return error(std::move(parsed).error());
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      return Result<Present<T>>(Present<T>(std::move(*parsed)));
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while constructing rfl::Present.");
    }
#endif
  }

  template <class P>
  static RFL_ALWAYS_INLINE void write(const W& _w, const Present<T>& _p,
                                      const P& _parent) {
    Parser<R, W, Inner, ProcessorsType>::write(_w, _p.value(), _parent);
  }

  /// Lazy template so read/write TUs never pull in schema headers (SIMP-76),
  /// while direct `Parser<R, W, Present<T>, P>::to_schema` calls work without
  /// requiring edits to `rfl/parsing/schema/make.hpp` (SIMP-228).
  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    return Parser<R, W, Inner, ProcessorsType>::to_schema(_definitions);
  }
};

template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, const Present<T>>
struct Parser<R, W, const Present<T>, ProcessorsType> {
  using Base = Parser<R, W, Present<T>, ProcessorsType>;
  using DefaultDispatch =
      std::conditional_t<present_detail::is_default_dispatch<Base>(), Parser,
                         void>;
  using InputVarType = typename R::InputVarType;

  template <int Depth = 0>
  static consteval std::uint8_t expected_tok_mask() noexcept {
    if constexpr (requires { Base::template expected_tok_mask<Depth>(); }) {
      return Base::template expected_tok_mask<Depth>();
    } else {
      return detail::TokMask::kAny;
    }
  }

  static Result<Present<T>> read(const R& _r, const InputVarType& _var) {
    return Base::read(_r, _var);
  }

  template <class P>
  static RFL_ALWAYS_INLINE void write(const W& _w, const Present<T>& _p,
                                      const P& _parent) {
    Base::write(_w, _p, _parent);
  }

  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    return Base::to_schema(_definitions);
  }
};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_PRESENT_HPP_
