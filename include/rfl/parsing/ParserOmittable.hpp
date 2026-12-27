#ifndef RFL_PARSING_PARSER_OMITTABLE_HPP_
#define RFL_PARSING_PARSER_OMITTABLE_HPP_

#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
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
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/OptionalReader.hpp"

namespace rfl {
template <class T>
class Omittable;
}  // namespace rfl

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

namespace omittable_detail {

template <class Base>
consteval bool is_default_dispatch() noexcept {
  if constexpr (requires { typename Base::DefaultDispatch; }) {
    return std::is_same_v<typename Base::DefaultDispatch, Base>;
  } else {
    return false;
  }
}

}  // namespace omittable_detail

/// Parser specialization for `rfl::Omittable<T>`.
///
/// Format semantics:
/// - Keyed non-schemaful formats (JSON, YAML, CBOR, UBJSON, MsgPack, Generic,
///   etc.): absent object keys leave `Omittable<T>` disengaged and are omitted
///   on write; present keys parse strictly as `T` (so `Omittable<optional<U>>`
///   preserves 3-state absent / explicit-null / value). Top-level or positional
///   (`NoFieldNames`) slots have no key to omit, so writing a disengaged
///   `Omittable<T>` emits `null` while reading still parses strictly as `T`.
/// - Schemaful formats: each `Omittable<T>` layer maps 1:1 to a `Type::Optional`
///   union across `to_schema`, `write`, and `read`. Cap'n Proto natively encodes
///   nested unions, preserving all 3 states for `Omittable<optional<U>>` /
///   smart pointers / nested `Omittable`; Avro forbids unions inside unions and
///   rejects nested-union `Omittable<Nullable/Variant/Omittable>` at compile
///   time in `rfl/avro/Parser.hpp`.

template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, Omittable<T>>
struct Parser<R, W, Omittable<T>, ProcessorsType> {
  using DefaultDispatch = Parser;
  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;
  using Inner = std::remove_cvref_t<T>;

  template <int Depth = 0>
  static consteval std::uint8_t expected_tok_mask() noexcept {
    return detail::variant_expected_tok_mask<R, W, Inner, ProcessorsType,
                                             Depth + 1>();
  }

  static Result<Omittable<T>> read(const R& _r, const InputVarType& _var) {
    static_assert(!internal::no_duplicate_keys_v<ProcessorsType> ||
                      internal::reader_supports_no_duplicate_keys_v<R>,
                  "rfl::NoDuplicateKeys is not supported by this reader.");
    if constexpr (schemaful::IsSchemafulReader<R>) {
      using O = schemaful::OptionalReader<R, W, Inner, ProcessorsType>;
      auto u = _r.to_union(_var);
      if (!u) return error(std::move(u).error());
      auto opt = _r.template read_union<std::optional<Inner>, O>(*u);
      if (!opt) return error(std::move(opt).error());
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        if (opt->has_value()) {
          return Result<Omittable<T>>(Omittable<T>(std::move(**opt)));
        }
        return Result<Omittable<T>>(Omittable<T>());
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        return error(e.what());
      } catch (...) {
        return error("Unknown exception while constructing rfl::Omittable.");
      }
#endif
    } else {
      // Key is present on the wire: parse strictly as Inner (do NOT swallow null).
      auto parsed = Parser<R, W, Inner, ProcessorsType>::read(_r, _var);
      if (!parsed) return error(std::move(parsed).error());
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        return Result<Omittable<T>>(Omittable<T>(std::move(*parsed)));
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& e) {
        return error(e.what());
      } catch (...) {
        return error("Unknown exception while constructing rfl::Omittable.");
      }
#endif
    }
  }

  template <class P>
  static RFL_ALWAYS_INLINE void write(const W& _w, const Omittable<T>& _o,
                                      const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      auto u = ParentType::add_union(_w, _parent);
      using UnionType = typename ParentType::template Union<decltype(u)>;
      auto p = UnionType{.index_ = static_cast<size_t>(_o.has_value() ? 0 : 1),
                         .union_ = &u};
      if (_o.has_value()) {
        Parser<R, W, Inner, ProcessorsType>::write(_w, *_o, p);
      } else {
        ParentType::add_null(_w, p);
      }
    } else {
      if (_o.has_value()) {
        Parser<R, W, Inner, ProcessorsType>::write(_w, *_o, _parent);
      } else {
        ParentType::add_null(_w, _parent);
      }
    }
  }

  /// Lazy template so read/write TUs never pull in schema headers (SIMP-76),
  /// while direct `Parser<R, W, Omittable<T>, P>::to_schema` calls work
  /// without requiring edits to `rfl/parsing/schema/make.hpp` (SIMP-228).
  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    auto inner = Parser<R, W, Inner, ProcessorsType>::to_schema(_definitions);
    if constexpr (schemaful::IsSchemafulReader<R> &&
                  schemaful::IsSchemafulWriter<W>) {
      using Opt = typename SchemaType::Optional;
      using RefT = decltype(std::declval<Opt&>().type_);
      return SchemaType{Opt{RefT::make(std::move(inner))}};
    }
    return inner;
  }
};

template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, const Omittable<T>>
struct Parser<R, W, const Omittable<T>, ProcessorsType> {
  using Base = Parser<R, W, Omittable<T>, ProcessorsType>;
  using DefaultDispatch =
      std::conditional_t<omittable_detail::is_default_dispatch<Base>(), Parser,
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

  static Result<Omittable<T>> read(const R& _r, const InputVarType& _var) {
    return Base::read(_r, _var);
  }

  template <class P>
  static RFL_ALWAYS_INLINE void write(const W& _w, const Omittable<T>& _o,
                                      const P& _parent) {
    Base::write(_w, _o, _parent);
  }

  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    return Base::to_schema(_definitions);
  }
};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_OMITTABLE_HPP_
