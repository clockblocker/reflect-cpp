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
#include "../internal/StringLiteral.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/tag_t.hpp"
#include "../json/Flags.hpp"
#include "../json/Parser.hpp"
#include "../json/Reader.hpp"
#include "../json/Writer.hpp"
#include "../json/internal/JsonDom.hpp"
#include "../json/internal/stream_io.hpp"
#include "../json/internal/to_schema_impl.hpp"
#include "../parsing/schema/Definition.hpp"
#include "../parsing/schema/Type.hpp"
#include "Router.hpp"
#include "Types.hpp"

namespace rfl::rpc {

namespace internal {

template <class T>
struct AsProcedureTuple {
  using type = std::tuple<T>;
};

template <class... Ps>
struct AsProcedureTuple<std::tuple<Ps...>> {
  using type = std::tuple<Ps...>;
};

template <class Output>
struct ExtractManifestOutput {
  using Success = Output;
  using Errors = std::tuple<>;
  static constexpr rfl::internal::StringLiteral discriminator = "_tag";
};

template <rfl::internal::StringLiteral Disc, class First, class... Rest>
struct ExtractManifestOutput<TaggedUnion<Disc, First, Rest...>> {
  using Success = First;
  using Errors = std::tuple<Rest...>;
  static constexpr rfl::internal::StringLiteral discriminator = Disc;
};

template <class P>
struct ManifestProcedureTraits {
  static constexpr bool is_stream = requires { typename P::Chunk; };
  using Payload = procedure_payload_t<P>;

  static constexpr auto get_discriminator() noexcept {
    if constexpr (requires { typename P::Output; }) {
      return ExtractManifestOutput<typename P::Output>::discriminator;
    } else if constexpr (requires { P::output; }) {
      return ExtractManifestOutput<
          std::remove_cvref_t<decltype(P::output)>>::discriminator;
    } else {
      return rfl::internal::StringLiteral("_tag");
    }
  }

