#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/effect.hpp>
#include <rfl/rpc/jsonrpc.hpp>

namespace test_rpc_158_parity {

struct AddReq {
  int left_val;
  int right_val;
  std::optional<std::string> note = std::nullopt;
};

struct AddOk {
  int sum_val;
};

struct ErrA {
  std::string msg_a;
};
struct ErrB {
  int code = 400;
  std::string message;
};
struct ErrC {
  std::string detail_c;
};
struct ErrD {
  std::vector<int> indices;
};
struct ErrE {
  bool retryable;
};
struct ErrF {
  using Tag = rfl::Literal<"FinalFailure">;
  std::string message;
};

using ManyErrProc = rfl::rpc::Procedure<"math.add", AddReq, AddOk, ErrA, ErrB,
                                        ErrC, ErrD, ErrE, ErrF>;

struct InnerSubErr1 {
  std::string sub_one;
};
struct InnerSubErr2 {
  int sub_two;
};
using NestedSubUnion = rfl::TaggedUnion<"_tag", InnerSubErr1, InnerSubErr2>;

using NestedTuErrProc =
    rfl::rpc::Procedure<"math.nested", AddReq, AddOk, NestedSubUnion, ErrA>;

struct DupTagFirst {
  using Tag = rfl::Literal<"SharedTag">;
  int first_only;
};
struct DupTagSecond {
  using Tag = rfl::Literal<"SharedTag">;
  std::string second_only;
};

using DupTagProc =
    rfl::rpc::Procedure<"math.dup", AddReq, AddOk, DupTagFirst, DupTagSecond>;

struct StreamReq {
  int count;
};
struct StreamItem {
  int seq_num;
};
using CountStream =
    rfl::rpc::StreamProcedure<"stream.count", StreamReq, StreamItem, ErrB>;

using PingProc = rfl::rpc::Procedure<"sys.ping", rfl::Nothing, rfl::Nothing>;

struct DepthLeaf {
  int x;
};
struct DepthMid {
  DepthLeaf leaf;
};
struct DepthTop {
  DepthMid mid;
};

// Mirrors the Effect Playground CustomCat / CustomWc manifest schema shapes.
using FileName = rfl::Validator<
    std::string, rfl::Size<rfl::Minimum<5>>, rfl::Size<rfl::Maximum<25>>,
    rfl::PatternValidator<R"(^[a-zA-Z0-9_.-]+\.txt$)", "TxtFilename">>;

struct CustomCatRequest {
  rfl::Description<
      "The file to copy, such as \"hello.txt\", in the files directory.",
      FileName>
      input_file;
  rfl::Description<"The file to write the copy to, in the files directory.",
                   FileName>
      output_file;
};

struct CustomCatSuccess {
  rfl::Description<"How many bytes the output file holds.", int> bytes_copied;
};

struct IoFailed {
  rfl::Description<"What the system said.", std::string> message;
};

using CustomCatProc =
    rfl::rpc::Procedure<"CustomCat", CustomCatRequest, CustomCatSuccess,
                        rfl::rpc::InvalidParams, IoFailed>;

static std::string canonical_json(const std::string_view _raw) {
  const auto g = rfl::json::read<rfl::Generic>(_raw);
  EXPECT_TRUE(g.has_value()) << (g ? "" : g.error().what()) << "\n" << _raw;
  return g ? rfl::json::write(*g) : std::string{};
}

TEST(rpc_158, peer_single_batch_mixed_and_malformed_sync_async_parity) {
  using WireRouter = rfl::rpc::Router<rfl::SnakeCaseToCamelCase,
                                      rfl::NoExtraFields>;
  using WirePeer =
      rfl::rpc::jsonrpc::Peer<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;

  WireRouter router;
  int notif_count = 0;
  int observed_user_data = 0;
  std::vector<std::function<void()>> deferred_tasks;

  router
      .add<ManyErrProc>(
          [&](const rfl::rpc::Context& _ctx,
              const AddReq& _req) -> ManyErrProc::OutcomeType {
            if (_ctx.user_data != nullptr) {
              observed_user_data = *_ctx.user_data_as<int>();
            }
            if (_req.left_val < 0) {
              return ErrB{.code = 422, .message = "negative left"};
            }
            return AddOk{.sum_val = _req.left_val + _req.right_val};
          })
      .add_async<"math.mul", AddReq>(
          [&](const rfl::rpc::Context&, const AddReq& _req, auto _respond) {
            const int product = _req.left_val * _req.right_val;
            deferred_tasks.push_back(
                [_respond = std::move(_respond), product]() {
                  _respond(AddOk{.sum_val = product});
                });
          })
      .add<"sys.log", AddReq>([&](const AddReq&) {
        ++notif_count;
        return rfl::Nothing{};
      })
      .add<PingProc>([]() { return rfl::Nothing{}; });

  std::vector<std::string> invalid_frames;
  std::vector<rfl::rpc::jsonrpc::ParsedResponse> unmatched;
  WirePeer peer(router);
  peer.on_invalid_frame(
          [&](const std::string_view _frame, const rfl::Error&) {
            invalid_frames.emplace_back(_frame);
          })
      .on_unmatched_response(
          [&](const rfl::rpc::jsonrpc::ParsedResponse& _resp) {
            unmatched.push_back(_resp);
          });

  // 1. Single request with user_data + escaped string note (single Pass-1 scan).
  int tag_val = 777;
  const auto single_reply = peer.handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"math.add","params":{"leftVal":10,"rightVal":32,"note":"hello \"escaped\"\nworld"}})",
      &tag_val);
  ASSERT_TRUE(single_reply.has_value());
  EXPECT_EQ(*single_reply, R"({"jsonrpc":"2.0","id":1,"result":{"sumVal":42}})");
  EXPECT_EQ(observed_user_data, 777);

  // 2. Single notification produces no reply.
  const auto notif_reply = peer.handle_frame(
      R"({"jsonrpc":"2.0","method":"sys.log","params":{"leftVal":1,"rightVal":2}})");
  EXPECT_FALSE(notif_reply.has_value());
  EXPECT_EQ(notif_count, 1);

  // 3. Pending client call resolved by incoming single result + error response
  //    (error object decoded directly from scanned error_token).
  std::optional<rfl::rpc::jsonrpc::ParsedResponse> got_ok;
  std::optional<rfl::rpc::jsonrpc::ParsedResponse> got_err;
  const auto req_ok = peer.prepare_request(
      rfl::rpc::RequestId(101), "remote.ok",
      [&](const rfl::rpc::jsonrpc::ParsedResponse& _r) { got_ok = _r; });
  const auto req_err = peer.prepare_request(
      rfl::rpc::RequestId(102), "remote.err",
      [&](const rfl::rpc::jsonrpc::ParsedResponse& _r) { got_err = _r; });
  (void)req_ok;
  (void)req_err;
  EXPECT_EQ(peer.pending_count(), 2u);

  EXPECT_FALSE(
      peer.handle_frame(R"({"jsonrpc":"2.0","id":101,"result":{"sumVal":9}})")
          .has_value());
  ASSERT_TRUE(got_ok.has_value());
  EXPECT_TRUE(got_ok->is_ok());
  EXPECT_EQ((got_ok->result_as<AddOk, rfl::SnakeCaseToCamelCase>()->sum_val),
            9);

  EXPECT_FALSE(
      peer.handle_frame(
              R"({"jsonrpc":"2.0","id":102,"error":{"code":-32001,"message":"boom","data":{"_tag":"ErrB","code":422,"message":"bad"}}})")
          .has_value());
  ASSERT_TRUE(got_err.has_value());
  EXPECT_TRUE(got_err->is_error());
  EXPECT_EQ(got_err->error->code, -32001);
  EXPECT_EQ(got_err->error->message, "boom");
  ASSERT_TRUE(got_err->error->data.has_value());
  EXPECT_EQ(peer.pending_count(), 0u);

  // Unmatched response routes to on_unmatched_response.
  EXPECT_FALSE(
      peer.handle_frame(R"({"jsonrpc":"2.0","id":999,"result":null})")
          .has_value());
  ASSERT_EQ(unmatched.size(), 1u);
  EXPECT_EQ(unmatched[0].id.str(), "999");

  // 4. Large pure-request batch (32 items) — sync & async preserve exact order.
  std::string big_batch = "[";
  for (int i = 0; i < 32; ++i) {
    if (i > 0) big_batch += ",";
    big_batch += R"({"jsonrpc":"2.0","id":)" + std::to_string(i + 1) +
                 R"(,"method":"math.add","params":{"leftVal":)" +
                 std::to_string(i) + R"(,"rightVal":10}})";
  }
  big_batch += "]";

  const auto big_sync_reply = peer.handle_frame(big_batch);
  ASSERT_TRUE(big_sync_reply.has_value());
  const auto big_sync_arr =
      rfl::json::read<rfl::Generic>(*big_sync_reply)->to_array().value();
  ASSERT_EQ(big_sync_arr.size(), 32u);
  for (int i = 0; i < 32; ++i) {
    const auto item = big_sync_arr[static_cast<std::size_t>(i)]
                          .to_object()
                          .value();
    EXPECT_EQ(item.get("id").value().to_int().value(), i + 1);
    EXPECT_EQ(item.get("result")
                  .value()
                  .to_object()
                  .value()
                  .get("sumVal")
                  .value()
                  .to_int()
                  .value(),
              i + 10);
  }

  std::optional<std::string> big_async_reply;
  int big_async_done = 0;
  peer.handle_frame_async(
      big_batch, [&](std::string _out) { big_async_reply = std::move(_out); },
      [&]() { ++big_async_done; });
  EXPECT_EQ(big_async_done, 1);
  ASSERT_TRUE(big_async_reply.has_value());
  EXPECT_EQ(*big_async_reply, *big_sync_reply);

  // 5. Pure-response batch resolves all pending calls with zero emitted reply.
  int resp_batch_hits = 0;
  (void)peer.prepare_request(
      rfl::rpc::RequestId(201), "r1",
      [&](const rfl::rpc::jsonrpc::ParsedResponse& _r) {
        EXPECT_TRUE(_r.is_ok());
        ++resp_batch_hits;
      });
  (void)peer.prepare_request(
      rfl::rpc::RequestId(202), "r2",
      [&](const rfl::rpc::jsonrpc::ParsedResponse& _r) {
        EXPECT_TRUE(_r.is_ok());
        ++resp_batch_hits;
      });
  EXPECT_FALSE(
      peer.handle_frame(
              R"([{"jsonrpc":"2.0","id":201,"result":1},{"jsonrpc":"2.0","id":202,"result":2}])")
          .has_value());
  EXPECT_EQ(resp_batch_hits, 2);
  EXPECT_EQ(peer.pending_count(), 0u);

  // 6. Mixed batch (sync): request + response + notification + invalid request
  //    + malformed response + request2.
  bool mixed_resp_resolved = false;
  (void)peer.prepare_request(
      rfl::rpc::RequestId(301), "m",
      [&](const rfl::rpc::jsonrpc::ParsedResponse& _r) {
        mixed_resp_resolved = _r.is_ok();
      });
  const std::size_t invalid_before = invalid_frames.size();
  const std::string mixed_frame =
      R"([)"
      R"({"jsonrpc":"2.0","id":10,"method":"math.add","params":{"leftVal":2,"rightVal":3}},)"
      R"({"jsonrpc":"2.0","id":301,"result":true},)"
      R"({"jsonrpc":"2.0","method":"sys.log","params":{"leftVal":0,"rightVal":0}},)"
      R"({"jsonrpc":"2.0","id":11,"method":123},)"
      R"({"jsonrpc":"2.0","id":302,"result":1,"error":{"code":-1,"message":"both"}},)"
      R"({"jsonrpc":"2.0","id":12,"method":"sys.ping"})"
      R"(])";
  const auto mixed_reply = peer.handle_frame(mixed_frame);
  EXPECT_TRUE(mixed_resp_resolved);
  EXPECT_EQ(notif_count, 2);
  EXPECT_EQ(invalid_frames.size(), invalid_before + 1u);
  ASSERT_TRUE(mixed_reply.has_value());
  const auto mixed_arr =
      rfl::json::read<rfl::Generic>(*mixed_reply)->to_array().value();
  ASSERT_EQ(mixed_arr.size(), 3u);
  EXPECT_EQ(mixed_arr[0].to_object().value().get("id").value().to_int().value(),
            10);
  EXPECT_EQ(mixed_arr[1]
                .to_object()
                .value()
                .get("error")
                .value()
                .to_object()
                .value()
                .get("code")
                .value()
                .to_int()
                .value(),
            -32600);
  EXPECT_EQ(mixed_arr[2].to_object().value().get("id").value().to_int().value(),
            12);

  // 7. Async mixed batch with deferred handler completing AFTER
  //    handle_frame_async returns (proves BoundaryBuf/ScannedParams lifetime
  //    safety across deferred async completion).
  bool async_resp_resolved = false;
  (void)peer.prepare_request(
      rfl::rpc::RequestId(401), "a",
      [&](const rfl::rpc::jsonrpc::ParsedResponse& _r) {
        async_resp_resolved = _r.is_ok();
      });
  std::optional<std::string> deferred_reply;
  int deferred_done = 0;
  peer.handle_frame_async(
      R"([)"
      R"({"jsonrpc":"2.0","id":50,"method":"math.mul","params":{"leftVal":6,"rightVal":7}},)"
      R"({"jsonrpc":"2.0","id":401,"result":"ok"},)"
      R"({"jsonrpc":"2.0","id":51,"method":"math.add","params":{"leftVal":1,"rightVal":2}})"
      R"(])",
      [&](std::string _out) { deferred_reply = std::move(_out); },
      [&]() { ++deferred_done; });
  EXPECT_TRUE(async_resp_resolved);
  EXPECT_EQ(deferred_done, 0);
  EXPECT_FALSE(deferred_reply.has_value());
  ASSERT_EQ(deferred_tasks.size(), 1u);
  deferred_tasks[0]();
  deferred_tasks.clear();
  EXPECT_EQ(deferred_done, 1);
  ASSERT_TRUE(deferred_reply.has_value());
  EXPECT_EQ(
      *deferred_reply,
      R"([{"jsonrpc":"2.0","id":50,"result":{"sumVal":42}},{"jsonrpc":"2.0","id":51,"result":{"sumVal":3}}])");

  // 8. Empty batch `[]`, malformed JSON, and primitive root with Router:
  //    invokes on_invalid_frame AND emits JSON-RPC error envelope (sync+async).
  for (const std::string_view bad_frame :
       {std::string_view("[]"), std::string_view("{not valid"),
        std::string_view("123"), std::string_view(R"("str")")}) {
    const std::size_t inv_sync_before = invalid_frames.size();
    const auto sync_err = peer.handle_frame(bad_frame);
    ASSERT_TRUE(sync_err.has_value()) << bad_frame;
    EXPECT_EQ(invalid_frames.size(), inv_sync_before + 1u) << bad_frame;

    const std::size_t inv_async_before = invalid_frames.size();
    std::optional<std::string> async_err;
    int done_cnt = 0;
    peer.handle_frame_async(
        bad_frame, [&](std::string _out) { async_err = std::move(_out); },
        [&]() { ++done_cnt; });
    EXPECT_EQ(done_cnt, 1) << bad_frame;
    EXPECT_EQ(invalid_frames.size(), inv_async_before + 1u) << bad_frame;
    ASSERT_TRUE(async_err.has_value()) << bad_frame;
    EXPECT_EQ(*async_err, *sync_err) << bad_frame;

    const int expected_code = (bad_frame == "{not valid") ? -32700 : -32600;
    const auto err_obj = rfl::json::read<rfl::Generic>(*sync_err)
                             ->to_object()
                             .value()
                             .get("error")
                             .value()
                             .to_object()
                             .value();
    EXPECT_EQ(err_obj.get("code").value().to_int().value(), expected_code)
        << bad_frame;
  }

  // 9. Raw Peer without Router: handles requests, notifications, batches, and
  //    invalid frames without emitting replies.
  int raw_reqs = 0;
  int raw_notifs = 0;
  int raw_invalids = 0;
  WirePeer raw_peer;
  raw_peer
      .on_request([&](const rfl::rpc::jsonrpc::ParsedRequest& _req) {
        EXPECT_EQ(_req.method, "raw.op");
        ++raw_reqs;
      })
      .on_notification([&](const rfl::rpc::jsonrpc::ParsedNotification& _n) {
        EXPECT_EQ(_n.method, "raw.note");
        ++raw_notifs;
      })
      .on_invalid_frame([&](std::string_view, const rfl::Error&) {
        ++raw_invalids;
      });

  EXPECT_FALSE(
      raw_peer
          .handle_frame(R"({"jsonrpc":"2.0","id":1,"method":"raw.op","params":{}})")
          .has_value());
  EXPECT_FALSE(
      raw_peer
          .handle_frame(
              R"([{"jsonrpc":"2.0","id":2,"method":"raw.op"},{"jsonrpc":"2.0","method":"raw.note"}])")
          .has_value());
  EXPECT_EQ(raw_reqs, 2);
  EXPECT_EQ(raw_notifs, 1);

  for (const std::string_view bad_frame :
       {std::string_view("[]"), std::string_view("{bad"),
        std::string_view("42")}) {
    const int before = raw_invalids;
    int done = 0;
    std::vector<std::string> emitted;
    raw_peer.handle_frame_async(
        bad_frame, [&](std::string _s) { emitted.push_back(std::move(_s)); },
        [&]() { ++done; });
    EXPECT_EQ(done, 1);
    EXPECT_TRUE(emitted.empty());
    EXPECT_EQ(raw_invalids, before + 1);
  }
}

