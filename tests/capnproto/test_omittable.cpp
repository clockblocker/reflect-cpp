#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Present.hpp>
#include <rfl/capnproto.hpp>
#include <rfl/schema/make.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_capnproto_omittable {

struct CapnpSimplePatch {
  rfl::Omittable<int> count;
  rfl::Omittable<std::string> label;
};

struct CapnpTriStatePatch {
  int id = 0;
  rfl::Omittable<int> count;
  rfl::Omittable<std::optional<int>> score;
  rfl::Omittable<std::optional<std::string>> nickname;
  rfl::Omittable<rfl::Description<"Optional rank", std::optional<int>>> rank;
  rfl::Omittable<rfl::Omittable<int>> nested;
  rfl::Present<std::optional<int>> requiredNullable;
};

struct CapnpPtrPatch {
  rfl::Omittable<std::unique_ptr<int>> uniq;
  rfl::Omittable<std::shared_ptr<int>> shared;
};

struct CapnpNullableRec {
  int id = 0;
  std::optional<std::string> nickname;
  std::optional<int> score;
};

struct CapnpPartialHolder {
  rfl::Partial<CapnpNullableRec> patch;
};

// SIMP-282: Wrapper-outside-Omittable / Present must apply presence ONCE at
// the owning layer (never double-wrapping Type::Optional under Pol.schemaful).
// Note: Cap'n Proto's IDL parser forbids underscores in field names and
// SnakeCaseToCamelCase intentionally skips explicit rfl::Rename names, so
// Rename wire names use camelCase matching all other tests/capnproto/*.cpp.
struct CapnpWrappedPresencePatch {
  rfl::Rename<"wireCount", rfl::Omittable<int>> count;
  rfl::Description<"desc", rfl::Omittable<int>> label_id;
  rfl::Deprecated<"use v2", "legacy flag", rfl::Omittable<int>> old_flag;
  rfl::Rename<"wireScore", rfl::Omittable<std::optional<int>>> score;
  rfl::Description<"desc score", rfl::Omittable<std::optional<int>>>
      bonus_score;
  rfl::Present<int> required_count{0};
  rfl::Description<"desc req", rfl::Present<int>> described_required{
      rfl::Present<int>(0)};
};

TEST(capnproto, test_omittable_non_nullable) {
  {
    const CapnpSimplePatch omitted_val{};
    write_and_read(omitted_val);
    const auto bytes = rfl::capnproto::write(omitted_val);
    const auto res = rfl::capnproto::read<CapnpSimplePatch>(bytes);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_FALSE(res->count.has_value());
    EXPECT_FALSE(res->label.has_value());
  }
  {
    const CapnpSimplePatch present_val{.count = 42, .label = "ok"};
    write_and_read(present_val);
    const auto bytes = rfl::capnproto::write(present_val);
    const auto res = rfl::capnproto::read<CapnpSimplePatch>(bytes);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_TRUE(res->count.has_value());
    EXPECT_EQ(*res->count, 42);
    ASSERT_TRUE(res->label.has_value());
    EXPECT_EQ(*res->label, "ok");
  }
}

