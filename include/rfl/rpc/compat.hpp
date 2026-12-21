#ifndef RFL_RPC_COMPAT_HPP_
#define RFL_RPC_COMPAT_HPP_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../json/internal/JsonDom.hpp"

namespace rfl::rpc {

/// Classification for a manifest compatibility finding.
/// - `Breaking`: an existing client talking to the updated server (or parsing
///   updated server responses/errors) can fail on the wire.
/// - `Review`: a schema constraint outside the directional subset (or a
///   sibling constraint beside `$ref`, pattern, const, default, or union arity)
///   changed and requires human verification.
enum class CompatSeverity : std::uint8_t {
  Breaking = 0,
  Review = 1,
};

/// Single path-addressed compatibility finding between two RPC manifests.
struct CompatIssue {
  CompatSeverity severity = CompatSeverity::Breaking;
  std::string path;
  std::string message;
};

/// Result of comparing a baseline `rfl::rpc::to_manifest()` JSON document
/// against a candidate manifest.
struct CompatReport {
  std::vector<CompatIssue> issues;

  bool ok() const noexcept { return issues.empty(); }
  explicit operator bool() const noexcept { return ok(); }

  bool has_breaking() const noexcept {
    for (const auto& issue : issues) {
      if (issue.severity == CompatSeverity::Breaking) {
        return true;
      }
    }
    return false;
  }