TEST(rpc_158, router_max_depth_guard_preserves_depth_enforcement) {
  rfl::rpc::Router<rfl::MaxDepth<2>> router;
  router.add<"check.leaf", DepthLeaf>([](const DepthLeaf& _l) { return _l; });
  router.add<"check.top", DepthTop>([](const DepthTop& _t) { return _t; });

  // Depth 1 object succeeds under MaxDepth<2>.
  const auto ok_reply = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"check.leaf","params":{"x":5}})",
      router);
  ASSERT_TRUE(ok_reply.has_value());
  EXPECT_EQ(*ok_reply, R"({"jsonrpc":"2.0","id":1,"result":{"x":5}})");

  // Depth 3 object inside params exceeds MaxDepth<2> -> rejected even though
  // outer frame was Pass-1 scanned at default depth.
  const auto deep_reply = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"check.top","params":{"mid":{"leaf":{"x":5}}}})",
      router);
  ASSERT_TRUE(deep_reply.has_value());
  EXPECT_NE(deep_reply->find(R"("error":)"), std::string::npos) << *deep_reply;

  // Over-deep skipped unknown field inside params also rejected by MaxDepth<2>.
  const auto deep_skip_reply = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"check.leaf","params":{"x":5,"extra":{"a":{"b":1}}}})",
      router);
  ASSERT_TRUE(deep_skip_reply.has_value());
  EXPECT_NE(deep_skip_reply->find(R"("error":)"), std::string::npos)
      << *deep_skip_reply;
}

