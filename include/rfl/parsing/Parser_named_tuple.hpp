#ifndef RFL_PARSING_PARSER_NAMED_TUPLE_HPP_
#define RFL_PARSING_PARSER_NAMED_TUPLE_HPP_

#include <map>
#include <type_traits>
#include <span>
#include <string>
#include <utility>

#include "../Metadata.hpp"
#include "../NamedTuple.hpp"
#include "../SchemaName.hpp"
#include "../internal/doc_hooks_fwd.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/no_optionals_v.hpp"
#include "NamedTupleParser.hpp"
#include "Parser_base.hpp"
#include "make_type_name.hpp"
#include "schema/Type_fwd.hpp"

namespace rfl::parsing {

/**
 * @brief Parser specialization for rfl::NamedTuple.
 */
template <class R, class W, class... FieldTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
struct Parser<R, W, NamedTuple<FieldTypes...>, ProcessorsType>
    : public NamedTupleParser<
          R, W, /*_ignore_empty_containers=*/false,
          /*_all_required=*/internal::no_optionals_v<ProcessorsType>,
          /*_no_field_names=*/internal::no_field_names_v<ProcessorsType>,
          ProcessorsType, FieldTypes...> {
  using Base = NamedTupleParser<
      R, W, /*_ignore_empty_containers=*/false,
      /*_all_required=*/internal::no_optionals_v<ProcessorsType>,
      /*_no_field_names=*/internal::no_field_names_v<ProcessorsType>,
      ProcessorsType, FieldTypes...>;

  using Base::to_schema_with_docs;

  template <typename View = void, class MetaTraits = void,
            class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions, View* _view,
      const std::span<const FieldMeta> _field_meta = {},
      const std::span<const std::string_view> _raw_names = {}) noexcept {
    return Base::template to_schema<View, MetaTraits>(_definitions, _view,
                                                      _field_meta, _raw_names);
  }

  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) noexcept {
    using NT = NamedTuple<FieldTypes...>;
    using DocHooks = internal::DocSchemaHooks<
        internal::explicit_doc_policy_t<ProcessorsType>>;
    const auto build_inline = [&]() {
      DocHooks::template assert_valid_docs<NT>();
      const auto doc_lookup = DocHooks::template make_lookup<NT>();
      auto s = Base::template to_schema_with_docs<void, void>(
          _definitions, nullptr, doc_lookup);
      if constexpr (DocHooks::template kHasStructDoc<NT>) {
        auto desc = DocHooks::template struct_doc<NT>();
        if (!desc.empty()) {
          s = wrap_description(std::move(s), std::move(desc));
        }
      }
      return s;
    };
    if constexpr (internal::has_schema_name_v<NT>) {
      const auto name = internal::get_schema_name<NT>();
      if (!name.empty()) {
        const auto key = definition_key<NT>(name);
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = SchemaType{typename SchemaType::Integer{}};
          (*_definitions)[key] = build_inline();
        }
        return SchemaType{typename SchemaType::Reference{name}};
      }
    }
    return build_inline();
  }
};

}  // namespace rfl::parsing

#endif
