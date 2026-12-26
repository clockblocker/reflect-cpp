#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/schema/make.hpp>
#include <string>
#include <version>

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
#include <expected>
#endif

namespace test_legacy_result_expected_schema {

struct Payload {
  int x;
  std::string name;
};

TEST(generic, test_legacy_result_wire_and_schema_no_422) {
  // Legacy Queue Result<T> wire format: untagged success payload, {"error":"..."} on failure.
  const rfl::Result<Payload> ok = Payload{.x = 7, .name = "ok"};
  const auto ok_json = rfl::json::write(ok);
  EXPECT_EQ(ok_json, R"({"x":7,"name":"ok"})");
  EXPECT_EQ(ok_json.find("\"tag\""), std::string::npos);

  const auto ok_back = rfl::json::read<rfl::Result<Payload>>(ok_json);
  ASSERT_TRUE(ok_back.has_value());
  ASSERT_TRUE(ok_back->has_value());
  EXPECT_EQ(ok_back->value().x, 7);
  EXPECT_EQ(ok_back->value().name, "ok");

  const rfl::Result<Payload> err = rfl::error("legacy-boom");
  const auto err_json = rfl::json::write(err);
  EXPECT_EQ(err_json, R"({"error":"legacy-boom"})");
  EXPECT_EQ(err_json.find("\"tag\""), std::string::npos);

  const auto err_back = rfl::json::read<rfl::Result<Payload>>(err_json);
  ASSERT_TRUE(err_back.has_value());
  ASSERT_FALSE(err_back->has_value());
  EXPECT_EQ(err_back->error().what(), "legacy-boom");

  // Legacy Queue ParserResult::to_schema delegates directly to T (never tagged oneOf).
  const auto res_schema = rfl::json::to_schema<rfl::Result<Payload>>();
  const auto t_schema = rfl::json::to_schema<Payload>();
  EXPECT_EQ(res_schema, t_schema);
  EXPECT_EQ(res_schema.find("Success"), std::string::npos);
  EXPECT_EQ(res_schema.find("Failure"), std::string::npos);

  const auto direct_res_schema = rfl::schema::make<rfl::Result<int>>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Int32>(
      direct_res_schema.root_.variant_));
}

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
TEST(generic, test_legacy_std_expected_wire_and_schema_no_422) {
  using Exp = std::expected<Payload, std::string>;
  using LegacyVariant =
      rfl::Variant<Payload, rfl::NamedTuple<rfl::Field<"error", std::string>>>;

  // Legacy Queue std::expected wire format: untagged success payload, {"error":...} on failure.
  const Exp ok = Payload{.x = 9, .name = "exp"};
  const auto ok_json = rfl::json::write(ok);
  EXPECT_EQ(ok_json, R"({"x":9,"name":"exp"})");
  EXPECT_EQ(ok_json.find("\"tag\""), std::string::npos);

  const auto ok_back = rfl::json::read<Exp>(ok_json);
  ASSERT_TRUE(ok_back.has_value());
  ASSERT_TRUE(ok_back->has_value());
  EXPECT_EQ(ok_back->value().x, 9);
  EXPECT_EQ(ok_back->value().name, "exp");

  const Exp err = std::unexpected(std::string("exp-fail"));
  const auto err_json = rfl::json::write(err);
  EXPECT_EQ(err_json, R"({"error":"exp-fail"})");

  const auto err_back = rfl::json::read<Exp>(err_json);
  ASSERT_TRUE(err_back.has_value());
  ASSERT_FALSE(err_back->has_value());
  EXPECT_EQ(err_back->error(), "exp-fail");

  // Legacy Queue ParserExpected::to_schema delegates to Variant<T, NamedTuple<Field<"error", E>>>.
  const auto exp_schema = rfl::json::to_schema<Exp>();
  const auto var_schema = rfl::json::to_schema<LegacyVariant>();
  EXPECT_EQ(exp_schema, var_schema);
  EXPECT_EQ(exp_schema.find("Success"), std::string::npos);
  EXPECT_EQ(exp_schema.find("Failure"), std::string::npos);

  const auto direct_exp_schema = rfl::schema::make<Exp>();
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::AnyOf>(
      direct_exp_schema.root_.variant_));
}
#endif

}  // namespace test_legacy_result_expected_schema