  static constexpr auto discriminator = get_discriminator();
};

template <class P>
struct ManifestSuccessType {
  using type = typename ExtractManifestOutput<
      std::remove_cvref_t<decltype(P::output)>>::Success;
};

template <class P>
  requires requires { typename P::Success; }
struct ManifestSuccessType<P> {
  using type = typename P::Success;
};

template <class P>
struct ManifestErrorsType {
  using type = typename ExtractManifestOutput<
      std::remove_cvref_t<decltype(P::output)>>::Errors;
};

template <class P>
  requires requires { typename P::Errors; }
struct ManifestErrorsType<P> {
  using type = typename P::Errors;
};

template <rfl::internal::StringLiteral Disc, class E>
constexpr std::string_view manifest_error_tag() noexcept {
  using TagLit = std::remove_cvref_t<rfl::internal::tag_t<Disc, E>>;
  return decltype(TagLit::template name_of<0>())::name_view();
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

template <class ProcessorsType, rfl::internal::StringLiteral Disc, class E>
void collect_one_manifest_error(
    std::map<std::string, parsing::schema::Type>* _definitions,
    std::vector<parsing::schema::Type>* _tuple_types,
    std::vector<ManifestErrorSlot>* _out) {
  const std::size_t idx = _tuple_types->size();
  _tuple_types->push_back(
      parsing::Parser<json::Reader, json::Writer, E, ProcessorsType>::to_schema(
          _definitions));
  _out->push_back(
      ManifestErrorSlot{std::string(manifest_error_tag<Disc, E>()), idx});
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
  using Traits = ManifestProcedureTraits<P>;
  using Payload = typename Traits::Payload;
  using ErrorsTuple = typename ManifestErrorsType<P>::type;

  ManifestProcedureSlot slot;
  slot.name = procedure_name<P>();
  slot.is_stream = Traits::is_stream;

  if constexpr (!std::same_as<std::remove_cvref_t<Payload>, Nothing>) {
    slot.payload_index = _tuple_types->size();
    _tuple_types->push_back(
        parsing::Parser<json::Reader, json::Writer, Payload,
                        ProcessorsType>::to_schema(_definitions));
  }

  if constexpr (Traits::is_stream) {
    using Chunk = typename P::Chunk;
    slot.chunk_index = _tuple_types->size();
    _tuple_types->push_back(
        parsing::Parser<json::Reader, json::Writer, Chunk,
                        ProcessorsType>::to_schema(_definitions));
  } else {
    using Success = typename ManifestSuccessType<P>::type;
    if constexpr (!std::same_as<std::remove_cvref_t<Success>, Nothing>) {
      slot.success_index = _tuple_types->size();
      _tuple_types->push_back(
          parsing::Parser<json::Reader, json::Writer, Success,
                          ProcessorsType>::to_schema(_definitions));
    }
  }

  collect_manifest_errors<ProcessorsType, Traits::discriminator>(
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

inline std::string build_manifest_json(
    const std::string& _raw_schema,
    const std::vector<ManifestProcedureSlot>& _slots,
    const json::WriteFlag _flag) {
  using json::internal::JsonDomDoc;
  using json::internal::JsonDomNode;

  JsonDomDoc doc;
  std::string err_msg;
  if (!json::internal::parse_json_dom(_raw_schema, 0, doc, err_msg) ||
      !doc.root || !doc.root->is_obj()) {
    return {};
  }

  JsonDomNode* prefix_items = nullptr;
  JsonDomNode* src_defs = nullptr;
  for (const auto* kv = doc.root->obj_head(); kv; kv = kv->next) {
    if (!prefix_items && kv->key_sv() == "prefixItems") {
      prefix_items = kv->val;
    } else if (!src_defs && kv->key_sv() == "$defs") {
      src_defs = kv->val;
    }
  }

  std::vector<JsonDomNode*> prefix_vec;
  if (prefix_items && prefix_items->is_arr()) {
    prefix_vec.reserve(prefix_items->arr_size());
    for (const auto* it = prefix_items->arr_head(); it; it = it->next) {
      prefix_vec.push_back(it->val);
    }
  }

  // `JsonDomDoc` is a pointer-stable bump-arena, so we can reuse the parsed
  // `prefixItems[i]` and `$defs` subtrees in place without deep copies.
  JsonDomNode* root = doc.alloc_object();
  doc.root = root;
  doc.obj_push(root, "manifestVersion", doc.alloc_int(1));
  doc.obj_push(root, "jsonSchemaDialect",
               doc.alloc_string("https://json-schema.org/draft/2020-12/schema"));

  auto reuse_slot = [&](const std::optional<std::size_t> _idx) -> JsonDomNode* {
    if (!_idx.has_value() || *_idx >= prefix_vec.size()) {
      return doc.alloc_null();
    }
    JsonDomNode* item = prefix_vec[*_idx];
    return item ? item : doc.alloc_null();
  };

  JsonDomNode* procs_arr = doc.alloc_array();
  for (const auto& slot : _slots) {
    JsonDomNode* proc_obj = doc.alloc_object();
    doc.obj_push(proc_obj, "name", doc.alloc_string(slot.name));
    doc.obj_push(proc_obj, "kind",
                 doc.alloc_string(slot.is_stream ? "stream" : "unary"));
    doc.obj_push(proc_obj, "payload", reuse_slot(slot.payload_index));
    if (slot.is_stream) {
      doc.obj_push(proc_obj, "chunk", reuse_slot(slot.chunk_index));
    } else {
      doc.obj_push(proc_obj, "success", reuse_slot(slot.success_index));
    }
    JsonDomNode* errs_arr = doc.alloc_array();
    for (const auto& err : slot.errors) {
      JsonDomNode* err_obj = doc.alloc_object();
      doc.obj_push(err_obj, "tag", doc.alloc_string(err.tag));
      doc.obj_push(err_obj, "schema", reuse_slot(err.schema_index));
      doc.arr_push(errs_arr, err_obj);
    }
    doc.obj_push(proc_obj, "errors", errs_arr);
    doc.arr_push(procs_arr, proc_obj);
  }
  doc.obj_push(root, "procedures", procs_arr);
  doc.obj_push(root, "$defs", src_defs ? src_defs : doc.alloc_object());

  return json::internal::write_doc_to_string(&doc, _flag);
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
template <class Procedures, class... Ps>
std::string to_manifest(const json::WriteFlag _flag = 0) {
  using ProcessorsType = Processors<Ps...>;
  using ProcTuple = typename internal::AsProcedureTuple<Procedures>::type;

  std::map<std::string, parsing::schema::Type> definitions;
  std::vector<parsing::schema::Type> tuple_types;
  std::vector<internal::ManifestProcedureSlot> proc_slots;
  internal::collect_manifest_procedures<ProcessorsType>(
      static_cast<ProcTuple*>(nullptr), &definitions, &tuple_types,
      &proc_slots);

  parsing::schema::Type::Tuple root_tuple;
  root_tuple.types_ = std::move(tuple_types);
  parsing::schema::finalize_definition_names(definitions);
  const parsing::schema::Definition def{
      .root_ = parsing::schema::Type{std::move(root_tuple)},
      .definitions_ = std::move(definitions)};
  const std::string raw_schema = json::to_schema_internal_schema(
      def, 0, rfl::internal::default_if_missing_v<ProcessorsType>);
  return internal::build_manifest_json(raw_schema, proc_slots, _flag);
}

}  // namespace rfl::rpc

#endif
