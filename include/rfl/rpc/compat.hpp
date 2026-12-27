#ifndef RFL_RPC_COMPAT_HPP_
#define RFL_RPC_COMPAT_HPP_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../json/Flags.hpp"
#include "../json/Reader.hpp"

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

using CompatToken = json::detail::Token;

inline bool compat_is_str(const CompatToken& _t) noexcept {
  return _t.bytes.starts_with('"');
}

inline bool compat_is_bool(const CompatToken& _t) noexcept {
  return _t.bytes == "true" || _t.bytes == "false";
}

inline bool compat_as_bool(const CompatToken& _t) noexcept {
  return _t.bytes == "true";
}

inline bool compat_is_num(const CompatToken& _t) noexcept {
  if (_t.bytes.empty()) return false;
  const char c = _t.bytes.front();
  return c == '-' || (c >= '0' && c <= '9');
}

inline std::optional<CompatToken> compat_obj_get(
    const CompatToken& _obj, const std::string_view _key) {
  if (!_obj.is_object()) {
    return std::nullopt;
  }
  json::detail::ObjectCursor cur(_obj);
  std::string_view key;
  CompatToken val;
  while (cur.next(key, val)) {
    if (key == _key) {
      return val;
    }
  }
  return std::nullopt;
}

inline int compat_cmp_numbers(const CompatToken& _a, const CompatToken& _b) {
  if (_a.is_integer() && _b.is_integer()) {
    const auto ia = _a.integer();
    const auto ib = _b.integer();
    if (ia && ib) {
      if (ia->negative != ib->negative) {
        return ia->negative ? -1 : 1;
      }
      if (ia->negative) {
        return (ia->magnitude > ib->magnitude)
                   ? -1
                   : ((ia->magnitude < ib->magnitude) ? 1 : 0);
      }
      return (ia->magnitude < ib->magnitude)
                 ? -1
                 : ((ia->magnitude > ib->magnitude) ? 1 : 0);
    }
  }
  const double dx = _a.real().value_or(0.0);
  const double dy = _b.real().value_or(0.0);
  if (dx < dy) return -1;
  if (dx > dy) return 1;
  return 0;
}

inline bool compat_token_equal(const std::optional<CompatToken>& _a,
                               const std::optional<CompatToken>& _b) {
  if (!_a.has_value() && !_b.has_value()) {
    return true;
  }
  if (!_a.has_value() || !_b.has_value()) {
    return false;
  }
  if (_a->bytes.data() == _b->bytes.data() &&
      _a->bytes.size() == _b->bytes.size()) {
    return true;
  }
  if (compat_is_num(*_a) && compat_is_num(*_b)) {
    return compat_cmp_numbers(*_a, *_b) == 0;
  }
  if (_a->is_null() || _b->is_null()) {
    return _a->is_null() && _b->is_null();
  }
  if (compat_is_bool(*_a) || compat_is_bool(*_b)) {
    return compat_is_bool(*_a) && compat_is_bool(*_b) &&
           compat_as_bool(*_a) == compat_as_bool(*_b);
  }
  if (compat_is_str(*_a) || compat_is_str(*_b)) {
    if (!compat_is_str(*_a) || !compat_is_str(*_b)) return false;
    if (_a->bytes == _b->bytes) return true;
    const auto sa = _a->string();
    const auto sb = _b->string();
    return sa && sb && *sa == *sb;
  }
  if (_a->is_array() || _b->is_array()) {
    if (!_a->is_array() || !_b->is_array() || _a->count != _b->count) {
      return false;
    }
    json::detail::ArrayCursor ca(*_a);
    json::detail::ArrayCursor cb(*_b);
    CompatToken va;
    CompatToken vb;
    while (ca.next(va)) {
      if (!cb.next(vb) || !compat_token_equal(va, vb)) {
        return false;
      }
    }
    return true;
  }
  if (_a->is_object() || _b->is_object()) {
    if (!_a->is_object() || !_b->is_object() || _a->count != _b->count) {
      return false;
    }
    json::detail::ObjectCursor ca(*_a);
    std::string_view ka;
    CompatToken va;
    while (ca.next(ka, va)) {
      const auto vb = compat_obj_get(*_b, ka);
      if (!vb || !compat_token_equal(va, vb)) {
        return false;
      }
    }
    json::detail::ObjectCursor cb(*_b);
    std::string_view kb;
    CompatToken vb;
    while (cb.next(kb, vb)) {
      const auto va2 = compat_obj_get(*_a, kb);
      if (!va2 || !compat_token_equal(va2, vb)) {
        return false;
      }
    }
    return true;
  }
  return _a->bytes == _b->bytes;
}

