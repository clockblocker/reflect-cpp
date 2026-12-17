#ifndef RFL_PARSING_PARSER_NAMED_TUPLE_HPP_
#define RFL_PARSING_PARSER_NAMED_TUPLE_HPP_

#include <map>
#include <span>
#include <string>
#include <utility>

#include "../Metadata.hpp"
#include "../NamedTuple.hpp"
#include "../SchemaName.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/no_optionals_v.hpp"
#include "NamedTupleParser.hpp"
#include "Parser_base.hpp"
#include "make_type_name.hpp"
#include "schema/Type.hpp"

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

  using Base::to_schema;

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) noexcept {
    using NT = NamedTuple<FieldTypes...>;
    const auto build_inline = [&]() {
      std::span<const FieldMeta> field_meta;
      if constexpr (internal::has_field_metadata_v<NT>) {
        field_meta = internal::get_field_metadata<NT>();
      }
      auto s = Base::template to_schema<void, void>(_definitions, nullptr,
                                                    field_meta);
      if constexpr (internal::has_struct_description_v<NT>) {
        const auto desc = internal::get_struct_description<NT>();
        if (!desc.empty()) {
          s = schema::wrap_description(std::move(s), std::string(desc));
        }
      }
      return s;
    };
    if constexpr (internal::has_schema_name_v<NT>) {
      const auto name = internal::get_schema_name<NT>();
      if (!name.empty()) {
        const auto key = definition_key<NT>(name);
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = schema::Type{schema::Type::Integer{}};
          (*_definitions)[key] = build_inline();
        }
        return schema::Type{schema::Type::Reference{name}};
      }
    }
    return build_inline();
  }
};

}  // namespace rfl::parsing

#endif
