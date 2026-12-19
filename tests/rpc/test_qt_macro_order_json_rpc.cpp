#include <gtest/gtest.h>

// Include order 1: Qt keyword macros -> JSON -> RPC -> JSON-RPC -> Effect.
#define slots
#define emit
#define signals public

#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/effect.hpp>
#include <rfl/rpc/jsonrpc.hpp>
#ifdef REFLECTCPP_NATIVE_MSGPACK
#include <rfl/rpc/effect_msgpack.hpp>
#include <rfl/rpc/msgpack.hpp>
#endif
#include <string>
#include <vector>

#ifndef slots
#error "reflect-cpp headers must not undefine caller macro `slots`"
#endif
#ifndef emit
#error "reflect-cpp headers must not undefine caller macro `emit`"
#endif
#ifndef signals
#error "reflect-cpp headers must not undefine caller macro `signals`"
#endif

namespace test_qt_macro_json_rpc {

struct QtLikeObject {
 public slots:
  int calls = 0;
  void ping() { emit pong(); }
 signals:
  void pong() { ++calls; }
};

struct PingReq {
  int value;
};

struct PingResp {
  int doubled;
};

struct TickChunk {
  int seq;
};

using PingProc = rfl::rpc::Procedure<"qt.ping", PingReq, PingResp>;
using TickStream = rfl::rpc::StreamProcedure<"qt.ticks", PingReq, TickChunk>;
using QtApi = rfl::rpc::Group<PingProc, TickStream>;

TEST(rpc, qt_macro_order_json_then_rpc_then_jsonrpc) {
  QtLikeObject q;
  q.ping();
  EXPECT_EQ(q.calls, 1);

  const auto manifest = rfl::rpc::to_manifest<QtApi>();
  EXPECT_NE(manifest.find(R"("qt.ping")"), std::string::npos);
  EXPECT_NE(manifest.find(R"("qt.ticks")"), std::string::npos);

  rfl::rpc::Router router;
  router.add<PingProc>([](const PingReq& _req) {
    return PingResp{.doubled = _req.value * 2};
  });
  router.add_stream<TickStream>(
      [](const PingReq& _req, rfl::rpc::ChunkSink<TickChunk>& _sink) {
        for (int i = 0; i < _req.value; ++i) {
          _sink.send(TickChunk{.seq = i});
        }
        return rfl::Nothing{};
      });

  std::vector<std::string> emitted;
  bool done = false;
  rfl::rpc::jsonrpc::handle_frame_async(
      R"({"jsonrpc":"2.0","id":1,"method":"qt.ping","params":{"value":21}})",
      router, [&](std::string _out) { emitted.push_back(std::move(_out)); },
      [&]() { done = true; });
  EXPECT_TRUE(done);
  ASSERT_EQ(emitted.size(), 1u);
  EXPECT_EQ(emitted[0], R"({"jsonrpc":"2.0","id":1,"result":{"doubled":42}})");

  // Exercise batch async path (BatchAsyncState).
  emitted.clear();
  done = false;
  rfl::rpc::jsonrpc::handle_frame_async(
      R"([{"jsonrpc":"2.0","id":2,"method":"qt.ping","params":{"value":3}},{"jsonrpc":"2.0","id":3,"method":"qt.ping","params":{"value":4}}])",
      router, [&](std::string _out) { emitted.push_back(std::move(_out)); },
      [&]() { done = true; });
  EXPECT_TRUE(done);
  ASSERT_EQ(emitted.size(), 1u);
  EXPECT_NE(emitted[0].find(R"("doubled":6)"), std::string::npos);
  EXPECT_NE(emitted[0].find(R"("doubled":8)"), std::string::npos);

  // Exercise streaming ChunkSink::send via effect framing.
  emitted.clear();
  done = false;
  rfl::rpc::effect::json::handle_frame_async(
      R"({"_tag":"Request","id":"9","tag":"qt.ticks","payload":{"value":2}})",
      router, [&](std::string _out) { emitted.push_back(std::move(_out)); },
      [&]() { done = true; });
  EXPECT_TRUE(done);
  EXPECT_GE(emitted.size(), 3u);

#ifdef REFLECTCPP_NATIVE_MSGPACK
  // Exercise native MessagePack router + Effect MessagePack framing under Qt
  // keyword macros (`slots`, `emit`, `signals`).
  rfl::rpc::MsgPackRouter<> mp_router;
  mp_router.add<PingProc>([](const PingReq& _req) {
    return PingResp{.doubled = _req.value * 2};
  });
  mp_router.add_stream<TickStream>(
      [](const PingReq& _req, rfl::rpc::MsgPackChunkSink<TickChunk>& _sink) {
        for (int i = 0; i < _req.value; ++i) {
          _sink.send(TickChunk{.seq = i});
        }
        return rfl::Nothing{};
      });
  rfl::rpc::effect::msgpack::StreamDecoder mp_decoder;
  std::vector<std::vector<std::byte>> mp_out;
  const auto mp_req = rfl::rpc::effect::msgpack::encode_request(
      rfl::rpc::RequestId(1), "qt.ticks", PingReq{.value = 2});
  const auto mp_res = mp_decoder.feed_and_dispatch(
      mp_req, mp_router,
      [&](const auto& _frame) { mp_out.push_back(_frame); });
  ASSERT_TRUE(mp_res.has_value());
  EXPECT_EQ(*mp_res, 1u);
  EXPECT_EQ(mp_out.size(), 3u);
#endif
}

}  // namespace test_qt_macro_json_rpc