inline std::string compat_node_summary(const std::optional<CompatToken>& _n) {
  if (!_n.has_value()) {
    return "unset";
  }
  if (compat_is_str(*_n)) {
    return _n->string().value_or(std::string(_n->bytes));
  }
  return std::string(_n->bytes);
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

/// Returns `true` when `_obj` is a JSON Schema object carrying only annotation
/// keywords (or no keywords at all), which is semantically equivalent to the
/// top boolean schema `true`.
inline bool compat_is_unconstrained_object(const CompatToken& _obj) {
  if (!_obj.is_object()) {
    return false;
  }
  json::detail::ObjectCursor cur(_obj);
  std::string_view k;
  CompatToken v;
  while (cur.next(k, v)) {
    if (!compat_is_annotation_key(k)) {
      return false;
    }
  }
  return true;
}

/// Extracts a JSON Schema 2020-12 `"type"` value (either a single type string
/// or a non-empty array of type strings) as an unordered set of type names.
inline std::optional<std::set<std::string>> compat_extract_type_set(
    const std::optional<CompatToken>& _tok) {
  if (!_tok.has_value()) {
    return std::nullopt;
  }
  std::set<std::string> out;
  if (compat_is_str(*_tok)) {
    auto s = _tok->string();
    if (!s) return std::nullopt;
    out.insert(std::move(*s));
    return out;
  }
  if (_tok->is_array()) {
    json::detail::ArrayCursor cur(*_tok);
    CompatToken item;
    while (cur.next(item)) {
      if (!compat_is_str(item)) {
        return std::nullopt;
      }
      auto s = item.string();
      if (!s) return std::nullopt;
      out.insert(std::move(*s));
    }
    if (out.empty()) {
      return std::nullopt;
    }
    return out;
  }
  return std::nullopt;
}

struct ParsedCompatError {
  std::string tag;
  CompatToken schema{};
};

struct ParsedCompatProc {
  std::string name;
  bool is_stream = false;
  std::optional<CompatToken> payload = std::nullopt;
  std::optional<CompatToken> success = std::nullopt;
  std::optional<CompatToken> chunk = std::nullopt;
  std::vector<ParsedCompatError> errors;
};

struct ParsedCompatManifest {
  /// Heap-stable backing buffer so moving `ParsedCompatManifest` never
  /// invalidates `Token::bytes` (even for SSO-sized strings) or `children`.
  struct Storage {
    std::string source;
    json::detail::BoundaryBuf bounds;
  };
  std::unique_ptr<Storage> storage;
  std::string dialect = "https://json-schema.org/draft/2020-12/schema";
  std::map<std::string, CompatToken, std::less<>> defs;
  std::vector<ParsedCompatProc> procedures;
};

inline Result<ParsedCompatManifest> parse_compat_manifest(
    const std::string_view _json_text, const std::string_view _label) {
  ParsedCompatManifest out;
  out.storage = std::make_unique<ParsedCompatManifest::Storage>();
  out.storage->source.assign(_json_text);

  auto root_res = json::detail::scan_with_depth(
      out.storage->source, out.storage->bounds, json::read_default, 256U);
  if (!root_res || !root_res->is_object()) {
    return error(std::string(_label) + ": invalid manifest JSON" +
                 (root_res ? "" : (": " + root_res.error().what())));
  }

  const CompatToken root = *root_res;

  if (const auto ver = compat_obj_get(root, "manifestVersion")) {
    bool valid_v1 = false;
    if (ver->is_integer()) {
      if (const auto iv = ver->integer()) {
        valid_v1 = (!iv->negative && iv->magnitude == 1ULL);
      }
    }
    if (!valid_v1) {
      return error(std::string(_label) +
                   ": unsupported or invalid manifestVersion (expected integer "
                   "1)");
    }
  }

  if (const auto dialect = compat_obj_get(root, "jsonSchemaDialect")) {
    if (!compat_is_str(*dialect)) {
      return error(std::string(_label) +
                   ": jsonSchemaDialect must be a non-empty string");
    }
    auto dstr = dialect->string();
    if (!dstr || dstr->empty()) {
      return error(std::string(_label) +
                   ": jsonSchemaDialect must be a non-empty string");
    }
    out.dialect = std::move(*dstr);
  }

  if (const auto defs = compat_obj_get(root, "$defs")) {
    if (!defs->is_object()) {
      return error(std::string(_label) + ": $defs must be a JSON object");
    }
    json::detail::ObjectCursor cur(*defs);
    std::string_view k;
    CompatToken v;
    while (cur.next(k, v)) {
      if (!v.is_object() && !compat_is_bool(v)) {
        return error(std::string(_label) + ": $defs entry '" + std::string(k) +
                     "' must be a JSON object or boolean");
      }
      out.defs.emplace(std::string(k), v);
    }
  }

  const auto procs = compat_obj_get(root, "procedures");
  if (!procs || !procs->is_array()) {
    return error(std::string(_label) + ": procedures must be a JSON array");
  }

  std::set<std::string> seen_procs;
  json::detail::ArrayCursor pcur(*procs);
  CompatToken p;
  while (pcur.next(p)) {
    if (!p.is_object()) {
      return error(std::string(_label) +
                   ": every procedure entry must be a JSON object");
    }
    const auto name_node = compat_obj_get(p, "name");
    if (!name_node || !compat_is_str(*name_node)) {
      return error(std::string(_label) +
                   ": procedure name must be a non-empty string");
    }
    auto name_str = name_node->string();
    if (!name_str || name_str->empty()) {
      return error(std::string(_label) +
                   ": procedure name must be a non-empty string");
    }
    if (!seen_procs.insert(*name_str).second) {
      return error(std::string(_label) + ": duplicate procedure name '" +
                   *name_str + "'");
    }

    const auto kind_node = compat_obj_get(p, "kind");
    if (!kind_node || !compat_is_str(*kind_node)) {
      return error(std::string(_label) + ": procedure '" + *name_str +
                   "' has invalid kind (expected 'unary' or 'stream')");
    }
    auto kind_str = kind_node->string();
    if (!kind_str || (*kind_str != "unary" && *kind_str != "stream")) {
      return error(std::string(_label) + ": procedure '" + *name_str +
                   "' has invalid kind (expected 'unary' or 'stream')");
    }

    ParsedCompatProc proc;
    proc.name = std::move(*name_str);
    proc.is_stream = (*kind_str == "stream");

    auto extract_opt_schema =
        [&](const std::string_view _field)
            -> Result<std::optional<CompatToken>> {
      const auto n = compat_obj_get(p, _field);
      if (!n || n->is_null()) {
        return std::optional<CompatToken>{std::nullopt};
      }
      if (!n->is_object() && !compat_is_bool(*n)) {
        return error(std::string(_label) + ": procedure '" + proc.name +
                     "' field '" + std::string(_field) +
                     "' must be a JSON object, boolean, or null");
      }
      return n;
    };

    const auto payload_r = extract_opt_schema("payload");
    if (!payload_r) return error(payload_r.error().what());
    proc.payload = *payload_r;

    const auto success_r = extract_opt_schema("success");
    if (!success_r) return error(success_r.error().what());
    proc.success = *success_r;

    const auto chunk_r = extract_opt_schema("chunk");
    if (!chunk_r) return error(chunk_r.error().what());
    proc.chunk = *chunk_r;

    if (const auto errs = compat_obj_get(p, "errors")) {
      if (!errs->is_array()) {
        return error(std::string(_label) + ": procedure '" + proc.name +
                     "' errors must be a JSON array");
      }
      std::set<std::string> seen_tags;
      json::detail::ArrayCursor ecur(*errs);
      CompatToken eobj;
      while (ecur.next(eobj)) {
        if (!eobj.is_object()) {
          return error(std::string(_label) + ": procedure '" + proc.name +
                       "' error entry must be a JSON object");
        }
        const auto tag_node = compat_obj_get(eobj, "tag");
        if (!tag_node || !compat_is_str(*tag_node)) {
          return error(std::string(_label) + ": procedure '" + proc.name +
                       "' error tag must be a non-empty string");
        }
        auto tag_str = tag_node->string();
        if (!tag_str || tag_str->empty()) {
          return error(std::string(_label) + ": procedure '" + proc.name +
                       "' error tag must be a non-empty string");
        }
        if (!seen_tags.insert(*tag_str).second) {
          return error(std::string(_label) + ": duplicate error tag '" +
                       *tag_str + "' on procedure '" + proc.name + "'");
        }
        const auto schema_node = compat_obj_get(eobj, "schema");
        if (!schema_node ||
            (!schema_node->is_object() && !compat_is_bool(*schema_node))) {
          return error(std::string(_label) + ": procedure '" + proc.name +
                       "' error '" + *tag_str +
                       "' schema must be a JSON object or boolean");
        }
        proc.errors.push_back(
            ParsedCompatError{std::move(*tag_str), *schema_node});
      }
    }

    out.procedures.push_back(std::move(proc));
  }

  return out;
}

struct ResolvedCompatSchema {
  CompatToken schema{};
  std::map<std::string, std::vector<CompatToken>, std::less<>> siblings;
};

inline Result<ResolvedCompatSchema> resolve_compat_schema(
    const CompatToken& _schema, const ParsedCompatManifest& _manifest) {
  static constexpr std::string_view kDefsPrefix = "#/$defs/";
  ResolvedCompatSchema out;
  out.schema = _schema;
  std::set<std::string> seen;

  while (out.schema.is_object()) {
    const auto ref_node = compat_obj_get(out.schema, "$ref");
    if (!ref_node) {
      break;
    }
    if (!compat_is_str(*ref_node)) {
      return error("$ref value must be a string");
    }
    auto ref_str = ref_node->string();
    if (!ref_str) {
      return error("$ref value must be a string");
    }
    {
      json::detail::ObjectCursor cur(out.schema);
      std::string_view k;
      CompatToken v;
      while (cur.next(k, v)) {
        if (!compat_is_annotation_key(k)) {
          out.siblings[std::string(k)].push_back(v);
        }
      }
    }
    if (!seen.insert(*ref_str).second) {
      return error("Unproductive schema cycle: " + *ref_str);
    }
    const std::string_view ref(*ref_str);
    if (ref.size() <= kDefsPrefix.size() ||
        ref.substr(0, kDefsPrefix.size()) != kDefsPrefix) {
      return error("Unknown definition: " + *ref_str);
    }
    const std::string_view def_key = ref.substr(kDefsPrefix.size());
    const auto found = _manifest.defs.find(def_key);
    if (found == _manifest.defs.end()) {
      return error("Unknown definition: " + *ref_str);
    }
    out.schema = found->second;
  }

  return out;
}

inline bool compat_token_vec_equal(const std::vector<CompatToken>& _a,
                                   const std::vector<CompatToken>& _b) {
  if (_a.size() != _b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < _a.size(); ++i) {
    if (!compat_token_equal(_a[i], _b[i])) {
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
                          const std::optional<CompatToken>& _a,
                          const std::optional<CompatToken>& _b,
                          const bool _input) {
    if (!_a.has_value() || !_b.has_value()) {
      if (_a.has_value() != _b.has_value()) {
        add_issue(CompatSeverity::Breaking, _path,
                  "changed between an empty and a typed contract");
      }
      return Nothing{};
    }

    const auto res_a = resolve_compat_schema(*_a, before_);
    if (!res_a) return error(res_a.error().what());
    const auto res_b = resolve_compat_schema(*_b, after_);
    if (!res_b) return error(res_b.error().what());

    // Compare non-annotation sibling keywords attached directly beside `$ref`.
    std::set<std::string_view> sibling_keys;
    for (const auto& [k, _] : res_a->siblings) sibling_keys.insert(k);
    for (const auto& [k, _] : res_b->siblings) sibling_keys.insert(k);
    for (const auto k : sibling_keys) {
      const auto ia = res_a->siblings.find(k);
      const auto ib = res_b->siblings.find(k);
      const bool eq = (ia != res_a->siblings.end() &&
                       ib != res_b->siblings.end() &&
                       compat_token_vec_equal(ia->second, ib->second));
      if (!eq) {
        add_issue(CompatSeverity::Review, _path,
                  std::string(k) +
                      " changed beside a reference. Review this constraint.");
      }
    }

    const CompatToken prior = res_a->schema;
    const CompatToken current = res_b->schema;

    // Track active pairs on the current recursion path only so reused DTOs get
    // diagnostics at each use while recursive self-references terminate cleanly.
    const auto pair_key = std::make_pair(prior.bytes.data(),
                                         current.bytes.data());
    if (!active_.insert(pair_key).second) {
      return Nothing{};
    }

    struct ActiveGuard {
      std::set<std::pair<const char*, const char*>>& set;
      std::pair<const char*, const char*> key;
      ~ActiveGuard() { set.erase(key); }
    } guard{active_, pair_key};

    const CompatToken sent = _input ? prior : current;
    const CompatToken received = _input ? current : prior;

    // Handle JSON Schema 2020-12 boolean subschemas (`true` = top / widest,
    // `false` = bottom / unsatisfiable) and non-object subschemas explicitly
    // instead of letting object-only keyword lookups silently pass them.
    if (!prior.is_object() || !current.is_object()) {
      const bool prior_valid = prior.is_object() || compat_is_bool(prior);
      const bool current_valid = current.is_object() || compat_is_bool(current);
      bool compatible = false;
      if (!prior_valid || !current_valid) {
        compatible = compat_token_equal(prior, current);
      } else {
        const bool sent_is_false =
            compat_is_bool(sent) && !compat_as_bool(sent);
        const bool recv_is_true =
            (compat_is_bool(received) && compat_as_bool(received)) ||
            compat_is_unconstrained_object(received);
        compatible = sent_is_false || recv_is_true;
      }
      if (!compatible) {
        add_issue(CompatSeverity::Breaking, _path,
                  "schema " + compat_node_summary(prior) + " -> " +
                      compat_node_summary(current) +
                      ". Check the receiving side.");
      }
      return Nothing{};
    }

    // Flag any unrecognized schema keyword outside the checked subset.
    std::set<std::string> all_keys;
    {
      json::detail::ObjectCursor cur(prior);
      std::string_view k;
      CompatToken v;
      while (cur.next(k, v)) all_keys.emplace(k);
    }
    {
      json::detail::ObjectCursor cur(current);
      std::string_view k;
      CompatToken v;
      while (cur.next(k, v)) all_keys.emplace(k);
    }
    for (const auto& k : all_keys) {
      if (!compat_is_compared_key(k)) {
        const auto va = compat_obj_get(prior, k);
        const auto vb = compat_obj_get(current, k);
        if (!compat_token_equal(va, vb)) {
          add_issue(CompatSeverity::Review, _path,
                    k + " changed outside the checked subset. Review this "
                        "constraint.");
        }
      }
    }

    // 1. `type` (unordered JSON Schema 2020-12 type sets: wider inputs &
    //    narrower outputs ok)
    const auto prior_type = compat_obj_get(prior, "type");
    const auto current_type = compat_obj_get(current, "type");
    bool type_compatible = false;
    if (!prior_type.has_value() && !current_type.has_value()) {
      type_compatible = true;
    } else {
      const auto sent_types =
          compat_extract_type_set(compat_obj_get(sent, "type"));
      const auto recv_types =
          compat_extract_type_set(compat_obj_get(received, "type"));
      if (sent_types && recv_types) {
        type_compatible = true;
        for (const auto& t : *sent_types) {
          if (!recv_types->contains(t)) {
            type_compatible = false;
            break;
          }
        }
      } else {
        type_compatible = compat_token_equal(prior_type, current_type);
      }
    }
    if (!type_compatible) {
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
      const auto limit = compat_obj_get(received, key);
      const auto val = compat_obj_get(sent, key);
      if (limit && compat_is_num(*limit)) {
        bool violated = false;
        if (!val || !compat_is_num(*val)) {
          violated = true;
        } else {
          const int cmp = compat_cmp_numbers(*val, *limit);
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
    if (const auto recv_enum = compat_obj_get(received, "enum");
        recv_enum && recv_enum->is_array()) {
      const auto sent_enum = compat_obj_get(sent, "enum");
      bool incompatible = (!sent_enum || !sent_enum->is_array());
      if (!incompatible) {
        json::detail::ArrayCursor scur(*sent_enum);
        CompatToken sv;
        while (scur.next(sv)) {
          bool found = false;
          json::detail::ArrayCursor rcur(*recv_enum);
          CompatToken rv;
          while (rcur.next(rv)) {
            if (compat_token_equal(sv, rv)) {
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
      const auto va = compat_obj_get(prior, key);
      const auto vb = compat_obj_get(current, key);
      if (!compat_token_equal(va, vb)) {
        add_issue(CompatSeverity::Review, _path,
                  std::string(key) + " changed. Review the wire meaning.");
      }
    }

    // 5. `oneOf`, `anyOf`, `allOf`, `prefixItems`
    static constexpr std::array<std::string_view, 4> kCombinators = {
        "oneOf", "anyOf", "allOf", "prefixItems"};
    for (const auto key : kCombinators) {
      const auto la = compat_obj_get(prior, key);
      const auto lb = compat_obj_get(current, key);
      const bool ha = la.has_value();
      const bool hb = lb.has_value();
      const bool a_arr = ha && la->is_array();
      const bool b_arr = hb && lb->is_array();
      const bool a_empty = a_arr && la->count == 0U;
      const bool b_empty = b_arr && lb->count == 0U;
      const bool is_disjunctive = (key == "anyOf" || key == "oneOf");
      const bool sent_empty = _input ? a_empty : b_empty;
      const bool recv_empty = _input ? b_empty : a_empty;

      if (ha != hb || (ha && !a_arr) || (hb && !b_arr)) {
        if (is_disjunctive && (a_empty || b_empty)) {
          if (recv_empty && !sent_empty) {
            add_issue(CompatSeverity::Breaking, _path,
                      std::string(key) +
                          " became empty (unsatisfiable). Check the receiving "
                          "side.");
          } else {
            add_issue(CompatSeverity::Review, _path,
                      std::string(key) +
                          " changed between empty and omitted. Verify "
                          "alternatives.");
          }
        } else {
          add_issue(CompatSeverity::Review, _path,
                    std::string(key) +
                        " branch count changed. Verify alternatives.");
        }
      } else if (a_arr && b_arr) {
        const std::size_t na = la->count;
        const std::size_t nb = lb->count;
        if (na != nb) {
          if (is_disjunctive && recv_empty && !sent_empty) {
            add_issue(CompatSeverity::Breaking, _path,
                      std::string(key) +
                          " became empty (unsatisfiable). Check the receiving "
                          "side.");
          } else {
            add_issue(CompatSeverity::Review, _path,
                      std::string(key) +
                          " branch count changed. Verify alternatives.");
          }
        } else if (na > 0U) {
          json::detail::ArrayCursor ca(*la);
          json::detail::ArrayCursor cb(*lb);
          CompatToken va;
          CompatToken vb;
          for (std::size_t idx = 0; idx < na && ca.next(va) && cb.next(vb);
               ++idx) {
            const auto sub_path = _path + "." + std::string(key) + "[" +
                                  std::to_string(idx) + "]";
            if (const auto r = compare(sub_path, va, vb, _input); !r) {
              return r;
            }
          }
        }
      }
    }

    // 6. `items`
    const auto old_items = compat_obj_get(prior, "items");
    const auto new_items = compat_obj_get(current, "items");
    if (old_items && (old_items->is_object() || compat_is_bool(*old_items)) &&
        new_items && (new_items->is_object() || compat_is_bool(*new_items))) {
      if (const auto r = compare(_path + "[]", old_items, new_items, _input);
          !r) {
        return r;
      }
    } else if (!compat_token_equal(old_items, new_items)) {
      add_issue(CompatSeverity::Breaking, _path, "array item policy changed");
    }

    // 7. `required`
    std::set<std::string> sent_required;
    if (const auto sreq = compat_obj_get(sent, "required");
        sreq && sreq->is_array()) {
      json::detail::ArrayCursor cur(*sreq);
      CompatToken item;
      while (cur.next(item)) {
        if (compat_is_str(item)) {
          if (auto s = item.string()) sent_required.insert(std::move(*s));
        }
      }
    }
    if (const auto rreq = compat_obj_get(received, "required");
        rreq && rreq->is_array()) {
      json::detail::ArrayCursor cur(*rreq);
      CompatToken item;
      while (cur.next(item)) {
        if (compat_is_str(item)) {
          if (auto s = item.string(); s && !sent_required.contains(*s)) {
            add_issue(
                CompatSeverity::Breaking, _path + "." + *s,
                _input ? "now required. Allow omission or provide a default."
                       : "no longer guaranteed. Keep emitting this field.");
          }
        }
      }
    }

    // 8. `properties`
    const auto old_props = compat_obj_get(prior, "properties");
    const auto new_props = compat_obj_get(current, "properties");
    const auto prior_ap = compat_obj_get(prior, "additionalProperties");
    const auto current_ap = compat_obj_get(current, "additionalProperties");

    if (old_props && old_props->is_object()) {
      json::detail::ObjectCursor cur(*old_props);
      std::string_view k;
      CompatToken v;
      while (cur.next(k, v)) {
        const auto replacement =
            (new_props && new_props->is_object())
                ? compat_obj_get(*new_props, k)
                : std::nullopt;
        if (!replacement) {
          add_issue(CompatSeverity::Breaking, _path + "." + std::string(k),
                    "removed. Preserve its wire name or version the change.");
        } else {
          if (const auto r =
                  compare(_path + "." + std::string(k), v, replacement, _input);
              !r) {
            return r;
          }
        }
      }
    }

    if (new_props && new_props->is_object()) {
      json::detail::ObjectCursor cur(*new_props);
      std::string_view k;
      CompatToken v;
      while (cur.next(k, v)) {
        const bool existed =
            (old_props && old_props->is_object() &&
             compat_obj_get(*old_props, k).has_value());
        if (existed) continue;
        if (!_input && prior_ap && compat_is_bool(*prior_ap) &&
            !compat_as_bool(*prior_ap)) {
          add_issue(CompatSeverity::Breaking, _path + "." + std::string(k),
                    "added to a closed response. Older clients reject extra "
                    "fields.");
        } else if (prior_ap && prior_ap->is_object()) {
          if (const auto r = compare(_path + "." + std::string(k), prior_ap, v,
                                     _input);
              !r) {
            return r;
          }
        }
      }
    }

    // 9. `additionalProperties`
    const bool prior_ap_is_obj = (prior_ap && prior_ap->is_object());
    const bool current_ap_is_obj = (current_ap && current_ap->is_object());
    if (prior_ap_is_obj && current_ap_is_obj) {
      if (const auto r = compare(_path + ".*", prior_ap, current_ap, _input);
          !r) {
        return r;
      }
    } else {
      const bool left_is_false =
          (prior_ap && compat_is_bool(*prior_ap) && !compat_as_bool(*prior_ap));
      const bool left_is_true =
          (!prior_ap ||
           (compat_is_bool(*prior_ap) && compat_as_bool(*prior_ap)));
      const bool right_is_false = (current_ap && compat_is_bool(*current_ap) &&
                                   !compat_as_bool(*current_ap));
      const bool right_is_true =
          (!current_ap ||
           (compat_is_bool(*current_ap) && compat_as_bool(*current_ap)));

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
  std::set<std::pair<const char*, const char*>> active_;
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
