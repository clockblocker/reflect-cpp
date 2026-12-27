#include <gtest/gtest.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>

namespace test_dto_partial_required {

struct Volume {
  int percent;
  bool muted;
  int hidden;
};

struct NullableSettings {
  bool muted;
  std::optional<std::string> nickname;
  rfl::DefaultVal<int> retries = 3;
};

struct ValidatedVolume {
  rfl::Validator<int, rfl::Minimum<0>, rfl::Maximum<100>> percent;
  rfl::Description<"Audio mute flag", bool> muted;
  rfl::Description<"Optional custom label", std::optional<std::string>> label;
};

struct DirectPatchStruct {
  rfl::Omittable<bool> muted;
  rfl::Omittable<std::optional<std::string>> nickname;
  rfl::Present<std::optional<int>> explicit_nullable;
};

TEST(json, test_partial_non_nullable_rejects_null_and_omits_from_schema) {
  using Selected = rfl::Pick<Volume, "percent", "muted">;
  using Patch = rfl::Partial<Selected>;

  // Idempotence and exact roundtrip with Required on non-nullable types.
  static_assert(std::is_same_v<rfl::Partial<Patch>, Patch>);
  static_assert(std::is_same_v<rfl::Required<Patch>, Selected>);
  static_assert(std::is_same_v<rfl::Required<Selected>, Selected>);

  // Omission accepted and serialized back as {}.
  const auto empty = rfl::json::read<Patch>("{}");
  ASSERT_TRUE(empty.has_value()) << empty.error().what();
  EXPECT_FALSE(empty->get<"percent">().has_value());
  EXPECT_FALSE(empty->get<"muted">().has_value());
  EXPECT_EQ(empty->get<"muted">(), rfl::omitted);
  EXPECT_EQ(rfl::json::write(*empty), "{}");

  // Concrete values accepted and roundtripped.
  const auto one = rfl::json::read<Patch>(R"({"muted":false})");
  ASSERT_TRUE(one.has_value()) << one.error().what();
  EXPECT_FALSE(one->get<"percent">().has_value());
  ASSERT_TRUE(one->get<"muted">().has_value());
  EXPECT_EQ(*one->get<"muted">(), false);
  EXPECT_EQ(rfl::json::write(*one), R"({"muted":false})");

  // Explicit null MUST be rejected on non-nullable source fields!
  EXPECT_FALSE(rfl::json::read<Patch>(R"({"muted":null})").has_value());
  EXPECT_FALSE(
      rfl::json::read<Patch>(R"({"muted":null,"percent":20})").has_value());
  EXPECT_FALSE(rfl::json::read<Patch>(R"({"percent":null})").has_value());

  // JSON Schema: properties are strict {"type":"boolean"} / {"type":"integer"}
  // (NO "type":"null") and required is [].
  const std::string schema = rfl::json::to_schema<Patch>();
  EXPECT_NE(schema.find(R"("muted":{"type":"boolean"})"), std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("percent":{"type":"integer"})"), std::string::npos)
      << schema;
  EXPECT_EQ(schema.find(R"("type":"null")"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("required":[])"), std::string::npos) << schema;

  // Under rfl::NoOptionals, Patch requires both keys at runtime AND in schema.
  EXPECT_FALSE((rfl::json::read<Patch, rfl::NoOptionals>("{}").has_value()));
  EXPECT_FALSE((rfl::json::read<Patch, rfl::NoOptionals>(R"({"muted":false})")
                    .has_value()));
  EXPECT_FALSE((rfl::json::read<Patch, rfl::NoOptionals>(
                    R"({"percent":20,"muted":null})")
                    .has_value()));
  EXPECT_TRUE((rfl::json::read<Patch, rfl::NoOptionals>(
                   R"({"percent":20,"muted":false})")
                   .has_value()));
  const std::string no_opt_schema =
      rfl::json::to_schema<Patch, rfl::NoOptionals>();
  EXPECT_NE(no_opt_schema.find(R"("required":["percent","muted"])"),
            std::string::npos)
      << no_opt_schema;
}

TEST(json, test_partial_and_required_preserve_tri_state_nullability) {
  using PatchSettings = rfl::Partial<NullableSettings>;
  using StrictSettings = rfl::Required<NullableSettings>;

  // Algebra: Required<Partial<T>> == Required<T>, Partial<Required<T>> ==
  // Partial<T>, Required<Required<T>> == Required<T>.
  static_assert(std::is_same_v<rfl::Required<PatchSettings>, StrictSettings>);
  static_assert(std::is_same_v<rfl::Partial<StrictSettings>, PatchSettings>);
  static_assert(std::is_same_v<rfl::Required<StrictSettings>, StrictSettings>);

  // Tri-state PATCH on nullable `nickname` (`Omittable<std::optional<string>>`):
  // 1) Omitted -> absent, roundtrips to {}
  const auto s_omit = rfl::json::read<PatchSettings>("{}");
  ASSERT_TRUE(s_omit.has_value()) << s_omit.error().what();
  EXPECT_FALSE(s_omit->get<"nickname">().has_value());
  EXPECT_FALSE(s_omit->get<"retries">().has_value());
  EXPECT_EQ(rfl::json::write(*s_omit), "{}");

  // 2) Explicit null -> PRESENT with std::nullopt, roundtrips to {"nickname":null}!
  const auto s_null = rfl::json::read<PatchSettings>(R"({"nickname":null})");
  ASSERT_TRUE(s_null.has_value()) << s_null.error().what();
  ASSERT_TRUE(s_null->get<"nickname">().has_value());
  EXPECT_FALSE(s_null->get<"nickname">()->has_value());
  EXPECT_EQ(rfl::json::write(*s_null), R"({"nickname":null})");

  // 3) Concrete string -> PRESENT with value
  const auto s_val = rfl::json::read<PatchSettings>(R"({"nickname":"ada"})");
  ASSERT_TRUE(s_val.has_value()) << s_val.error().what();
  ASSERT_TRUE(s_val->get<"nickname">().has_value());
  EXPECT_EQ(*s_val->get<"nickname">(), "ada");
  EXPECT_EQ(rfl::json::write(*s_val), R"({"nickname":"ada"})");

  // 4) Non-nullable fields (`muted`, unwrapped `retries`) still reject null!
  EXPECT_FALSE(
      rfl::json::read<PatchSettings>(R"({"muted":null})").has_value());
  EXPECT_FALSE(
      rfl::json::read<PatchSettings>(R"({"retries":null})").has_value());

  // Schema of PatchSettings: muted/retries non-null, nickname nullable, none required.
  const std::string patch_schema = rfl::json::to_schema<PatchSettings>();
  EXPECT_NE(patch_schema.find(R"("muted":{"type":"boolean"})"),
            std::string::npos)
      << patch_schema;
  EXPECT_NE(patch_schema.find(R"("retries":{"type":"integer"})"),
            std::string::npos)
      << patch_schema;
  EXPECT_NE(patch_schema.find(
                R"("nickname":{"anyOf":[{"type":"string"},{"type":"null"}]})"),
            std::string::npos)
      << patch_schema;
  EXPECT_NE(patch_schema.find(R"("required":[])"), std::string::npos)
      << patch_schema;

  // StrictSettings (Required<NullableSettings>):
  // - Missing `nickname` OR missing `retries` (DefaultVal stripped!) -> REJECTED!
  EXPECT_FALSE(
      rfl::json::read<StrictSettings>(R"({"muted":false,"retries":1})")
          .has_value());
  EXPECT_FALSE(
      rfl::json::read<StrictSettings>(R"({"muted":false,"nickname":null})")
          .has_value());
  // - Present `"nickname": null` -> ACCEPTED and preserved on roundtrip!
  const auto strict_null = rfl::json::read<StrictSettings>(
      R"({"muted":false,"nickname":null,"retries":5})");
  ASSERT_TRUE(strict_null.has_value()) << strict_null.error().what();
  EXPECT_EQ(strict_null->get<"muted">(), false);
  EXPECT_FALSE(strict_null->get<"nickname">()->has_value());
  EXPECT_EQ(strict_null->get<"retries">(), 5);
  EXPECT_EQ(rfl::json::write(*strict_null),
            R"({"muted":false,"nickname":null,"retries":5})");

  // Schema of StrictSettings: ALL THREE keys in `required`, AND `nickname`
  // keeps its nullable `anyOf: [string, null]`.
  const std::string strict_schema = rfl::json::to_schema<StrictSettings>();
  EXPECT_NE(strict_schema.find(
                R"("nickname":{"anyOf":[{"type":"string"},{"type":"null"}]})"),
            std::string::npos)
      << strict_schema;
  EXPECT_NE(strict_schema.find(R"("required":["muted","nickname","retries"])"),
            std::string::npos)
      << strict_schema;
}

TEST(json, test_partial_required_with_validators_and_descriptions) {
  using PartialValidated = rfl::Partial<ValidatedVolume>;
  using RequiredValidated = rfl::Required<PartialValidated>;

  // Validator enforced when present, skipped when omitted, rejects null.
  EXPECT_TRUE(rfl::json::read<PartialValidated>("{}").has_value());
  EXPECT_TRUE(
      rfl::json::read<PartialValidated>(R"({"percent":42})").has_value());
  EXPECT_FALSE(
      rfl::json::read<PartialValidated>(R"({"percent":150})").has_value());
  EXPECT_FALSE(
      rfl::json::read<PartialValidated>(R"({"percent":null})").has_value());
  EXPECT_FALSE(
      rfl::json::read<PartialValidated>(R"({"muted":null})").has_value());
  EXPECT_TRUE(
      rfl::json::read<PartialValidated>(R"({"label":null})").has_value());

  const std::string p_schema = rfl::json::to_schema<PartialValidated>();
  EXPECT_NE(p_schema.find(R"("description":"Audio mute flag")"),
            std::string::npos)
      << p_schema;
  EXPECT_NE(p_schema.find(R"("maximum":100)"), std::string::npos) << p_schema;
  EXPECT_NE(p_schema.find(R"("required":[])"), std::string::npos) << p_schema;

  // Required restores all 3 required keys while keeping descriptions + nullability.
  const std::string r_schema = rfl::json::to_schema<RequiredValidated>();
  EXPECT_NE(r_schema.find(R"("description":"Optional custom label")"),
            std::string::npos)
      << r_schema;
  EXPECT_NE(r_schema.find(R"("required":["percent","muted","label"])"),
            std::string::npos)
      << r_schema;
  EXPECT_FALSE(
      rfl::json::read<RequiredValidated>(R"({"percent":10,"muted":false})")
          .has_value());
  EXPECT_TRUE(rfl::json::read<RequiredValidated>(
                  R"({"percent":10,"muted":false,"label":null})")
                  .has_value());
}

TEST(json, test_direct_json_struct_with_omittable_and_present) {
  // Exercises the zero-DOM DirectJsonReader / DirectJsonWriter / DirectJsonDiag
  // fast paths directly on plain aggregate structs!
  const auto p1 =
      rfl::json::read<DirectPatchStruct>(R"({"explicit_nullable":null})");
  ASSERT_TRUE(p1.has_value()) << p1.error().what();
  EXPECT_FALSE(p1->muted.has_value());
  EXPECT_FALSE(p1->nickname.has_value());
  EXPECT_FALSE(p1->explicit_nullable->has_value());
  EXPECT_EQ(rfl::json::write(*p1), R"({"explicit_nullable":null})");

  // Missing Present field rejected even though inner std::optional<int> is nullable.
  EXPECT_FALSE(rfl::json::read<DirectPatchStruct>("{}").has_value());

  // Null rejected on DirectJson Omittable<bool>.
  const auto bad = rfl::json::read<DirectPatchStruct>(
      R"({"muted":null,"explicit_nullable":null})");
  EXPECT_FALSE(bad.has_value());

  // Explicit null preserved on DirectJson Omittable<std::optional<std::string>>.
  const auto p2 = rfl::json::read<DirectPatchStruct>(
      R"({"muted":true,"nickname":null,"explicit_nullable":42})");
  ASSERT_TRUE(p2.has_value()) << p2.error().what();
  ASSERT_TRUE(p2->muted.has_value());
  EXPECT_EQ(*p2->muted, true);
  ASSERT_TRUE(p2->nickname.has_value());
  EXPECT_FALSE(p2->nickname->has_value());
  EXPECT_EQ(*p2->explicit_nullable, 42);
  EXPECT_EQ(rfl::json::write(*p2),
            R"({"muted":true,"nickname":null,"explicit_nullable":42})");

  // Unambiguous C++ construction of all 3 states using rfl::omitted vs std::nullopt.
  DirectPatchStruct manual{
      .muted = rfl::omitted,
      .nickname = std::nullopt,  // PRESENT null!
      .explicit_nullable = std::nullopt,
  };
  EXPECT_FALSE(manual.muted.has_value());
  EXPECT_TRUE(manual.nickname.has_value());
  EXPECT_FALSE(manual.nickname->has_value());
  EXPECT_EQ(rfl::json::write(manual),
            R"({"nickname":null,"explicit_nullable":null})");
}

}  // namespace test_dto_partial_required