  std::string format() const {
    std::string out;
    for (std::size_t i = 0; i < issues.size(); ++i) {
      if (i > 0) {
        out.push_back('\n');
      }
      if (!issues[i].path.empty()) {
        out += issues[i].path;
        out += ": ";
      }
      out += issues[i].message;
    }
    return out;
  }
};

namespace internal {

inline const json::internal::JsonDomNode* compat_obj_get(
    const json::internal::JsonDomNode* _obj,
    const std::string_view _key) noexcept {
  if (!_obj || !_obj->is_obj()) {
    return nullptr;
  }
  for (const auto* it = _obj->obj_head(); it; it = it->next) {
    if (it->key_sv() == _key) {
      return it->val;
    }
  }
  return nullptr;
}

inline int compat_cmp_numbers(
    const json::internal::JsonDomNode* _a,
    const json::internal::JsonDomNode* _b) noexcept {
  using Kind = json::internal::JsonDomNode::Kind;
  if (_a->kind() == Kind::Int && _b->kind() == Kind::Int) {
    const auto x = _a->as_sint();
    const auto y = _b->as_sint();
    return (x < y) ? -1 : ((x > y) ? 1 : 0);
  }
  if (_a->kind() == Kind::Uint && _b->kind() == Kind::Uint) {
    const auto x = _a->as_uint();
    const auto y = _b->as_uint();
    return (x < y) ? -1 : ((x > y) ? 1 : 0);
  }
  if (_a->kind() == Kind::Int && _b->kind() == Kind::Uint) {
    const auto x = _a->as_sint();
    if (x < 0) {
      return -1;
    }
    const auto ux = static_cast<std::uint64_t>(x);
    const auto y = _b->as_uint();
    return (ux < y) ? -1 : ((ux > y) ? 1 : 0);
  }
  if (_a->kind() == Kind::Uint && _b->kind() == Kind::Int) {
    return -compat_cmp_numbers(_b, _a);
  }
  const double dx = _a->as_num();
  const double dy = _b->as_num();
  if (dx < dy) {
    return -1;
  }
  if (dx > dy) {
    return 1;
  }
  return 0;
}

inline bool compat_dom_equal(
    const json::internal::JsonDomNode* _a,
    const json::internal::JsonDomNode* _b) noexcept {
  if (_a == _b) {
    return true;
  }
  if (!_a || !_b) {
    return false;
  }
  if (_a->is_num() && _b->is_num()) {
    return compat_cmp_numbers(_a, _b) == 0;
  }
  if (_a->kind() != _b->kind()) {
    return false;
  }
  using Kind = json::internal::JsonDomNode::Kind;
  switch (_a->kind()) {
    case Kind::Null:
      return true;
    case Kind::Bool:
      return _a->as_bool() == _b->as_bool();
    case Kind::String:
      return _a->as_str() == _b->as_str();
    case Kind::Raw:
      return _a->as_raw() == _b->as_raw();
    case Kind::Array: {
      if (_a->arr_size() != _b->arr_size()) {
        return false;
      }
      const auto* ia = _a->arr_head();
      const auto* ib = _b->arr_head();
      while (ia && ib) {
        if (!compat_dom_equal(ia->val, ib->val)) {
          return false;
        }
        ia = ia->next;
        ib = ib->next;
      }
      return true;
    }
    case Kind::Object: {
      if (_a->obj_size() != _b->obj_size()) {
        return false;
      }
      for (const auto* ia = _a->obj_head(); ia; ia = ia->next) {
        const auto* bv = compat_obj_get(_b, ia->key_sv());
        if (!bv || !compat_dom_equal(ia->val, bv)) {
          return false;
        }
      }
      return true;
    }
    default:
      return false;
  }
}

inline std::string compat_node_summary(const json::internal::JsonDomNode* _n) {
  if (!_n) {
    return "unset";
  }
  if (_n->is_str()) {
    return std::string(_n->as_str());
  }
  return json::internal::write_dom_node_to_string(_n, 0);
}

inline bool compat_is_annotation_key(const std::string_view _key) noexcept {
  return _key == "title" || _key == "description" || _key == "examples" ||
         _key == "$comment" || _key == "deprecated" || _key == "$ref";
}

inline bool compat_is_bound_key(const std::string_view _key) noexcept {
  return _key == "minimum" || _key == "exclusiveMinimum" ||
         _key == "minLength" || _key == "minItems" ||
         _key == "minProperties" || _key == "maximum" ||
         _key == "exclusiveMaximum" || _key == "maxLength" ||
         _key == "maxItems" || _key == "maxProperties";
}

inline bool compat_is_min_bound(const std::string_view _key) noexcept {
  return _key == "minimum" || _key == "exclusiveMinimum" ||
         _key == "minLength" || _key == "minItems" || _key == "minProperties";
}

inline bool compat_is_compared_key(const std::string_view _key) noexcept {
  return compat_is_annotation_key(_key) || compat_is_bound_key(_key) ||
         _key == "type" || _key == "properties" || _key == "required" ||
         _key == "additionalProperties" || _key == "items" || _key == "enum" ||
         _key == "const" || _key == "pattern" || _key == "multipleOf" ||
         _key == "default" || _key == "oneOf" || _key == "anyOf" ||
         _key == "allOf" || _key == "prefixItems";
}

struct ParsedCompatError {
  std::string tag;
  const json::internal::JsonDomNode* schema = nullptr;
};

struct ParsedCompatProc {
  std::string name;
  bool is_stream = false;
  const json::internal::JsonDomNode* payload = nullptr;
  const json::internal::JsonDomNode* success = nullptr;
  const json::internal::JsonDomNode* chunk = nullptr;
  std::vector<ParsedCompatError> errors;
};

struct ParsedCompatManifest {
  json::internal::JsonDomDoc doc;
  std::string dialect = "https://json-schema.org/draft/2020-12/schema";
  std::map<std::string_view, const json::internal::JsonDomNode*> defs;
  std::vector<ParsedCompatProc> procedures;
};

template <class Doc>
inline bool compat_parse_json_dom(const std::string_view _json_text, Doc& _doc,
                                  std::string& _parse_err,
                                  const std::size_t _max_depth) {
  if constexpr (requires(Doc& d) {
                  json::internal::parse_json_dom(_json_text, 0, d, _parse_err,
                                                 _max_depth);
                }) {
    return json::internal::parse_json_dom(_json_text, 0, _doc, _parse_err,
                                          _max_depth);
  } else {
    if (!json::internal::parse_json_dom(_json_text, 0, _doc, _parse_err)) {
      return false;
    }
    if (_doc.root) {
      std::vector<std::pair<const json::internal::JsonDomNode*, std::size_t>>
          work;
      work.emplace_back(_doc.root, 0U);
      while (!work.empty()) {
        const auto [node, depth] = work.back();
        work.pop_back();
        if (!node) continue;
        if (node->is_arr()) {
          if (depth >= _max_depth) {
            _parse_err = "Maximum JSON nesting depth exceeded";
            return false;
          }
          for (const auto* it = node->arr_head(); it != nullptr;
               it = it->next) {
            work.emplace_back(it->val, depth + 1U);
          }
        } else if (node->is_obj()) {
          if (depth >= _max_depth) {
            _parse_err = "Maximum JSON nesting depth exceeded";
            return false;
          }
          for (const auto* it = node->obj_head(); it != nullptr;
               it = it->next) {
            work.emplace_back(it->val, depth + 1U);
          }
        }
      }
    }
    return true;
  }
}

inline Result<ParsedCompatManifest> parse_compat_manifest(
    const std::string_view _json_text, const std::string_view _label) {
  ParsedCompatManifest out;
  std::string parse_err;
  if (!compat_parse_json_dom(_json_text, out.doc, parse_err, 256U) ||
      !out.doc.root || !out.doc.root->is_obj()) {
    return error(std::string(_label) + ": invalid manifest JSON" +
                 (parse_err.empty() ? "" : (": " + parse_err)));
  }

  const auto* root = out.doc.root;

  if (const auto* ver = compat_obj_get(root, "manifestVersion")) {
    const bool valid_v1 =
        (ver->is_sint() && ver->as_sint() == 1) ||
        (ver->is_uint() && ver->as_uint() == 1U);
    if (!valid_v1) {
      return error(std::string(_label) +
                   ": unsupported or invalid manifestVersion (expected integer 1)");
    }
  }

  if (const auto* dialect = compat_obj_get(root, "jsonSchemaDialect")) {
    if (!dialect->is_str() || dialect->as_str().empty()) {
      return error(std::string(_label) +
                   ": jsonSchemaDialect must be a non-empty string");
    }
    out.dialect = std::string(dialect->as_str());
  }

  if (const auto* defs = compat_obj_get(root, "$defs")) {
    if (!defs->is_obj()) {
      return error(std::string(_label) + ": $defs must be a JSON object");
    }
    for (const auto* kv = defs->obj_head(); kv; kv = kv->next) {
      if (!kv->val || !kv->val->is_obj()) {
        return error(std::string(_label) + ": $defs entry '" +
                     std::string(kv->key_sv()) + "' must be a JSON object");
      }
      out.defs[kv->key_sv()] = kv->val;
    }
  }

  const auto* procs = compat_obj_get(root, "procedures");
  if (!procs || !procs->is_arr()) {
    return error(std::string(_label) + ": procedures must be a JSON array");
  }

  std::set<std::string_view> seen_procs;
  for (const auto* it = procs->arr_head(); it; it = it->next) {
    const auto* p = it->val;
    if (!p || !p->is_obj()) {
      return error(std::string(_label) +
                   ": every procedure entry must be a JSON object");
    }
    const auto* name_node = compat_obj_get(p, "name");
    if (!name_node || !name_node->is_str() || name_node->as_str().empty()) {
      return error(std::string(_label) +
                   ": procedure name must be a non-empty string");
    }
    if (!seen_procs.insert(name_node->as_str()).second) {
      return error(std::string(_label) + ": duplicate procedure name '" +
                   std::string(name_node->as_str()) + "'");
    }

    const auto* kind_node = compat_obj_get(p, "kind");
    if (!kind_node || !kind_node->is_str() ||
        (kind_node->as_str() != "unary" && kind_node->as_str() != "stream")) {
      return error(std::string(_label) + ": procedure '" +
                   std::string(name_node->as_str()) +
                   "' has invalid kind (expected 'unary' or 'stream')");
    }

    ParsedCompatProc proc;
    proc.name = std::string(name_node->as_str());
    proc.is_stream = (kind_node->as_str() == "stream");

    auto extract_opt_schema =
        [&](const std::string_view _field)
            -> Result<const json::internal::JsonDomNode*> {
      const auto* n = compat_obj_get(p, _field);
      if (!n || n->is_null()) {
        return static_cast<const json::internal::JsonDomNode*>(nullptr);
      }
      if (!n->is_obj()) {
        return error(std::string(_label) + ": procedure '" + proc.name +
                     "' field '" + std::string(_field) +
                     "' must be a JSON object or null");
      }
      return n;
    };

    const auto payload_r = extract_opt_schema("payload");
    if (!payload_r) {
      return error(payload_r.error().what());
    }
    proc.payload = *payload_r;

    const auto success_r = extract_opt_schema("success");
    if (!success_r) {
      return error(success_r.error().what());
    }
    proc.success = *success_r;

    const auto chunk_r = extract_opt_schema("chunk");
    if (!chunk_r) {
      return error(chunk_r.error().what());
    }
    proc.chunk = *chunk_r;

    if (const auto* errs = compat_obj_get(p, "errors")) {
      if (!errs->is_arr()) {
        return error(std::string(_label) + ": procedure '" + proc.name +
                     "' errors must be a JSON array");
      }
      std::set<std::string_view> seen_tags;
      for (const auto* eit = errs->arr_head(); eit; eit = eit->next) {
        const auto* eobj = eit->val;
        if (!eobj || !eobj->is_obj()) {
          return error(std::string(_label) + ": procedure '" + proc.name +
                       "' error entry must be a JSON object");
        }
        const auto* tag_node = compat_obj_get(eobj, "tag");
        if (!tag_node || !tag_node->is_str() || tag_node->as_str().empty()) {
          return error(std::string(_label) + ": procedure '" + proc.name +
                       "' error tag must be a non-empty string");
        }
        if (!seen_tags.insert(tag_node->as_str()).second) {
          return error(std::string(_label) + ": duplicate error tag '" +
                       std::string(tag_node->as_str()) + "' on procedure '" +
                       proc.name + "'");
        }
        const auto* schema_node = compat_obj_get(eobj, "schema");
        if (!schema_node || !schema_node->is_obj()) {
          return error(std::string(_label) + ": procedure '" + proc.name +
                       "' error '" + std::string(tag_node->as_str()) +
                       "' schema must be a JSON object");
        }
        proc.errors.push_back(
            ParsedCompatError{std::string(tag_node->as_str()), schema_node});
      }
    }

    out.procedures.push_back(std::move(proc));
  }

  return out;
}

struct ResolvedCompatSchema {
  const json::internal::JsonDomNode* schema = nullptr;
  std::map<std::string_view, std::vector<const json::internal::JsonDomNode*>>
      siblings;
};

inline Result<ResolvedCompatSchema> resolve_compat_schema(
    const json::internal::JsonDomNode* _schema,
    const ParsedCompatManifest& _manifest) {
  static constexpr std::string_view kDefsPrefix = "#/$defs/";
  ResolvedCompatSchema out;
  out.schema = _schema;
  std::set<std::string_view> seen;

  while (out.schema && out.schema->is_obj()) {
    const auto* ref_node = compat_obj_get(out.schema, "$ref");
    if (!ref_node) {
      break;
    }
    if (!ref_node->is_str()) {
      return error("$ref value must be a string");
    }
    const std::string_view ref = ref_node->as_str();
    for (const auto* kv = out.schema->obj_head(); kv; kv = kv->next) {
      if (!compat_is_annotation_key(kv->key_sv())) {
        out.siblings[kv->key_sv()].push_back(kv->val);
      }
    }
    if (!seen.insert(ref).second) {
      return error("Unproductive schema cycle: " + std::string(ref));
    }
    if (ref.size() <= kDefsPrefix.size() ||
        ref.substr(0, kDefsPrefix.size()) != kDefsPrefix) {
      return error("Unknown definition: " + std::string(ref));
    }
    const std::string_view def_key = ref.substr(kDefsPrefix.size());
    const auto found = _manifest.defs.find(def_key);
    if (found == _manifest.defs.end()) {
      return error("Unknown definition: " + std::string(ref));
    }
    out.schema = found->second;
  }

  return out;
}

inline bool compat_node_vec_equal(
    const std::vector<const json::internal::JsonDomNode*>& _a,
    const std::vector<const json::internal::JsonDomNode*>& _b) noexcept {
  if (_a.size() != _b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < _a.size(); ++i) {
    if (!compat_dom_equal(_a[i], _b[i])) {
      return false;
    }
  }
  return true;
}

class ManifestCompatChecker {
 public:
  ManifestCompatChecker(const ParsedCompatManifest& _before,
                        const ParsedCompatManifest& _after)
      : before_(_before), after_(_after) {}

