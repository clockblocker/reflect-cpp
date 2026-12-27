#ifndef RFL_PARSING_SCHEMA_MAKE_HPP_
#define RFL_PARSING_SCHEMA_MAKE_HPP_

#include <map>
#include <string>
#include <utility>

#include "../../Processors.hpp"
#include "../../schema/make.hpp"
#include "../NamedTupleParser.hpp"
#include "../Parser.hpp"
#include "Definition.hpp"
#include "LegacyParserHook.hpp"
#include "Policy.hpp"
#include "Type.hpp"

namespace rfl::parsing {

// Out-of-line schema forwarding bridges for `Parser<R, W, T, ProcessorsType>`
// and `NamedTupleParser<...>` so ordinary read/write translation units never
// include `rfl/schema/make.hpp` or `default_to_generic.hpp` (SIMP-76).
template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, T>
schema::Type Parser<R, W, T, ProcessorsType>::to_schema(
    std::map<std::string, schema::Type>* _definitions) {
  constexpr schema::Policy pol =
      schema::detail::policy_for_codec<R, W, ProcessorsType>();
  return rfl::schema::detail::SchemaBuilder<
      pol, ProcessorsType, schema::detail::LegacyParserHook<R, W>>::
      template build<T>(_definitions);
}

template <class R, class W, class... FieldTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
schema::Type Parser<R, W, internal::ReadonlyNamedTuple<FieldTypes...>,
                    ProcessorsType>::to_schema(
    std::map<std::string, schema::Type>* _definitions) {
  constexpr schema::Policy pol =
      schema::detail::policy_for_codec<R, W, ProcessorsType>();
  if constexpr (schema::detail::LegacyParserHook<R, W>::template is_custom<
                    NT, ProcessorsType>()) {
    if constexpr (internal::has_schema_name_v<RoType>) {
      const auto name = internal::get_schema_name<RoType>();
      if (!name.empty()) {
        const auto& key = definition_key<RoType, ProcessorsType>(name);
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = schema::Type{schema::Type::Integer{}};
          (*_definitions)[key] = InnerParser::to_schema(_definitions);
        }
        return schema::Type{schema::Type::Reference{name}};
      }
    }
    if constexpr (internal::has_schema_name_v<NT>) {
      const auto name = internal::get_schema_name<NT>();
      if (!name.empty()) {
        const auto& key = definition_key<NT, ProcessorsType>(name);
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = schema::Type{schema::Type::Integer{}};
          (*_definitions)[key] = InnerParser::to_schema(_definitions);
        }
        return schema::Type{schema::Type::Reference{name}};
      }
    }
    return InnerParser::to_schema(_definitions);
  } else {
    return rfl::schema::detail::SchemaBuilder<
        pol, ProcessorsType, schema::detail::LegacyParserHook<R, W>>::
        template build<RoType>(_definitions);
  }
}

template <class R, class W, class... FieldTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W,
                              const internal::ReadonlyNamedTuple<FieldTypes...>>
schema::Type Parser<R, W, const internal::ReadonlyNamedTuple<FieldTypes...>,
                    ProcessorsType>::to_schema(
    std::map<std::string, schema::Type>* _definitions) {
  return Base::to_schema(_definitions);
}

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          bool _no_field_names, class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
template <typename Owner, typename View>
schema::Type NamedTupleParser<R, W, _ignore_empty_containers, _all_required,
                              _no_field_names, ProcessorsType, FieldTypes...>::
    to_schema(std::map<std::string, schema::Type>* _definitions, View* _view) {
  constexpr schema::Policy pol =
      schema::detail::policy_from_named_tuple_parser(
          static_cast<const NamedTupleParser*>(nullptr));
  return rfl::schema::detail::SchemaBuilder<
      pol, ProcessorsType, schema::detail::LegacyParserHook<R, W>>::
      template build_named_tuple<Owner, View, NamedTupleType>(_definitions,
                                                              _view);
}

template <class R, class W, std::size_t N, class ProcessorsType,
          class Representation>
