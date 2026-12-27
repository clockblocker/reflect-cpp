#include <gtest/gtest.h>

// Include order 2: Non-empty custom macros for `slots` and `emit` ->
// JSON-RPC -> RPC -> JSON -> rfl.hpp. Verifies exact macro definitions are
// preserved byte-for-byte without modification.
#define slots RFL_QT_PRESERVED_SLOTS_TOKEN
#define emit RFL_QT_PRESERVED_EMIT_TOKEN

#include <rfl/rpc/jsonrpc.hpp>
#include <rfl/rpc.hpp>
#include <rfl/json.hpp>
#include <rfl.hpp>
#include <string>
#include <string_view>
#include <vector>

#ifndef slots
#error "reflect-cpp headers must not undefine caller macro `slots`"
#endif
#ifndef emit
#error "reflect-cpp headers must not undefine caller macro `emit`"
#endif

#define RFL_QT_STR_IMPL(x) #x
#define RFL_QT_STR(x) RFL_QT_STR_IMPL(x)

static_assert(std::string_view(RFL_QT_STR(slots)) ==
                  "RFL_QT_PRESERVED_SLOTS_TOKEN",
              "Caller macro `slots` expansion changed");
static_assert(std::string_view(RFL_QT_STR(emit)) ==
                  "RFL_QT_PRESERVED_EMIT_TOKEN",
              "Caller macro `emit` expansion changed");

namespace test_qt_macro_jsonrpc_first {

struct EchoReq {
  int n;
};

struct EchoResp {
  int n;
};

using EchoProc = rfl::rpc::Procedure<"qt.echo", EchoReq, EchoResp>;

TEST(rpc, qt_macro_order_jsonrpc_first_preserves_custom_macros) {
  rfl::rpc::Router router;
  router.add<EchoProc>([](const EchoReq& _req) { return EchoResp{.n = _req.n}; });

  // Exercise Peer::handle_frame_async mixed-batch state (MixedBatchState).
  rfl::rpc::jsonrpc::Peer<> peer(router);
  std::vector<std::string> emitted;
  bool done = false;
  peer.handle_frame_async(
      R"([{"jsonrpc":"2.0","id":1,"method":"qt.echo","params":{"n":5}},{"jsonrpc":"2.0","id":2,"result":{"ok":true}}])",
      [&](std::string _out) { emitted.push_back(std::move(_out)); },
      [&]() { done = true; });
  EXPECT_TRUE(done);
  ASSERT_EQ(emitted.size(), 1u);
  EXPECT_NE(emitted[0].find(R"("n":5)"), std::string::npos);

  // Also verify manifest generation in this include order.
  const auto manifest = rfl::rpc::to_manifest<rfl::rpc::Group<EchoProc>>();
  EXPECT_NE(manifest.find(R"("qt.echo")"), std::string::npos);
}

}  // namespace test_qt_macro_jsonrpc_first