  Result<CompatReport> run() {
    if (before_.dialect != after_.dialect) {
      report_.issues.push_back(CompatIssue{
          CompatSeverity::Review,
          {},
          "Schema dialect changed. Verify compatibility before updating "
          "clients."});
    }

    std::map<std::string_view, const ParsedCompatProc*> after_by_name;
    for (const auto& p : after_.procedures) {
      after_by_name[p.name] = &p;
    }

    for (const auto& old_proc : before_.procedures) {
      const auto it = after_by_name.find(old_proc.name);
      if (it == after_by_name.end()) {
        add_issue(CompatSeverity::Breaking, old_proc.name,
                  "removed. Keep the procedure available for existing "
                  "clients.");
        continue;
      }
      const auto& new_proc = *it->second;
      if (old_proc.is_stream != new_proc.is_stream) {
        add_issue(CompatSeverity::Breaking, old_proc.name,
                  "unary/stream kind changed");
      }

      if (const auto r = compare(old_proc.name + ".payload", old_proc.payload,
                                 new_proc.payload, true);
          !r) {
        return error(r.error().what());
      }
      if (const auto r = compare(old_proc.name + ".success", old_proc.success,
                                 new_proc.success, false);
          !r) {
        return error(r.error().what());
      }
      if (const auto r = compare(old_proc.name + ".chunk", old_proc.chunk,
                                 new_proc.chunk, false);
          !r) {
        return error(r.error().what());
      }

      std::map<std::string_view, const ParsedCompatError*> old_errors;
      for (const auto& e : old_proc.errors) {
        old_errors[e.tag] = &e;
      }
      for (const auto& new_err : new_proc.errors) {
        const auto eit = old_errors.find(new_err.tag);
        if (eit == old_errors.end()) {
          add_issue(CompatSeverity::Breaking,
                    old_proc.name + ".error." + new_err.tag,
                    "added error tag. Existing clients may not handle this "
                    "error.");
        } else {
          if (const auto r = compare(old_proc.name + ".error." + new_err.tag,
                                     eit->second->schema, new_err.schema,
                                     false);
              !r) {
            return error(r.error().what());
          }
        }
      }
    }

    return std::move(report_);
  }