TEST(rpc_158, decode_outcome_single_pass_tagged_union_and_fallbacks) {
  // 1. 6 distinct plain domain errors -> single-pass TaggedUnion fast path.
  const auto make_err_resp = [](const std::string& _data_json) {
    const std::string frame =
        R"({"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"fail","data":)" +
        _data_json + R"(}})";
    auto parsed = rfl::rpc::jsonrpc::decode_response(frame);
    EXPECT_TRUE(parsed.has_value()) << frame;
    return std::move(*parsed);
  };

  {
    const auto resp = make_err_resp(R"({"_tag":"ErrA","msgA":"first"})");
    const auto out =
        resp.decode_outcome<ManyErrProc, rfl::SnakeCaseToCamelCase,
                            rfl::NoExtraFields>();
    ASSERT_TRUE(out.has_value());
    ASSERT_TRUE(std::holds_alternative<ErrA>(out->storage()));
    EXPECT_EQ(std::get<ErrA>(out->storage()).msg_a, "first");
  }
  {
    const auto resp = make_err_resp(R"({"_tag":"ErrD","indices":[1,2,3]})");
    const auto out =
        resp.decode_outcome<ManyErrProc, rfl::SnakeCaseToCamelCase,
                            rfl::NoExtraFields>();
    ASSERT_TRUE(out.has_value());
    ASSERT_TRUE(std::holds_alternative<ErrD>(out->storage()));
    EXPECT_EQ(std::get<ErrD>(out->storage()).indices,
              (std::vector<int>{1, 2, 3}));
  }
  {
    const auto resp =
        make_err_resp(R"({"_tag":"FinalFailure","message":"last"})");
    const auto out =
        resp.decode_outcome<ManyErrProc, rfl::SnakeCaseToCamelCase,
                            rfl::NoExtraFields>();
    ASSERT_TRUE(out.has_value());
    ASSERT_TRUE(std::holds_alternative<ErrF>(out->storage()));
    EXPECT_EQ(std::get<ErrF>(out->storage()).message, "last");
  }

  // 2. Non-object error.data and unknown _tag fall back losslessly to RpcError.
  for (const std::string& raw_data :
       {std::string(R"("plain string")"), std::string("42"),
        std::string("null"), std::string("[1,2]"),
        std::string(R"({"_tag":"UnknownErr","x":1})"),
        std::string(R"({"_tag":"ErrA","wrongField":99})")}) {
    const auto resp = make_err_resp(raw_data);
    const auto out =
        resp.decode_outcome<ManyErrProc, rfl::SnakeCaseToCamelCase,
                            rfl::NoExtraFields>();
    ASSERT_TRUE(out.has_value()) << raw_data;
    ASSERT_TRUE(std::holds_alternative<rfl::rpc::RpcError>(out->storage()))
        << raw_data;
    const auto& rpc_err = std::get<rfl::rpc::RpcError>(out->storage());
    EXPECT_EQ(rpc_err.code, -32000);
    if (raw_data == "null") {
      EXPECT_FALSE(rpc_err.data.has_value());
    } else {
      ASSERT_TRUE(rpc_err.data.has_value());
      EXPECT_EQ(rpc_err.data->str(), raw_data);
    }
  }

  // 3. Nested TaggedUnion domain error -> single-scan token-reusing fallback.
  {
    const auto resp =
        make_err_resp(R"({"_tag":"InnerSubErr2","subTwo":99})");
    const auto out =
        resp.decode_outcome<NestedTuErrProc, rfl::SnakeCaseToCamelCase,
                            rfl::NoExtraFields>();
    ASSERT_TRUE(out.has_value());
    ASSERT_TRUE(std::holds_alternative<NestedSubUnion>(out->storage()));
    const auto& nested = std::get<NestedSubUnion>(out->storage());
    EXPECT_EQ(rfl::get<InnerSubErr2>(nested.variant()).sub_two, 99);
  }
  {
    const auto resp = make_err_resp(R"({"_tag":"ErrA","msgA":"sibling"})");
    const auto out =
        resp.decode_outcome<NestedTuErrProc, rfl::SnakeCaseToCamelCase,
                            rfl::NoExtraFields>();
    ASSERT_TRUE(out.has_value());
    ASSERT_TRUE(std::holds_alternative<ErrA>(out->storage()));
    EXPECT_EQ(std::get<ErrA>(out->storage()).msg_a, "sibling");
  }

  // 4. Duplicate wire tags -> DomainErrorsUniqueTags is false -> single-scan
  //    token-reusing sequential fallback preserves first-match precedence.
  {
    const auto resp1 =
        make_err_resp(R"({"_tag":"SharedTag","firstOnly":7})");
    const auto out1 =
        resp1.decode_outcome<DupTagProc, rfl::SnakeCaseToCamelCase,
                             rfl::NoExtraFields>();
    ASSERT_TRUE(out1.has_value());
    ASSERT_TRUE(std::holds_alternative<DupTagFirst>(out1->storage()));
    EXPECT_EQ(std::get<DupTagFirst>(out1->storage()).first_only, 7);

    const auto resp2 =
        make_err_resp(R"({"_tag":"SharedTag","secondOnly":"hi"})");
    const auto out2 =
        resp2.decode_outcome<DupTagProc, rfl::SnakeCaseToCamelCase,
                             rfl::NoExtraFields>();
    ASSERT_TRUE(out2.has_value());
    ASSERT_TRUE(std::holds_alternative<DupTagSecond>(out2->storage()));
    EXPECT_EQ(std::get<DupTagSecond>(out2->storage()).second_only, "hi");
  }
}

