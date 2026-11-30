#include <gtest/gtest.h>

#include <cstddef>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/ParserTaggedUnion.hpp>
#include <rfl/parsing/schemaful/VariantReader.hpp>
#include <string>
#include <variant>
#include <vector>

namespace test_variant_dispatch {

using Path = std::vector<rfl::ErrorDetail::PathSegment>;

struct Alt0 { int v0; };
struct Alt1 { int v1; };
struct Alt2 { int v2; };
struct Alt3 { int v3; };
struct Alt4 { int v4; };
struct Alt5 {
  rfl::Validator<int, rfl::Minimum<0>> positive;
};
struct Alt6 { int v6; };
struct Alt7 { int v7; };
struct Alt8 { int v8; };
struct Alt9 { int v9; };
struct Alt10 { int v10; };
struct Alt11 { int v11; };
struct Alt12 {
  rfl::Literal<"multi_a", "MultiA", "ma"> kind;
  int v12;
};
struct Alt13 { int v13; };
struct Alt14 { int v14; };
struct Alt15 { int v15; };
struct Alt16 { int v16; };
struct Alt17 { int v17; };
struct Alt18 {
  rfl::Literal<"multi_b", "MultiB"> kind;
  int v18;
};
struct Alt19 { int v19; };
struct Alt20 { int v20; };
struct Alt21 { int v21; };
struct Alt22 { int v22; };
struct Alt23 { int v23; };

// Compile-time duplicate detection on TaggedUnionTagLookup.
static_assert(
    !rfl::parsing::TaggedUnionTagLookup<rfl::Literal<"a", "b">,
                                        rfl::Literal<"c">>::has_duplicates());
static_assert(
    rfl::parsing::TaggedUnionTagLookup<rfl::Literal<"a", "b">,
                                       rfl::Literal<"b", "c">>::has_duplicates());
static_assert(
    rfl::parsing::TaggedUnionTagLookup<rfl::Literal<"a", "a">>::has_duplicates());
static_assert(!rfl::parsing::TaggedUnionTagLookup<>::has_duplicates());

using TU24 = rfl::TaggedUnion<
    "kind", Alt0, Alt1, Alt2, Alt3, Alt4, Alt5, Alt6, Alt7, Alt8, Alt9, Alt10,
    Alt11, Alt12, Alt13, Alt14, Alt15, Alt16, Alt17, Alt18, Alt19, Alt20, Alt21,
    Alt22, Alt23>;

TEST(json, test_tagged_union_wide_24_alternatives) {
  // First alternative
  {
    const auto res = rfl::json::read<TU24>(R"({"kind":"Alt0","v0":100})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().variant().index(), 0);
    EXPECT_EQ(rfl::get<Alt0>(res.value().variant()).v0, 100);
    EXPECT_EQ(rfl::json::write(res.value()), R"({"kind":"Alt0","v0":100})");
  }

  // Middle alternative with multi-value rfl::Literal discriminator (all 3 tags)
  for (const char* alias : {"multi_a", "MultiA", "ma"}) {
    const std::string input =
        std::string(R"({"kind":")") + alias + R"(","v12":123})";
    const auto res = rfl::json::read<TU24>(input);
    ASSERT_TRUE(res.has_value()) << alias << ": " << res.error().what();
    EXPECT_EQ(res.value().variant().index(), 12);
    const auto& alt = rfl::get<Alt12>(res.value().variant());
    EXPECT_EQ(alt.kind.str(), alias);
    EXPECT_EQ(alt.v12, 123);
    EXPECT_EQ(rfl::json::write(res.value()), input);
  }

  // Second multi-value alternative
  {
    const auto res = rfl::json::read<TU24>(R"({"kind":"MultiB","v18":188})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().variant().index(), 18);
    EXPECT_EQ(rfl::get<Alt18>(res.value().variant()).v18, 188);
  }

  // Last alternative
  {
    const auto res = rfl::json::read<TU24>(R"({"kind":"Alt23","v23":230})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().variant().index(), 23);
    EXPECT_EQ(rfl::get<Alt23>(res.value().variant()).v23, 230);
    EXPECT_EQ(rfl::json::write(res.value()), R"({"kind":"Alt23","v23":230})");
  }

  // Unknown tag: preserves discriminator path and declaration-order tag list.
  {
    const auto res = rfl::json::read<TU24>(R"({"kind":"NoSuchTag","v0":1})");
    ASSERT_FALSE(res.has_value());
    const auto& details = res.error().details();
    ASSERT_EQ(details.size(), 1u);
    EXPECT_EQ(details[0].path, (Path{"kind"}));
    EXPECT_NE(res.error().what().find(
                  "Could not parse tagged union, could not match kind "
                  "'NoSuchTag'. The following tags are allowed: Alt0, Alt1"),
              std::string::npos)
        << res.error().what();
    EXPECT_NE(res.error().what().find("multi_a, MultiA, ma"), std::string::npos)
        << res.error().what();
    EXPECT_NE(res.error().what().find("Alt23"), std::string::npos)
        << res.error().what();
  }

  // Missing discriminator: preserves discriminator path.
  {
    const auto res = rfl::json::read<TU24>(R"({"v0":1})");
    ASSERT_FALSE(res.has_value());
    const auto& details = res.error().details();
    ASSERT_EQ(details.size(), 1u);
    EXPECT_EQ(details[0].path, (Path{"kind"}));
  }

  // Error inside matched alternative preserves nested Error::details() path.
  {
    const auto res = rfl::json::read<TU24>(R"({"kind":"Alt5","positive":-7})");
    ASSERT_FALSE(res.has_value());
    const auto& details = res.error().details();
    ASSERT_EQ(details.size(), 1u);
    EXPECT_EQ(details[0].path, (Path{"positive"}));
    EXPECT_TRUE(res.error().what().starts_with(
        "Could not parse tagged union with discriminator kind 'Alt5': "))
        << res.error().what();
  }

  // NoFieldNames positional round-trip and unknown tag path segment.
  {
    const auto res =
        rfl::json::read<TU24, rfl::NoFieldNames>(R"(["Alt23",230])");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().variant().index(), 23);
    EXPECT_EQ(rfl::get<Alt23>(res.value().variant()).v23, 230);
    EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(res.value()),
              R"(["Alt23",230])");

    const auto bad =
        rfl::json::read<TU24, rfl::NoFieldNames>(R"(["Unknown",1])");
    ASSERT_FALSE(bad.has_value());
    ASSERT_EQ(bad.error().details().size(), 1u);
    EXPECT_EQ(bad.error().details()[0].path, (Path{std::size_t{0}}));
  }

  // Schema generation uses mutually exclusive oneOf and includes first/last.
  {
    const auto schema = rfl::json::to_schema<TU24>();
    EXPECT_NE(schema.find(R"("oneOf":[)"), std::string::npos) << schema;
    EXPECT_NE(schema.find("Alt0__tagged"), std::string::npos) << schema;
    EXPECT_NE(schema.find("Alt12"), std::string::npos) << schema;
    EXPECT_NE(schema.find("Alt23__tagged"), std::string::npos) << schema;
  }
}

using StdFV24 = std::variant<
    rfl::Field<"f0", Alt0>, rfl::Field<"f1", Alt1>, rfl::Field<"f2", Alt2>,
    rfl::Field<"f3", Alt3>, rfl::Field<"f4", Alt4>, rfl::Field<"f5", Alt5>,
    rfl::Field<"f6", Alt6>, rfl::Field<"f7", Alt7>, rfl::Field<"f8", Alt8>,
    rfl::Field<"f9", Alt9>, rfl::Field<"f10", Alt10>, rfl::Field<"f11", Alt11>,
    rfl::Field<"f12", Alt12>, rfl::Field<"f13", Alt13>,
    rfl::Field<"f14", Alt14>, rfl::Field<"f15", Alt15>,
    rfl::Field<"f16", Alt16>, rfl::Field<"f17", Alt17>,
    rfl::Field<"f18", Alt18>, rfl::Field<"f19", Alt19>,
    rfl::Field<"f20", Alt20>, rfl::Field<"f21", Alt21>,
    rfl::Field<"f22", Alt22>, rfl::Field<"f23", Alt23>>;

TEST(json, test_field_variant_wide_24_alternatives) {
  // First alternative
  {
    const auto res = rfl::json::read<StdFV24>(R"({"f0":{"v0":10}})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().index(), 0u);
    EXPECT_EQ(std::get<0>(res.value()).value().v0, 10);
    EXPECT_EQ(rfl::json::write(res.value()), R"({"f0":{"v0":10}})");
  }

  // Middle alternative
  {
    const auto res = rfl::json::read<StdFV24>(R"({"f11":{"v11":110}})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().index(), 11u);
    EXPECT_EQ(std::get<11>(res.value()).value().v11, 110);
    EXPECT_EQ(rfl::json::write(res.value()), R"({"f11":{"v11":110}})");
  }

  // Last alternative
  {
    const auto res = rfl::json::read<StdFV24>(R"({"f23":{"v23":230}})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().index(), 23u);
    EXPECT_EQ(std::get<23>(res.value()).value().v23, 230);
    EXPECT_EQ(rfl::json::write(res.value()), R"({"f23":{"v23":230}})");
  }

  // Unknown key
  {
    const auto res = rfl::json::read<StdFV24>(R"({"unknown_key":{"v0":1}})");
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(
        res.error().what(),
        "Could not parse rfl::Variant, could not match field named "
        "'unknown_key'.");
  }

  // Multiple keys
  {
    const auto res =
        rfl::json::read<StdFV24>(R"({"f0":{"v0":1},"f23":{"v23":2}})");
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().what(),
              "Could not parse rfl::Variant: Expected the object to have "
              "exactly one field, but found more than one.");
  }

  // Empty object
  {
    const auto res = rfl::json::read<StdFV24>(R"({})");
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().what(),
              "Could not parse: Expected the object to have "
              "exactly one field, but found none.");
  }

  // Error inside alternative preserves nested Error::details() path.
  {
    const auto res = rfl::json::read<StdFV24>(R"({"f5":{"positive":-4}})");
    ASSERT_FALSE(res.has_value());
    const auto& details = res.error().details();
    ASSERT_EQ(details.size(), 1u);
    EXPECT_EQ(details[0].path, (Path{"f5", "positive"}));
    EXPECT_TRUE(res.error().what().starts_with(
        "Could not parse rfl::Variant with field 'f5': "))
        << res.error().what();
  }

  // Schema respects VariantsAsOneOf
  {
    const auto default_schema = rfl::json::to_schema<StdFV24>();
    EXPECT_NE(default_schema.find(R"("anyOf":[)"), std::string::npos);
    const auto one_of_schema =
        rfl::json::to_schema<StdFV24, rfl::VariantsAsOneOf>();
    EXPECT_NE(one_of_schema.find(R"("oneOf":[)"), std::string::npos);
  }
}

using StdVar16 = std::variant<Alt0, Alt1, Alt2, Alt3, Alt4, Alt5, Alt6, Alt7,
                              Alt8, Alt9, Alt10, Alt11, Alt13, Alt14, Alt15,
                              Alt16>;

using RflVar16 = rfl::Variant<Alt0, Alt1, Alt2, Alt3, Alt4, Alt5, Alt6, Alt7,
                              Alt8, Alt9, Alt10, Alt11, Alt13, Alt14, Alt15,
                              Alt16>;

TEST(json, test_untagged_variants_16_alternatives) {
  // std::variant round-trip: first, middle, last
  {
    const auto r0 = rfl::json::read<StdVar16>(R"({"v0":1})");
    ASSERT_TRUE(r0.has_value()) << r0.error().what();
    EXPECT_EQ(r0.value().index(), 0u);
    EXPECT_EQ(rfl::json::write(r0.value()), R"({"v0":1})");

    const auto r8 = rfl::json::read<StdVar16>(R"({"v8":88})");
    ASSERT_TRUE(r8.has_value()) << r8.error().what();
    EXPECT_EQ(r8.value().index(), 8u);
    EXPECT_EQ(rfl::json::write(r8.value()), R"({"v8":88})");

    const auto r15 = rfl::json::read<StdVar16>(R"({"v16":160})");
    ASSERT_TRUE(r15.has_value()) << r15.error().what();
    EXPECT_EQ(r15.value().index(), 15u);
    EXPECT_EQ(rfl::json::write(r15.value()), R"({"v16":160})");

    // Error aggregation when all 16 alternatives fail
    const auto err = rfl::json::read<StdVar16>(R"({"unrelated":42})");
    ASSERT_FALSE(err.has_value());
    EXPECT_TRUE(err.error().what().starts_with(
        "Could not parse the variant. Each of the possible alternatives "
        "failed for the following reasons: "))
        << err.error().what();
    EXPECT_NE(err.error().what().find("16)"), std::string::npos)
        << err.error().what();

    // Schema generation: default anyOf vs VariantsAsOneOf oneOf
    EXPECT_NE(rfl::json::to_schema<StdVar16>().find(R"("anyOf":[)"),
              std::string::npos);
    EXPECT_NE(
        (rfl::json::to_schema<StdVar16, rfl::VariantsAsOneOf>().find(
            R"("oneOf":[)")),
        std::string::npos);
  }

  // rfl::Variant round-trip: first, middle, last
  {
    const auto r0 = rfl::json::read<RflVar16>(R"({"v0":1})");
    ASSERT_TRUE(r0.has_value()) << r0.error().what();
    EXPECT_EQ(r0.value().index(), 0);
    EXPECT_EQ(rfl::json::write(r0.value()), R"({"v0":1})");

    const auto r8 = rfl::json::read<RflVar16>(R"({"v8":88})");
    ASSERT_TRUE(r8.has_value()) << r8.error().what();
    EXPECT_EQ(r8.value().index(), 8);
    EXPECT_EQ(rfl::json::write(r8.value()), R"({"v8":88})");

    const auto r15 = rfl::json::read<RflVar16>(R"({"v16":160})");
    ASSERT_TRUE(r15.has_value()) << r15.error().what();
    EXPECT_EQ(r15.value().index(), 15);
    EXPECT_EQ(rfl::json::write(r15.value()), R"({"v16":160})");

    // Error aggregation when all 16 alternatives fail
    const auto err = rfl::json::read<RflVar16>(R"({"unrelated":42})");
    ASSERT_FALSE(err.has_value());
    EXPECT_TRUE(err.error().what().starts_with(
        "Could not parse the variant. Each of the possible alternatives "
        "failed for the following reasons: "))
        << err.error().what();
    EXPECT_NE(err.error().what().find("16)"), std::string::npos)
        << err.error().what();

    // Schema generation: default anyOf vs VariantsAsOneOf oneOf
    EXPECT_NE(rfl::json::to_schema<RflVar16>().find(R"("anyOf":[)"),
              std::string::npos);
    EXPECT_NE(
        (rfl::json::to_schema<RflVar16, rfl::VariantsAsOneOf>().find(
            R"("oneOf":[)")),
        std::string::npos);
  }
}

TEST(json, test_schemaful_variant_reader_16_alternatives) {
  using ReaderType = rfl::parsing::schemaful::VariantReader<
      rfl::json::Reader, rfl::json::Writer, StdVar16, rfl::Processors<>, Alt0,
      Alt1, Alt2, Alt3, Alt4, Alt5, Alt6, Alt7, Alt8, Alt9, Alt10, Alt11, Alt13,
      Alt14, Alt15, Alt16>;

  const std::vector<std::string> payloads = {
      R"({"v0":0})",    R"({"v1":1})",    R"({"v2":2})",
      R"({"v3":3})",    R"({"v4":4})",    R"({"positive":5})",
      R"({"v6":6})",    R"({"v7":7})",    R"({"v8":8})",
      R"({"v9":9})",    R"({"v10":10})",  R"({"v11":11})",
      R"({"v13":13})",  R"({"v14":14})",  R"({"v15":15})",
      R"({"v16":16})",
  };

  const rfl::json::Reader r;
  for (std::size_t idx = 0; idx < payloads.size(); ++idx) {
    yyjson_doc* doc =
        yyjson_read(payloads[idx].data(), payloads[idx].size(), 0);
    ASSERT_NE(doc, nullptr);
    const rfl::json::Reader::InputVarType var{yyjson_doc_get_root(doc)};
    const auto res = ReaderType::read(r, idx, var);
    yyjson_doc_free(doc);
    ASSERT_TRUE(res.has_value()) << "idx=" << idx << ": " << res.error().what();
    EXPECT_EQ(res.value().index(), idx);
  }

  // Out-of-bounds indices return exact error message.
  {
    const std::string json = R"({"v0":0})";
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    ASSERT_NE(doc, nullptr);
    const rfl::json::Reader::InputVarType var{yyjson_doc_get_root(doc)};

    const auto oob1 = ReaderType::read(r, 16, var);
    ASSERT_FALSE(oob1.has_value());
    EXPECT_EQ(oob1.error().what(),
              "Could not parse union: Index out of bounds.");

    const auto oob2 = ReaderType::read(r, 1024, var);
    ASSERT_FALSE(oob2.has_value());
    EXPECT_EQ(oob2.error().what(),
              "Could not parse union: Index out of bounds.");

    // Valid index with mismatched inner payload returns inner parse error.
    const auto bad_inner = ReaderType::read(r, 3, var);
    ASSERT_FALSE(bad_inner.has_value());
    EXPECT_NE(bad_inner.error().what().find("v3"), std::string::npos)
        << bad_inner.error().what();

    // Empty VariantReader safely returns index out of bounds without warnings.
    using EmptyReader = rfl::parsing::schemaful::VariantReader<
        rfl::json::Reader, rfl::json::Writer, std::variant<int>,
        rfl::Processors<>>;
    const auto empty_res = EmptyReader::read(r, 0, var);
    ASSERT_FALSE(empty_res.has_value());
    EXPECT_EQ(empty_res.error().what(),
              "Could not parse union: Index out of bounds.");

    yyjson_doc_free(doc);
  }
}

}  // namespace test_variant_dispatch