 private:
  void add_issue(const CompatSeverity _sev, std::string _path,
                 std::string _msg) {
    report_.issues.push_back(
        CompatIssue{_sev, std::move(_path), std::move(_msg)});
  }

  Result<Nothing> compare(const std::string& _path,
                          const json::internal::JsonDomNode* _a,
                          const json::internal::JsonDomNode* _b,
                          const bool _input) {
    if (!_a || !_b) {
      if (_a != _b) {
        add_issue(CompatSeverity::Breaking, _path,
                  "changed between an empty and a typed contract");
      }
      return Nothing{};
    }

    const auto res_a = resolve_compat_schema(_a, before_);
    if (!res_a) {
      return error(res_a.error().what());
    }
    const auto res_b = resolve_compat_schema(_b, after_);
    if (!res_b) {
      return error(res_b.error().what());
    }

    // Compare non-annotation sibling keywords attached directly beside `$ref`.
    std::set<std::string_view> sibling_keys;
    for (const auto& [k, _] : res_a->siblings) {
      sibling_keys.insert(k);
    }
    for (const auto& [k, _] : res_b->siblings) {
      sibling_keys.insert(k);
    }
    for (const auto k : sibling_keys) {
      const auto ia = res_a->siblings.find(k);
      const auto ib = res_b->siblings.find(k);
      const bool eq = (ia != res_a->siblings.end() &&
                       ib != res_b->siblings.end() &&
                       compat_node_vec_equal(ia->second, ib->second));
      if (!eq) {
        add_issue(CompatSeverity::Review, _path,
                  std::string(k) +
                      " changed beside a reference. Review this constraint.");
      }
    }

    const auto* prior = res_a->schema;
    const auto* current = res_b->schema;

    // Track active pairs on the current recursion path only so reused DTOs get
    // diagnostics at each use while recursive self-references terminate cleanly.
    const auto pair_key = std::make_pair(prior, current);
    if (!active_.insert(pair_key).second) {
      return Nothing{};
    }

    struct ActiveGuard {
      std::set<std::pair<const json::internal::JsonDomNode*,
                         const json::internal::JsonDomNode*>>& set;
      std::pair<const json::internal::JsonDomNode*,
                const json::internal::JsonDomNode*>
          key;
      ~ActiveGuard() { set.erase(key); }
    } guard{active_, pair_key};

    // Flag any unrecognized schema keyword outside the checked subset.
    std::set<std::string_view> all_keys;
    for (const auto* kv = prior->obj_head(); kv; kv = kv->next) {
      all_keys.insert(kv->key_sv());
    }
    for (const auto* kv = current->obj_head(); kv; kv = kv->next) {
      all_keys.insert(kv->key_sv());
    }
    for (const auto k : all_keys) {
      if (!compat_is_compared_key(k)) {
        const auto* va = compat_obj_get(prior, k);
        const auto* vb = compat_obj_get(current, k);
        if (!compat_dom_equal(va, vb)) {
          add_issue(CompatSeverity::Review, _path,
                    std::string(k) +
                        " changed outside the checked subset. Review this "
                        "constraint.");
        }
      }
    }

    const auto* sent = _input ? prior : current;
    const auto* received = _input ? current : prior;

    // 1. `type`
    const auto* prior_type = compat_obj_get(prior, "type");
    const auto* current_type = compat_obj_get(current, "type");
    if (!compat_dom_equal(prior_type, current_type)) {
      add_issue(CompatSeverity::Breaking, _path,
                "type " +
                    (prior_type ? compat_node_summary(prior_type) : "untyped") +
                    " -> " +
                    (current_type ? compat_node_summary(current_type)
                                  : "untyped") +
                    ". Check the receiving side.");
    }

    // 2. Numeric & size bounds (directional: wider inputs & narrower outputs ok)
    static constexpr std::array<std::string_view, 10> kBounds = {
        "minimum", "exclusiveMinimum", "minLength", "minItems", "minProperties",
        "maximum", "exclusiveMaximum", "maxLength", "maxItems", "maxProperties",
    };
    for (const auto key : kBounds) {
      const auto* limit = compat_obj_get(received, key);
      const auto* val = compat_obj_get(sent, key);
      if (limit && limit->is_num()) {
        bool violated = false;
        if (!val || !val->is_num()) {
          violated = true;
        } else {
          const int cmp = compat_cmp_numbers(val, limit);
          violated = compat_is_min_bound(key) ? (cmp < 0) : (cmp > 0);
        }
        if (violated) {
          add_issue(CompatSeverity::Breaking, _path,
                    std::string(key) + " " +
                        compat_node_summary(compat_obj_get(prior, key)) +
                        " -> " +
                        compat_node_summary(compat_obj_get(current, key)) +
                        ". Keep the receiver's range wide enough.");
        }
      }
    }

    // 3. `enum` (every sent value must be accepted by receiver)
    if (const auto* recv_enum = compat_obj_get(received, "enum");
        recv_enum && recv_enum->is_arr()) {
      const auto* sent_enum = compat_obj_get(sent, "enum");
      bool incompatible = (!sent_enum || !sent_enum->is_arr());
      if (!incompatible) {
        for (const auto* sit = sent_enum->arr_head(); sit; sit = sit->next) {
          bool found = false;
          for (const auto* rit = recv_enum->arr_head(); rit; rit = rit->next) {
            if (compat_dom_equal(sit->val, rit->val)) {
              found = true;
              break;
            }
          }
          if (!found) {
            incompatible = true;
            break;
          }
        }
      }
      if (incompatible) {
        add_issue(CompatSeverity::Breaking, _path,
                  "enum contains values the receiver may not recognize");
      }
    }

    // 4. `const`, `pattern`, `multipleOf`, `default`
    static constexpr std::array<std::string_view, 4> kReviewExact = {
        "const", "pattern", "multipleOf", "default"};
    for (const auto key : kReviewExact) {
      const auto* va = compat_obj_get(prior, key);
      const auto* vb = compat_obj_get(current, key);
      if (!compat_dom_equal(va, vb)) {
        add_issue(CompatSeverity::Review, _path,
                  std::string(key) + " changed. Review the wire meaning.");
      }
    }

    // 5. `oneOf`, `anyOf`, `allOf`, `prefixItems`
    static constexpr std::array<std::string_view, 4> kCombinators = {
        "oneOf", "anyOf", "allOf", "prefixItems"};
    for (const auto key : kCombinators) {
      const auto* la = compat_obj_get(prior, key);
      const auto* lb = compat_obj_get(current, key);
      const std::size_t na = (la && la->is_arr()) ? la->arr_size() : 0U;
      const std::size_t nb = (lb && lb->is_arr()) ? lb->arr_size() : 0U;
      if (na != nb) {
        add_issue(CompatSeverity::Review, _path,
                  std::string(key) + " branch count changed. Verify "
                                     "alternatives.");
      } else if (na > 0U) {
        const auto* ia = la->arr_head();
        const auto* ib = lb->arr_head();
        for (std::size_t idx = 0; idx < na; ++idx) {
          const auto sub_path = _path + "." + std::string(key) + "[" +
                                std::to_string(idx) + "]";
          if (const auto r = compare(sub_path, ia->val, ib->val, _input); !r) {
            return r;
          }
          ia = ia->next;
          ib = ib->next;
        }
      }
    }

    // 6. `items`
    const auto* old_items = compat_obj_get(prior, "items");
    const auto* new_items = compat_obj_get(current, "items");
    if (old_items && old_items->is_obj() && new_items && new_items->is_obj()) {
      if (const auto r = compare(_path + "[]", old_items, new_items, _input);
          !r) {
        return r;
      }
    } else if (!compat_dom_equal(old_items, new_items)) {
      add_issue(CompatSeverity::Breaking, _path, "array item policy changed");
    }

    // 7. `required`
    std::set<std::string_view> sent_required;
    if (const auto* sreq = compat_obj_get(sent, "required");
        sreq && sreq->is_arr()) {
      for (const auto* it = sreq->arr_head(); it; it = it->next) {
        if (it->val && it->val->is_str()) {
          sent_required.insert(it->val->as_str());
        }
      }
    }
    if (const auto* rreq = compat_obj_get(received, "required");
        rreq && rreq->is_arr()) {
      for (const auto* it = rreq->arr_head(); it; it = it->next) {
        if (it->val && it->val->is_str() &&
            !sent_required.contains(it->val->as_str())) {
          add_issue(
              CompatSeverity::Breaking,
              _path + "." + std::string(it->val->as_str()),
              _input ? "now required. Allow omission or provide a default."
                     : "no longer guaranteed. Keep emitting this field.");
        }
      }
    }

    // 8. `properties`
    const auto* old_props = compat_obj_get(prior, "properties");
    const auto* new_props = compat_obj_get(current, "properties");
    const auto* prior_ap = compat_obj_get(prior, "additionalProperties");
    const auto* current_ap = compat_obj_get(current, "additionalProperties");

    if (old_props && old_props->is_obj()) {
      for (const auto* kv = old_props->obj_head(); kv; kv = kv->next) {
        const auto* replacement =
            (new_props && new_props->is_obj())
                ? compat_obj_get(new_props, kv->key_sv())
                : nullptr;
        if (!replacement) {
          add_issue(CompatSeverity::Breaking,
                    _path + "." + std::string(kv->key_sv()),
                    "removed. Preserve its wire name or version the change.");
        } else {
          if (const auto r = compare(_path + "." + std::string(kv->key_sv()),
                                     kv->val, replacement, _input);
              !r) {
            return r;
          }
        }
      }
    }

    if (new_props && new_props->is_obj()) {
      for (const auto* kv = new_props->obj_head(); kv; kv = kv->next) {
        const bool existed = (old_props && old_props->is_obj() &&
                              compat_obj_get(old_props, kv->key_sv()) != nullptr);
        if (existed) {
          continue;
        }
        if (!_input && prior_ap && prior_ap->is_bool() && !prior_ap->as_bool()) {
          add_issue(CompatSeverity::Breaking,
                    _path + "." + std::string(kv->key_sv()),
                    "added to a closed response. Older clients reject extra "
                    "fields.");
        } else if (prior_ap && prior_ap->is_obj()) {
          if (const auto r = compare(_path + "." + std::string(kv->key_sv()),
                                     prior_ap, kv->val, _input);
              !r) {
            return r;
          }
        }
      }
    }

    // 9. `additionalProperties`
    const bool prior_ap_is_obj = (prior_ap && prior_ap->is_obj());
    const bool current_ap_is_obj = (current_ap && current_ap->is_obj());
    if (prior_ap_is_obj && current_ap_is_obj) {
      if (const auto r = compare(_path + ".*", prior_ap, current_ap, _input);
          !r) {
        return r;
      }
    } else {
      const bool left_is_false =
          (prior_ap && prior_ap->is_bool() && !prior_ap->as_bool());
      const bool left_is_true =
          (!prior_ap || (prior_ap->is_bool() && prior_ap->as_bool()));
      const bool right_is_false =
          (current_ap && current_ap->is_bool() && !current_ap->as_bool());
      const bool right_is_true =
          (!current_ap || (current_ap->is_bool() && current_ap->as_bool()));

      const bool same =
          (left_is_true && right_is_true) || (left_is_false && right_is_false);
      if (!same) {
        const bool safe_direction = _input ? (left_is_false || right_is_true)
                                           : (right_is_false || left_is_true);
        if (!safe_direction) {
          add_issue(CompatSeverity::Breaking, _path,
                    "additionalProperties changed. Check extension keys.");
        }
      }
    }

    return Nothing{};
  }

