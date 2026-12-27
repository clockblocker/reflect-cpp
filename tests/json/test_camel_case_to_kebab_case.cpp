#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/case_convert.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_camel_case_to_kebab_case {

struct TargetConfig {
  std::string targetName;
  bool supportResourceCounts;
  int maxUnrollIterations;
  rfl::Rename<"default", bool> isDefault;
};

struct XmlCompatStruct {
  std::string firstName;
  std::string xml_content;
};

TEST(json, test_camel_case_to_kebab_case_direct_roundtrip_and_parity) {
  const TargetConfig cfg{
      .targetName = "nvidia-qpu",
      .supportResourceCounts = true,
      .maxUnrollIterations = 1000,
      .isDefault = true,
  };

  const std::string direct_json =
      rfl::json::write<rfl::CamelCaseToKebabCase>(cfg);
  const std::string chained_json =
      rfl::json::write<rfl::CamelCaseToSnakeCase, rfl::SnakeCaseToKebabCase>(
          cfg);

  EXPECT_EQ(
      direct_json,
      R"({"target-name":"nvidia-qpu","support-resource-counts":true,"max-unroll-iterations":1000,"default":true})");
  EXPECT_EQ(direct_json, chained_json);

  const auto parsed =
      rfl::json::read<TargetConfig, rfl::CamelCaseToKebabCase,
                      rfl::NoExtraFields>(direct_json);
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->targetName, "nvidia-qpu");
  EXPECT_TRUE(parsed->supportResourceCounts);
  EXPECT_EQ(parsed->maxUnrollIterations, 1000);
  EXPECT_TRUE(parsed->isDefault.value());

  // Schema also uses kebab-case names while keeping explicit rfl::Rename.
  const std::string schema =
      rfl::json::to_schema<TargetConfig, rfl::CamelCaseToKebabCase>();
  EXPECT_NE(schema.find("\"target-name\""), std::string::npos);
  EXPECT_NE(schema.find("\"support-resource-counts\""), std::string::npos);
  EXPECT_NE(schema.find("\"default\""), std::string::npos);
}

TEST(json, test_camel_case_to_kebab_case_preserves_xml_content) {
  const XmlCompatStruct s{.firstName = "ada", .xml_content = "body"};
  const std::string out = rfl::json::write<rfl::CamelCaseToKebabCase>(s);
  EXPECT_EQ(out, R"({"first-name":"ada","xml_content":"body"})");
  const auto back = rfl::json::read<XmlCompatStruct, rfl::CamelCaseToKebabCase>(
      out);
  ASSERT_TRUE(back) << back.error().what();
  EXPECT_EQ(back->firstName, "ada");
  EXPECT_EQ(back->xml_content, "body");
}

TEST(json, test_case_convert_reusable_acronym_helpers) {
  EXPECT_EQ(rfl::case_convert::camel_to_snake("eraseQEC"), "erase_qec");
  EXPECT_EQ(rfl::case_convert::camel_to_snake("QECPass"), "qec_pass");
  EXPECT_EQ(rfl::case_convert::camel_to_snake("XMLHttpRequest"),
            "xml_http_request");
  EXPECT_EQ(rfl::case_convert::camel_to_snake("v2Mode"), "v2_mode");
  EXPECT_EQ(rfl::case_convert::camel_to_snake("firstName"), "first_name");
  EXPECT_EQ(rfl::case_convert::camel_to_snake(""), "");

  EXPECT_EQ(rfl::case_convert::camel_to_kebab("eraseQEC"), "erase-qec");
  EXPECT_EQ(rfl::case_convert::camel_to_kebab("XMLHttpRequest"),
            "xml-http-request");
  EXPECT_EQ(rfl::case_convert::camel_to_kebab("foo_bar"), "foo-bar");

  EXPECT_EQ(rfl::case_convert::snake_to_kebab("two_qubit_gate_count"),
            "two-qubit-gate-count");
  EXPECT_EQ(rfl::case_convert::snake_to_camel("two_qubit_gate"),
            "twoQubitGate");
  EXPECT_EQ(rfl::case_convert::snake_to_pascal("two_qubit_gate"),
            "TwoQubitGate");
  EXPECT_EQ(rfl::case_convert::to_lower("CuDaQ"), "cudaq");
  EXPECT_EQ(rfl::case_convert::to_upper("CuDaQ"), "CUDAQ");
}

}  // namespace test_camel_case_to_kebab_case
