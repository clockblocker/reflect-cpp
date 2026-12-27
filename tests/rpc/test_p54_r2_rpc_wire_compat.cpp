#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/compat.hpp>
#include <rfl/rpc/effect.hpp>
#include <rfl/rpc/jsonrpc.hpp>

namespace test_p54_r2_rpc_wire_compat {

struct NumberPayload {
  double value = 0.0;
};

struct TextPayload {
  std::string text{};
};

struct NumberResult {
  double doubled = 0.0;
};

using NumberProc =
    rfl::rpc::Procedure<"math.double", NumberPayload, NumberResult>;

// ============================================================================
// SIMP-353: Async transport callback exception propagation in JsonFrame.hpp
// ============================================================================

TEST(p54_r2_rpc_wire_compat, simp353_single_and_batch_async_emit_throws) {
  rfl::rpc::Router router;
  router.add<"ping">([]() { return 1; });
  router.add<"boom">([]() -> int { throw std::runtime_error("handler boom"); });
  router.add_async<"respond_then_throw">(
      [](const rfl::rpc::Context&, auto _respond) {
        _respond(42);
        throw std::runtime_error("post-completion throw");
      });

  // 1. Single JSON-RPC 2.0 request: throwing _emit must propagate, on_done once.
  {
    int done_calls = 0;
    EXPECT_THROW(
        rfl::rpc::jsonrpc::handle_frame_async(
            R"({"jsonrpc":"2.0","id":1,"method":"ping"})", router,
            [](std::string) { throw std::runtime_error("write failed"); },
            [&]() { ++done_calls; }),
        std::runtime_error);
    EXPECT_EQ(done_calls, 1);
  }

  // 2. Single Effect JSON-RPC & Native JSON requests: throwing _emit propagates.
  {
    int done_calls = 0;
    EXPECT_THROW(
        rfl::rpc::effect::jsonrpc::handle_frame_async(
            R"({"jsonrpc":"2.0","id":2,"method":"ping","params":{}})", router,
            [](std::string) { throw std::runtime_error("effect jrpc write"); },
            [&]() { ++done_calls; }),
        std::runtime_error);
    EXPECT_EQ(done_calls, 1);
  }
  {
    int done_calls = 0;
    EXPECT_THROW(
        rfl::rpc::effect::json::handle_frame_async(
            R"({"_tag":"Request","id":"3","tag":"ping","payload":{}})", router,
            [](std::string) { throw std::runtime_error("effect json write"); },
            [&]() { ++done_calls; }),
        std::runtime_error);
    EXPECT_EQ(done_calls, 1);
  }

  // 3. Batch JSON-RPC 2.0 request: throwing _emit propagates, on_done once.
  {
    int done_calls = 0;
    EXPECT_THROW(
        rfl::rpc::jsonrpc::handle_frame_async(
            R"([{"jsonrpc":"2.0","id":1,"method":"ping"},{"jsonrpc":"2.0","id":2,"method":"ping"}])",
            router,
            [](std::string) { throw std::runtime_error("batch write failed"); },
            [&]() { ++done_calls; }),
        std::runtime_error);
    EXPECT_EQ(done_calls, 1);
  }

  // 4. Batch request where an async handler responds synchronously then throws:
  //    post-completion exception propagates (not swallowed) and on_done runs once.
  {
    int done_calls = 0;
    std::vector<std::string> emitted;
    EXPECT_THROW(
        rfl::rpc::jsonrpc::handle_frame_async(
            R"([{"jsonrpc":"2.0","id":10,"method":"respond_then_throw"},{"jsonrpc":"2.0","id":11,"method":"ping"}])",
            router,
            [&](std::string _out) { emitted.push_back(std::move(_out)); },
            [&]() { ++done_calls; }),
        std::runtime_error);
    EXPECT_EQ(done_calls, 1);
  }

  // 5. Control: handler throwing BEFORE completion is still encoded as -32603.
  {
    int done_calls = 0;
    std::vector<std::string> emitted;
    EXPECT_NO_THROW(rfl::rpc::jsonrpc::handle_frame_async(
        R"({"jsonrpc":"2.0","id":5,"method":"boom"})", router,
        [&](std::string _out) { emitted.push_back(std::move(_out)); },
        [&]() { ++done_calls; }));
    EXPECT_EQ(done_calls, 1);
    ASSERT_EQ(emitted.size(), 1U);
    EXPECT_NE(emitted[0].find("-32603"), std::string::npos) << emitted[0];
  }
}

// ============================================================================
// SIMP-356: Encode-before-register in Client & Peer prepare_request/prepare_call
// ============================================================================

TEST(p54_r2_rpc_wire_compat, simp356_client_and_peer_no_pending_leak_and_id_reuse) {
  namespace jrpc = rfl::rpc::jsonrpc;
  const double kNaN = std::numeric_limits<double>::quiet_NaN();
  const std::string bad_utf8 = std::string("bad") + static_cast<char>(0xFF);

  // 1. Client::prepare_request (explicit ID + throwing NaN payload) ->
  //    no leak, immediate reuse of the EXACT SAME RequestId cleanly succeeds.
  {
    jrpc::Client client;
    const rfl::rpc::RequestId id(42);
    int stale_calls = 0;
    EXPECT_THROW(
        (void)client.prepare_request(
            id, "math.double", NumberPayload{.value = kNaN},
            [&](const jrpc::ParsedResponse&) { ++stale_calls; }),
        std::exception);
    EXPECT_EQ(client.pending_count(), 0U);
    EXPECT_FALSE(client.cancel(id));

    // Even if a stray response for id arrives now, stale callback is not called.
    const auto stray = client.handle_response_frame(
        R"({"jsonrpc":"2.0","id":42,"result":{"doubled":1.0}})");
    ASSERT_TRUE(stray.has_value());
    EXPECT_EQ(*stray, 0U);
    EXPECT_EQ(stale_calls, 0);

    // Immediately reuse the SAME RequestId with a valid payload & new callback.
    int fresh_calls = 0;
    double got_val = 0.0;
    const auto req = client.prepare_request(
        id, "math.double", NumberPayload{.value = 7.0},
        [&](const jrpc::ParsedResponse& _r) {
          ++fresh_calls;
          ASSERT_TRUE(_r.is_ok());
          const auto dec = _r.result_as<NumberResult>();
          ASSERT_TRUE(dec.has_value());
          got_val = dec->doubled;
        });
    EXPECT_EQ(req.id, id);
    EXPECT_EQ(client.pending_count(), 1U);
    const auto matched = client.handle_response_frame(
        R"({"jsonrpc":"2.0","id":42,"result":{"doubled":14.0}})");
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(*matched, 1U);
    EXPECT_EQ(stale_calls, 0);
    EXPECT_EQ(fresh_calls, 1);
    EXPECT_DOUBLE_EQ(got_val, 14.0);
    EXPECT_EQ(client.pending_count(), 0U);
  }

  // 2. Client::prepare_request (explicit ID + invalid UTF-8 payload & method) ->
  //    no leak, and reusing the SAME ID with an empty callback leaves 0 pending.
  {
    jrpc::Client client;
    const rfl::rpc::RequestId id("req-utf8");
    int stale_calls = 0;
    EXPECT_THROW(
        (void)client.prepare_request(
            id, "text.echo", TextPayload{.text = bad_utf8},
            [&](const jrpc::ParsedResponse&) { ++stale_calls; }),
        std::exception);
    EXPECT_EQ(client.pending_count(), 0U);

    EXPECT_THROW(
        (void)client.prepare_request(
            id, bad_utf8, [&](const jrpc::ParsedResponse&) { ++stale_calls; }),
        std::exception);
    EXPECT_EQ(client.pending_count(), 0U);

    // Reusing the same ID with an empty callback must NOT resurrect stale cb.
    const auto req = client.prepare_request(id, "text.echo", {});
    EXPECT_EQ(req.id, id);
    EXPECT_EQ(client.pending_count(), 0U);
    const auto matched = client.handle_response_frame(
        R"({"jsonrpc":"2.0","id":"req-utf8","result":null})");
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(*matched, 0U);
    EXPECT_EQ(stale_calls, 0);
  }

  // 3. Client::prepare_call<NumberProc> (explicit ID + NaN payload) ->
  //    no leak, immediate reuse of the EXACT SAME RequestId cleanly succeeds.
  {
    jrpc::Client client;
    const rfl::rpc::RequestId id(99);
    int stale_calls = 0;
    EXPECT_THROW(
        (void)client.prepare_call<NumberProc>(
            id, NumberPayload{.value = kNaN},
            [&](const auto&) { ++stale_calls; }),
        std::exception);
    EXPECT_EQ(client.pending_count(), 0U);

    int fresh_calls = 0;
    double got_val = 0.0;
    const auto req = client.prepare_call<NumberProc>(
        id, NumberPayload{.value = 3.5}, [&](const auto& _res) {
          ++fresh_calls;
          ASSERT_TRUE(_res.has_value());
          ASSERT_TRUE(_res->is_success());
          got_val = std::get<NumberResult>(_res->storage()).doubled;
        });
    EXPECT_EQ(req.id, id);
    EXPECT_EQ(client.pending_count(), 1U);
    const auto matched = client.handle_response_frame(
        R"({"jsonrpc":"2.0","id":99,"result":{"doubled":7.0}})");
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(*matched, 1U);
    EXPECT_EQ(stale_calls, 0);
    EXPECT_EQ(fresh_calls, 1);
    EXPECT_DOUBLE_EQ(got_val, 7.0);
    EXPECT_EQ(client.pending_count(), 0U);
  }

  // 4. Peer::prepare_call<NumberProc> (explicit ID + auto ID with NaN) ->
  //    no leak, immediate reuse of the EXACT SAME RequestId cleanly succeeds.
  {
    jrpc::Peer<> peer;
    const rfl::rpc::RequestId id("peer-id-1");
    int stale_calls = 0;
    EXPECT_THROW(
        (void)peer.prepare_call<NumberProc>(
            id, NumberPayload{.value = kNaN},
            [&](const auto&) { ++stale_calls; }),
        std::exception);
    EXPECT_EQ(peer.pending_count(), 0U);

    EXPECT_THROW(
        (void)peer.prepare_call<NumberProc>(
            NumberPayload{.value = kNaN},
            [&](const auto&) { ++stale_calls; }),
        std::exception);
    EXPECT_EQ(peer.pending_count(), 0U);

    int fresh_calls = 0;
    double got_val = 0.0;
    const auto req = peer.prepare_call<NumberProc>(
        id, NumberPayload{.value = 10.0}, [&](const auto& _res) {
          ++fresh_calls;
          ASSERT_TRUE(_res.has_value());
          ASSERT_TRUE(_res->is_success());
          got_val = std::get<NumberResult>(_res->storage()).doubled;
        });
    EXPECT_EQ(req.id, id);
    EXPECT_EQ(peer.pending_count(), 1U);
    EXPECT_FALSE(
        peer.handle_frame(
                R"({"jsonrpc":"2.0","id":"peer-id-1","result":{"doubled":20.0}})")
            .has_value());
    EXPECT_EQ(stale_calls, 0);
    EXPECT_EQ(fresh_calls, 1);
    EXPECT_DOUBLE_EQ(got_val, 20.0);
    EXPECT_EQ(peer.pending_count(), 0U);
  }

  // 5. Client::send_request / call with throwing transport clears pending entry.
  {
    jrpc::Client client(
        [](std::string) { throw std::runtime_error("socket closed"); });
    const rfl::rpc::RequestId id(77);
    int stale_calls = 0;
    EXPECT_THROW(
        (void)client.send_request(
            id, "math.double", NumberPayload{.value = 2.0},
            [&](const jrpc::ParsedResponse&) { ++stale_calls; }),
        std::runtime_error);
    EXPECT_EQ(client.pending_count(), 0U);

    std::string sent_frame;
    client.set_sender([&](std::string _f) { sent_frame = std::move(_f); });
    const auto res = client.send_request(
        id, "math.double", NumberPayload{.value = 2.0},
        [&](const jrpc::ParsedResponse&) {});
    ASSERT_TRUE(res.has_value());
    EXPECT_EQ(*res, id);
    EXPECT_EQ(client.pending_count(), 1U);
    EXPECT_FALSE(sent_frame.empty());
  }
}

// ============================================================================
// SIMP-357: compat.hpp boolean subschemas, empty combinators, type sets
// ============================================================================

TEST(p54_r2_rpc_wire_compat, simp357_boolean_subschemas_empty_combinators_type_sets) {
  auto make_manifest = [](const std::string_view _field,
                          const std::string_view _schema,
                          const std::string_view _defs = "{}") {
    return std::string(R"({"manifestVersion":1,"procedures":[{"name":"Op","kind":"unary",")") +
           std::string(_field) + R"(":)" + std::string(_schema) +
           R"(}],"$defs":)" + std::string(_defs) + "}";
  };