TEST(rpc_158, effect_streaming_envelopes_wire_parity) {
  rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields> router;
  router
      .add<"op.ok", AddReq>([](const AddReq& _r) {
        return AddOk{.sum_val = _r.left_val + _r.right_val};
      })
      .add<"op.fail_typed", rfl::Nothing>([]() {
        return rfl::rpc::Response::fail(
            rfl::json::Raw::from_trusted_string(R"({"_tag":"ErrB","code":400,"message":"nope"})"),
            "nope", 400);
      })
      .add<"op.fail_null", rfl::Nothing>([]() {
        return rfl::rpc::Response::error(500, "bare failure", std::nullopt);
      })
      .add<"op.die_bad_utf8", rfl::Nothing>([]() {
        std::string bad = "bad";
        bad.push_back(static_cast<char>(0xFF));
        bad.push_back(static_cast<char>(0xFE));
        bad += "msg";
        return rfl::rpc::Response::die(std::move(bad), -32603, "CustomErr");
      })
      .add<"op.intr_with_id", rfl::Nothing>(
          []() { return rfl::rpc::Response::interrupt(42); })
      .add<"op.intr_no_id", rfl::Nothing>(
          []() { return rfl::rpc::Response::interrupt(std::nullopt); })
      .add_stream<CountStream>(
          [](const StreamReq& _req,
             rfl::rpc::ChunkSink<StreamItem, rfl::SnakeCaseToCamelCase,
                                 rfl::NoExtraFields>& _sink) {
            std::vector<StreamItem> batch;
            for (int i = 0; i < _req.count; ++i) {
              batch.push_back(StreamItem{.seq_num = i});
            }
            _sink.emit_batch(batch);
          });

  // ---- Effect JSON-RPC dialect ----
  {
    const auto req = rfl::rpc::effect::jsonrpc::encode_request<
        rfl::SnakeCaseToCamelCase>(rfl::rpc::RequestId(1), "op.ok",
                                   AddReq{.left_val = 3, .right_val = 4});
    EXPECT_EQ(
        req,
        R"({"jsonrpc":"2.0","id":1,"method":"op.ok","params":{"leftVal":3,"rightVal":4}})");

    const auto ok = rfl::rpc::effect::jsonrpc::handle_frame(req, router);
    ASSERT_TRUE(ok.has_value());
    EXPECT_EQ(*ok, R"({"jsonrpc":"2.0","id":1,"result":{"sumVal":7}})");

    const auto fail_typed = rfl::rpc::effect::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":2,"method":"op.fail_typed","params":{}})",
        router);
    ASSERT_TRUE(fail_typed.has_value());
    EXPECT_EQ(
        *fail_typed,
        R"({"jsonrpc":"2.0","id":2,"error":{"_tag":"Cause","code":400,"message":"nope","data":[{"_tag":"Fail","error":{"_tag":"ErrB","code":400,"message":"nope"}}]}})");

    const auto fail_null = rfl::rpc::effect::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":3,"method":"op.fail_null","params":{}})",
        router);
    ASSERT_TRUE(fail_null.has_value());
    EXPECT_EQ(
        *fail_null,
        R"({"jsonrpc":"2.0","id":3,"error":{"_tag":"Cause","code":500,"message":"bare failure","data":[{"_tag":"Fail","error":null}]}})");

    const auto die_utf8 = rfl::rpc::effect::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":4,"method":"op.die_bad_utf8","params":{}})",
        router);
    ASSERT_TRUE(die_utf8.has_value());
    EXPECT_EQ(
        *die_utf8,
        R"({"jsonrpc":"2.0","id":4,"error":{"_tag":"Cause","code":0,"message":"bad??msg","data":[{"_tag":"Die","defect":{"name":"CustomErr","message":"bad??msg"}}]}})");

    const auto intr_id = rfl::rpc::effect::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":5,"method":"op.intr_with_id","params":{}})",
        router);
    ASSERT_TRUE(intr_id.has_value());
    EXPECT_EQ(
        *intr_id,
        R"({"jsonrpc":"2.0","id":5,"error":{"_tag":"Cause","code":0,"message":"Interrupted","data":[{"_tag":"Interrupt","fiberId":42}]}})");

    const auto intr_none = rfl::rpc::effect::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":6,"method":"op.intr_no_id","params":{}})",
        router);
    ASSERT_TRUE(intr_none.has_value());
    EXPECT_EQ(
        *intr_none,
        R"({"jsonrpc":"2.0","id":6,"error":{"_tag":"Cause","code":0,"message":"Interrupted","data":[{"_tag":"Interrupt"}]}})");

    EXPECT_EQ(rfl::rpc::effect::jsonrpc::encode_ping(),
              R"({"jsonrpc":"2.0","method":"@effect/rpc/Ping"})");
    EXPECT_EQ(
        rfl::rpc::effect::jsonrpc::encode_interrupt(rfl::rpc::RequestId(7)),
        R"({"jsonrpc":"2.0","method":"@effect/rpc/Interrupt","params":{"requestId":7}})");
    EXPECT_EQ(
        rfl::rpc::effect::jsonrpc::encode_ack(rfl::rpc::RequestId("abc")),
        R"({"jsonrpc":"2.0","method":"@effect/rpc/Ack","params":{"requestId":"abc"}})");

    const auto pong = rfl::rpc::effect::jsonrpc::handle_frame(
        rfl::rpc::effect::jsonrpc::encode_ping(), router);
    ASSERT_TRUE(pong.has_value());
    EXPECT_EQ(*pong, R"({"jsonrpc":"2.0","method":"@effect/rpc/Pong"})");

    const auto parse_err =
        rfl::rpc::effect::jsonrpc::handle_frame("{bad", router);
    ASSERT_TRUE(parse_err.has_value());
    EXPECT_NE(
        parse_err->find(
            R"({"jsonrpc":"2.0","id":-32603,"error":{"_tag":"Defect","code":1,"message":"A defect occurred","data":{"name":"Error","message":"Unparseable frame:)"),
        std::string::npos)
        << *parse_err;

    std::vector<std::string> stream_frames;
    rfl::rpc::effect::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":8,"method":"stream.count","params":{"count":2}})",
        router,
        [&](std::string _f) { stream_frames.push_back(std::move(_f)); });
    ASSERT_EQ(stream_frames.size(), 2u);
    EXPECT_EQ(
        stream_frames[0],
        R"({"jsonrpc":"2.0","chunk":true,"id":8,"result":[{"seqNum":0},{"seqNum":1}]})");
    EXPECT_EQ(stream_frames[1], R"({"jsonrpc":"2.0","id":8,"result":null})");
  }

  // ---- Effect Native JSON dialect ----
  {
    const auto req = rfl::rpc::effect::json::encode_request<
        rfl::SnakeCaseToCamelCase>(rfl::rpc::RequestId("1"), "op.ok",
                                   AddReq{.left_val = 5, .right_val = 6});
    EXPECT_EQ(
        req,
        R"({"_tag":"Request","id":"1","tag":"op.ok","payload":{"leftVal":5,"rightVal":6},"headers":[]})");

    const auto ok = rfl::rpc::effect::json::handle_frame(req, router);
    ASSERT_TRUE(ok.has_value());
    EXPECT_EQ(
        *ok,
        R"({"_tag":"Exit","requestId":"1","exit":{"_tag":"Success","value":{"sumVal":11}}})");

    const auto fail_typed = rfl::rpc::effect::json::handle_frame(
        R"({"_tag":"Request","id":"2","tag":"op.fail_typed","payload":{}})",
        router);
    ASSERT_TRUE(fail_typed.has_value());
    EXPECT_EQ(
        *fail_typed,
        R"({"_tag":"Exit","requestId":"2","exit":{"_tag":"Failure","cause":[{"_tag":"Fail","error":{"_tag":"ErrB","code":400,"message":"nope"}}]}})");

    const auto fail_null = rfl::rpc::effect::json::handle_frame(
        R"({"_tag":"Request","id":"3","tag":"op.fail_null","payload":{}})",
        router);
    ASSERT_TRUE(fail_null.has_value());
    EXPECT_EQ(
        *fail_null,
        R"({"_tag":"Exit","requestId":"3","exit":{"_tag":"Failure","cause":[{"_tag":"Fail","error":null}]}})");

    const auto die_utf8 = rfl::rpc::effect::json::handle_frame(
        R"({"_tag":"Request","id":"4","tag":"op.die_bad_utf8","payload":{}})",
        router);
    ASSERT_TRUE(die_utf8.has_value());
    EXPECT_EQ(
        *die_utf8,
        R"({"_tag":"Exit","requestId":"4","exit":{"_tag":"Failure","cause":[{"_tag":"Die","defect":{"name":"CustomErr","message":"bad??msg"}}]}})");

    const auto intr_id = rfl::rpc::effect::json::handle_frame(
        R"({"_tag":"Request","id":"5","tag":"op.intr_with_id","payload":{}})",
        router);
    ASSERT_TRUE(intr_id.has_value());
    EXPECT_EQ(
        *intr_id,
        R"({"_tag":"Exit","requestId":"5","exit":{"_tag":"Failure","cause":[{"_tag":"Interrupt","fiberId":42}]}})");

    const auto intr_none = rfl::rpc::effect::json::handle_frame(
        R"({"_tag":"Request","id":"6","tag":"op.intr_no_id","payload":{}})",
        router);
    ASSERT_TRUE(intr_none.has_value());
    EXPECT_EQ(
        *intr_none,
        R"({"_tag":"Exit","requestId":"6","exit":{"_tag":"Failure","cause":[{"_tag":"Interrupt"}]}})");

    EXPECT_EQ(rfl::rpc::effect::json::encode_ping(), R"({"_tag":"Ping"})");
    const auto pong = rfl::rpc::effect::json::handle_frame(
        rfl::rpc::effect::json::encode_ping(), router);
    ASSERT_TRUE(pong.has_value());
    EXPECT_EQ(*pong, R"({"_tag":"Pong"})");

    std::vector<std::string> stream_frames;
    rfl::rpc::effect::json::handle_frame(
        R"({"_tag":"Request","id":"8","tag":"stream.count","payload":{"count":2}})",
        router,
        [&](std::string _f) { stream_frames.push_back(std::move(_f)); });
    ASSERT_EQ(stream_frames.size(), 2u);
    EXPECT_EQ(
        stream_frames[0],
        R"({"_tag":"Chunk","requestId":"8","values":[{"seqNum":0},{"seqNum":1}]})");
    EXPECT_EQ(
        stream_frames[1],
        R"({"_tag":"Exit","requestId":"8","exit":{"_tag":"Success","value":null}})");
  }
}

