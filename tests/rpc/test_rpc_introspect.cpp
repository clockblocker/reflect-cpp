#include <gtest/gtest.h>

#include <rfl/TaggedUnion.hpp>
#include <rfl/rpc.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace test_rpc_introspect {

struct GetUserReq {
  int id;
};
struct GetUserResp {
  std::string name;
};
struct NotFoundErr {
  std::string message;
};
struct DeniedErr {
  std::string message;
};
struct LogChunk {
  std::string line;
};

using GetUser =
    rfl::rpc::Procedure<"users.get", GetUserReq, GetUserResp, NotFoundErr>;
using DeleteUser =
    rfl::rpc::Procedure<"users.delete", GetUserReq, rfl::Nothing, NotFoundErr,
                        DeniedErr>;
using TailLogs =
    rfl::rpc::StreamProcedure<"logs.tail", rfl::Nothing, LogChunk, DeniedErr>;

struct CustomPlainContract {
  GetUserReq payload;
  rfl::TaggedUnion<"kind", GetUserResp, NotFoundErr> output;
};

using UsersGroup = rfl::rpc::Group<GetUser, DeleteUser>;
using LogsGroup = rfl::rpc::Group<TailLogs>;
using EmptyGroup = rfl::rpc::Group<>;

// Nested group composition via Group<...> and MergeGroups<...>.
using NestedApi =
    rfl::rpc::Group<UsersGroup, EmptyGroup, rfl::rpc::Group<LogsGroup>,
                    CustomPlainContract>;
using MergedApi =
    rfl::rpc::MergeGroups<UsersGroup, LogsGroup, CustomPlainContract>;

static_assert(std::is_same_v<NestedApi, MergedApi>);
static_assert(
    std::is_same_v<NestedApi, std::tuple<GetUser, DeleteUser, TailLogs,
                                         CustomPlainContract>>);
static_assert(rfl::rpc::group_size_v<NestedApi> == 4u);
static_assert(rfl::rpc::group_size_v<EmptyGroup> == 0u);
static_assert(rfl::rpc::group_size_v<GetUser> == 1u);

// ProcedureTraits compile-time checks for Procedure, StreamProcedure, and plain
// contract structs.
static_assert(rfl::rpc::ProcedureTraits<GetUser>::name() == "users.get");
static_assert(!rfl::rpc::ProcedureTraits<GetUser>::is_stream);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<GetUser>::Payload, GetUserReq>);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<GetUser>::Success, GetUserResp>);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<GetUser>::Chunk, rfl::Nothing>);
static_assert(std::is_same_v<rfl::rpc::ProcedureTraits<GetUser>::Errors,
                             std::tuple<NotFoundErr>>);
static_assert(rfl::rpc::ProcedureTraits<GetUser>::error_count == 1u);
static_assert(rfl::rpc::ProcedureTraits<GetUser>::discriminator() == "_tag");

static_assert(rfl::rpc::ProcedureTraits<TailLogs>::name() == "logs.tail");
static_assert(rfl::rpc::ProcedureTraits<TailLogs>::is_stream);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<TailLogs>::Payload, rfl::Nothing>);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<TailLogs>::Success, rfl::Nothing>);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<TailLogs>::Chunk, LogChunk>);
static_assert(std::is_same_v<rfl::rpc::ProcedureTraits<TailLogs>::Errors,
                             std::tuple<DeniedErr>>);
static_assert(rfl::rpc::ProcedureTraits<TailLogs>::error_count == 1u);

static_assert(rfl::rpc::ProcedureTraits<CustomPlainContract>::name() ==
              "CustomPlainContract");
static_assert(!rfl::rpc::ProcedureTraits<CustomPlainContract>::is_stream);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<CustomPlainContract>::Payload,
                   GetUserReq>);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<CustomPlainContract>::Success,
                   GetUserResp>);
