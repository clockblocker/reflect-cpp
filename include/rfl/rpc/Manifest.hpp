#ifndef RFL_RPC_MANIFEST_HPP_
#define RFL_RPC_MANIFEST_HPP_

#include <concepts>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Processors.hpp"
#include "../Result.hpp"
#include "../TaggedUnion.hpp"
#include "../always_false.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/tag_t.hpp"
#include "../json/Flags.hpp"
#include "../json/Parser.hpp"
#include "../json/Reader.hpp"
#include "../json/SchemaOptions.hpp"
#include "../json/Writer.hpp"
#include "../json/internal/to_schema_impl.hpp"
#include "../json/to_schema.hpp"
#include "../parsing/schema/Definition.hpp"
#include "../parsing/schema/LegacyParserHook.hpp"
#include "../parsing/schema/Policy.hpp"
#include "../parsing/schema/Type.hpp"
#include "../schema/make.hpp"
#include "Types.hpp"

namespace rfl::rpc {

namespace internal {

template <rfl::internal::StringLiteral Disc, class E>
inline constexpr bool has_manifest_error_tag_v = []() consteval {
  using TagLit = std::remove_cvref_t<rfl::internal::tag_t<Disc, E>>;
  if constexpr (rfl::internal::is_literal<TagLit>::value) {
    return TagLit::num_fields_ > 0U;
  } else {
    return false;
  }
}();

template <rfl::internal::StringLiteral Disc, class E>
constexpr std::string_view manifest_error_tag() noexcept {
  using TagLit = std::remove_cvref_t<rfl::internal::tag_t<Disc, E>>;
  if constexpr (rfl::internal::is_literal<TagLit>::value) {
    static_assert(
        TagLit::num_fields_ > 0U,
        "rfl::rpc::to_manifest: error type's rfl::Literal discriminator must "
        "have at least one tag value.");
    if constexpr (TagLit::num_fields_ > 0U) {
      return decltype(TagLit::template name_of<0>())::name_view();
    } else {
      return {};
    }
  } else {
    static_assert(
        rfl::always_false_v<E>,
        "rfl::rpc::to_manifest: error type has a non-Literal discriminator "
        "field; declare it as rfl::Literal<\"...\"> or omit it so the C++ "
        "type name is used as the wire tag.");
    return {};
  }
}

struct ManifestErrorSlot {
  std::string tag;
  std::size_t schema_index;
};

struct ManifestProcedureSlot {
  std::string name;
  bool is_stream = false;
  std::optional<std::size_t> payload_index;
  std::optional<std::size_t> success_index;
  std::optional<std::size_t> chunk_index;
  std::vector<ManifestErrorSlot> errors;
};

template <class ProcessorsType, class T>
parsing::schema::Type build_manifest_schema_type(
    std::map<std::string, parsing::schema::Type>* _definitions) {
  constexpr parsing::schema::Policy kPolicy =
      parsing::schema::detail::policy_for_codec<json::Reader, json::Writer,
                                                ProcessorsType>();
  return rfl::schema::detail::SchemaBuilder<
      kPolicy, ProcessorsType,
      parsing::schema::detail::LegacyParserHook<json::Reader, json::Writer>>::
      template build<T>(_definitions);
}

template <class ProcessorsType, rfl::internal::StringLiteral Disc, class E>
void collect_one_manifest_error(
    std::map<std::string, parsing::schema::Type>* _definitions,
    std::vector<parsing::schema::Type>* _tuple_types,
    std::vector<ManifestErrorSlot>* _out);

template <class ProcessorsType, rfl::internal::StringLiteral InnerDisc,
          class... Alts>
void collect_tagged_union_manifest_errors(
    TaggedUnion<InnerDisc, Alts...>*,
    std::map<std::string, parsing::schema::Type>* _definitions,
    std::vector<parsing::schema::Type>* _tuple_types,
    std::vector<ManifestErrorSlot>* _out) {
  if constexpr (sizeof...(Alts) > 0) {
    (collect_one_manifest_error<ProcessorsType, InnerDisc, Alts>(
         _definitions, _tuple_types, _out),
     ...);
  } else {
    (void)_definitions;
    (void)_tuple_types;
    (void)_out;
  }
}

template <class ProcessorsType, rfl::internal::StringLiteral Disc, class E>
void collect_one_manifest_error(
    std::map<std::string, parsing::schema::Type>* _definitions,
    std::vector<parsing::schema::Type>* _tuple_types,
    std::vector<ManifestErrorSlot>* _out) {
  using CleanE = std::remove_cvref_t<E>;
  if constexpr (is_tagged_union_v<CleanE>) {
    collect_tagged_union_manifest_errors<ProcessorsType>(
        static_cast<CleanE*>(nullptr), _definitions, _tuple_types, _out);
  } else {
    const std::size_t idx = _tuple_types->size();
    _tuple_types->push_back(
        build_manifest_schema_type<ProcessorsType, CleanE>(_definitions));
    _out->push_back(
        ManifestErrorSlot{std::string(manifest_error_tag<Disc, CleanE>()),
                          idx});
  }
}

template <class ProcessorsType, rfl::internal::StringLiteral Disc, class... Es>
void collect_manifest_errors(
    std::tuple<Es...>*,
    std::map<std::string, parsing::schema::Type>* _definitions,
    std::vector<parsing::schema::Type>* _tuple_types,
    std::vector<ManifestErrorSlot>* _out) {
  if constexpr (sizeof...(Es) > 0) {
    (collect_one_manifest_error<ProcessorsType, Disc, Es>(_definitions,
                                                          _tuple_types, _out),
     ...);
  } else {
    (void)_definitions;
    (void)_tuple_types;
    (void)_out;
  }
}

template <class ProcessorsType, class P>
void collect_manifest_procedure(
    std::map<std::string, parsing::schema::Type>* _definitions,
    std::vector<parsing::schema::Type>* _tuple_types,
    std::vector<ManifestProcedureSlot>* _slots) {
  using Traits = ProcedureTraits<P>;
  using Payload = typename Traits::Payload;
  using ErrorsTuple = typename Traits::Errors;

  ManifestProcedureSlot slot;
  slot.name = procedure_name<P>();
  slot.is_stream = Traits::is_stream;

  if constexpr (!std::same_as<std::remove_cvref_t<Payload>, Nothing>) {
    slot.payload_index = _tuple_types->size();
    _tuple_types->push_back(
        build_manifest_schema_type<ProcessorsType, Payload>(_definitions));
  }

  if constexpr (Traits::is_stream) {
    using Chunk = typename Traits::Chunk;
    slot.chunk_index = _tuple_types->size();
    _tuple_types->push_back(
        build_manifest_schema_type<ProcessorsType, Chunk>(_definitions));
  } else {
    using Success = typename Traits::Success;
    if constexpr (!std::same_as<std::remove_cvref_t<Success>, Nothing>) {
      slot.success_index = _tuple_types->size();
      _tuple_types->push_back(
          build_manifest_schema_type<ProcessorsType, Success>(_definitions));
    }
  }

  collect_manifest_errors<ProcessorsType,
                          procedure_discriminator_literal<P>()>(
      static_cast<ErrorsTuple*>(nullptr), _definitions, _tuple_types,
      &slot.errors);
  _slots->push_back(std::move(slot));
}

template <class ProcessorsType, class... Ps>
void collect_manifest_procedures(
    std::tuple<Ps...>*,
    std::map<std::string, parsing::schema::Type>* _definitions,
    std::vector<parsing::schema::Type>* _tuple_types,
    std::vector<ManifestProcedureSlot>* _slots) {
  if constexpr (sizeof...(Ps) > 0) {
    (collect_manifest_procedure<ProcessorsType, Ps>(_definitions, _tuple_types,
                                                    _slots),
     ...);
  } else {
    (void)_definitions;
    (void)_tuple_types;
    (void)_slots;
  }
}

/// Zero-DOM streaming manifest assembler slicing `prefixItems` and `$defs`
/// from `json::to_schema_internal_schema` directly into `rfl::json::Writer`.
inline std::string build_manifest_json(
    const std::string& _raw_schema,
    const std::vector<ManifestProcedureSlot>& _slots,
    const json::WriteFlags _flag) {
  const json::ReadFlags scan_flags =
      (_flag.has(json::allow_inf_and_nan) &&
       !_flag.has(json::inf_and_nan_as_null))
          ? json::ReadFlags(json::allow_inf_and_nan)
          : json::read_default;
  json::detail::BoundaryBuf bounds;
  auto root_tok = json::detail::scan(_raw_schema, bounds, scan_flags);
  if (!root_tok || !root_tok->is_object()) {
    return {};
  }

  std::vector<std::string_view> prefix_slices;
  std::string_view defs_slice = "{}";
  {
    json::detail::ObjectCursor cur(*root_tok);
    std::string_view key;
    json::detail::Token val;
    while (cur.next(key, val)) {
      if (key == "prefixItems" && val.is_array()) {
        prefix_slices.reserve(val.count);
        json::detail::ArrayCursor acur(val);
        json::detail::Token item;
        while (acur.next(item)) {
          prefix_slices.push_back(item.raw_json_slice());
        }
      } else if (key == "$defs" && val.is_object()) {
        defs_slice = val.raw_json_slice();
      }
    }
  }

  json::Writer w(_flag);
  auto root = w.object_as_root(4U);
  w.add_value_to_object("manifestVersion", 1, &root);
  w.add_value_to_object(
      "jsonSchemaDialect",
      std::string_view("https://json-schema.org/draft/2020-12/schema"), &root);

  auto emit_slot = [&](const std::string_view _key,
                       const std::optional<std::size_t> _idx,
                       json::Writer::OutputObjectType* _obj) {
    if (!_idx.has_value() || *_idx >= prefix_slices.size()) {
      w.add_null_to_object(_key, _obj);
      return;
    }
    w.add_raw_json_to_object(_key, prefix_slices[*_idx], _obj);
  };

  {
    auto procs_arr = w.add_array_to_object("procedures", _slots.size(), &root);
    for (const auto& slot : _slots) {
      auto proc_obj = w.add_object_to_array(5U, &procs_arr);
      w.add_value_to_object("name", std::string_view(slot.name), &proc_obj);
      w.add_value_to_object(
          "kind", std::string_view(slot.is_stream ? "stream" : "unary"),
          &proc_obj);
      emit_slot("payload", slot.payload_index, &proc_obj);
      if (slot.is_stream) {
        emit_slot("chunk", slot.chunk_index, &proc_obj);
      } else {
        emit_slot("success", slot.success_index, &proc_obj);
      }
      {
        auto errs_arr =
            w.add_array_to_object("errors", slot.errors.size(), &proc_obj);
        for (const auto& err : slot.errors) {
          auto err_obj = w.add_object_to_array(2U, &errs_arr);
          w.add_value_to_object("tag", std::string_view(err.tag), &err_obj);
          emit_slot("schema", err.schema_index, &err_obj);
          w.end_object(&err_obj);
        }
        w.end_array(&errs_arr);
      }
      w.end_object(&proc_obj);
    }
    w.end_array(&procs_arr);
  }

  w.add_raw_json_to_object("$defs", defs_slice, &root);
  w.end_object(&root);
  return std::move(w).finish();
}

}  // namespace internal

/// Emits a structured JSON RPC manifest for a procedure group
/// (`rfl::rpc::Group<...>` / `std::tuple<...>`) or a single procedure contract:
///
/// ```json
/// {
///   "manifestVersion": 1,
///   "jsonSchemaDialect": "https://json-schema.org/draft/2020-12/schema",
///   "procedures": [
///     {
///       "name": "CustomCat",
///       "kind": "unary",
///       "payload": { "$ref": "#/$defs/protocol__CustomCatRequest" },
///       "success": { "$ref": "#/$defs/protocol__CustomCatSuccess" },
///       "errors": [
///         { "tag": "InvalidRequest", "schema": { "$ref": "#/$defs/protocol__InvalidRequest" } },
///         { "tag": "IoFailed", "schema": { "$ref": "#/$defs/protocol__IoFailed" } }
///       ]
///     }
///   ],
///   "$defs": { ... }
/// }
/// ```
///
/// Supports `rfl::rpc::Procedure`, `rfl::rpc::StreamProcedure`, and plain
/// `{ payload, output }` contract structs. Success and error schemas are
/// emitted untagged under `$defs`, with each error's wire discriminator tag
/// recorded explicitly in `errors[i].tag`. `rfl::Nothing` payloads/successes
/// emit `null` without polluting `$defs`.
namespace internal {

template <class SchemaType>
inline void maybe_finalize_definition_names(
    std::map<std::string, SchemaType>& _defs) {
  if constexpr (requires { finalize_definition_names(_defs); }) {
    finalize_definition_names(_defs);
  }
}

}  // namespace internal

template <class Procedures, class... Ps>
std::string to_manifest(const json::WriteFlags _flag = json::write_default) {
  using ProcessorsType = Processors<Ps...>;
  using ProcTuple = flatten_group_t<Procedures>;

  std::map<std::string, parsing::schema::Type> definitions;
  std::vector<parsing::schema::Type> schema_types;
  std::vector<internal::ManifestProcedureSlot> proc_slots;
  internal::collect_manifest_procedures<ProcessorsType>(
      static_cast<ProcTuple*>(nullptr), &definitions, &schema_types,
      &proc_slots);

  internal::maybe_finalize_definition_names(definitions);
  parsing::schema::Type::Tuple root_tuple;
  root_tuple.types_ = std::move(schema_types);
  const parsing::schema::Definition def{
      .root_ = parsing::schema::Type{std::move(root_tuple)},
      .definitions_ = std::move(definitions),
  };
  const json::WriteFlags schema_write_flags(
      _flag.raw() & (json::WriteFlags(json::allow_inf_and_nan).raw() |
                     json::inf_and_nan_as_null.raw()));
  const std::string raw_schema =
      json::to_schema_internal_schema(def, schema_write_flags);
  return internal::build_manifest_json(raw_schema, proc_slots, _flag);
}

/// Emits the JSON Schema for a procedure group (`rfl::rpc::Group<...>`, nested
/// group composition, `std::tuple<...>`, or a single procedure contract),
/// suitable for Effect/TypeScript schema code generation.
template <class Procedures, class... Ps>
std::string to_schema(const json::WriteFlags _flag = json::write_default) {
  return json::to_schema<flatten_group_t<Procedures>, Ps...>(_flag);
}

/// Emits the JSON Schema for a procedure group using customizable
/// `rfl::json::SchemaOptions` (e.g. `SchemaOptions::mcp()`,
/// `SchemaOptions::openai_strict()`).
template <class Procedures, class... Ps>
std::string to_schema(const json::SchemaOptions& _options) {
  return json::to_schema<flatten_group_t<Procedures>, Ps...>(_options);
}

}  // namespace rfl::rpc

#endif