TEST(rpc_158, single_pass_to_manifest_flags_and_structure_parity) {
  // 1. Empty Group<> emits exact minimal manifest with "$defs": {}.
  const auto empty_compact = rfl::rpc::to_manifest<rfl::rpc::Group<>>();
  EXPECT_EQ(
      empty_compact,
      R"({"manifestVersion":1,"jsonSchemaDialect":"https://json-schema.org/draft/2020-12/schema","procedures":[],"$defs":{}})");

  // 2. Mixed unary + streaming + Nothing + regex/validator Effect-shape group.
  using Api =
      rfl::rpc::Group<CustomCatProc, CountStream, PingProc, ManyErrProc>;

  const auto compact =
      rfl::rpc::to_manifest<Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
          rfl::json::write_default);
  const auto pretty =
      rfl::rpc::to_manifest<Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
          rfl::json::pretty);
  const auto pretty2 =
      rfl::rpc::to_manifest<Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
          rfl::json::pretty_two_spaces);
  const auto with_nl =
      rfl::rpc::to_manifest<Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
          rfl::json::pretty | rfl::json::newline_at_end);
  const auto esc_slashes =
      rfl::rpc::to_manifest<Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
          rfl::json::escape_slashes);

  ASSERT_FALSE(with_nl.empty());
  EXPECT_EQ(with_nl.back(), '\n');
  EXPECT_EQ(with_nl.substr(0, with_nl.size() - 1u), pretty);
  EXPECT_NE(esc_slashes.find(R"(\/\/json-schema.org\/)"), std::string::npos);

  const std::string canon_compact = canonical_json(compact);
  EXPECT_EQ(canonical_json(pretty), canon_compact);
  EXPECT_EQ(canonical_json(pretty2), canon_compact);
  EXPECT_EQ(canonical_json(esc_slashes), canon_compact);

  const auto root = rfl::json::read<rfl::Generic>(compact)->to_object().value();
  EXPECT_EQ(root.get("manifestVersion").value().to_int().value(), 1);
  EXPECT_EQ(root.get("jsonSchemaDialect").value().to_string().value(),
            "https://json-schema.org/draft/2020-12/schema");

  const auto procs = root.get("procedures").value().to_array().value();
  ASSERT_EQ(procs.size(), 4u);
  EXPECT_EQ(procs[0].to_object().value().get("name").value().to_string().value(),
            "CustomCat");
  EXPECT_EQ(procs[0].to_object().value().get("kind").value().to_string().value(),
            "unary");
  EXPECT_EQ(procs[1].to_object().value().get("name").value().to_string().value(),
            "stream.count");
  EXPECT_EQ(procs[1].to_object().value().get("kind").value().to_string().value(),
            "stream");
  EXPECT_TRUE(procs[1].to_object().value().get("chunk").has_value());
  EXPECT_FALSE(procs[1].to_object().value().get("success").has_value());
  EXPECT_TRUE(procs[2].to_object().value().get("payload").value().is_null());
  EXPECT_TRUE(procs[2].to_object().value().get("success").value().is_null());

  // Custom Tag ("FinalFailure") recorded in errors array, all $refs resolve,
  // and $defs keys are strictly sorted lexicographically.
  const auto math_errs =
      procs[3].to_object().value().get("errors").value().to_array().value();
  ASSERT_EQ(math_errs.size(), 6u);
  EXPECT_EQ(
      math_errs[5].to_object().value().get("tag").value().to_string().value(),
      "FinalFailure");

  const auto defs = root.get("$defs").value().to_object().value();
  ASSERT_FALSE(defs.empty());
  std::string prev_key;
  for (const auto& [k, v] : defs) {
    (void)v;
    if (!prev_key.empty()) {
      EXPECT_LT(prev_key, k) << "$defs keys must be lexicographically sorted";
    }
    prev_key = k;
  }
}