schema::Type ParserBitset<R, W, N, ProcessorsType, Representation>::to_schema(
    std::map<std::string, schema::Type>* _definitions) {
  constexpr schema::Policy pol =
      schema::detail::policy_for_codec<R, W, ProcessorsType>();
  return rfl::schema::detail::SchemaBuilder<
      pol, ProcessorsType,
      schema::detail::SkipSelfHook<std::bitset<N>,
                                   schema::detail::LegacyParserHook<R, W>>>::
      template build<std::bitset<N>>(_definitions);
}

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          class ProcessorsType, class TupleType>
  requires AreReaderAndWriter<R, W, TupleType>
schema::Type TupleParser<R, W, _ignore_empty_containers, _all_required,
                         ProcessorsType, TupleType>::
    to_schema(std::map<std::string, schema::Type>* _definitions) {
  constexpr schema::Policy pol =
      schema::detail::policy_for_codec<R, W, ProcessorsType>();
  return rfl::schema::detail::SchemaBuilder<
      pol, ProcessorsType,
      schema::detail::SkipSelfHook<TupleType,
                                   schema::detail::LegacyParserHook<R, W>>>::
      template build<TupleType>(_definitions);
}

template <class R, class W, class VecType, class ProcessorsType>
  requires AreReaderAndWriter<R, W, VecType>
schema::Type VectorParser<R, W, VecType, ProcessorsType>::to_schema(
    std::map<std::string, schema::Type>* _definitions) {
  constexpr schema::Policy pol =
      schema::detail::policy_for_codec<R, W, ProcessorsType>();
  return rfl::schema::detail::SchemaBuilder<
      pol, ProcessorsType,
      schema::detail::SkipSelfHook<VecType,
                                   schema::detail::LegacyParserHook<R, W>>>::
      template build<VecType>(_definitions);
}

template <class R, class W, class T, size_t _size, class ProcessorsType>
schema::Type ParserArray<R, W, T, _size, ProcessorsType>::to_schema(
    std::map<std::string, schema::Type>* _definitions) {
  constexpr schema::Policy pol =
      schema::detail::policy_for_codec<R, W, ProcessorsType>();
  return rfl::schema::detail::SchemaBuilder<
      pol, ProcessorsType,
      schema::detail::SkipSelfHook<std::array<T, _size>,
                                   schema::detail::LegacyParserHook<R, W>>>::
      template build<std::array<T, _size>>(_definitions);
}

template <class R, class W, class T, class ProcessorsType>
schema::Type ParserBasicType<R, W, T, ProcessorsType>::to_schema(
    std::map<std::string, schema::Type>* _definitions) {
  constexpr schema::Policy pol =
      schema::detail::policy_for_codec<R, W, ProcessorsType>();
  return rfl::schema::detail::SchemaBuilder<
      pol, ProcessorsType,
      schema::detail::SkipSelfHook<T, schema::detail::LegacyParserHook<R, W>>>::
      template build<T>(_definitions);
}

namespace schema {

namespace detail {

template <class... Ps>
struct normalize_processors {
  using type = Processors<Ps...>;
};

template <class... Ps>
struct normalize_processors<Processors<Ps...>> {
  using type = Processors<Ps...>;
};

template <class... Ps>
using normalize_processors_t = typename normalize_processors<Ps...>::type;

}  // namespace detail

/**
 * @brief Generates the schema for the type T using a codec `<R, W>`.
 *
 * Delegates directly to the single authoritative `rfl::schema::detail::SchemaBuilder`
 * while preserving backward compatibility for legacy custom
 * `Parser<R, W, Custom, ProcessorsType>` specializations via `LegacyParserHook`.
 *
 * Prefer the codec-free `rfl::schema::make<T, Ps...>()` (or
 * `rfl::schema::make_with_policy<Pol, T, Ps...>()`) in new code.
 */
template <class R, class W, class T, class... Ps>
Definition make() {
  using ProcessorsType = detail::normalize_processors_t<Ps...>;
  constexpr Policy pol = detail::policy_for_codec<R, W, ProcessorsType>();
  std::map<std::string, Type> definitions;
  auto root =
      rfl::schema::detail::SchemaBuilder<pol, ProcessorsType,
                                         detail::LegacyParserHook<R, W>>::
          template build<T>(&definitions);
  finalize_definition_names(definitions);
  return Definition{.root_ = std::move(root),
                    .definitions_ = std::move(definitions)};
}

}  // namespace schema
}  // namespace rfl::parsing

#endif
