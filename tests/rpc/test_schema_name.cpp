#include <gtest/gtest.h>

#include <rfl/SchemaName.hpp>
#include <rfl/rpc.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

namespace rpc_schema_name {
template <class T>
struct Response {
  T value;
};
using Number = Response<int>;
using Other = Response<bool>;
using Read = rfl::rpc::Procedure<"read", rfl::Nothing, Number>;
using Write = rfl::rpc::Procedure<"write", Number, rfl::Nothing>;
using Invalid = rfl::rpc::Procedure<"invalid", Other, rfl::Nothing>;
}  // namespace rpc_schema_name

template <>
struct rfl::SchemaName<rpc_schema_name::Number> {
  static constexpr std::string_view value = "PublicNumber";
};

template <>
struct rfl::SchemaName<rpc_schema_name::Other> {
  static constexpr std::string_view value = "PublicNumber";
};

namespace rpc_schema_name {
TEST(rpc, schema_name_shared_across_procedures) {
  const auto json = rfl::rpc::to_manifest<rfl::rpc::Group<Read, Write>>();
  EXPECT_NE(json.find(R"("PublicNumber":{)"), std::string::npos);
  EXPECT_NE(json.find(R"("success":{"$ref":"#/$defs/PublicNumber"})"),
            std::string::npos);
  EXPECT_NE(json.find(R"("payload":{"$ref":"#/$defs/PublicNumber"})"),
            std::string::npos);
  EXPECT_EQ(json.find("rpc_schema_name"), std::string::npos);
#if RFL_HAS_EXCEPTIONS
  using Bad = rfl::rpc::Group<Read, Invalid>;
  EXPECT_THROW(rfl::rpc::to_manifest<Bad>(), std::invalid_argument);
#endif
}
}  // namespace rpc_schema_name
