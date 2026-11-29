#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_named_tuple_parser_isolation {

struct AddStructNameWithDefault {
  rfl::DefaultVal<int> count = 7;
  std::string name = "ok";
};

TEST(json, test_add_struct_name_with_default_val_schema_and_read) {
  const auto asn_schema = rfl::json::to_schema<AddStructNameWithDefault,
                                               rfl::AddStructName<"type">>();
  EXPECT_NE(asn_schema.find("\"type\":{\"type\":\"string\",\"enum\":["
                            "\"AddStructNameWithDefault\"]}"),
            std::string::npos);
  EXPECT_NE(asn_schema.find("\"default\":7"), std::string::npos);

  const auto parsed =
      rfl::json::read<AddStructNameWithDefault, rfl::AddStructName<"type">>(
          R"({"type":"AddStructNameWithDefault","name":"hi"})")
          .value();
  EXPECT_EQ(parsed.count.get(), 7);
  EXPECT_EQ(parsed.name, "hi");
}

}  // namespace test_named_tuple_parser_isolation