  // --- 1. Boolean subschemas (`true` / `false`) ---
  {
    // Input: false -> true is widening (SAFE); true -> false is narrowing (BREAKING).
    const auto in_false = make_manifest("payload", R"({"anyOf":[false]})");
    const auto in_true = make_manifest("payload", R"({"anyOf":[true]})");
    const auto widen_in = rfl::rpc::check_manifest_compatibility(in_false, in_true);
    ASSERT_TRUE(widen_in.has_value()) << widen_in.error().what();
    EXPECT_TRUE(widen_in->ok()) << widen_in->format();

    const auto narrow_in = rfl::rpc::check_manifest_compatibility(in_true, in_false);
    ASSERT_TRUE(narrow_in.has_value()) << narrow_in.error().what();
    EXPECT_FALSE(narrow_in->ok());
    EXPECT_TRUE(narrow_in->has_breaking());

    // Output: false -> true is widening (BREAKING); true -> false is narrowing (SAFE).
    const auto out_false = make_manifest("success", R"({"anyOf":[false]})");
    const auto out_true = make_manifest("success", R"({"anyOf":[true]})");
    const auto widen_out = rfl::rpc::check_manifest_compatibility(out_false, out_true);
    ASSERT_TRUE(widen_out.has_value()) << widen_out.error().what();
    EXPECT_FALSE(widen_out->ok());
    EXPECT_TRUE(widen_out->has_breaking());

    const auto narrow_out = rfl::rpc::check_manifest_compatibility(out_true, out_false);
    ASSERT_TRUE(narrow_out.has_value()) << narrow_out.error().what();
    EXPECT_TRUE(narrow_out->ok()) << narrow_out->format();

    // Object <-> boolean directional transitions (including top-level & $defs).
    const auto in_str = make_manifest("payload", R"({"type":"string"})");
    const auto in_top_true = make_manifest("payload", "true");
    const auto in_top_false = make_manifest("payload", "false");
    const auto in_empty = make_manifest("payload", "{}");

    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(in_str, in_top_true)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_top_true, in_str)->has_breaking());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_str, in_top_false)->has_breaking());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_top_false, in_str)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_empty, in_top_true)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_top_true, in_empty)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_empty, in_top_false)->has_breaking());

    // $defs boolean schemas via $ref.
    const auto ref_true = make_manifest(
        "payload", R"({"$ref":"#/$defs/S"})", R"({"S":true})");
    const auto ref_false = make_manifest(
        "payload", R"({"$ref":"#/$defs/S"})", R"({"S":false})");
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(ref_false, ref_true)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(ref_true, ref_false)->has_breaking());

    // Array `items` boolean subschemas.
    const auto items_true = make_manifest("payload", R"({"type":"array","items":true})");
    const auto items_false = make_manifest("payload", R"({"type":"array","items":false})");
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(items_false, items_true)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(items_true, items_false)->has_breaking());
  }

  // --- 2. Empty `anyOf` / `oneOf` arrays vs omitted combinators ---
  {
    const auto out_empty_obj = make_manifest("success", "{}");
    const auto out_empty_anyof = make_manifest("success", R"({"anyOf":[]})");
    const auto out_empty_oneof = make_manifest("success", R"({"oneOf":[]})");

    // Must NOT silently return ok() == true.
    const auto r1 =
        rfl::rpc::check_manifest_compatibility(out_empty_obj, out_empty_anyof);
    ASSERT_TRUE(r1.has_value());
    EXPECT_FALSE(r1->ok());

    const auto r2 =
        rfl::rpc::check_manifest_compatibility(out_empty_oneof, out_empty_obj);
    ASSERT_TRUE(r2.has_value());
    EXPECT_FALSE(r2->ok());
    EXPECT_TRUE(r2->has_breaking());

    // Identical empty combinators pass cleanly.
    const auto r_same =
        rfl::rpc::check_manifest_compatibility(out_empty_anyof, out_empty_anyof);
    ASSERT_TRUE(r_same.has_value());
    EXPECT_TRUE(r_same->ok()) << r_same->format();

    // Input becoming empty anyOf: [] is Breaking.
    const auto in_open = make_manifest("payload", "{}");
    const auto in_unsat = make_manifest("payload", R"({"anyOf":[]})");
    const auto r3 = rfl::rpc::check_manifest_compatibility(in_open, in_unsat);
    ASSERT_TRUE(r3.has_value());
    EXPECT_TRUE(r3->has_breaking());

    // Non-empty anyOf shrinking to empty anyOf: [] on input is Breaking.
    const auto in_one =
        make_manifest("payload", R"({"anyOf":[{"type":"string"}]})");
    const auto r4 = rfl::rpc::check_manifest_compatibility(in_one, in_unsat);
    ASSERT_TRUE(r4.has_value());
    EXPECT_TRUE(r4->has_breaking());
  }

  // --- 3. Unordered JSON Schema 2020-12 `"type"` sets ---
  {
    const auto in_str = make_manifest("payload", R"({"type":"string"})");
    const auto in_str_arr = make_manifest("payload", R"({"type":["string"]})");
    const auto in_sn = make_manifest("payload", R"({"type":["string","null"]})");
    const auto in_ns = make_manifest("payload", R"({"type":["null","string"]})");
    const auto in_sni =
        make_manifest("payload", R"({"type":["null","integer","string"]})");
    const auto in_si =
        make_manifest("payload", R"({"type":["string","integer"]})");

    // Reordered equivalent arrays & scalar-vs-singleton array are identical.
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(in_sn, in_ns)->ok());
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(in_ns, in_sn)->ok());
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(in_str, in_str_arr)->ok());
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(in_str_arr, in_str)->ok());

    // Input widening is SAFE; input narrowing is BREAKING.
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(in_str, in_sn)->ok());
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(in_sn, in_sni)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_sn, in_str)->has_breaking());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(in_si, in_sn)->has_breaking());

    // Output narrowing is SAFE; output widening is BREAKING.
    const auto out_str = make_manifest("success", R"({"type":"string"})");
    const auto out_sn = make_manifest("success", R"({"type":["string","null"]})");
    const auto out_ns = make_manifest("success", R"({"type":["null","string"]})");

    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(out_sn, out_ns)->ok());
    EXPECT_TRUE(rfl::rpc::check_manifest_compatibility(out_sn, out_str)->ok());
    EXPECT_TRUE(
        rfl::rpc::check_manifest_compatibility(out_str, out_sn)->has_breaking());
  }

  // --- 4. Duplicate-key object equality & empty string_view safety ---
  {
    const auto dup_a = make_manifest("payload", R"({"const":{"x":1,"x":1}})");
    const auto dup_b = make_manifest("payload", R"({"const":{"x":1,"y":2}})");
    const auto rep = rfl::rpc::check_manifest_compatibility(dup_a, dup_b);
    ASSERT_TRUE(rep.has_value());
    EXPECT_FALSE(rep->ok());

    const auto empty_sv =
        rfl::rpc::check_manifest_compatibility(std::string_view{}, dup_a);
    EXPECT_FALSE(empty_sv.has_value());
  }
}

