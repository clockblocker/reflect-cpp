#ifndef RFL_PARSING_SCHEMA_LEGACY_PARSER_HOOK_HPP_
#define RFL_PARSING_SCHEMA_LEGACY_PARSER_HOOK_HPP_

#include <bitset>
#include <concepts>
#include <map>
#include <string>
#include <type_traits>

#include "../../Bytestring.hpp"
#include "../../NamedTuple.hpp"
#include "../../internal/is_named_tuple.hpp"
#include "../../internal/no_field_names_v.hpp"
#include "../AreReaderAndWriter.hpp"
#include "../Parser_base.hpp"
#include "../RecordPolicy.hpp"
#include "../schemaful/IsSchemafulReader.hpp"
#include "../schemaful/IsSchemafulWriter.hpp"
#include "Policy.hpp"
#include "Type.hpp"

namespace rfl::parsing {

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          bool _no_field_names, class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
class NamedTupleParser;

namespace schema::detail {

template <class R, class W, bool IgnoreEmpty, bool AllReq, bool NoFieldNames,
          class ProcessorsType, class... FieldTypes>
consteval Policy policy_from_named_tuple_parser(
    const NamedTupleParser<R, W, IgnoreEmpty, AllReq, NoFieldNames,
                           ProcessorsType, FieldTypes...>*) noexcept {
  constexpr bool is_schemaful =
      schemaful::IsSchemafulReader<R> && schemaful::IsSchemafulWriter<W>;
  return Policy{
      .schemaful = is_schemaful,
      .all_required = AllReq,
      .ignore_empty_containers = IgnoreEmpty,
      .allow_generic = !is_schemaful,
      .allow_skip = !is_schemaful,
      .emit_defaults = !is_schemaful,
      .force_field_names =
          !NoFieldNames && internal::no_field_names_v<ProcessorsType>,
      .bitset_mode = is_schemaful ? BitsetMode::bytestring
                                  : BitsetMode::string_pattern,
      .direction = DirectionMode::input,
  };
}

template <class R, class W>
consteval Policy policy_from_named_tuple_parser(const void*) noexcept {
  constexpr bool is_schemaful =
      schemaful::IsSchemafulReader<R> && schemaful::IsSchemafulWriter<W>;
  return Policy{
      .schemaful = is_schemaful,
      .all_required = is_schemaful,
      .ignore_empty_containers = false,
      .allow_generic = !is_schemaful,
      .allow_skip = !is_schemaful,
      .emit_defaults = !is_schemaful,
      .force_field_names = false,
      .bitset_mode = is_schemaful ? BitsetMode::bytestring
                                  : BitsetMode::string_pattern,
      .direction = DirectionMode::input,
  };
}

template <class R, class W, class ProcessorsType>
consteval Policy policy_for_codec() noexcept {
  Policy pol = []() consteval {
    if constexpr (AreReaderAndWriter<R, W,
                                     rfl::parsing::detail::RecordPolicyProbeNT>) {
      return policy_from_named_tuple_parser<R, W>(
          static_cast<const Parser<R, W,
                                   rfl::parsing::detail::RecordPolicyProbeNT,
                                   ProcessorsType>*>(nullptr));
    } else {
      return policy_from_named_tuple_parser<R, W>(
          static_cast<const void*>(nullptr));
    }
  }();
  if constexpr (requires {
                  typename Parser<R, W, std::bitset<1>,
                                  ProcessorsType>::BitsetRepresentation;
                }) {
    if constexpr (std::is_same_v<
                      typename Parser<R, W, std::bitset<1>,
                                      ProcessorsType>::BitsetRepresentation,
                      Bytestring>) {
      pol.bitset_mode = BitsetMode::bytestring;
    }
  }
  return pol;
}

/// Backward-compatibility hook bridging legacy user or format-level
/// `Parser<R, W, Custom, ProcessorsType>` specializations (such as
/// `CustomParser`, format-specific `std::bitset`, or format rejections)
/// into the single authoritative `rfl::schema::detail::SchemaBuilder`.
template <class R, class W>
struct LegacyParserHook {
  template <class U, class ProcessorsType>
  static constexpr bool is_custom() noexcept {
    if constexpr (internal::is_named_tuple<U>::value) {
      return false;
    } else {
      using P = Parser<R, W, U, ProcessorsType>;
      if constexpr (requires {
                      typename P::DefaultToSchemaTag;
                      typename P::DefaultSchemaTarget;
                      requires std::is_same_v<typename P::DefaultSchemaTarget,
                                              U>;
                    }) {
        // Subclasses of built-in helper bases (ParserBasicType, ParserBitset,
        // ParserArray, TupleParser, VectorParser) are custom for schema only
        // when they declare their own `to_schema`, hiding the unevaluated
        // `to_schema(DefaultToSchemaTag)` overload without ODR-using or
        // instantiating `Base::to_schema` (SIMP-113). Users overriding
        // `to_schema` should declare `static schema::Type to_schema(...)`
        // directly without a redundant `using Base::to_schema;`.
        constexpr bool inherits_base_to_schema = requires {
          { P::to_schema(typename P::DefaultToSchemaTag{}) }
              -> std::same_as<typename P::DefaultToSchemaTag>;
        };
        return !inherits_base_to_schema &&
               requires(std::map<std::string, Type>* defs) {
                 { P::to_schema(defs) } -> std::same_as<Type>;
               };
      } else {
        constexpr bool is_default_dispatch = []() consteval {
          if constexpr (requires { typename P::DefaultDispatch; }) {
            return std::is_same_v<typename P::DefaultDispatch, P>;
          } else {
            return false;
          }
        }();
        return !is_default_dispatch &&
               requires(std::map<std::string, Type>* defs) {
                 { P::to_schema(defs) } -> std::same_as<Type>;
               };
      }
    }
  }

  template <class U, class ProcessorsType>
  static Type to_schema(std::map<std::string, Type>* _definitions) {
    return Parser<R, W, U, ProcessorsType>::to_schema(_definitions);
  }
};

/// Prevents unbounded self-reentry if a built-in helper base's `to_schema`
/// (e.g. `ParserBasicType::to_schema`) is called directly or delegated to by a
/// subclass, while still preserving custom hooks for nested child types.
template <class Self, class InnerHook>
struct SkipSelfHook {
  template <class U, class ProcessorsType>
  static constexpr bool is_custom() noexcept {
    if constexpr (std::is_same_v<std::remove_cvref_t<U>,
                                 std::remove_cvref_t<Self>>) {
      return false;
    } else {
      return InnerHook::template is_custom<U, ProcessorsType>();
    }
  }

  template <class U, class ProcessorsType>
  static Type to_schema(std::map<std::string, Type>* _definitions) {
    return InnerHook::template to_schema<U, ProcessorsType>(_definitions);
  }
};

}  // namespace schema::detail
}  // namespace rfl::parsing

#endif
