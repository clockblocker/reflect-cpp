#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl/Metadata.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace test_schema_name {

struct Node {
  int value;
  std::vector<Node> children;
};

struct Tree {
  Node left;
  Node right;
};

struct Duplicate {
  bool flag;
};

struct Collision {
  Node left;
  Duplicate right;
};

struct InvalidSlash {
  int id;
};

struct InvalidDot {
  int id;
};

struct InvalidDotDot {
  int id;
};

struct InvalidLeadingDash {
  int id;
};

struct InvalidTilde {
  int id;
};

struct InvalidNul {
  int id;
};

struct NestedInvalid {
  InvalidSlash value;
};

struct Empty {
  int id;
};

struct NullPtrName {
  int id;
};

struct Named {
  int id;
};

struct DefaultName {
  int id;
};

struct Mixed {
  Named left;
  DefaultName right;
};

// Recursive tagged union alternative with custom SchemaName.
struct TaggedExpr;
using ExprUnion = rfl::TaggedUnion<"kind", TaggedExpr>;

struct TaggedExpr {
  int id;
  std::vector<ExprUnion> children;
};

struct ExtraAlt {
  std::string label;
};

// Same-tag reuse across two different TaggedUnions should share one definition.
struct SameTagReuse {
  rfl::TaggedUnion<"kind", Node> first;
  rfl::TaggedUnion<"kind", Node, ExtraAlt> second;
};

// Different discriminators wrapping the same named type must be rejected as a
// collision instead of silently reusing the first discriminator's schema.
struct DiffTagCollision {
  rfl::TaggedUnion<"kind", Node> first;
  rfl::TaggedUnion<"type", Node> second;
};

// Enum + DTO aliases with opt-in SchemaName.
enum class PlaybackState { playing, paused, stopped };

struct PlayerSource {
  int volume;
  bool muted;
  PlaybackState state;
  std::string internal_secret;
};

using PublicPlayer = rfl::Omit<PlayerSource, "internal_secret">;
using PatchPlayer = rfl::Partial<rfl::Pick<PlayerSource, "volume", "muted">>;
using FrozenPlayer = rfl::Readonly<PublicPlayer>;

struct PlayerApiEnvelope {
  PublicPlayer current;
  PatchPlayer patch;
  FrozenPlayer frozen;
  PlaybackState fallback_state;
};

struct DocumentedItem {
  int max_clients;
};

}  // namespace test_schema_name

template <>
struct rfl::SchemaName<test_schema_name::Node> {
  static constexpr std::string_view value = "PublicNode";
};
template <>
struct rfl::SchemaName<test_schema_name::Tree> {
  static std::string value() { return "Tree.v1"; }
};
template <>
struct rfl::SchemaName<test_schema_name::Duplicate> {
  static constexpr auto value = "PublicNode";
};
template <>
struct rfl::SchemaName<test_schema_name::InvalidSlash> {
  static constexpr auto value = "bad/path";
};
template <>
struct rfl::SchemaName<test_schema_name::InvalidDot> {
  static constexpr std::string_view value = ".";
};
template <>
struct rfl::SchemaName<test_schema_name::InvalidDotDot> {
  static constexpr std::string_view value = "..";
};
template <>
struct rfl::SchemaName<test_schema_name::InvalidLeadingDash> {
  static constexpr std::string_view value = "-bad";
};
template <>
struct rfl::SchemaName<test_schema_name::InvalidTilde> {
  static constexpr std::string_view value = "bad~1name";
};
template <>
struct rfl::SchemaName<test_schema_name::InvalidNul> {
  static constexpr std::string_view value{"foo\0bar", 7};
};
template <>
struct rfl::SchemaName<test_schema_name::Empty> {
  static constexpr std::string_view value = "";
};
template <>
struct rfl::SchemaName<test_schema_name::NullPtrName> {
  static constexpr const char* value = nullptr;
};
template <>
struct rfl::SchemaName<test_schema_name::Named> {
  static constexpr auto value = "test_schema_name__DefaultName";
};
template <>
struct rfl::SchemaName<test_schema_name::TaggedExpr> {
  static constexpr std::string_view value = "ExprNode";
};
template <>
struct rfl::SchemaName<test_schema_name::ExtraAlt> {
  static constexpr std::string_view value = "ExtraAlt";
};
template <>
struct rfl::SchemaName<test_schema_name::PlaybackState> {
  static constexpr std::string_view value = "PlaybackState";
};
template <>
struct rfl::SchemaName<test_schema_name::PublicPlayer> {
  static constexpr std::string_view value = "PublicPlayer";
};
template <>
struct rfl::SchemaName<test_schema_name::PatchPlayer> {
  static constexpr std::string_view value = "PatchPlayer";
};
template <>
struct rfl::SchemaName<test_schema_name::FrozenPlayer> {
  static constexpr std::string_view value = "FrozenPlayer";
};
template <>
struct rfl::SchemaName<test_schema_name::DocumentedItem> {
  static constexpr std::string_view value = "DocumentedItem";
};
template <>
struct rfl::Metadata<test_schema_name::DocumentedItem> {
  static constexpr std::string_view description = "Item with metadata";
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "max_clients", .description = "Max concurrent clients"},
  }};
};