// ============================================================================
// SIMP-358: Hybrid method+result/error frames & invalid id/requestId rejection
// ============================================================================

TEST(p54_r2_rpc_wire_compat, simp358_hybrid_jsonrpc_and_effect_invalid_ids) {
  namespace jrpc = rfl::rpc::jsonrpc;

  int ping_calls = 0;
  std::vector<std::string> interrupt_ids;
  std::vector<std::string> ack_ids;

  rfl::rpc::Router router;
  router.add<"ping">([&]() {
    ++ping_calls;
    return 1;
  });
  router.on_interrupt(
      [&](const rfl::rpc::RequestId& _id) { interrupt_ids.push_back(_id.str()); });
  router.on_ack(
      [&](const rfl::rpc::RequestId& _id) { ack_ids.push_back(_id.str()); });

  // 1. Hybrid JSON-RPC 2.0 frames (method + result or method + error) must be
  //    rejected consistently across classify_frame, decode_message,
  //    handle_frame, Peer(router), and routerless Peer.
  constexpr std::string_view kHybridResult =
      R"({"jsonrpc":"2.0","id":1,"method":"ping","result":123})";
  constexpr std::string_view kHybridError =
      R"({"jsonrpc":"2.0","id":"h2","method":"ping","error":{"code":-1,"message":"err"}})";
  constexpr std::string_view kHybridNotif =
      R"({"jsonrpc":"2.0","method":"ping","result":123})";

  for (const std::string_view frame :
       {kHybridResult, kHybridError, kHybridNotif}) {
    EXPECT_EQ(jrpc::classify_frame(frame), jrpc::PeerMessageKind::Invalid)
        << frame;
    EXPECT_FALSE(jrpc::decode_message(frame).has_value()) << frame;

    const auto server_reply = jrpc::handle_frame(frame, router);
    ASSERT_TRUE(server_reply.has_value()) << frame;
    EXPECT_NE(server_reply->find("-32600"), std::string::npos) << *server_reply;

    jrpc::Peer<> router_peer(router);
    const auto peer_reply = router_peer.handle_frame(frame);
    ASSERT_TRUE(peer_reply.has_value()) << frame;
    EXPECT_NE(peer_reply->find("-32600"), std::string::npos) << *peer_reply;

    int raw_invalids = 0;
    int raw_reqs = 0;
    jrpc::Peer<> raw_peer;
    raw_peer
        .on_request([&](const jrpc::ParsedRequest&) { ++raw_reqs; })
        .on_invalid_frame(
            [&](std::string_view, const rfl::Error&) { ++raw_invalids; });
    EXPECT_FALSE(raw_peer.handle_frame(frame).has_value());
    EXPECT_EQ(raw_reqs, 0);
    EXPECT_EQ(raw_invalids, 1);
  }
  EXPECT_EQ(ping_calls, 0);

  // Valid `id` is preserved on `-32600` hybrid rejection; absent `id` -> null.
  EXPECT_NE(jrpc::handle_frame(kHybridResult, router)->find(R"("id":1)"),
            std::string::npos);
  EXPECT_NE(jrpc::handle_frame(kHybridError, router)->find(R"("id":"h2")"),
            std::string::npos);
  EXPECT_NE(jrpc::handle_frame(kHybridNotif, router)->find(R"("id":null)"),
            std::string::npos);

  // 2. Effect Native JSON (`effect::json`) rejects ScannedValKind::Other for
  //    `id` on Request and `requestId` on Ack / Interrupt.
  for (const std::string_view bad_req : {
           std::string_view(
               R"({"_tag":"Request","id":{"bad":1},"tag":"ping","payload":{}})"),
           std::string_view(
               R"({"_tag":"Request","id":[1,2],"tag":"ping","payload":{}})"),
           std::string_view(
               R"({"_tag":"Request","id":true,"tag":"ping","payload":{}})"),
       }) {
    const auto out = rfl::rpc::effect::json::handle_frame(bad_req, router);
    ASSERT_TRUE(out.has_value()) << bad_req;
    EXPECT_NE(out->find(R"("_tag":"Defect")"), std::string::npos) << *out;
  }
  EXPECT_EQ(ping_calls, 0);

  for (const std::string_view bad_ctrl : {
           std::string_view(R"({"_tag":"Ack","requestId":{"bad":1}})"),
           std::string_view(R"({"_tag":"Interrupt","requestId":false})"),
           std::string_view(R"({"_tag":"Interrupt","requestId":[7]})"),
       }) {
    const auto out = rfl::rpc::effect::json::handle_frame(bad_ctrl, router);
    ASSERT_TRUE(out.has_value()) << bad_ctrl;
    EXPECT_NE(out->find(R"("_tag":"Defect")"), std::string::npos) << *out;
  }
  EXPECT_TRUE(interrupt_ids.empty());
  EXPECT_TRUE(ack_ids.empty());

  // 3. Effect JSON-RPC (`effect::jsonrpc`) rejects ScannedValKind::Other for
  //    nested `params.requestId` on Interrupt / Ack (does not invoke hooks).
  EXPECT_FALSE(
      rfl::rpc::effect::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","method":"@effect/rpc/Interrupt","params":{"requestId":{"bad":1}}})",
          router)
          .has_value());
  EXPECT_FALSE(
      rfl::rpc::effect::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","method":"@effect/rpc/Interrupt","params":{"requestId":true}})",
          router)
          .has_value());
  EXPECT_FALSE(
      rfl::rpc::effect::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","method":"@effect/rpc/Ack","params":{"requestId":[1]}})",
          router)
          .has_value());
  EXPECT_TRUE(interrupt_ids.empty());
  EXPECT_TRUE(ack_ids.empty());

  // Valid control IDs (including -0 normalized to 0) still deliver cleanly.
  EXPECT_FALSE(
      rfl::rpc::effect::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","method":"@effect/rpc/Interrupt","params":{"requestId":-0}})",
          router)
          .has_value());
  EXPECT_FALSE(
      rfl::rpc::effect::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","method":"@effect/rpc/Ack","params":{"requestId":"k1"}})",
          router)
          .has_value());
  ASSERT_EQ(interrupt_ids.size(), 1U);
  EXPECT_EQ(interrupt_ids[0], "0");
  ASSERT_EQ(ack_ids.size(), 1U);
  EXPECT_EQ(ack_ids[0], R"("k1")");

  // 4. Escaped envelope keys and >2^53 integer IDs round-trip cleanly.
  const auto escaped_reply = jrpc::handle_frame(
      R"({"jsonrpc":"2.0","\u0069d":9007199254740993,"\u006dethod":"ping"})",
      router);
  ASSERT_TRUE(escaped_reply.has_value());
  EXPECT_EQ(*escaped_reply,
            R"({"jsonrpc":"2.0","id":9007199254740993,"result":1})");
  EXPECT_EQ(ping_calls, 1);
}

}  // namespace test_p54_r2_rpc_wire_compat
