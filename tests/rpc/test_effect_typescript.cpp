#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <rfl/Bytestring.hpp>
#include <rfl/Description.hpp>
#include <rfl/Literal.hpp>
#include <rfl/NoOptionals.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Present.hpp>
#include <rfl/Rename.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/UnqualifiedSchemaNames.hpp>
#include <rfl/io/load_string.hpp>
#include <rfl/rpc/effect.hpp>
#include <rfl/rpc/effect_typescript.hpp>
#include <string>
#include <vector>

namespace test_effect_typescript {

using namespace rfl::rpc;

struct Request {
  int frame_id;
  std::optional<rfl::Literal<"low", "high">> quality;
};

struct Frame {
  rfl::Bytestring terrain;
  std::array<double, 2> origin;
};

struct Missing {
  std::string message;
};

using ReadFrame =
    Procedure<"ReadFrame", Request, Frame, Missing, InvalidParams>;
using Status = Procedure<"GetStatus", rfl::Nothing, rfl::Nothing>;
using Watch = StreamProcedure<"frames.watch", rfl::Nothing, Frame, Missing>;
using API = Group<Group<ReadFrame, Status>, Watch>;

TEST(rpc, effect_typescript_contract) {
  const auto result = effect::to_typescript<API, rfl::SnakeCaseToCamelCase>();
  ASSERT_TRUE(result) << result.error().what();
  const auto& ts = *result;
  EXPECT_NE(ts.find(R"(["frameId"]:)"), std::string::npos);
  EXPECT_EQ(ts.find("frame_id"), std::string::npos);
  EXPECT_NE(
      ts.find(
          R"(Schema.optionalKey(Schema.NullOr(Schema.Literals(["low", "high"]))))"),
      std::string::npos);
  EXPECT_NE(ts.find(R"(["terrain"]: Schema.Uint8Array)"), std::string::npos);
  EXPECT_NE(ts.find("Schema.isBetweenLength(2, 2)"), std::string::npos);
  EXPECT_NE(ts.find("codecFor: Schema.toCodecIso"), std::string::npos);
  EXPECT_NE(ts.find(R"(_tag: Schema.Literal("Missing"))"), std::string::npos);
  EXPECT_NE(ts.find(R"(_tag: Schema.Literal("InvalidParams"))"),
            std::string::npos);
  EXPECT_NE(ts.find("error: ReadFrameError"), std::string::npos);
  EXPECT_NE(ts.find("GetStatusSuccess = Schema.Null"), std::string::npos);
  EXPECT_EQ(ts.find("GetStatusPayload"), std::string::npos);
  EXPECT_NE(ts.find(R"(frames$2ewatchRpc = Rpc.make("frames.watch")"),
            std::string::npos);
  EXPECT_NE(ts.find("success: frames$2ewatchChunk,\n  error: "
                    "frames$2ewatchError,\n  stream: true"),
            std::string::npos);
  EXPECT_NE(ts.find("RpcGroup.make(\n  ReadFrameRpc,\n  GetStatusRpc,\n  "
                    "frames$2ewatchRpc,"),
            std::string::npos);
  EXPECT_EQ(ts.find("Schema.Uint8Array"), ts.rfind("Schema.Uint8Array"));
  const auto strict = effect::to_typescript<ReadFrame, rfl::NoOptionals>();
  ASSERT_TRUE(strict);
  EXPECT_NE(strict->find(R"(["quality"]: Schema.NullOr()"), std::string::npos);
}

TEST(rpc, effect_typescript_msgpack_opt_in) {
  const auto plain = effect::to_typescript<API>();
  ASSERT_TRUE(plain);
  EXPECT_EQ(plain->find("msgpackr"), std::string::npos);
  EXPECT_EQ(plain->find("makeMsgPackSerialization"), std::string::npos);
  EXPECT_NE(plain->find("export const msgPackSerialization"),
            std::string::npos);
  const auto binary = effect::to_typescript<API>({.msgpack = true});
  ASSERT_TRUE(binary);
  EXPECT_NE(binary->find(R"(from "msgpackr")"), std::string::npos);
  EXPECT_NE(binary->find("export function makeMsgPackSerialization("),
            std::string::npos);
  EXPECT_NE(binary->find("codecFor: Schema.toCodecIso"), std::string::npos);
}

struct Patch {
  rfl::Omittable<rfl::Bytestring> mask;
  rfl::Present<std::optional<std::string>> label;
};

TEST(rpc, effect_typescript_integrated_schema) {
  using Update = Procedure<"Update", Patch, Frame, Missing>;
  const auto ts = effect::to_typescript<Update, rfl::UnqualifiedSchemaNames>();
  ASSERT_TRUE(ts) << ts.error().what();
  EXPECT_NE(ts->find(R"(["mask"]: Schema.optionalKey(Schema.Uint8Array))"),
            std::string::npos);
  EXPECT_NE(ts->find(R"(["label"]: Schema.NullOr(Schema.String))"),
            std::string::npos);
  EXPECT_NE(ts->find(R"(_tag: Schema.Literal("Missing"))"), std::string::npos);
}

struct Documented {
  rfl::Description<"Display label.", std::optional<std::string>> label;
};

TEST(rpc, effect_typescript_described_optional) {
  using Update = Procedure<"Update", Documented, bool>;
  const auto source = effect::to_typescript<Update>();
  ASSERT_TRUE(source) << source.error().what();
  EXPECT_NE(source->find("/** Display label. */"), std::string::npos);
  EXPECT_NE(source->find("Schema.optionalKey(Schema.NullOr(Schema.String))"
                         ".annotate({ description: \"Display label.\" })"),
            std::string::npos);
}

struct Tile {
  rfl::Rename<"a\"b", std::map<std::string, std::vector<Frame>>> data;
};

TEST(rpc, effect_typescript_wire_names) {
  using A = Procedure<"1.a", Tile, bool>;
  using B = Procedure<"$31$2ea", Tile, bool>;
  const auto ts = effect::to_typescript<Group<A, B>>();
  ASSERT_TRUE(ts);
  EXPECT_NE(ts->find(R"($31$2eaRpc = Rpc.make("1.a")"), std::string::npos);
  EXPECT_NE(ts->find(R"($2431$242eaRpc = Rpc.make("$31$2ea")"),
            std::string::npos);
  EXPECT_NE(ts->find(R"(["a\"b"]: Schema.Record(Schema.String, Schema.Array()"),
            std::string::npos);
}

struct Node {
  std::vector<Node> children;
};

TEST(rpc, effect_typescript_file_and_errors) {
  const auto dir =
      std::filesystem::temp_directory_path() /
      ("rfl-effect-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()));
  ASSERT_TRUE(std::filesystem::create_directory(dir));
  const auto path = (dir / "api.ts").string();
  EXPECT_TRUE(effect::generate_typescript<API>(path));
  const auto expected = effect::to_typescript<API>();
  ASSERT_TRUE(expected);
  using Duplicate = Group<ReadFrame, ReadFrame>;
  const auto duplicate = effect::generate_typescript<Duplicate>(path);
  ASSERT_FALSE(duplicate);
  EXPECT_NE(duplicate.error().what().find("ReadFrame"), std::string::npos);
  using Tree = Procedure<"Tree", Node, bool>;
  const auto recursive = effect::generate_typescript<Tree>(path);
  ASSERT_FALSE(recursive);
  EXPECT_NE(recursive.error().what().find("Recursive"), std::string::npos);
  const auto actual = rfl::io::load_string(path);
  ASSERT_TRUE(actual);
  EXPECT_EQ(*expected, *actual);
  EXPECT_FALSE(effect::generate_typescript<API>(dir.string()));
  std::filesystem::remove_all(dir);
}

}  // namespace test_effect_typescript
