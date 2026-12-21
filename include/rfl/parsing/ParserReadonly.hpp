#ifndef RFL_PARSING_PARSER_READONLY_HPP_
#define RFL_PARSING_PARSER_READONLY_HPP_

#include <map>
#include <type_traits>
#include <span>
#include <string>
#include <utility>

#include "../Metadata.hpp"
#include "../Readonly.hpp"
#include "../Result.hpp"
#include "../SchemaName.hpp"
#include "../internal/doc_hooks_fwd.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parser_base.hpp"
#include "Parser_named_tuple.hpp"
#include "make_type_name.hpp"
#include "schema/Type_fwd.hpp"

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

  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) noexcept {
    using DocHooks = internal::DocSchemaHooks<
        internal::explicit_doc_policy_t<ProcessorsType>>;
    constexpr bool kRoHasDirectDocs =
        DocHooks::template kHasReadonlyDirectDocs<RoType>;
    const auto build_inline = [&]() {
      if constexpr (kRoHasDirectDocs) {
        DocHooks::template assert_valid_docs<RoType>();
        const auto doc_lookup = DocHooks::template make_lookup<RoType>();
        auto s = InnerParser::Base::template to_schema_with_docs<void, void>(
            _definitions, nullptr, doc_lookup);
        if constexpr (DocHooks::template kHasStructDoc<RoType>) {
          auto desc = DocHooks::template struct_doc<RoType>();
          if (!desc.empty()) {
            s = wrap_description(std::move(s), std::move(desc));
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

#endif  // RFL_PARSING_PARSER_READONLY_HPP_