// Lane 15 P1-2: NoFieldNames decode_outcome with domain errors placing `_tag`
// at different positional indices must compile and decode via single-error fold.
struct PosTagErr0 {
  rfl::Literal<"PosTagErr0"> _tag{};
  int code = 0;
};
struct PosTagErr1 {
  int code = 0;
  rfl::Literal<"PosTagErr1"> _tag{};
};
using MismatchedTagPosProc =
    rfl::rpc::Procedure<"pos.mismatch", rfl::Nothing, int, PosTagErr0,
                        PosTagErr1>;

TEST(rpc_158_parity, no_field_names_mismatched_domain_error_tag_positions) {
  auto make_pos_err = [](const std::string& raw_data) {
    const auto parsed = rfl::rpc::jsonrpc::decode_response(
        R"({"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"e","data":)" +
        raw_data + "}}");
    EXPECT_TRUE(parsed.has_value());
    return parsed.value();
  };
  const auto out0 =
      make_pos_err(R"(["PosTagErr0",7])")
          .decode_outcome<MismatchedTagPosProc, rfl::NoFieldNames>();
  ASSERT_TRUE(out0.has_value());
  ASSERT_TRUE(std::holds_alternative<PosTagErr0>(out0->storage()));
  EXPECT_EQ(std::get<PosTagErr0>(out0->storage()).code, 7);

  const auto out1 =
      make_pos_err(R"([9,"PosTagErr1"])")
          .decode_outcome<MismatchedTagPosProc, rfl::NoFieldNames>();
  ASSERT_TRUE(out1.has_value());
  ASSERT_TRUE(std::holds_alternative<PosTagErr1>(out1->storage()));
  EXPECT_EQ(std::get<PosTagErr1>(out1->storage()).code, 9);
}

}  // namespace test_rpc_158_parity
