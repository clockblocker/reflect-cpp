#ifndef RFL_PARSING_PARSER_READONLY_HPP_
#define RFL_PARSING_PARSER_READONLY_HPP_

#include <exception>
#include <map>
#include <string>
#include <type_traits>
#include <utility>

#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../internal/default_tag.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/metadata_fwd.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parser_base.hpp"
#include "Parser_named_tuple.hpp"

namespace rfl::internal {
template <class... FieldTypes>
class ReadonlyNamedTuple;
}  // namespace rfl::internal

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

namespace readonly_detail {

template <class Base>
consteval bool is_default_dispatch() noexcept {
  if constexpr (requires { typename Base::DefaultDispatch; }) {
    return std::is_same_v<typename Base::DefaultDispatch, Base>;
  } else {
    return false;
  }
}

}  // namespace readonly_detail

template <class R, class W, class... FieldTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
struct Parser<R, W, internal::ReadonlyNamedTuple<FieldTypes...>,
              ProcessorsType> {
  using DefaultDispatch = Parser;
  using RoType = internal::ReadonlyNamedTuple<FieldTypes...>;
  using NT = NamedTuple<FieldTypes...>;
  using InnerParser = Parser<R, W, NT, ProcessorsType>;
  using InputVarType = typename R::InputVarType;

  /// Explicit, zero-ODR-use identity opt-in for built-in `NamedTuple` parsers
  /// and cooperating adapters (SIMP-168). Built-in format specializations
  /// declare `using DefaultNamedTupleDispatch = Parser;`; custom one-sided
  /// overrides that want owner-aware dispatch on their inherited side opt in
  /// explicitly via `using DefaultNamedTupleRead = Parser;` or
  /// `using DefaultNamedTupleWrite = Parser;`.
  static consteval bool uses_default_read() noexcept {
    if constexpr (requires { typename InnerParser::DefaultNamedTupleRead; }) {
      return std::is_same_v<typename InnerParser::DefaultNamedTupleRead,
                            InnerParser>;
    } else if constexpr (requires {
                           typename InnerParser::DefaultNamedTupleDispatch;
                         }) {
      return std::is_same_v<typename InnerParser::DefaultNamedTupleDispatch,
                            InnerParser>;
    }
    return false;
  }

  static consteval bool uses_default_write() noexcept {
    if constexpr (requires { typename InnerParser::DefaultNamedTupleWrite; }) {
      return std::is_same_v<typename InnerParser::DefaultNamedTupleWrite,
                            InnerParser>;
    } else if constexpr (requires {
                           typename InnerParser::DefaultNamedTupleDispatch;
                         }) {
      return std::is_same_v<typename InnerParser::DefaultNamedTupleDispatch,
                            InnerParser>;
    }
    return false;
  }

  static Result<RoType> read(const R& _r, const InputVarType& _var) {
    auto parsed = [&]() {
      if constexpr (uses_default_read()) {
        return InnerParser::template read_for_owner<RoType>(_r, _var);
      } else {
        using ReadProcessors =
            internal::retarget_defaulted_tag_owner_t<ProcessorsType, RoType,
                                                     NT>;
        return Parser<R, W, NT, ReadProcessors>::read(_r, _var);
      }
    }();
    if (!parsed) return error(std::move(parsed).error());
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      return Result<RoType>(RoType(std::move(*parsed)));
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while constructing rfl::Readonly.");
    }
#endif
  }

  template <class P>
  static void write(const W& _w, const RoType& _ro, const P& _parent) {
    using EffectiveMeta = internal::effective_meta_target_t<RoType>;
    if constexpr (internal::metadata_needs_wire_processing_v<EffectiveMeta>) {
      (void)wire::meta_any_skip_write_v<RoType, NT, ProcessorsType>;
    }
    if constexpr (uses_default_write()) {
      if constexpr (internal::metadata_has_field_skip_write_v<EffectiveMeta>) {
        InnerParser::template write_for_owner<RoType>(_w, _ro.named_tuple(),
                                                      _parent);
      } else {
        InnerParser::template write_for_owner<void>(_w, _ro.named_tuple(),
                                                    _parent);
      }
    } else {
      InnerParser::write(_w, _ro.named_tuple(), _parent);
    }
  }

  /// Out-of-line definition in `rfl/parsing/schema/make.hpp` so read/write TUs
  /// never pull in schema headers (SIMP-76), while direct
  /// `Parser<R, W, Readonly<T>, P>::to_schema` and wrapper calls share the
  /// single-owner `SchemaBuilder::build_readonly_named_tuple<RoType>` path
  /// including public `SchemaName` and private definition keys (SIMP-336).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);
};

template <class R, class W, class... FieldTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W,
                              const internal::ReadonlyNamedTuple<FieldTypes...>>
struct Parser<R, W, const internal::ReadonlyNamedTuple<FieldTypes...>,
              ProcessorsType> {
  using Base =
      Parser<R, W, internal::ReadonlyNamedTuple<FieldTypes...>, ProcessorsType>;
  using DefaultDispatch =
      std::conditional_t<readonly_detail::is_default_dispatch<Base>(), Parser,
                         void>;
  using RoType = internal::ReadonlyNamedTuple<FieldTypes...>;
  using InputVarType = typename R::InputVarType;

  static Result<const RoType> read(const R& _r, const InputVarType& _var) {
    auto res = Base::read(_r, _var);
    if (!res) return error(std::move(res).error());
#if RFL_HAS_EXCEPTIONS
    try {
#endif
#ifdef REFLECTCPP_USE_STD_EXPECTED
      return Result<const RoType>(std::in_place, std::move(*res));
#else
      return Result<const RoType>(
          internal::cpp20::FromFactoryTag{},
          [&]() -> RoType&& { return std::move(*res); });
#endif
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while constructing const rfl::Readonly.");
    }
#endif
  }

  template <class P>
  static void write(const W& _w, const RoType& _ro, const P& _parent) {
    Base::write(_w, _ro, _parent);
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);
};

}  // namespace rfl::parsing

#endif  // RFL_PARSING_PARSER_READONLY_HPP_