  const ParsedCompatManifest& before_;
  const ParsedCompatManifest& after_;
  CompatReport report_;
  std::set<std::pair<const json::internal::JsonDomNode*,
                     const json::internal::JsonDomNode*>>
      active_;
};

}  // namespace internal

/// Compares a baseline `rfl::rpc::to_manifest()` JSON document against a
/// candidate manifest, modeling an existing client communicating with an
/// updated server (inputs checked contravariantly; outputs, stream chunks, and
/// declared errors checked covariantly).
///
/// Safe changes (new optional inputs, wider input bounds/enums, narrower output
/// bounds/enums, new procedures, and prose/annotation edits) yield an empty
/// `CompatReport`. Malformed JSON, unsupported `manifestVersion`, duplicate
/// procedure/error names, unknown `$ref`, or unproductive `$ref` cycles return
/// an `rfl::Error`.
inline Result<CompatReport> check_manifest_compatibility(
    const std::string_view _before_manifest_json,
    const std::string_view _after_manifest_json) {
  const auto before =
      internal::parse_compat_manifest(_before_manifest_json, "before");
  if (!before) {
    return error(before.error().what());
  }
  const auto after =
      internal::parse_compat_manifest(_after_manifest_json, "after");
  if (!after) {
    return error(after.error().what());
  }
  internal::ManifestCompatChecker checker(*before, *after);
  return checker.run();
}

}  // namespace rfl::rpc

#endif  // RFL_RPC_COMPAT_HPP_