TEST(capnproto, test_omittable_nullable_preserves_three_states) {
  // Schema must emit a 2-level nested union matching ParserOmittable read/write
  // (SIMP-260: Cap'n Proto natively encodes 3-state absent / null / value).
  const auto schema = rfl::capnproto::to_schema<CapnpTriStatePatch>();
  EXPECT_NE(schema.str().find("scoreSome :union"), std::string::npos)
      << schema.str();
  EXPECT_NE(schema.str().find("nicknameSome :union"), std::string::npos)
      << schema.str();

  // Direct Parser::to_schema and codec-free kSchemafulBinaryPolicy both emit
  // nested Type::Optional{Type::Optional{Int32}}.
  std::map<std::string, rfl::parsing::schema::Type> defs;
  const auto direct_t =
      rfl::parsing::Parser<rfl::capnproto::Reader, rfl::capnproto::Writer,
                           rfl::Omittable<std::optional<int>>,
                           rfl::Processors<>>::to_schema(&defs);
  const auto* outer_opt =
      rfl::get_if<rfl::parsing::schema::Type::Optional>(&direct_t.variant_);
  ASSERT_NE(outer_opt, nullptr);
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Optional>(
      outer_opt->type_->variant_));

  const auto cf_def = rfl::schema::make_with_policy<
      rfl::parsing::schema::kSchemafulBinaryPolicy,
      rfl::Omittable<std::optional<int>>>();
  const auto* cf_outer =
      rfl::get_if<rfl::parsing::schema::Type::Optional>(&cf_def.root_.variant_);
  ASSERT_NE(cf_outer, nullptr);
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Optional>(
      cf_outer->type_->variant_));

  // State 1: Omitted (outer disengaged).
  {
    const CapnpTriStatePatch s_omit{
        .id = 1,
        .count = rfl::omitted,
        .score = rfl::omitted,
        .nickname = rfl::omitted,
        .rank = rfl::omitted,
        .nested = rfl::omitted,
        .requiredNullable = std::nullopt,
    };
    write_and_read(s_omit);
    const auto res =
        rfl::capnproto::read<CapnpTriStatePatch>(rfl::capnproto::write(s_omit));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res->id, 1);
    EXPECT_FALSE(res->count.has_value());
    EXPECT_FALSE(res->score.has_value());
    EXPECT_FALSE(res->nickname.has_value());
    EXPECT_FALSE(res->rank.has_value());
    EXPECT_FALSE(res->nested.has_value());
    EXPECT_FALSE(res->requiredNullable->has_value());
  }

  // State 2: Present explicit null / inner omitted (outer engaged, inner empty).
  {
    const CapnpTriStatePatch s_null{
        .id = 2,
        .count = 7,
        .score = std::nullopt,
        .nickname = std::nullopt,
        .rank = rfl::Description<"Optional rank", std::optional<int>>(
            std::nullopt),
        .nested = rfl::Omittable<int>(rfl::omitted),
        .requiredNullable = std::nullopt,
    };
    write_and_read(s_null);
    const auto res =
        rfl::capnproto::read<CapnpTriStatePatch>(rfl::capnproto::write(s_null));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res->id, 2);
    ASSERT_TRUE(res->count.has_value());
    EXPECT_EQ(*res->count, 7);
    ASSERT_TRUE(res->score.has_value());
    EXPECT_FALSE(res->score->has_value());
    ASSERT_TRUE(res->nickname.has_value());
    EXPECT_FALSE(res->nickname->has_value());
    ASSERT_TRUE(res->rank.has_value());
    EXPECT_FALSE(res->rank->value().has_value());
    ASSERT_TRUE(res->nested.has_value());
    EXPECT_FALSE(res->nested->has_value());
    EXPECT_FALSE(res->requiredNullable->has_value());
  }

  // State 3: Present concrete values (outer engaged, inner engaged).
  {
    const CapnpTriStatePatch s_val{
        .id = 3,
        .count = 9,
        .score = 100,
        .nickname = std::string("ada"),
        .rank = rfl::Description<"Optional rank", std::optional<int>>(5),
        .nested = rfl::Omittable<int>(88),
        .requiredNullable = 13,
    };
    write_and_read(s_val);
    const auto res =
        rfl::capnproto::read<CapnpTriStatePatch>(rfl::capnproto::write(s_val));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res->id, 3);
    ASSERT_TRUE(res->count.has_value());
    EXPECT_EQ(*res->count, 9);
    ASSERT_TRUE(res->score.has_value());
    ASSERT_TRUE(res->score->has_value());
    EXPECT_EQ(**res->score, 100);
    ASSERT_TRUE(res->nickname.has_value());
    ASSERT_TRUE(res->nickname->has_value());
    EXPECT_EQ(**res->nickname, "ada");
    ASSERT_TRUE(res->rank.has_value());
    ASSERT_TRUE(res->rank->value().has_value());
    EXPECT_EQ(*res->rank->value(), 5);
    ASSERT_TRUE(res->nested.has_value());
    ASSERT_TRUE(res->nested->has_value());
    EXPECT_EQ(**res->nested, 88);
    ASSERT_TRUE(res->requiredNullable->has_value());
    EXPECT_EQ(**res->requiredNullable, 13);
  }
}

