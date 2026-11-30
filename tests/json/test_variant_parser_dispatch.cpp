#include <gtest/gtest.h>

#include <cstddef>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/schemaful/VariantReader.hpp>
#include <string>
#include <variant>
#include <vector>

namespace test_variant_parser_dispatch {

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
struct Alt13 { int v13; };
struct Alt14 { int v14; };
struct Alt15 { int v15; };
struct Alt16 { int v16; };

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

  // std::variant of rfl::Field alternatives exercises ParserVariant::write's
  // direct VariantFieldWriter path without intermediate rfl::Variant round-trip.
  {
    using StdFieldVar =
        std::variant<rfl::Field<"f0", Alt0>, rfl::Field<"f8", Alt8>,
                     rfl::Field<"f16", Alt16>>;
    const auto res = rfl::json::read<StdFieldVar>(R"({"f8":{"v8":88}})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().index(), 1u);
    EXPECT_EQ(rfl::json::write(res.value()), R"({"f8":{"v8":88}})");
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

}  // namespace test_variant_parser_dispatch
