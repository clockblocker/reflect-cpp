#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/json/internal/to_schema_impl.hpp>

namespace test_to_schema_158_inline_wave {

using SchemaType = rfl::parsing::schema::Type;
using ValidationType = rfl::parsing::schema::ValidationType;

struct SharedLeaf {
  std::string code;
};

struct MidA {
  SharedLeaf leaf;
};

struct MidC {
  SharedLeaf leaf;
};

struct BranchB {
  MidC mid_c;
  MidA mid_a;
};

struct BranchD {
  MidA mid_a;
};

struct DeepRoot {
  BranchD branch_d;
  BranchB branch_b;
};

static std::string canonical_json(const std::string_view _raw) {
  const auto parsed = rfl::json::read<rfl::Generic>(_raw);
  EXPECT_TRUE(parsed.has_value()) << (parsed ? "" : parsed.error().what())
                                  << "\n"
                                  << _raw;
  return parsed ? rfl::json::write(*parsed) : std::string{};
}

static void collect_all_refs(const rfl::Generic& _node,
                             std::set<std::string>& _refs) {
  if (const auto obj = _node.to_object()) {
    for (const auto& [k, v] : *obj) {
      if (k == "$ref") {
        if (const auto s = v.to_string()) {
          _refs.insert(*s);
        }
      } else {
        collect_all_refs(v, _refs);
      }
    }
  } else if (const auto arr = _node.to_array()) {
    for (const auto& item : *arr) {
      collect_all_refs(item, _refs);
    }
  }
}

static std::string prop_name(const int _idx) {
  std::string s = "p";
  if (_idx < 10) {
    s += "00";
  } else if (_idx < 100) {
    s += "0";
  }
  s += std::to_string(_idx);
  return s;
}

TEST(json_158, inline_defs_root_transitive_closure_and_pruning) {
  rfl::json::SchemaOptions opts;
  opts.inline_defs = rfl::json::InlineDefs::root;
  opts.omit_empty_defs = true;

  const auto compact = rfl::json::to_schema<DeepRoot>(opts);
  const auto parsed = rfl::json::read<rfl::Generic>(compact);
  ASSERT_TRUE(parsed.has_value()) << compact;
  const auto root_obj = parsed->to_object().value();

  // Root is inlined, never duplicated in $defs.
  EXPECT_EQ(root_obj.get("type").value().to_string().value(), "object");
  const auto defs = root_obj.get("$defs").value().to_object().value();
  ASSERT_EQ(defs.size(), 5u);

  // Strictly sorted keys containing exact transitive closure (no DeepRoot).
  std::vector<std::string> keys;
  for (const auto& [k, v] : defs) {
    (void)v;
    keys.push_back(k);
  }
  EXPECT_EQ(
      keys,
      (std::vector<std::string>{
          "test_to_schema_158_inline_wave__BranchB",
          "test_to_schema_158_inline_wave__BranchD",
          "test_to_schema_158_inline_wave__MidA",
          "test_to_schema_158_inline_wave__MidC",
          "test_to_schema_158_inline_wave__SharedLeaf",
      }));

  // Every $ref anywhere in the schema resolves inside $defs.
  std::set<std::string> refs;
  collect_all_refs(*parsed, refs);
  for (const auto& ref : refs) {
    constexpr std::string_view kPrefix = "#/$defs/";
    ASSERT_TRUE(ref.starts_with(kPrefix)) << ref;
    EXPECT_TRUE(defs.get(ref.substr(kPrefix.size())).has_value()) << ref;
  }

  // Flag parity (pretty, pretty_two_spaces, escape_slashes, escape_unicode,
  // newline_at_end) produces identical semantic JSON.
  for (const rfl::json::WriteFlags fl :
       {rfl::json::pretty, rfl::json::pretty_two_spaces,
        rfl::json::escape_slashes, rfl::json::escape_unicode,
        rfl::json::pretty | rfl::json::newline_at_end}) {
    auto fopts = opts;
    fopts.write_flags = fl;
    const auto out = rfl::json::to_schema<DeepRoot>(fopts);
    if ((fl.raw() & rfl::json::newline_at_end.raw()) != 0U) {
      ASSERT_FALSE(out.empty());
      EXPECT_EQ(out.back(), '\n');
    }
    EXPECT_EQ(canonical_json(out), canonical_json(compact));
  }

  // Programmatic Definition with:
  // - an unreachable def ("Unreachable"),
  // - an additionalProperties ref ("ExtraSchema") toggled by
  //   force_additional_properties_false,
  // - a Validated(AllOf{Size{Minimum{1}}}) TypedArray referencing "ValItem".
  rfl::parsing::schema::Definition def;
  {
    SchemaType::Object val_item_obj;
    val_item_obj.types_.insert(
        std::pair<std::string, SchemaType>("k", SchemaType{SchemaType::String{}}));
    val_item_obj.additional_properties_ = false;
    val_item_obj.required_ = {"k"};
    def.definitions_.emplace("ValItem", SchemaType{std::move(val_item_obj)});

    SchemaType::Object extra_obj;
    extra_obj.types_.insert(
        std::pair<std::string, SchemaType>("e", SchemaType{SchemaType::Integer{}}));
    extra_obj.additional_properties_ = false;
    extra_obj.required_ = {"e"};
    def.definitions_.emplace("ExtraSchema", SchemaType{std::move(extra_obj)});

    SchemaType::Object dead_obj;
    dead_obj.types_.insert(
        std::pair<std::string, SchemaType>("dead", SchemaType{SchemaType::Boolean{}}));
    dead_obj.additional_properties_ = false;
    dead_obj.required_ = {"dead"};
    def.definitions_.emplace("Unreachable", SchemaType{std::move(dead_obj)});

    ValidationType min1{ValidationType::Minimum{ValidationType::BoundValue{1}}};
    ValidationType sz{ValidationType::Size{
        rfl::Ref<ValidationType>::make(std::move(min1))}};
    ValidationType all_of{ValidationType::AllOf{{std::move(sz)}}};
    SchemaType validated_arr{SchemaType::Validated{
        .type_ = rfl::Ref<SchemaType>::make(SchemaType{SchemaType::TypedArray{
            .type_ = rfl::Ref<SchemaType>::make(
                SchemaType{SchemaType::Reference{"ValItem"}})}}),
        .validation_ = std::move(all_of),
    }};

    SchemaType::Object holder;
    holder.types_.insert(
        std::pair<std::string, SchemaType>("items", std::move(validated_arr)));
    holder.additional_properties_ =
        std::make_shared<SchemaType>(SchemaType{SchemaType::Reference{"ExtraSchema"}});
    holder.required_ = {"items"};
    def.definitions_.emplace("Holder", SchemaType{std::move(holder)});

    SchemaType::Object root;
    root.types_.insert(std::pair<std::string, SchemaType>(
        "holder", SchemaType{SchemaType::Reference{"Holder"}}));
    root.additional_properties_ = false;
    root.required_ = {"holder"};
    def.definitions_.emplace("RootHolder", SchemaType{std::move(root)});
    def.root_ = SchemaType{SchemaType::Reference{"RootHolder"}};
  }

  {
    rfl::json::SchemaOptions keep_extra;
    keep_extra.inline_defs = rfl::json::InlineDefs::root;
    keep_extra.force_additional_properties_false = false;
    const auto out = rfl::json::to_schema_internal_schema(def, keep_extra);
    const auto d = rfl::json::read<rfl::Generic>(out)
                       ->to_object()
                       .value()
                       .get("$defs")
                       .value()
                       .to_object()
                       .value();
    EXPECT_TRUE(d.get("Holder").has_value());
    EXPECT_TRUE(d.get("ValItem").has_value());
    EXPECT_TRUE(d.get("ExtraSchema").has_value());
    EXPECT_FALSE(d.get("Unreachable").has_value());
    EXPECT_FALSE(d.get("RootHolder").has_value());
  }

  {
    rfl::json::SchemaOptions force_false;
    force_false.inline_defs = rfl::json::InlineDefs::root;
    force_false.force_additional_properties_false = true;
    const auto out = rfl::json::to_schema_internal_schema(def, force_false);
    const auto d = rfl::json::read<rfl::Generic>(out)
                       ->to_object()
                       .value()
                       .get("$defs")
                       .value()
                       .to_object()
                       .value();
    EXPECT_TRUE(d.get("Holder").has_value());
    EXPECT_TRUE(d.get("ValItem").has_value());
    // ExtraSchema pruned because additionalProperties was forced to false.
    EXPECT_FALSE(d.get("ExtraSchema").has_value());
    EXPECT_FALSE(d.get("Unreachable").has_value());
  }
}

TEST(json_158, inline_defs_all_acyclic_wave_order_and_budget_1024) {
  // Deterministic 3-wave proof graph verifying exact wave-by-wave
  // lexicographical discovery order AND exact `kMaxInlineExpansions == 1024`
  // budget accounting:
  //
  //   Root (inline object):
  //     "z_branch" -> SelfZ   (inserted FIRST in Root!)
  //     "a_branch" -> SelfA   (inserted SECOND in Root!)
  //
  //   SelfZ / SelfA (each self-recursive + 150 fields `p000..p149` -> Leaf)
  //   Leaf          (1 field `inner` -> LeafInner)
  //   LeafInner     (1 field `v` -> string)
  //
  // Exact expansion count trace:
  //   - Root pass:
  //       SelfZ (+1) + 150 * (Leaf + LeafInner) (+300) = 301
  //       SelfA (+1) + 150 * (Leaf + LeafInner) (+300) = 602
  //     Discovered for Wave 1 (sorted lexicographically!): ["SelfA", "SelfZ"]
  //   - Wave 1 item 0 ("SelfA", processed BEFORE "SelfZ" despite Root order):
  //       150 * 2 (+300) -> exp = 902 <= 1024 => ALL 150 properties inlined!
  //   - Wave 1 item 1 ("SelfZ"):
  //       Remaining budget = 1024 - 902 = 122 = 61 * 2:
  //       - p000..p060 (first 61): fully inlined (exp reaches 1024)
  //       - p061..p149 (remaining 89): emit {"$ref":"#/$defs/Leaf"} -> Wave 2
  //   - Wave 2 ("Leaf", exp == 1024):
  //       `inner` emits {"$ref":"#/$defs/LeafInner"} -> Wave 3
  //   - Wave 3 ("LeafInner", exp == 1024):
  //       emitted cleanly with `v: {"type":"string"}`.
  rfl::parsing::schema::Definition def;

  {
    SchemaType::Object leaf_inner;
    leaf_inner.types_.insert(
        std::pair<std::string, SchemaType>("v", SchemaType{SchemaType::String{}}));
    leaf_inner.additional_properties_ = false;
    leaf_inner.required_ = {"v"};
    def.definitions_.emplace("LeafInner", SchemaType{std::move(leaf_inner)});
  }
  {
    SchemaType::Object leaf;
    leaf.types_.insert(std::pair<std::string, SchemaType>(
        "inner", SchemaType{SchemaType::Reference{"LeafInner"}}));
    leaf.additional_properties_ = false;
    leaf.required_ = {"inner"};
    def.definitions_.emplace("Leaf", SchemaType{std::move(leaf)});
  }

  auto make_self_node = [](const std::string& _self_name) {
    SchemaType::Object obj;
    obj.types_.insert(std::pair<std::string, SchemaType>(
        "self_ref", SchemaType{SchemaType::Reference{_self_name}}));
    obj.required_.push_back("self_ref");
    for (int i = 0; i < 150; ++i) {
      const std::string key = prop_name(i);
      obj.types_.insert(std::pair<std::string, SchemaType>(
          key, SchemaType{SchemaType::Reference{"Leaf"}}));
      obj.required_.push_back(key);
    }
    obj.additional_properties_ = false;
    return SchemaType{std::move(obj)};
  };

  def.definitions_.emplace("SelfZ", make_self_node("SelfZ"));
  def.definitions_.emplace("SelfA", make_self_node("SelfA"));

  {
    SchemaType::Object root_obj;
    // Deliberately insert z_branch BEFORE a_branch to prove Wave 1 runs
    // strictly in lexicographical order ("SelfA" before "SelfZ").
    root_obj.types_.insert(std::pair<std::string, SchemaType>(
        "z_branch", SchemaType{SchemaType::Reference{"SelfZ"}}));
    root_obj.types_.insert(std::pair<std::string, SchemaType>(
        "a_branch", SchemaType{SchemaType::Reference{"SelfA"}}));
    root_obj.additional_properties_ = false;
    root_obj.required_ = {"z_branch", "a_branch"};
    def.root_ = SchemaType{std::move(root_obj)};
  }

  rfl::json::SchemaOptions opts;
  opts.inline_defs = rfl::json::InlineDefs::all_acyclic;
  opts.omit_schema_keyword = true;
  opts.omit_empty_defs = true;

  const auto compact = rfl::json::to_schema_internal_schema(def, opts);
  const auto parsed = rfl::json::read<rfl::Generic>(compact);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  const auto root = parsed->to_object().value();
  const auto defs = root.get("$defs").value().to_object().value();

  // Exact sorted 3-wave closure: ["Leaf", "LeafInner", "SelfA", "SelfZ"].
  std::vector<std::string> def_keys;
  for (const auto& [k, v] : defs) {
    (void)v;
    def_keys.push_back(k);
  }
  EXPECT_EQ(def_keys, (std::vector<std::string>{"Leaf", "LeafInner", "SelfA",
                                                "SelfZ"}));

  // Verify Wave 1 item 0 ("SelfA"): ALL 150 properties fully inlined.
  const auto self_a_props = defs.get("SelfA")
                                .value()
                                .to_object()
                                .value()
                                .get("properties")
                                .value()
                                .to_object()
                                .value();
  EXPECT_EQ(self_a_props.get("self_ref")
                .value()
                .to_object()
                .value()
                .get("$ref")
                .value()
                .to_string()
                .value(),
            "#/$defs/SelfA");
  for (int i = 0; i < 150; ++i) {
    const auto p = self_a_props.get(prop_name(i)).value().to_object().value();
    EXPECT_FALSE(p.get("$ref").has_value())
        << "SelfA." << prop_name(i) << " should be inlined in Wave 1";
    EXPECT_EQ(p.get("type").value().to_string().value(), "object");
  }

  // Verify Wave 1 item 1 ("SelfZ"): exact first 61 inlined, exact remaining 89
  // fall back to {"$ref":"#/$defs/Leaf"} once kMaxInlineExpansions == 1024.
  const auto self_z_props = defs.get("SelfZ")
                                .value()
                                .to_object()
                                .value()
                                .get("properties")
                                .value()
                                .to_object()
                                .value();
  int z_inlined = 0;
  int z_refs = 0;
  for (int i = 0; i < 150; ++i) {
    const auto p = self_z_props.get(prop_name(i)).value().to_object().value();
    if (i < 61) {
      EXPECT_FALSE(p.get("$ref").has_value())
          << "SelfZ." << prop_name(i) << " should still be within 1024 budget";
      EXPECT_EQ(p.get("type").value().to_string().value(), "object");
      ++z_inlined;
    } else {
      ASSERT_TRUE(p.get("$ref").has_value())
          << "SelfZ." << prop_name(i) << " must hit 1024 cap and emit $ref";
      EXPECT_EQ(p.get("$ref").value().to_string().value(), "#/$defs/Leaf");
      ++z_refs;
    }
  }
  EXPECT_EQ(z_inlined, 61);
  EXPECT_EQ(z_refs, 89);

  // Verify Wave 2 ("Leaf") references Wave 3 ("LeafInner") with zero dangling
  // $refs anywhere in the emitted document.
  const auto leaf_inner_ref = defs.get("Leaf")
                                  .value()
                                  .to_object()
                                  .value()
                                  .get("properties")
                                  .value()
                                  .to_object()
                                  .value()
                                  .get("inner")
                                  .value()
                                  .to_object()
                                  .value()
                                  .get("$ref")
                                  .value()
                                  .to_string()
                                  .value();
  EXPECT_EQ(leaf_inner_ref, "#/$defs/LeafInner");

  std::set<std::string> all_refs;
  collect_all_refs(*parsed, all_refs);
  for (const auto& ref : all_refs) {
    constexpr std::string_view kPrefix = "#/$defs/";
    ASSERT_TRUE(ref.starts_with(kPrefix)) << ref;
    EXPECT_TRUE(defs.get(ref.substr(kPrefix.size())).has_value())
        << "Dangling $ref: " << ref;
  }

  // Formatting/escaping flags (`pretty`, `pretty_two_spaces`, `escape_slashes`,
  // `escape_unicode`) produce semantically identical JSON with zero double-
  // formatting or double-escaping.
  const std::string canon_compact = canonical_json(compact);
  for (const rfl::json::WriteFlags fl :
       {rfl::json::pretty, rfl::json::pretty_two_spaces,
        rfl::json::escape_slashes, rfl::json::escape_unicode}) {
    auto fopts = opts;
    fopts.write_flags = fl;
    const auto formatted = rfl::json::to_schema_internal_schema(def, fopts);
    EXPECT_EQ(canonical_json(formatted), canon_compact);
  }
}

TEST(json_158, inline_defs_all_acyclic_preserves_nonfinite_default_flags) {
  // Recursive def with non-finite double default ensures `compact_def_flags`
  // retains `allow_inf_and_nan` and `inf_and_nan_as_null` inside `$defs`.
  rfl::parsing::schema::Definition def;
  {
    SchemaType::Object node;
    node.types_.insert(std::pair<std::string, SchemaType>(
        "next", SchemaType{SchemaType::Reference{"InfNode"}}));
    node.types_.insert(std::pair<std::string, SchemaType>(
        "limit",
        SchemaType{SchemaType::DefaultVal{
            .type_ = rfl::Ref<SchemaType>::make(SchemaType{SchemaType::Double{}}),
            .default_value_ =
                rfl::Generic(std::numeric_limits<double>::infinity()),
        }}));
    node.additional_properties_ = false;
    node.required_ = {"next"};
    def.definitions_.emplace("InfNode", SchemaType{std::move(node)});
    def.root_ = SchemaType{SchemaType::Reference{"InfNode"}};
  }

  {
    rfl::json::SchemaOptions opts;
    opts.inline_defs = rfl::json::InlineDefs::all_acyclic;
    opts.write_flags = rfl::json::inf_and_nan_as_null;
    const auto out = rfl::json::to_schema_internal_schema(def, opts);
    const auto parsed = rfl::json::read<rfl::Generic>(out);
    ASSERT_TRUE(parsed.has_value()) << out;
    const auto def_limit = parsed->to_object()
                               .value()
                               .get("$defs")
                               .value()
                               .to_object()
                               .value()
                               .get("InfNode")
                               .value()
                               .to_object()
                               .value()
                               .get("properties")
                               .value()
                               .to_object()
                               .value()
                               .get("limit")
                               .value()
                               .to_object()
                               .value()
                               .get("default")
                               .value();
    EXPECT_TRUE(def_limit.is_null()) << out;
  }

  {
    rfl::json::SchemaOptions opts;
    opts.inline_defs = rfl::json::InlineDefs::all_acyclic;
    opts.write_flags = rfl::json::allow_inf_and_nan;
    const auto out = rfl::json::to_schema_internal_schema(def, opts);
    EXPECT_NE(out.find(R"("default":Infinity)"), std::string::npos) << out;
  }
}

}  // namespace test_to_schema_158_inline_wave