TEST(capnproto, test_omittable_smart_ptrs_and_partial_holder) {
  // Omittable<unique_ptr<int>> and Omittable<shared_ptr<int>> preserve all 3
  // states (omitted / nullptr / value).
  {
    const CapnpPtrPatch p_omit{};
    write_and_read(p_omit);
    const auto res =
        rfl::capnproto::read<CapnpPtrPatch>(rfl::capnproto::write(p_omit));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_FALSE(res->uniq.has_value());
    EXPECT_FALSE(res->shared.has_value());
  }
  {
    const CapnpPtrPatch p_null{
        .uniq = std::unique_ptr<int>(nullptr),
        .shared = std::shared_ptr<int>(nullptr),
    };
    write_and_read(p_null);
    const auto res =
        rfl::capnproto::read<CapnpPtrPatch>(rfl::capnproto::write(p_null));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_TRUE(res->uniq.has_value());
    EXPECT_EQ(*res->uniq, nullptr);
    ASSERT_TRUE(res->shared.has_value());
    EXPECT_EQ(*res->shared, nullptr);
  }
  {
    const CapnpPtrPatch p_val{
        .uniq = std::make_unique<int>(11),
        .shared = std::make_shared<int>(22),
    };
    write_and_read(p_val);
    const auto res =
        rfl::capnproto::read<CapnpPtrPatch>(rfl::capnproto::write(p_val));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_TRUE(res->uniq.has_value());
    ASSERT_NE(*res->uniq, nullptr);
    EXPECT_EQ(**res->uniq, 11);
    ASSERT_TRUE(res->shared.has_value());
    ASSERT_NE(*res->shared, nullptr);
    EXPECT_EQ(**res->shared, 22);
  }

  // rfl::Partial<CapnpNullableRec> nested in a Cap'n Proto struct preserves all
  // 3 states.
  {
    const CapnpPartialHolder h_null{
        .patch = rfl::Partial<CapnpNullableRec>(
            rfl::Omittable<int>(rfl::omitted),
            rfl::Omittable<std::optional<std::string>>(std::nullopt),
            rfl::Omittable<std::optional<int>>(42))};
    write_and_read(h_null);
    const auto res =
        rfl::capnproto::read<CapnpPartialHolder>(rfl::capnproto::write(h_null));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_FALSE(res->patch.get<"id">().has_value());
    ASSERT_TRUE(res->patch.get<"nickname">().has_value());
    EXPECT_FALSE(res->patch.get<"nickname">()->has_value());
    ASSERT_TRUE(res->patch.get<"score">().has_value());
    ASSERT_TRUE(res->patch.get<"score">()->has_value());
    EXPECT_EQ(**res->patch.get<"score">(), 42);
  }
}