static_assert(
    std::is_same_v<rfl::rpc::ProcedureTraits<CustomPlainContract>::Errors,
                   std::tuple<NotFoundErr>>);
static_assert(
    rfl::rpc::ProcedureTraits<CustomPlainContract>::discriminator() == "kind");

TEST(rpc, procedure_iteration_and_non_templated_info) {
  std::vector<rfl::rpc::ProcedureInfo> infos;
  auto record = [&](const rfl::rpc::ProcedureInfo& _info) {
    infos.push_back(_info);
  };

  rfl::rpc::for_each_procedure<NestedApi>([&](auto _tag) {
    using Tag = decltype(_tag);
    using Proc = typename Tag::type;
    EXPECT_EQ(Tag::name(), rfl::rpc::ProcedureTraits<Proc>::name());
    record(_tag);
  });

  ASSERT_EQ(infos.size(), 4u);
  EXPECT_EQ(infos[0].index, 0u);
  EXPECT_EQ(infos[0].name, "users.get");
  EXPECT_FALSE(infos[0].is_stream);
  EXPECT_EQ(infos[0].error_count, 1u);

  EXPECT_EQ(infos[1].index, 1u);
  EXPECT_EQ(infos[1].name, "users.delete");
  EXPECT_FALSE(infos[1].is_stream);
  EXPECT_EQ(infos[1].error_count, 2u);

  EXPECT_EQ(infos[2].index, 2u);
  EXPECT_EQ(infos[2].name, "logs.tail");
  EXPECT_TRUE(infos[2].is_stream);
  EXPECT_EQ(infos[2].error_count, 1u);

  EXPECT_EQ(infos[3].index, 3u);
  EXPECT_EQ(infos[3].name, "CustomPlainContract");
  EXPECT_FALSE(infos[3].is_stream);
  EXPECT_EQ(infos[3].discriminator, "kind");

  // Single procedure and empty group iteration.
  int single_count = 0;
  rfl::rpc::for_each_procedure<GetUser>([&](auto _tag) {
    EXPECT_EQ(_tag.name(), "users.get");
    ++single_count;
  });
  EXPECT_EQ(single_count, 1);

  int empty_count = 0;
  rfl::rpc::for_each_procedure<EmptyGroup>([&](auto) { ++empty_count; });
  EXPECT_EQ(empty_count, 0);
}

TEST(rpc, nested_groups_work_in_router_manifest_and_schema) {
  // Raw nested std::tuple (not just rfl::rpc::Group) also flattens everywhere.
  using RawNested = std::tuple<UsersGroup, std::tuple<LogsGroup>>;

  rfl::rpc::Router router;
  router.add<GetUser>(
      [](const GetUserReq& _r) { return GetUserResp{.name = std::to_string(_r.id)}; });
  router.add<DeleteUser>([](const GetUserReq&) { return rfl::Nothing{}; });

  EXPECT_FALSE(router.has_all<RawNested>());
  const auto missing = router.missing_methods<RawNested>();
  ASSERT_EQ(missing.size(), 1u);
  EXPECT_EQ(missing[0], "logs.tail");

  router.add_stream<TailLogs>(
      [](rfl::rpc::ChunkSink<LogChunk>& _sink) {
        _sink.send(LogChunk{.line = "ok"});
        return rfl::Nothing{};
      });
  EXPECT_TRUE(router.has_all<RawNested>());
  EXPECT_TRUE(router.missing_methods<RawNested>().empty());

  const auto manifest = rfl::rpc::to_manifest<RawNested>();
  EXPECT_NE(manifest.find(R"("users.get")"), std::string::npos);
  EXPECT_NE(manifest.find(R"("users.delete")"), std::string::npos);
  EXPECT_NE(manifest.find(R"("logs.tail")"), std::string::npos);

  const auto schema = rfl::rpc::to_schema<RawNested>();
  EXPECT_NE(schema.find("prefixItems"), std::string::npos);
}

}  // namespace test_rpc_introspect
