#include <cstdint>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <vector>

#include "write_and_read.hpp"

namespace test_int64_as_string {

struct Trade {
  int64_t trade_id;
  uint64_t sequence;
  int32_t quantity;
  double price;
};

TEST(json, test_int64_as_string_roundtrip) {
  const auto trade = Trade{
      .trade_id = 9007199254740993LL,
      .sequence = std::numeric_limits<uint64_t>::max(),
      .quantity = 42,
      .price = 12.5,
  };

  // With rfl::Int64AsString: 64-bit ints become strings, 32-bit/double stay numbers.
  write_and_read<rfl::Int64AsString>(
      trade,
      R"({"trade_id":"9007199254740993","sequence":"18446744073709551615","quantity":42,"price":12.5})");

  // Default behavior (without processor) is completely unchanged.
  write_and_read(
      trade,
      R"({"trade_id":9007199254740993,"sequence":18446744073709551615,"quantity":42,"price":12.5})");
}

TEST(json, test_int64_as_string_nested_optional_vector_validator) {
  struct Envelope {
    std::optional<int64_t> min_id;
    std::vector<uint64_t> ids;
    rfl::Validator<int64_t, rfl::Minimum<1>> positive_id;
  };

  const auto env = Envelope{
      .min_id = std::numeric_limits<int64_t>::min(),
      .ids = {0ULL, 9007199254740993ULL},
      .positive_id = 9007199254740993LL,
  };

  write_and_read<rfl::Int64AsString>(
      env,
      R"({"min_id":"-9223372036854775808","ids":["0","9007199254740993"],"positive_id":"9007199254740993"})");

  // Validator still rejects values failing the numeric constraint.
  EXPECT_FALSE((rfl::json::read<Envelope, rfl::Int64AsString>(
      R"({"ids":[],"positive_id":"0"})")));

  // Works inside rfl::Processors<...> alongside other processors.
  using Procs = rfl::Processors<rfl::SnakeCaseToCamelCase, rfl::Int64AsString>;
  const auto trade = Trade{
      .trade_id = -9223372036854775807LL,
      .sequence = 1ULL,
      .quantity = 3,
      .price = 1.5,
  };
  write_and_read<Procs>(
      trade,
      R"({"tradeId":"-9223372036854775807","sequence":"1","quantity":3,"price":1.5})");
}

TEST(json, test_int64_as_string_errors_and_schema) {
  struct SingleSigned {
    int64_t v;
  };
  struct SingleUnsigned {
    uint64_t v;
  };

  // Bare JSON number is rejected when Int64AsString is active.
  EXPECT_FALSE((rfl::json::read<SingleSigned, rfl::Int64AsString>(R"({"v":42})")));
  // Syntax and overflow errors.
  EXPECT_FALSE((rfl::json::read<SingleSigned, rfl::Int64AsString>(R"({"v":""})")));
  EXPECT_FALSE((rfl::json::read<SingleSigned, rfl::Int64AsString>(R"({"v":" 42"})")));
  EXPECT_FALSE((rfl::json::read<SingleSigned, rfl::Int64AsString>(R"({"v":"42abc"})")));
  EXPECT_FALSE((rfl::json::read<SingleSigned, rfl::Int64AsString>(
      R"({"v":"9223372036854775808"})")));
  EXPECT_FALSE((rfl::json::read<SingleSigned, rfl::Int64AsString>(
      R"({"v":"-9223372036854775809"})")));
  EXPECT_FALSE((rfl::json::read<SingleUnsigned, rfl::Int64AsString>(
      R"({"v":"18446744073709551616"})")));
  EXPECT_FALSE((rfl::json::read<SingleUnsigned, rfl::Int64AsString>(
      R"({"v":"-1"})")));

  // JSON schema emits OpenAPI/Protobuf-JSON string+format hints for 64-bit
  // integers and leaves narrower integers as plain "integer".
  const auto schema = rfl::json::to_schema<Trade, rfl::Int64AsString>();
  EXPECT_NE(schema.find(R"("trade_id":{"type":"string","format":"int64"})"),
            std::string::npos);
  EXPECT_NE(schema.find(R"("sequence":{"type":"string","format":"uint64"})"),
            std::string::npos);
  EXPECT_NE(schema.find(R"("quantity":{"type":"integer"})"), std::string::npos);
}

TEST(json, test_int64_as_string_numeric_validator_schema) {
  struct ValidatedIds {
    rfl::Validator<int64_t, rfl::Minimum<1>> positive_id;
    rfl::Validator<uint64_t, rfl::Minimum<1>, rfl::Maximum<100>> bounded_seq;
    rfl::Validator<int64_t, rfl::ExclusiveMinimum<0>,
                   rfl::ExclusiveMaximum<1000>>
        exclusive_id;
    rfl::Validator<uint64_t, rfl::EqualTo<42>> exact_u64;
    rfl::Validator<int64_t, rfl::NotEqualTo<0>> nonzero_i64;
    rfl::Validator<int64_t, rfl::AnyOf<rfl::Minimum<10>, rfl::Maximum<0>>>
        any_of_i64;
    rfl::Description<"documented id",
                     rfl::Validator<int64_t, rfl::Minimum<1>>>
        described_id;
    std::optional<rfl::Validator<uint64_t, rfl::Minimum<1>>> opt_seq;
    rfl::Validator<int32_t, rfl::Minimum<1>, rfl::Maximum<10>> narrow_count;
  };

  // Runtime validation still enforces every numeric constraint while reading
  // and writing 64-bit integers as base-10 strings.
  const auto valid = ValidatedIds{
      .positive_id = 9007199254740993LL,
      .bounded_seq = 50ULL,
      .exclusive_id = 500LL,
      .exact_u64 = 42ULL,
      .nonzero_i64 = -7LL,
      .any_of_i64 = 10LL,
      .described_id = 7LL,
      .opt_seq = 9ULL,
      .narrow_count = 5,
  };
  write_and_read<rfl::Int64AsString>(
      valid,
      R"({"positive_id":"9007199254740993","bounded_seq":"50","exclusive_id":"500","exact_u64":"42","nonzero_i64":"-7","any_of_i64":"10","described_id":"7","opt_seq":"9","narrow_count":5})");

  // Out-of-bounds 64-bit strings are still rejected by runtime validators.
  EXPECT_FALSE((rfl::json::read<ValidatedIds, rfl::Int64AsString>(
      R"({"positive_id":"1","bounded_seq":"101","exclusive_id":"500","exact_u64":"42","nonzero_i64":"1","any_of_i64":"10","described_id":"1","narrow_count":5})")));

  // JSON Schema keeps 64-bit validated fields as strings with format hints
  // instead of emitting numeric schema types ("type":"number"/"integer").
  const auto schema = rfl::json::to_schema<ValidatedIds, rfl::Int64AsString>();
  EXPECT_NE(schema.find(R"("positive_id":{"type":"string","format":"int64"})"),
            std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("bounded_seq":{"type":"string","format":"uint64"})"),
            std::string::npos)
      << schema;
  EXPECT_NE(
      schema.find(R"("exclusive_id":{"type":"string","format":"int64"})"),
      std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("exact_u64":{"type":"string","format":"uint64"})"),
            std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("nonzero_i64":{"type":"string","format":"int64"})"),
            std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("any_of_i64":{"type":"string","format":"int64"})"),
            std::string::npos)
      << schema;
  EXPECT_NE(
      schema.find(
          R"("described_id":{"type":"string","description":"documented id","format":"int64"})"),
      std::string::npos)
      << schema;
  EXPECT_NE(
      schema.find(
          R"("opt_seq":{"anyOf":[{"type":"string","format":"uint64"},{"type":"null"}]})"),
      std::string::npos)
      << schema;
  // Narrower validated integer fields still emit integer + numeric constraints.
  EXPECT_NE(
      schema.find(
          R"("narrow_count":{"allOf":[{"minimum":1,"type":"integer"},{"maximum":10,"type":"integer"}]})"),
      std::string::npos)
      << schema;
  EXPECT_EQ(schema.find(R"("type":"number")"), std::string::npos) << schema;

  // Combining Int64AsString with IntegerBounds keeps 64-bit validated fields
  // as strings while keeping narrower bounded integer schemas intact.
  const auto bounded_schema =
      rfl::json::to_schema<ValidatedIds, rfl::Int64AsString,
                           rfl::IntegerBounds>();
  EXPECT_NE(
      bounded_schema.find(
          R"("positive_id":{"type":"string","format":"int64"})"),
      std::string::npos)
      << bounded_schema;
  EXPECT_NE(
      bounded_schema.find(
          R"("bounded_seq":{"type":"string","format":"uint64"})"),
      std::string::npos)
      << bounded_schema;

  // Without Int64AsString, 64-bit numeric validators keep integer schema types.
  const auto plain_schema = rfl::json::to_schema<ValidatedIds>();
  EXPECT_NE(plain_schema.find(R"("positive_id":{"minimum":1,"type":"integer"})"),
            std::string::npos)
      << plain_schema;
}

}  // namespace test_int64_as_string