TEST(capnproto, test_simp282_wrappers_outside_omittable_and_present) {
  // Codec-free kSchemafulBinaryPolicy must wrap Type::Optional EXACTLY once
  // for Rename / Description / Deprecated around Omittable<int>, and twice
  // (not 3x) for Rename around Omittable<std::optional<int>>.
  {
    const auto def = rfl::schema::make_with_policy<
        rfl::parsing::schema::kSchemafulBinaryPolicy,
        rfl::Rename<"wire_count", rfl::Omittable<int>>>();
    const auto* outer =
        rfl::get_if<rfl::parsing::schema::Type::Optional>(&def.root_.variant_);
    ASSERT_NE(outer, nullptr);
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Int32>(
        outer->type_->variant_));
  }
  {
    const auto def = rfl::schema::make_with_policy<
        rfl::parsing::schema::kSchemafulBinaryPolicy,
        rfl::Description<"desc", rfl::Omittable<int>>>();
    const auto* desc = rfl::get_if<rfl::parsing::schema::Type::Description>(
        &def.root_.variant_);
    ASSERT_NE(desc, nullptr);
    EXPECT_EQ(desc->description_, "desc");
    const auto* outer =
        rfl::get_if<rfl::parsing::schema::Type::Optional>(&desc->type_->variant_);
    ASSERT_NE(outer, nullptr);
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Int32>(
        outer->type_->variant_));
  }
  {
    const auto def = rfl::schema::make_with_policy<
        rfl::parsing::schema::kSchemafulBinaryPolicy,
        rfl::Rename<"wire_score", rfl::Omittable<std::optional<int>>>>();
    const auto* outer =
        rfl::get_if<rfl::parsing::schema::Type::Optional>(&def.root_.variant_);
    ASSERT_NE(outer, nullptr);
    const auto* inner = rfl::get_if<rfl::parsing::schema::Type::Optional>(
        &outer->type_->variant_);
    ASSERT_NE(inner, nullptr);
    EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Int32>(
        inner->type_->variant_));
  }

  // Live Cap'n Proto schema must emit 1-level unions for wrapped Omittable<int>,
  // 2-level nested unions for wrapped Omittable<std::optional<int>>, and plain
  // Int32 fields for Present<int> / Description<..., Present<int>>.
  const auto schema = rfl::capnproto::to_schema<CapnpWrappedPresencePatch>();
  const std::string& s = schema.str();
  EXPECT_NE(s.find("wireCountSome @"), std::string::npos) << s;
  EXPECT_EQ(s.find("wireCountSome :union"), std::string::npos) << s;
  EXPECT_NE(s.find("labelIdSome @"), std::string::npos) << s;
  EXPECT_EQ(s.find("labelIdSome :union"), std::string::npos) << s;
  EXPECT_NE(s.find("oldFlagSome @"), std::string::npos) << s;
  EXPECT_EQ(s.find("oldFlagSome :union"), std::string::npos) << s;
  EXPECT_NE(s.find("wireScoreSome :union"), std::string::npos) << s;
  EXPECT_NE(s.find("bonusScoreSome :union"), std::string::npos) << s;
  EXPECT_NE(s.find("requiredCount @"), std::string::npos) << s;
  EXPECT_EQ(s.find("requiredCount :union"), std::string::npos) << s;
  EXPECT_NE(s.find("describedRequired @"), std::string::npos) << s;
  EXPECT_EQ(s.find("describedRequired :union"), std::string::npos) << s;

  // State 1: All Omittable fields omitted, Present fields populated.
  {
    const CapnpWrappedPresencePatch s_omit{
        .count = rfl::Omittable<int>(rfl::omitted),
        .label_id = rfl::Omittable<int>(rfl::omitted),
        .old_flag = rfl::Omittable<int>(rfl::omitted),
        .score = rfl::Omittable<std::optional<int>>(rfl::omitted),
        .bonus_score = rfl::Omittable<std::optional<int>>(rfl::omitted),
        .required_count = rfl::Present<int>(10),
        .described_required = rfl::Present<int>(20),
    };
    write_and_read(s_omit);
    const auto res = rfl::capnproto::read<CapnpWrappedPresencePatch>(
        rfl::capnproto::write(s_omit));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_FALSE(res->count.value().has_value());
    EXPECT_FALSE(res->label_id.value().has_value());
    EXPECT_FALSE(res->old_flag.value().has_value());
    EXPECT_FALSE(res->score.value().has_value());
    EXPECT_FALSE(res->bonus_score.value().has_value());
    EXPECT_EQ(res->required_count.value(), 10);
    EXPECT_EQ(res->described_required.value().value(), 20);
  }

  // State 2: Non-nullable Omittable engaged, nullable Omittable explicit null.
  {
    const CapnpWrappedPresencePatch s_null{
        .count = rfl::Omittable<int>(7),
        .label_id = rfl::Omittable<int>(8),
        .old_flag = rfl::Omittable<int>(9),
        .score = rfl::Omittable<std::optional<int>>(std::nullopt),
        .bonus_score = rfl::Omittable<std::optional<int>>(std::nullopt),
        .required_count = rfl::Present<int>(11),
        .described_required = rfl::Present<int>(21),
    };
    write_and_read(s_null);
    const auto res = rfl::capnproto::read<CapnpWrappedPresencePatch>(
        rfl::capnproto::write(s_null));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_TRUE(res->count.value().has_value());
    EXPECT_EQ(*res->count.value(), 7);
    ASSERT_TRUE(res->label_id.value().has_value());
    EXPECT_EQ(*res->label_id.value(), 8);
    ASSERT_TRUE(res->old_flag.value().has_value());
    EXPECT_EQ(*res->old_flag.value(), 9);
    ASSERT_TRUE(res->score.value().has_value());
    EXPECT_FALSE(res->score.value()->has_value());
    ASSERT_TRUE(res->bonus_score.value().has_value());
    EXPECT_FALSE(res->bonus_score.value()->has_value());
    EXPECT_EQ(res->required_count.value(), 11);
    EXPECT_EQ(res->described_required.value().value(), 21);
  }

  // State 3: All fields populated with concrete values.
  {
    const CapnpWrappedPresencePatch s_val{
        .count = rfl::Omittable<int>(42),
        .label_id = rfl::Omittable<int>(43),
        .old_flag = rfl::Omittable<int>(44),
        .score = rfl::Omittable<std::optional<int>>(100),
        .bonus_score = rfl::Omittable<std::optional<int>>(200),
        .required_count = rfl::Present<int>(12),
        .described_required = rfl::Present<int>(22),
    };
    write_and_read(s_val);
    const auto res = rfl::capnproto::read<CapnpWrappedPresencePatch>(
        rfl::capnproto::write(s_val));
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_TRUE(res->count.value().has_value());
    EXPECT_EQ(*res->count.value(), 42);
    ASSERT_TRUE(res->label_id.value().has_value());
    EXPECT_EQ(*res->label_id.value(), 43);
    ASSERT_TRUE(res->old_flag.value().has_value());
    EXPECT_EQ(*res->old_flag.value(), 44);
    ASSERT_TRUE(res->score.value().has_value());
    ASSERT_TRUE(res->score.value()->has_value());
    EXPECT_EQ(**res->score.value(), 100);
    ASSERT_TRUE(res->bonus_score.value().has_value());
    ASSERT_TRUE(res->bonus_score.value()->has_value());
    EXPECT_EQ(**res->bonus_score.value(), 200);
    EXPECT_EQ(res->required_count.value(), 12);
    EXPECT_EQ(res->described_required.value().value(), 22);
  }
}

}  // namespace test_capnproto_omittable