namespace test_schema_name {

TEST(json, schema_name_recursive_and_repeated) {
  const auto json = rfl::json::to_schema<Tree>();
  EXPECT_NE(json.find(R"("$ref":"#/$defs/Tree.v1")"), std::string::npos);
  EXPECT_NE(json.find(R"("Tree.v1":{)"), std::string::npos);
  EXPECT_NE(json.find(R"("PublicNode":{)"), std::string::npos);
  EXPECT_EQ(json.find("test_schema_name"), std::string::npos);
  EXPECT_EQ(json.find(R"(\u0000)"), std::string::npos);
  std::size_t refs = 0;
  for (auto pos = json.find("#/$defs/PublicNode"); pos != std::string::npos;
       pos = json.find("#/$defs/PublicNode", pos + 1)) {
    ++refs;
  }
  EXPECT_EQ(refs, 3u);
  EXPECT_EQ(rfl::json::write(Node{7, {}}), R"({"value":7,"children":[]})");
}

TEST(json, schema_name_tagged_recursion_reuse_and_empty_or_null) {
  using Tagged = rfl::TaggedUnion<"kind", Node>;
  const auto json = rfl::json::to_schema<Tagged>();
  EXPECT_NE(json.find("#/$defs/PublicNode__tagged"), std::string::npos);
  EXPECT_NE(json.find(R"("PublicNode__tagged":{)"), std::string::npos);
  EXPECT_NE(json.find(R"("PublicNode":{)"), std::string::npos);

  // Recursive tagged union terminates and self-references ExprNode__tagged.
  const auto rec = rfl::json::to_schema<ExprUnion>();
  EXPECT_NE(rec.find(R"("ExprNode__tagged":{)"), std::string::npos);
  EXPECT_EQ(rec.find("test_schema_name"), std::string::npos);
  EXPECT_EQ(rec.find(R"(\u0000)"), std::string::npos);
  std::size_t expr_refs = 0;
  for (auto pos = rec.find("#/$defs/ExprNode__tagged");
       pos != std::string::npos;
       pos = rec.find("#/$defs/ExprNode__tagged", pos + 1)) {
    ++expr_refs;
  }
  EXPECT_EQ(expr_refs, 2u);

  // Same-discriminator reuse across two TaggedUnions shares one definition.
  const auto reuse = rfl::json::to_schema<SameTagReuse>();
  EXPECT_NE(reuse.find(R"("PublicNode__tagged":{)"), std::string::npos);
  EXPECT_NE(reuse.find(R"("ExtraAlt__tagged":{)"), std::string::npos);

  // Empty and nullptr SchemaName fall back to default generated names.
  EXPECT_NE(rfl::json::to_schema<Empty>().find("test_schema_name__Empty"),
            std::string::npos);
  EXPECT_NE(
      rfl::json::to_schema<NullPtrName>().find("test_schema_name__NullPtrName"),
      std::string::npos);
}

TEST(json, schema_name_dto_aliases_plain_enum_and_metadata) {
  const auto env = rfl::json::to_schema<PlayerApiEnvelope>();
  EXPECT_NE(env.find(R"("PublicPlayer":{)"), std::string::npos);
  EXPECT_NE(env.find(R"("PatchPlayer":{)"), std::string::npos);
  EXPECT_NE(env.find(R"("FrozenPlayer":{)"), std::string::npos);
  EXPECT_NE(env.find(R"("PlaybackState":{)"), std::string::npos);
  EXPECT_NE(env.find(R"("current":{"$ref":"#/$defs/PublicPlayer"})"),
            std::string::npos);
  EXPECT_NE(env.find(R"("patch":{"$ref":"#/$defs/PatchPlayer"})"),
            std::string::npos);
  EXPECT_NE(env.find(R"("frozen":{"$ref":"#/$defs/FrozenPlayer"})"),
            std::string::npos);
  EXPECT_NE(env.find(R"("fallback_state":{"$ref":"#/$defs/PlaybackState"})"),
            std::string::npos);

  const auto doc = rfl::json::to_schema<DocumentedItem>();
  EXPECT_NE(doc.find(R"("$ref":"#/$defs/DocumentedItem")"), std::string::npos);
  EXPECT_NE(doc.find(R"("description":"Item with metadata")"),
            std::string::npos);
  EXPECT_NE(doc.find(R"("description":"Max concurrent clients")"),
            std::string::npos);
}

#if RFL_HAS_EXCEPTIONS
TEST(json, schema_name_rejects_collisions_and_invalid_identifiers) {
  EXPECT_THROW(rfl::json::to_schema<Collision>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<Mixed>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<DiffTagCollision>(), std::invalid_argument);

  // Invalid identifiers at root.
  EXPECT_THROW(rfl::json::to_schema<InvalidSlash>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<InvalidDot>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<InvalidDotDot>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<InvalidLeadingDash>(),
               std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<InvalidTilde>(), std::invalid_argument);
  EXPECT_THROW(rfl::json::to_schema<InvalidNul>(), std::invalid_argument);

  // Nested inside noexcept traversal paths (struct, NamedTuple/Pick,
  // Readonly, TaggedUnion, std::tuple).
  EXPECT_THROW(rfl::json::to_schema<NestedInvalid>(), std::invalid_argument);
  using PickInvalid = rfl::Pick<NestedInvalid, "value">;
  EXPECT_THROW(rfl::json::to_schema<PickInvalid>(), std::invalid_argument);
  using ReadonlyInvalid = rfl::Readonly<NestedInvalid>;
  EXPECT_THROW(rfl::json::to_schema<ReadonlyInvalid>(), std::invalid_argument);
  using TaggedInvalid = rfl::TaggedUnion<"kind", InvalidDot>;
  EXPECT_THROW(rfl::json::to_schema<TaggedInvalid>(), std::invalid_argument);
  using TupleInvalid = std::tuple<int, InvalidSlash>;
  EXPECT_THROW(rfl::json::to_schema<TupleInvalid>(), std::invalid_argument);
}
#endif

}  // namespace test_schema_name
