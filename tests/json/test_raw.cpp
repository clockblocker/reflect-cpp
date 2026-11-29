#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "write_and_read.hpp"

namespace test_raw {

struct Envelope {
  std::string type;
  rfl::json::Raw payload;
};

struct OptionalEnvelope {
  int id;
  std::optional<rfl::json::Raw> payload;
};

TEST(json, test_raw_factories_and_accessors) {
  const rfl::json::Raw def;
  EXPECT_EQ(def.str(), "null");
  EXPECT_EQ(def.value(), "null");
  EXPECT_EQ(def.get(), "null");
  EXPECT_EQ(*def, "null");
  EXPECT_EQ(def(), "null");
  EXPECT_STREQ(def.c_str(), "null");

  // Unchecked string constructors must remain private; callers go through
  // from_string() (validated) or from_trusted_string() (explicit opt-in).
  static_assert(!std::is_constructible_v<rfl::json::Raw, std::string>);
  static_assert(!std::is_constructible_v<rfl::json::Raw, std::string_view>);
  static_assert(!std::is_constructible_v<rfl::json::Raw, const char*>);

  const auto from_cstr = rfl::json::Raw::from_trusted_string(R"({"a":1})");
  const auto from_sv =
      rfl::json::Raw::from_trusted_string(std::string_view{R"({"a":1})"});
  const auto from_str =
      rfl::json::Raw::from_trusted_string(std::string{R"({"a":1})"});
  EXPECT_EQ(from_cstr, from_sv);
  EXPECT_EQ(from_sv, from_str);
  EXPECT_NE(from_cstr, def);

  const auto empty_raw = rfl::json::Raw::from_trusted_string("");
  EXPECT_EQ(empty_raw.str(), "null");
  EXPECT_EQ(empty_raw, def);
  EXPECT_EQ(rfl::json::write(empty_raw), "null");
  EXPECT_EQ(rfl::json::write(def), "null");
  EXPECT_EQ(rfl::json::write(std::vector<rfl::json::Raw>{empty_raw, def}),
            "[null,null]");
  EXPECT_EQ(rfl::json::write(Envelope{.type = "empty", .payload = empty_raw}),
            R"({"type":"empty","payload":null})");

  // Validating factory enforces strict RFC 8259 JSON and preserves valid JSON verbatim.
  const auto valid = rfl::json::Raw::from_string(R"({ "k" : [1, 2] })");
  ASSERT_TRUE(valid.has_value());
  EXPECT_EQ(valid->str(), R"({ "k" : [1, 2] })");
  for (const std::string_view bad_input :
       {std::string_view{""}, std::string_view{"{not json"},
        std::string_view{"1 2"}, std::string_view{"123 garbage"},
        std::string_view{"// comment\n1"}, std::string_view{"/* comment */1"},
        std::string_view{"\xEF\xBB\xBF{}"}, std::string_view{"[1,2,]"},
        std::string_view{"{a:'b'}"}, std::string_view{"NaN"},
        std::string_view{"Infinity"}}) {
    EXPECT_FALSE(rfl::json::Raw::from_string(bad_input).has_value())
        << "Expected rejection for: " << bad_input;
  }

  // Moved-from Raw::to_generic() degrades gracefully to null Generic.
  auto movable =
      rfl::json::Raw::from_string(
          R"({"long_key_to_avoid_small_string_optimization":1234567890})")
          .value();
  auto moved_to = std::move(movable);
  EXPECT_EQ(moved_to.get(),
            R"({"long_key_to_avoid_small_string_optimization":1234567890})");
  const auto moved_from_generic = movable.to_generic();
  ASSERT_TRUE(moved_from_generic.has_value());
  EXPECT_TRUE(moved_from_generic->is_null());
}

TEST(json, test_raw_root_values) {
  for (const char* sample :
       {R"({"a":1,"b":[true,false,null,"hi"]})", R"([1,2,3])", R"("hello")",
        "42", "3.5", "true", "false", "null"}) {
    write_and_read(rfl::json::Raw::from_string(sample).value(), sample);
  }
  const auto bad =
      rfl::json::Raw::from_json_obj(rfl::json::Reader::YYJSONInputVar{});
  EXPECT_FALSE(bad.has_value());

  // Non-standard NaN rejected by yyjson_val_write_opts with descriptive message.
  const auto nan_read =
      rfl::json::read<rfl::json::Raw>("NaN", YYJSON_READ_ALLOW_INF_AND_NAN);
  EXPECT_FALSE(nan_read.has_value());
  EXPECT_NE(nan_read.error().what().find("Could not serialize JSON value"),
            std::string::npos);
}

TEST(json, test_raw_struct_field) {
  const Envelope env{
      .type = "event",
      .payload =
          rfl::json::Raw::from_string(R"({"nested":{"k":[1,"two",true,null]}})")
              .value()};
  write_and_read(
      env,
      R"({"type":"event","payload":{"nested":{"k":[1,"two",true,null]}}})");

  const auto null_field =
      rfl::json::read<Envelope>(R"({"type":"nil","payload":null})");
  ASSERT_TRUE(null_field.has_value());
  EXPECT_EQ(null_field->payload, rfl::json::Raw::from_string("null").value());

  const auto missing = rfl::json::read<Envelope>(R"({"type":"missing"})");
  EXPECT_FALSE(missing.has_value());
}

TEST(json, test_raw_optional_field) {
  const auto missing = rfl::json::read<OptionalEnvelope>(R"({"id":1})");
  ASSERT_TRUE(missing.has_value());
  EXPECT_FALSE(missing->payload.has_value());
  EXPECT_EQ(rfl::json::write(*missing), R"({"id":1})");

  const auto explicit_null =
      rfl::json::read<OptionalEnvelope>(R"({"id":2,"payload":null})");
  ASSERT_TRUE(explicit_null.has_value());
  EXPECT_FALSE(explicit_null->payload.has_value());

  const auto present =
      rfl::json::read<OptionalEnvelope>(R"({"id":3,"payload":{"x":[1,2]}})");
  ASSERT_TRUE(present.has_value());
  ASSERT_TRUE(present->payload.has_value());
  EXPECT_EQ(*present->payload,
            rfl::json::Raw::from_string(R"({"x":[1,2]})").value());
  EXPECT_EQ(rfl::json::write(*present), R"({"id":3,"payload":{"x":[1,2]}})");
}

TEST(json, test_raw_containers) {
  const std::vector<rfl::json::Raw> vec{
      rfl::json::Raw::from_string("1").value(),
      rfl::json::Raw::from_string(R"("two")").value(),
      rfl::json::Raw::from_string(R"({"three":3})").value(),
      rfl::json::Raw::from_string("[4,5]").value(),
      rfl::json::Raw::from_string("true").value(),
      rfl::json::Raw::from_string("null").value(),
  };
  write_and_read(vec, R"([1,"two",{"three":3},[4,5],true,null])");

  const std::map<std::string, rfl::json::Raw> mp{
      {"a", rfl::json::Raw::from_string("123").value()},
      {"b", rfl::json::Raw::from_string(R"({"nested":true})").value()},
      {"c", rfl::json::Raw::from_string(R"(["x","y"])").value()},
  };
  write_and_read(mp, R"({"a":123,"b":{"nested":true},"c":["x","y"]})");
}

TEST(json, test_raw_passthrough_and_pretty) {
  // Non-canonical whitespace and key order must pass through untouched on write.
  const std::string unformatted = R"({  "z" : 2, "a" : [ 1, 2 ] })";
  const Envelope env{
      .type = "pass",
      .payload = rfl::json::Raw::from_string(unformatted).value()};
  EXPECT_EQ(rfl::json::write(env),
            R"({"type":"pass","payload":)" + unformatted + "}");
  EXPECT_EQ(
      rfl::json::write(rfl::json::Raw::from_string(unformatted).value()),
      unformatted);

  const auto pretty_out = rfl::json::write(env, rfl::json::pretty);
  EXPECT_NE(pretty_out.find('\n'), std::string::npos);
  EXPECT_NE(pretty_out.find(unformatted), std::string::npos);

  const auto reparsed = rfl::json::read<Envelope>(pretty_out);
  ASSERT_TRUE(reparsed.has_value());
  EXPECT_EQ(reparsed->type, "pass");
  EXPECT_EQ(reparsed->payload,
            rfl::json::Raw::from_string(R"({"z":2,"a":[1,2]})").value());
}

struct DefaultValEnvelope {
  int id = 0;
  rfl::DefaultVal<rfl::json::Raw> payload =
      rfl::json::Raw::from_trusted_string(R"({"a":1})");
};

TEST(json, test_raw_default_val_and_schema) {
  const auto defaulted = rfl::json::read<DefaultValEnvelope>(R"({"id":7})");
  ASSERT_TRUE(defaulted.has_value());
  EXPECT_EQ(defaulted->id, 7);
  EXPECT_EQ(defaulted->payload.value(),
            rfl::json::Raw::from_string(R"({"a":1})").value());

  const auto schema = rfl::json::to_schema<DefaultValEnvelope>();
  EXPECT_NE(schema.find(R"("default":{"a":1})"), std::string::npos);
  EXPECT_NE(schema.find(R"("required":["id"])"), std::string::npos);

  const auto gen = rfl::to_generic(*defaulted);
  const auto round_tripped = rfl::from_generic<DefaultValEnvelope>(gen);
  ASSERT_TRUE(round_tripped.has_value());
  EXPECT_EQ(round_tripped->payload.value(),
            rfl::json::Raw::from_string(R"({"a":1})").value());
}

TEST(json, test_raw_to_schema) {
  const auto schema = rfl::json::to_schema<OptionalEnvelope>();
  EXPECT_NE(schema.find("rfl__Generic"), std::string::npos);
  EXPECT_NE(schema.find(R"("required":["id"])"), std::string::npos);

  const auto req_schema = rfl::json::to_schema<Envelope>();
  EXPECT_NE(req_schema.find("rfl__Generic"), std::string::npos);
  EXPECT_NE(req_schema.find(R"("required":["type","payload"])"),
            std::string::npos);
}

TEST(json, test_raw_bignum_and_nested_reparse) {
  // With YYJSON_READ_BIGNUM_AS_RAW, integers wider than 64 bits survive verbatim.
  const std::string big = "1234567890123456789012345678901234567890";
  const auto big_env = rfl::json::read<Envelope>(
      R"({"type":"bignum","payload":{"amount":)" + big + "}}",
      YYJSON_READ_BIGNUM_AS_RAW);
  ASSERT_TRUE(big_env.has_value());
  EXPECT_EQ(big_env->payload.str(), R"({"amount":)" + big + "}");

  // Nested Raw inside a Raw payload can be re-parsed into a typed struct.
  const auto outer = rfl::json::read<Envelope>(
      R"({"type":"outer","payload":{"type":"inner","payload":[1,2,3]}})");
  ASSERT_TRUE(outer.has_value());
  const auto inner = rfl::json::read<Envelope>(outer->payload.str());
  ASSERT_TRUE(inner.has_value());
  EXPECT_EQ(inner->type, "inner");
  EXPECT_EQ(inner->payload.str(), "[1,2,3]");
}

}  // namespace test_raw
