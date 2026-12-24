#ifndef RFL_PARSING_PARSER_READONLY_HPP_
#define RFL_PARSING_PARSER_READONLY_HPP_

#include <map>
#include <span>
#include <string>
#include <utility>

#include "../Documentation.hpp"
#include "../Metadata.hpp"
#include "../Readonly.hpp"
#include "../Result.hpp"
#include "../SchemaName.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parser_base.hpp"
#include "Parser_named_tuple.hpp"
#include "make_type_name.hpp"
#include "schema/Type.hpp"

namespace rfl::parsing {

template <class R, class W, class... FieldTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
struct Parser<R, W, internal::ReadonlyNamedTuple<FieldTypes...>,
              ProcessorsType> {
  using RoType = internal::ReadonlyNamedTuple<FieldTypes...>;
  using NT = NamedTuple<FieldTypes...>;
  using InnerParser = Parser<R, W, NT, ProcessorsType>;
  using InputVarType = typename R::InputVarType;

  static Result<RoType> read(const R& _r, const InputVarType& _var) noexcept {
    return InnerParser::read(_r, _var).transform(
        [](NT&& _nt) { return RoType(std::move(_nt)); });
  }

  template <class P>
  static void write(const W& _w, const RoType& _ro, const P& _parent) {
    InnerParser::write(_w, _ro.named_tuple(), _parent);
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) noexcept {
    using DocPolicy = internal::doc_policy_t<ProcessorsType>;
    constexpr bool kRoHasDirectDocs = []() consteval {
      bool has_cat = false;
      if constexpr (internal::doc_policy_uses_catalog_v<DocPolicy>) {
        using Cat = internal::doc_policy_catalog_t<DocPolicy>;
        has_cat = internal::has_catalog_field_docs_direct_v<RoType, Cat> ||
                  internal::has_catalog_struct_desc_direct_v<RoType, Cat>;
      }
      bool has_leg = false;
      if constexpr (internal::doc_policy_uses_metadata_v<DocPolicy>) {
        has_leg = internal::has_field_metadata_v<RoType> ||
                  internal::has_struct_description_v<RoType>;
      }
      return has_cat || has_leg;
    }();
    const auto build_inline = [&]() {
      if constexpr (kRoHasDirectDocs) {
        internal::assert_valid_constexpr_catalog_docs<RoType, DocPolicy>();
        const auto doc_lookup =
            internal::make_field_doc_lookup<RoType, DocPolicy>();
        auto s = InnerParser::Base::template to_schema_with_docs<void, void>(
            _definitions, nullptr, doc_lookup);
        if constexpr (has_struct_doc_v<RoType, DocPolicy>) {
          auto desc = struct_doc<RoType, DocPolicy>();
          if (!desc.empty()) {
            s = schema::wrap_description(std::move(s), std::move(desc));
          }
        }
        return s;
      } else {
        return InnerParser::to_schema(_definitions);
      }
    };
    if constexpr (internal::has_schema_name_v<RoType>) {
      const auto name = internal::get_schema_name<RoType>();
      if (!name.empty()) {
        const auto key = definition_key<RoType>(name);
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

#endif  // RFL_PARSING_PARSER_READONLY_HPP_
