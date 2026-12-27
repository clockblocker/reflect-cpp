#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <rfl.hpp>
#include <rfl/json.hpp>
#if __has_include(<rfl/Metadata.hpp>)
#include <rfl/Metadata.hpp>
#endif
#include <rfl/rpc.hpp>
#include <rfl/rpc/effect.hpp>
#include <rfl/rpc/jsonrpc.hpp>

namespace test_rpc {

struct AddRequest {
  int left_val;
  int right_val;
};

struct AddSuccess {
  using Tag = rfl::Literal<"Success">;
  int sum_val;
};

struct OverflowError {
  rfl::Description<"Why the addition overflowed.", std::string> message;
};

struct CodedError {
  int code = 0;
  std::string message{};
};

struct BadInputError {
  std::vector<std::string> reasons;
};

using AddProc = rfl::rpc::Procedure<"Add", AddRequest, AddSuccess,
                                    OverflowError, BadInputError>;

// Plain user-defined procedure struct (without rfl::rpc::Procedure) — name is
// derived by stripping the namespace prefix.
struct PlainMultiply {
  AddRequest payload;
  rfl::TaggedUnion<"_tag", AddSuccess, OverflowError> output;
};

struct CountRequest {
  int upto;
};

struct CountChunk {
  int value;
};

using CountStream =
    rfl::rpc::StreamProcedure<"Count", CountRequest, CountChunk, OverflowError>;

struct MathService {
  int bias = 100;

  AddSuccess add_biased(const AddRequest& _req) const {
    return AddSuccess{.sum_val = _req.left_val + _req.right_val + bias};
  }
};

struct DomainException : std::runtime_error {
  OverflowError err;
  explicit DomainException(std::string _msg)
      : std::runtime_error(_msg), err{.message = std::move(_msg)} {}
};

struct SecondaryException : std::runtime_error {
  int code;
  SecondaryException(int _code, std::string _msg)
      : std::runtime_error(_msg), code(_code) {}
};

struct CheckedPair {
  int sum;
  std::string tag;
};

struct CheckedDivide {
  AddRequest payload;
  rfl::TaggedUnion<"_tag", AddSuccess, BadInputError, OverflowError> output;
};

struct AliasedError {
  using Tag = rfl::Literal<"CustomCode">;
  std::string message;
};

struct PlainUntaggedEcho {
  AddRequest payload;
  AddSuccess output;
};

using PingProc = rfl::rpc::Procedure<"Ping", rfl::Nothing, rfl::Nothing>;
using AliasedProc =
    rfl::rpc::Procedure<"CheckAlias", AddRequest, AddSuccess, AliasedError>;

struct OptionalFilter {
  std::optional<int> limit = std::nullopt;
  std::optional<std::string> tag = std::nullopt;
};

struct EmptyParams {};

struct TextEcho {
  std::string text;
};

struct SessionState {
  bool authenticated = false;
  std::string role{};
  int calls = 0;
};

}  // namespace test_rpc

template <>
struct rfl::rpc::ErrorTraits<test_rpc::BadInputError> {
  static std::string message(const test_rpc::BadInputError& _err) {
    std::string out;
    for (const auto& r : _err.reasons) {
      out += (out.empty() ? "" : "; ") + r;
    }
    return out;
  }
};

namespace test_rpc {

using WireRouter =
    rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;

struct TestHarness {
  int notifications_seen = 0;
  std::vector<std::string> interrupts;
  std::vector<std::string> acks;
  bool eof_seen = false;
  std::string last_trace_id;
  std::string last_span_id;
  std::optional<bool> last_sampled;
  std::vector<std::pair<std::string, std::string>> last_headers;
  MathService service{.bias = 100};

  WireRouter make_router() {
    WireRouter router;
    router
        .on_decode_error([](rfl::Error&& _err) {
          return BadInputError{.reasons = {_err.what()}};
        })
        .on_exception<DomainException>(
            [](const DomainException& _e) { return _e.err; });
    router.on_interrupt([this](const rfl::rpc::RequestId& _id) {
      interrupts.push_back(_id.str());
    });
    router.on_ack([this](const rfl::rpc::RequestId& _id) {
      acks.push_back(_id.str());
    });
    router.on_eof([this]() { eof_seen = true; });

    router.add<AddProc>(
        [](const AddRequest& _req)
            -> rfl::rpc::Outcome<AddSuccess, OverflowError, CodedError> {
          if (_req.left_val > 1000) {
            return OverflowError{.message = "too big"};
          }
          if (_req.left_val == -42) {
            return CodedError{.code = -32042, .message = "custom code"};
          }
          if (_req.left_val < -1000) {
            throw DomainException("negative overflow");
          }
          if (_req.right_val == 9999) {
            throw std::runtime_error("unexpected crash");
          }
          if (_req.right_val == 8888) {
            return rfl::rpc::Interrupted{.fiber_id = 7};
          }
          return AddSuccess{.sum_val = _req.left_val + _req.right_val};
        });

    router.add<PlainMultiply>([](const AddRequest& _req) -> AddSuccess {
      return AddSuccess{.sum_val = _req.left_val * _req.right_val};
    });

    router.add<"AddBiased">(&MathService::add_biased, &service);

    router.add<"Inspect">([this](const rfl::rpc::Context& _ctx) -> std::string {
      last_headers = _ctx.headers;
      if (_ctx.trace) {
        last_trace_id = _ctx.trace->trace_id.value_or("");
        last_span_id = _ctx.trace->span_id.value_or("");
        last_sampled = _ctx.trace->sampled;
      }
      return "ok";
    });

    router.add<"Notify">([this]() { ++notifications_seen; });

    router.add<"ResultReturn">([](const AddRequest& _req) -> rfl::Result<AddSuccess> {
      if (_req.left_val < 0) return rfl::error("must be non-negative");
      return AddSuccess{.sum_val = _req.left_val + _req.right_val};
    });

    router.add_stream<CountStream>(
        [](const CountRequest& _req,
           rfl::rpc::ChunkSink<CountChunk, rfl::SnakeCaseToCamelCase,
                               rfl::NoExtraFields>& _sink)
            -> rfl::rpc::Outcome<rfl::Nothing, OverflowError> {
          if (_req.upto < 0) {
            return OverflowError{.message = "negative count"};
          }
          if (_req.upto == 100) {
            _sink.emit_batch(
                {CountChunk{.value = 10}, CountChunk{.value = 20}});
            return rfl::Nothing{};
          }
          for (int i = 1; i <= _req.upto; ++i) {
            _sink.emit(CountChunk{.value = i});
          }
          return rfl::Nothing{};
        });

    return router;
  }
};

TEST(rpc, jsonrpc_unary_errors_batch_and_notifications) {
  TestHarness h;
  const WireRouter router = h.make_router();

  // Numeric id preserved verbatim.
  const auto req = rfl::rpc::jsonrpc::encode_request<rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId(0), "Add", AddRequest{.left_val = 2, .right_val = 3});
  const auto resp = rfl::rpc::jsonrpc::handle_frame(req, router);
  ASSERT_TRUE(resp.has_value());
  EXPECT_EQ(*resp, R"({"jsonrpc":"2.0","id":0,"result":{"sumVal":5}})");

  // String id preserved verbatim, typed failure with ErrorTraits auto message.
  const auto fail_resp = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":"req-1","method":"Add","params":{"leftVal":2000,"rightVal":1}})",
      router);
  ASSERT_TRUE(fail_resp.has_value());
  EXPECT_EQ(
      *fail_resp,
      R"({"jsonrpc":"2.0","id":"req-1","error":{"code":-32000,"message":"too big","data":{"_tag":"OverflowError","message":"too big"}}})");

  // Error with custom numeric `.code` field propagates to JSON-RPC error.code.
  const auto coded_resp = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"Add","params":{"leftVal":-42,"rightVal":0}})",
      router);
  ASSERT_TRUE(coded_resp.has_value());
  EXPECT_EQ(
      *coded_resp,
      R"({"jsonrpc":"2.0","id":1,"error":{"code":-32042,"message":"custom code","data":{"_tag":"CodedError","code":-32042,"message":"custom code"}}})");

  // Decode error routed through on_decode_error + custom ErrorTraits.
  const auto bad_params = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"Add","params":{"leftVal":1,"extra":true}})",
      router);
  ASSERT_TRUE(bad_params.has_value());
  EXPECT_NE(bad_params->find(R"("_tag":"BadInputError")"), std::string::npos);

  // Unknown method -> -32601.
  const auto unknown = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"Nope","params":{}})", router);
  ASSERT_TRUE(unknown.has_value());
  EXPECT_EQ(
      *unknown,
      R"({"jsonrpc":"2.0","id":3,"error":{"code":-32601,"message":"Unknown method: Nope"}})");

  // Plain procedure struct name stripping & member-function binding.
  const auto mul = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":4,"method":"PlainMultiply","params":{"leftVal":6,"rightVal":7}})",
      router);
  ASSERT_TRUE(mul.has_value());
  EXPECT_EQ(*mul, R"({"jsonrpc":"2.0","id":4,"result":{"sumVal":42}})");

  const auto biased = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":5,"method":"AddBiased","params":{"leftVal":1,"rightVal":2}})",
      router);
  ASSERT_TRUE(biased.has_value());
  EXPECT_EQ(*biased, R"({"jsonrpc":"2.0","id":5,"result":{"sumVal":103}})");

  // Notification runs handler and returns no frame.
  const auto notif = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","method":"Notify"})", router);
  EXPECT_FALSE(notif.has_value());
  EXPECT_EQ(h.notifications_seen, 1);

  // Batch array omits notification replies; empty batch -> -32600.
  const auto batch = rfl::rpc::jsonrpc::handle_frame(
      R"([{"jsonrpc":"2.0","id":1,"method":"Add","params":{"leftVal":1,"rightVal":2}},{"jsonrpc":"2.0","method":"Notify"},{"jsonrpc":"2.0","id":2,"method":"Add","params":{"leftVal":3,"rightVal":4}}])",
      router);
  ASSERT_TRUE(batch.has_value());
  EXPECT_EQ(
      *batch,
      R"([{"jsonrpc":"2.0","id":1,"result":{"sumVal":3}},{"jsonrpc":"2.0","id":2,"result":{"sumVal":7}}])");
  EXPECT_EQ(h.notifications_seen, 2);

  const auto empty_batch = rfl::rpc::jsonrpc::handle_frame("[]", router);
  ASSERT_TRUE(empty_batch.has_value());
  EXPECT_NE(empty_batch->find("-32600"), std::string::npos);

  // Parse error (-32700) and invalid UTF-8 rejection.
  const auto parse_err = rfl::rpc::jsonrpc::handle_frame("{bad", router);
  ASSERT_TRUE(parse_err.has_value());
  EXPECT_NE(parse_err->find("-32700"), std::string::npos);

  const std::string bad_utf8 =
      std::string(R"({"jsonrpc":"2.0","id":9,"method":"Add","params":{"leftVal":"a)") +
      static_cast<char>(0xff) + R"("}})";
  const auto utf8_err = rfl::rpc::jsonrpc::handle_frame(bad_utf8, router);
  ASSERT_TRUE(utf8_err.has_value());
  EXPECT_NE(utf8_err->find("-32700"), std::string::npos);

  // Handler returning rfl::Result<T>.
  const auto res_ok = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":10,"method":"ResultReturn","params":{"leftVal":3,"rightVal":4}})",
      router);
  ASSERT_TRUE(res_ok.has_value());
  EXPECT_EQ(*res_ok, R"({"jsonrpc":"2.0","id":10,"result":{"sumVal":7}})");

  const auto res_err = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":11,"method":"ResultReturn","params":{"leftVal":-1,"rightVal":4}})",
      router);
  ASSERT_TRUE(res_err.has_value());
  EXPECT_EQ(
      *res_err,
      R"({"jsonrpc":"2.0","id":11,"error":{"code":-32603,"message":"must be non-negative"}})");
}

TEST(rpc, effect_jsonrpc_dialect_cause_control_and_streaming) {
  TestHarness h;
  const WireRouter router = h.make_router();

  // Success preserves numeric id.
  const auto ok = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":0,"method":"Add","params":{"leftVal":4,"rightVal":5}})",
      router);
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(*ok, R"({"jsonrpc":"2.0","id":0,"result":{"sumVal":9}})");

  // Typed Failure -> Effect Cause with Fail.
  const auto fail = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":"1","method":"Add","params":{"leftVal":2000,"rightVal":1}})",
      router);
  ASSERT_TRUE(fail.has_value());
  EXPECT_EQ(
      *fail,
      R"({"jsonrpc":"2.0","id":"1","error":{"_tag":"Cause","code":0,"message":"too big","data":[{"_tag":"Fail","error":{"_tag":"OverflowError","message":"too big"}}]}})");

  // Exception mapped via on_exception -> typed Fail.
  const auto mapped = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"Add","params":{"leftVal":-2000,"rightVal":1}})",
      router);
  ASSERT_TRUE(mapped.has_value());
  EXPECT_EQ(
      *mapped,
      R"({"jsonrpc":"2.0","id":2,"error":{"_tag":"Cause","code":0,"message":"negative overflow","data":[{"_tag":"Fail","error":{"_tag":"OverflowError","message":"negative overflow"}}]}})");

  // Unhandled std::exception -> Effect Cause with Die.
  const auto die = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"Add","params":{"leftVal":1,"rightVal":9999}})",
      router);
  ASSERT_TRUE(die.has_value());
  EXPECT_EQ(
      *die,
      R"({"jsonrpc":"2.0","id":3,"error":{"_tag":"Cause","code":0,"message":"unexpected crash","data":[{"_tag":"Die","defect":{"name":"Error","message":"unexpected crash"}}]}})");

  // Explicit Interrupt outcome.
  const auto intr_exit = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":4,"method":"Add","params":{"leftVal":1,"rightVal":8888}})",
      router);
  ASSERT_TRUE(intr_exit.has_value());
  EXPECT_EQ(
      *intr_exit,
      R"({"jsonrpc":"2.0","id":4,"error":{"_tag":"Cause","code":0,"message":"Interrupted","data":[{"_tag":"Interrupt","fiberId":7}]}})");

  // Control messages: Ping -> Pong; Interrupt / Ack / Eof invoke hooks.
  const auto pong = rfl::rpc::effect::jsonrpc::handle_frame(
      rfl::rpc::effect::jsonrpc::encode_ping(), router);
  ASSERT_TRUE(pong.has_value());
  EXPECT_EQ(*pong, R"({"jsonrpc":"2.0","method":"@effect/rpc/Pong"})");

  EXPECT_FALSE(rfl::rpc::effect::jsonrpc::handle_frame(
                   rfl::rpc::effect::jsonrpc::encode_interrupt(
                       rfl::rpc::RequestId(42)),
                   router)
                   .has_value());
  ASSERT_EQ(h.interrupts.size(), 1u);
  EXPECT_EQ(h.interrupts[0], "42");

  EXPECT_FALSE(rfl::rpc::effect::jsonrpc::handle_frame(
                   rfl::rpc::effect::jsonrpc::encode_ack(
                       rfl::rpc::RequestId("s1")),
                   router)
                   .has_value());
  ASSERT_EQ(h.acks.size(), 1u);
  EXPECT_EQ(h.acks[0], R"("s1")");

  // Unparseable frame -> connection-level Defect with id -32603.
  const auto defect =
      rfl::rpc::effect::jsonrpc::handle_frame("not json", router);
  ASSERT_TRUE(defect.has_value());
  EXPECT_NE(defect->find(R"("id":-32603)"), std::string::npos);
  EXPECT_NE(defect->find(R"("_tag":"Defect")"), std::string::npos);

  // Streaming chunks + terminal Exit.
  std::vector<std::string> frames;
  rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":9,"method":"Count","params":{"upto":2}})",
      router, [&](const std::string& _f) { frames.push_back(_f); });
  ASSERT_EQ(frames.size(), 3u);
  EXPECT_EQ(frames[0],
            R"({"jsonrpc":"2.0","chunk":true,"id":9,"result":[{"value":1}]})");
  EXPECT_EQ(frames[1],
            R"({"jsonrpc":"2.0","chunk":true,"id":9,"result":[{"value":2}]})");
  EXPECT_EQ(frames[2], R"({"jsonrpc":"2.0","id":9,"result":null})");

  // Streaming batch emit.
  frames.clear();
  rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":10,"method":"Count","params":{"upto":100}})",
      router, [&](const std::string& _f) { frames.push_back(_f); });
  ASSERT_EQ(frames.size(), 2u);
  EXPECT_EQ(
      frames[0],
      R"({"jsonrpc":"2.0","chunk":true,"id":10,"result":[{"value":10},{"value":20}]})");
  EXPECT_EQ(frames[1], R"({"jsonrpc":"2.0","id":10,"result":null})");
}

TEST(rpc, effect_native_json_dialect_metadata_and_streaming) {
  TestHarness h;
  const WireRouter router = h.make_router();

  const auto ok = rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":"r1","tag":"Add","payload":{"leftVal":10,"rightVal":20},"headers":[]})",
      router);
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(
      *ok,
      R"({"_tag":"Exit","requestId":"r1","exit":{"_tag":"Success","value":{"sumVal":30}}})");

  const auto fail = rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":5,"tag":"Add","payload":{"leftVal":2000,"rightVal":1},"headers":[]})",
      router);
  ASSERT_TRUE(fail.has_value());
  EXPECT_EQ(
      *fail,
      R"({"_tag":"Exit","requestId":5,"exit":{"_tag":"Failure","cause":[{"_tag":"Fail","error":{"_tag":"OverflowError","message":"too big"}}]}})");

  // Headers + distributed trace context propagation.
  const auto inspect = rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":6,"tag":"Inspect","payload":null,"headers":[["x-req","abc"],["x-role","admin"]],"traceId":"tr-123","spanId":"sp-456","sampled":true})",
      router);
  ASSERT_TRUE(inspect.has_value());
  EXPECT_EQ(h.last_trace_id, "tr-123");
  EXPECT_EQ(h.last_span_id, "sp-456");
  ASSERT_TRUE(h.last_sampled.has_value());
  EXPECT_TRUE(*h.last_sampled);
  ASSERT_EQ(h.last_headers.size(), 2u);
  EXPECT_EQ(h.last_headers[0].first, "x-req");
  EXPECT_EQ(h.last_headers[0].second, "abc");

  // Ping / Pong and Eof.
  const auto pong = rfl::rpc::effect::json::handle_frame(
      rfl::rpc::effect::json::encode_ping(), router);
  ASSERT_TRUE(pong.has_value());
  EXPECT_EQ(*pong, R"({"_tag":"Pong"})");

  EXPECT_FALSE(
      rfl::rpc::effect::json::handle_frame(R"({"_tag":"Eof"})", router)
          .has_value());
  EXPECT_TRUE(h.eof_seen);

  // Streaming chunks + terminal Exit.
  std::vector<std::string> frames;
  rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":11,"tag":"Count","payload":{"upto":2},"headers":[]})",
      router, [&](const std::string& _f) { frames.push_back(_f); });
  ASSERT_EQ(frames.size(), 3u);
  EXPECT_EQ(frames[0],
            R"({"_tag":"Chunk","requestId":11,"values":[{"value":1}]})");
  EXPECT_EQ(frames[1],
            R"({"_tag":"Chunk","requestId":11,"values":[{"value":2}]})");
  EXPECT_EQ(
      frames[2],
      R"({"_tag":"Exit","requestId":11,"exit":{"_tag":"Success","value":null}})");

  // Malformed frame -> Defect envelope.
  const auto defect = rfl::rpc::effect::json::handle_frame("not json", router);
  ASSERT_TRUE(defect.has_value());
  EXPECT_NE(defect->find(R"("_tag":"Defect")"), std::string::npos);
}

TEST(rpc, group_schema_generation) {
  using Api = rfl::rpc::Group<AddProc, PlainMultiply>;
  const std::string schema =
      rfl::rpc::to_schema<Api, rfl::SnakeCaseToCamelCase>();
  EXPECT_NE(schema.find("leftVal"), std::string::npos);
  EXPECT_NE(schema.find("sumVal"), std::string::npos);
  EXPECT_NE(schema.find("OverflowError"), std::string::npos);
  EXPECT_NE(schema.find("PlainMultiply"), std::string::npos);
  const std::string pretty_schema =
      rfl::rpc::to_schema<Api, rfl::SnakeCaseToCamelCase>(rfl::json::pretty);
  EXPECT_NE(pretty_schema.find('\n'), std::string::npos);
  EXPECT_NE(pretty_schema.find("leftVal"), std::string::npos);

  const std::string pretty_manifest =
      rfl::rpc::to_manifest<Api, rfl::SnakeCaseToCamelCase>(
          rfl::json::pretty_two_spaces);
  EXPECT_NE(pretty_manifest.find("\n  \"procedures\""), std::string::npos);
  EXPECT_NE(pretty_manifest.find("\"PlainMultiply\""), std::string::npos);
}

TEST(rpc, composable_typed_on_exception_and_fallthrough) {
  WireRouter router;
  router
      .on_exception<SecondaryException>(
          [](const SecondaryException& _e) -> std::optional<CodedError> {
            if (_e.code == 0) return std::nullopt;  // decline -> fall through
            return CodedError{.code = _e.code, .message = _e.what()};
          })
      .on_exception<DomainException>(
          [](const DomainException& _e) { return _e.err; })
      .on_exception([](std::exception_ptr _ep)
                        -> std::optional<rfl::rpc::Response> {
        try {
          std::rethrow_exception(_ep);
        } catch (const SecondaryException& _e) {
          return WireRouter::fail(
              OverflowError{.message = std::string("fallback: ") + _e.what()});
        } catch (...) {
          return std::nullopt;
        }
      })
      .add<"Thrower">([](const AddRequest& _req) -> AddSuccess {
        if (_req.left_val == 1) throw SecondaryException(-32010, "coded");
        if (_req.left_val == 2) throw SecondaryException(0, "declined");
        if (_req.left_val == 3) throw DomainException("second mapper");
        if (_req.left_val == 4) throw std::runtime_error("unmatched die");
        return AddSuccess{.sum_val = _req.left_val + _req.right_val};
      });

  // 1. First typed mapper handles non-zero SecondaryException.
  const auto r1 = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"Thrower","params":{"leftVal":1,"rightVal":0}})",
      router);
  ASSERT_TRUE(r1.has_value());
  EXPECT_EQ(
      *r1,
      R"({"jsonrpc":"2.0","id":1,"error":{"_tag":"Cause","code":-32010,"message":"coded","data":[{"_tag":"Fail","error":{"_tag":"CodedError","code":-32010,"message":"coded"}}]}})");

  // 2. First mapper returns std::nullopt -> falls through to generic mapper.
  const auto r2 = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"Thrower","params":{"leftVal":2,"rightVal":0}})",
      router);
  ASSERT_TRUE(r2.has_value());
  EXPECT_EQ(
      *r2,
      R"({"jsonrpc":"2.0","id":2,"error":{"_tag":"Cause","code":0,"message":"fallback: declined","data":[{"_tag":"Fail","error":{"_tag":"OverflowError","message":"fallback: declined"}}]}})");

  // 3. Second typed mapper handles DomainException.
  const auto r3 = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"Thrower","params":{"leftVal":3,"rightVal":0}})",
      router);
  ASSERT_TRUE(r3.has_value());
  EXPECT_EQ(
      *r3,
      R"({"jsonrpc":"2.0","id":3,"error":{"_tag":"Cause","code":0,"message":"second mapper","data":[{"_tag":"Fail","error":{"_tag":"OverflowError","message":"second mapper"}}]}})");

  // 4. Unmatched std::runtime_error falls through to default Die.
  const auto r4 = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":4,"method":"Thrower","params":{"leftVal":4,"rightVal":0}})",
      router);
  ASSERT_TRUE(r4.has_value());
  EXPECT_EQ(
      *r4,
      R"({"jsonrpc":"2.0","id":4,"error":{"_tag":"Cause","code":0,"message":"unmatched die","data":[{"_tag":"Die","defect":{"name":"Error","message":"unmatched die"}}]}})");
}

TEST(rpc, two_stage_checked_handlers_and_narrowed_types) {
  auto check_nonzero = [](const AddRequest& _req) -> rfl::Result<CheckedPair> {
    if (_req.right_val == 0) {
      return rfl::error("rightVal must be non-zero");
    }
    return CheckedPair{.sum = _req.left_val / _req.right_val, .tag = "ok"};
  };
  auto act_narrowed = [](const CheckedPair& _checked) -> AddSuccess {
    return AddSuccess{.sum_val = _checked.sum};
  };

  auto check_with_ctx = [](const rfl::rpc::Context& _ctx,
                           const AddRequest& _req) -> rfl::Result<AddRequest> {
    if (_ctx.headers.empty()) {
      return rfl::error("missing header");
    }
    return _req;
  };
  auto act_add = [](const AddRequest& _req) -> AddSuccess {
    return AddSuccess{.sum_val = _req.left_val + _req.right_val};
  };

  WireRouter router;
  router
      .on_decode_error([](rfl::Error&& _err) {
        return BadInputError{.reasons = {_err.what()}};
      })
      .add<CheckedDivide>(check_nonzero, act_narrowed)
      .add<"CheckedAdd">(check_with_ctx, act_add);

  // Success with narrowed CheckedPair type.
  const auto ok = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"CheckedDivide","params":{"leftVal":20,"rightVal":4}})",
      router);
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(*ok, R"({"jsonrpc":"2.0","id":1,"result":{"sumVal":5}})");

  // Check failure routes through on_decode_error -> BadInputError.
  const auto check_fail = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"CheckedDivide","params":{"leftVal":20,"rightVal":0}})",
      router);
  ASSERT_TRUE(check_fail.has_value());
  EXPECT_EQ(
      *check_fail,
      R"({"jsonrpc":"2.0","id":2,"error":{"_tag":"Cause","code":0,"message":"rightVal must be non-zero","data":[{"_tag":"Fail","error":{"_tag":"BadInputError","reasons":["rightVal must be non-zero"]}}]}})");

  // Decode failure routes through the same on_decode_error.
  const auto decode_fail = rfl::rpc::effect::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"CheckedDivide","params":{"leftVal":20}})",
      router);
  ASSERT_TRUE(decode_fail.has_value());
  EXPECT_NE(decode_fail->find(R"("_tag":"BadInputError")"), std::string::npos);

  // Compile-time Name overload with Context in check.
  const auto no_hdr = rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":4,"tag":"CheckedAdd","payload":{"leftVal":2,"rightVal":3},"headers":[]})",
      router);
  ASSERT_TRUE(no_hdr.has_value());
  EXPECT_EQ(
      *no_hdr,
      R"({"_tag":"Exit","requestId":4,"exit":{"_tag":"Failure","cause":[{"_tag":"Fail","error":{"_tag":"BadInputError","reasons":["missing header"]}}]}})");

  const auto with_hdr = rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":5,"tag":"CheckedAdd","payload":{"leftVal":2,"rightVal":3},"headers":[["x-auth","ok"]]})",
      router);
  ASSERT_TRUE(with_hdr.has_value());
  EXPECT_EQ(
      *with_hdr,
      R"({"_tag":"Exit","requestId":5,"exit":{"_tag":"Success","value":{"sumVal":5}}})");
}

TEST(rpc, to_manifest_structured_contract_export) {
  using Api = rfl::rpc::Group<AddProc, PlainMultiply, CountStream, PingProc,
                              AliasedProc, PlainUntaggedEcho>;
  const auto manifest_str =
      rfl::rpc::to_manifest<Api, rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>(
          rfl::json::pretty);
  const auto parsed = rfl::json::read<rfl::Generic>(manifest_str);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  const auto root = parsed->to_object().value();

  EXPECT_EQ(root.get("manifestVersion").value().to_int().value(), 1);
  EXPECT_EQ(root.get("jsonSchemaDialect").value().to_string().value(),
            "https://json-schema.org/draft/2020-12/schema");

  // No __tagged wrappers, no rfl__Nothing, and no wrapper procedure structs in $defs.
  const auto defs = root.get("$defs").value().to_object().value();
  EXPECT_EQ(manifest_str.find("__tagged"), std::string::npos);
  EXPECT_EQ(manifest_str.find("rfl__Nothing"), std::string::npos);
  EXPECT_FALSE(defs.get("test_rpc__PlainMultiply").has_value());
  EXPECT_TRUE(defs.get("test_rpc__AddRequest").has_value());
  EXPECT_TRUE(defs.get("test_rpc__AddSuccess").has_value());
  EXPECT_TRUE(defs.get("test_rpc__OverflowError").has_value());
  EXPECT_TRUE(defs.get("test_rpc__BadInputError").has_value());
  EXPECT_TRUE(defs.get("test_rpc__CountRequest").has_value());
  EXPECT_TRUE(defs.get("test_rpc__CountChunk").has_value());
  EXPECT_TRUE(defs.get("test_rpc__AliasedError").has_value());

  // Wire processors (SnakeCaseToCamelCase + NoExtraFields) apply to $defs.
  const auto add_req = defs.get("test_rpc__AddRequest").value().to_object().value();
  EXPECT_FALSE(add_req.get("additionalProperties").value().to_bool().value());
  const auto add_req_props = add_req.get("properties").value().to_object().value();
  EXPECT_TRUE(add_req_props.get("leftVal").has_value());
  EXPECT_TRUE(add_req_props.get("rightVal").has_value());

  // Success struct is emitted untagged (no _tag field).
  const auto add_ok_props = defs.get("test_rpc__AddSuccess")
                                .value()
                                .to_object()
                                .value()
                                .get("properties")
                                .value()
                                .to_object()
                                .value();
  EXPECT_FALSE(add_ok_props.get("_tag").has_value());
  EXPECT_TRUE(add_ok_props.get("sumVal").has_value());

  const auto procs = root.get("procedures").value().to_array().value();
  ASSERT_EQ(procs.size(), 6u);

  // 0: rfl::rpc::Procedure<"Add", ...>
  {
    const auto p = procs[0].to_object().value();
    EXPECT_EQ(p.get("name").value().to_string().value(), "Add");
    EXPECT_EQ(p.get("kind").value().to_string().value(), "unary");
    EXPECT_EQ(
        p.get("payload").value().to_object().value().get("$ref").value().to_string().value(),
        "#/$defs/test_rpc__AddRequest");
    EXPECT_EQ(
        p.get("success").value().to_object().value().get("$ref").value().to_string().value(),
        "#/$defs/test_rpc__AddSuccess");
    const auto errs = p.get("errors").value().to_array().value();
    ASSERT_EQ(errs.size(), 2u);
    EXPECT_EQ(errs[0].to_object().value().get("tag").value().to_string().value(),
              "OverflowError");
    EXPECT_EQ(errs[0]
                  .to_object()
                  .value()
                  .get("schema")
                  .value()
                  .to_object()
                  .value()
                  .get("$ref")
                  .value()
                  .to_string()
                  .value(),
              "#/$defs/test_rpc__OverflowError");
    EXPECT_EQ(errs[1].to_object().value().get("tag").value().to_string().value(),
              "BadInputError");
  }

  // 1: Plain struct { payload, TaggedUnion output }
  {
    const auto p = procs[1].to_object().value();
    EXPECT_EQ(p.get("name").value().to_string().value(), "PlainMultiply");
    EXPECT_EQ(p.get("kind").value().to_string().value(), "unary");
    const auto errs = p.get("errors").value().to_array().value();
    ASSERT_EQ(errs.size(), 1u);
    EXPECT_EQ(errs[0].to_object().value().get("tag").value().to_string().value(),
              "OverflowError");
  }

  // 2: StreamProcedure<"Count", ...>
  {
    const auto p = procs[2].to_object().value();
    EXPECT_EQ(p.get("name").value().to_string().value(), "Count");
    EXPECT_EQ(p.get("kind").value().to_string().value(), "stream");
    EXPECT_FALSE(p.get("success").has_value());
    EXPECT_EQ(
        p.get("chunk").value().to_object().value().get("$ref").value().to_string().value(),
        "#/$defs/test_rpc__CountChunk");
    const auto errs = p.get("errors").value().to_array().value();
    ASSERT_EQ(errs.size(), 1u);
    EXPECT_EQ(errs[0].to_object().value().get("tag").value().to_string().value(),
              "OverflowError");
  }

  // 3: Nothing payload + Nothing success
  {
    const auto p = procs[3].to_object().value();
    EXPECT_EQ(p.get("name").value().to_string().value(), "Ping");
    EXPECT_EQ(p.get("kind").value().to_string().value(), "unary");
    EXPECT_TRUE(p.get("payload").value().is_null());
    EXPECT_TRUE(p.get("success").value().is_null());
    EXPECT_TRUE(p.get("errors").value().to_array().value().empty());
  }

  // 4: Custom error Tag (`using Tag = rfl::Literal<"CustomCode">`)
  {
    const auto p = procs[4].to_object().value();
    EXPECT_EQ(p.get("name").value().to_string().value(), "CheckAlias");
    const auto errs = p.get("errors").value().to_array().value();
    ASSERT_EQ(errs.size(), 1u);
    EXPECT_EQ(errs[0].to_object().value().get("tag").value().to_string().value(),
              "CustomCode");
    EXPECT_EQ(errs[0]
                  .to_object()
                  .value()
                  .get("schema")
                  .value()
                  .to_object()
                  .value()
                  .get("$ref")
                  .value()
                  .to_string()
                  .value(),
              "#/$defs/test_rpc__AliasedError");
  }

  // 5: Plain untagged output struct (no TaggedUnion, 0 errors)
  {
    const auto p = procs[5].to_object().value();
    EXPECT_EQ(p.get("name").value().to_string().value(), "PlainUntaggedEcho");
    EXPECT_EQ(p.get("kind").value().to_string().value(), "unary");
    EXPECT_TRUE(p.get("errors").value().to_array().value().empty());
  }

  // Single procedure (not wrapped in Group) + empty Group<>
  const auto single =
      rfl::rpc::to_manifest<AddProc, rfl::SnakeCaseToCamelCase>();
  const auto single_obj = rfl::json::read<rfl::Generic>(single)->to_object().value();
  EXPECT_EQ(single_obj.get("procedures").value().to_array().value().size(), 1u);

  const auto empty = rfl::rpc::to_manifest<rfl::rpc::Group<>>();
  EXPECT_EQ(
      empty,
      R"({"manifestVersion":1,"jsonSchemaDialect":"https://json-schema.org/draft/2020-12/schema","procedures":[],"$defs":{}})");
}

TEST(rpc, zero_dom_envelope_and_rfc_edge_cases) {
  int notify_count = 0;
  WireRouter router;
  router
      .add<AddProc>([](const AddRequest& _req) -> AddSuccess {
        return AddSuccess{.sum_val = _req.left_val + _req.right_val};
      })
      .add<"EchoText">([](const TextEcho& _req) -> TextEcho { return _req; })
      .add<"Notify">([&]() { ++notify_count; })
      .add<"ListFiltered">([](const OptionalFilter& _f) -> int {
        return _f.limit.value_or(-1);
      })
      .add<"EmptyCall">([](const EmptyParams&) -> std::string { return "empty"; })
      .add<"PositionalAdd">([](const std::tuple<int, int>& _p) -> int {
        return std::get<0>(_p) + std::get<1>(_p);
      });

  // Out-of-order envelope keys + unknown extra keys on zero-DOM hot path.
  const auto reordered = rfl::rpc::jsonrpc::handle_frame(
      R"({"params":{"leftVal":7,"rightVal":8},"extra":{"nested":[1,true,null]},"method":"Add","id":42,"jsonrpc":"2.0"})",
      router);
  ASSERT_TRUE(reordered.has_value());
  EXPECT_EQ(*reordered, R"({"jsonrpc":"2.0","id":42,"result":{"sumVal":15}})");

  // Escaped & UTF-8 text inside params stays valid end-to-end.
  const auto escaped_params = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":"u1","method":"EchoText","params":{"text":"line1\nline2 \u00e9"}})",
      router);
  ASSERT_TRUE(escaped_params.has_value());
  EXPECT_NE(escaped_params->find(R"("text":"line1\nline2 )"),
            std::string::npos);

  // Escaped envelope key & escaped method name parse cleanly on native V3 Scanner.
  const auto escaped_key = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"\u006dethod":"A\u0064d","params":{"leftVal":3,"rightVal":4}})",
      router);
  ASSERT_TRUE(escaped_key.has_value());
  EXPECT_EQ(*escaped_key, R"({"jsonrpc":"2.0","id":2,"result":{"sumVal":7}})");

  // Escaped string request ID falls back cleanly and round-trips.
  const auto escaped_id = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":"req-\"q\"","method":"Add","params":{"leftVal":1,"rightVal":2}})",
      router);
  ASSERT_TRUE(escaped_id.has_value());
  EXPECT_EQ(*escaped_id,
            R"({"jsonrpc":"2.0","id":"req-\"q\"","result":{"sumVal":3}})");

  // Duplicate envelope key preserves first-key-wins parity on native V3 Scanner.
  const auto dup_key_first_valid = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"Add","method":"Nope","params":{"leftVal":5,"rightVal":6}})",
      router);
  ASSERT_TRUE(dup_key_first_valid.has_value());
  EXPECT_EQ(*dup_key_first_valid,
            R"({"jsonrpc":"2.0","id":3,"result":{"sumVal":11}})");

  const auto dup_key_first_unknown = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"Nope","method":"Add","params":{"leftVal":5,"rightVal":6}})",
      router);
  ASSERT_TRUE(dup_key_first_unknown.has_value());
  EXPECT_NE(dup_key_first_unknown->find(R"("code":-32601)"), std::string::npos);

  // JSON-RPC 2.0 §4.2: non-structured params rejected with -32600 (id preserved).
  for (const std::string_view bad_params_frame : {
           std::string_view(
               R"({"jsonrpc":"2.0","id":10,"method":"Add","params":123})"),
           std::string_view(
               R"({"jsonrpc":"2.0","id":10,"method":"Add","params":"foo"})"),
           std::string_view(
               R"({"jsonrpc":"2.0","id":10,"method":"Add","params":true})"),
           std::string_view(
               R"({"jsonrpc":"2.0","id":10,"method":"Add","params":null})"),
       }) {
    const auto r = rfl::rpc::jsonrpc::handle_frame(bad_params_frame, router);
    ASSERT_TRUE(r.has_value());
    EXPECT_NE(r->find(R"("id":10)"), std::string::npos) << *r;
    EXPECT_NE(r->find(R"("code":-32600)"), std::string::npos) << *r;
  }

  // JSON-RPC 2.0 §4.2: structured array params accepted.
  const auto pos = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":11,"method":"PositionalAdd","params":[19,23]})",
      router);
  ASSERT_TRUE(pos.has_value());
  EXPECT_EQ(*pos, R"({"jsonrpc":"2.0","id":11,"result":42})");

  // Omitted params on all-optional struct, empty struct, and required struct.
  const auto opt_omitted = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":12,"method":"ListFiltered"})", router);
  ASSERT_TRUE(opt_omitted.has_value());
  EXPECT_EQ(*opt_omitted, R"({"jsonrpc":"2.0","id":12,"result":-1})");

  const auto empty_omitted = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":13,"method":"EmptyCall"})", router);
  ASSERT_TRUE(empty_omitted.has_value());
  EXPECT_EQ(*empty_omitted, R"({"jsonrpc":"2.0","id":13,"result":"empty"})");

  const auto req_omitted = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":14,"method":"Add"})", router);
  ASSERT_TRUE(req_omitted.has_value());
  EXPECT_NE(req_omitted->find(R"("code":-32602)"), std::string::npos)
      << *req_omitted;

  // Non-object root value -> -32600 Invalid Request (not -32700).
  const auto prim_root = rfl::rpc::jsonrpc::handle_frame("123", router);
  ASSERT_TRUE(prim_root.has_value());
  EXPECT_NE(prim_root->find(R"("code":-32600)"), std::string::npos);

  // Trailing garbage -> -32700 Parse error.
  const auto trailing = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"Notify"} junk)", router);
  ASSERT_TRUE(trailing.has_value());
  EXPECT_NE(trailing->find(R"("code":-32700)"), std::string::npos);

  // Batch with non-object entry returns -32600 for bad item + result for good.
  const auto mixed_batch = rfl::rpc::jsonrpc::handle_frame(
      R"([123,{"jsonrpc":"2.0","id":20,"method":"Add","params":{"leftVal":2,"rightVal":3}}])",
      router);
  ASSERT_TRUE(mixed_batch.has_value());
  EXPECT_NE(mixed_batch->find(R"("code":-32600)"), std::string::npos);
  EXPECT_NE(mixed_batch->find(R"({"jsonrpc":"2.0","id":20,"result":{"sumVal":5}})"),
            std::string::npos);

  // Syntax error later in batch rejects the whole batch with -32700 without
  // executing earlier entries.
  const int before_bad_batch = notify_count;
  const auto broken_batch = rfl::rpc::jsonrpc::handle_frame(
      R"([{"jsonrpc":"2.0","method":"Notify"},{bad])", router);
  ASSERT_TRUE(broken_batch.has_value());
  EXPECT_NE(broken_batch->find(R"("code":-32700)"), std::string::npos);
  EXPECT_EQ(notify_count, before_bad_batch);
}

TEST(rpc, user_data_before_dispatch_and_context_decode_error) {
  WireRouter router;
  router
      .before_dispatch([](const rfl::rpc::Context& _ctx)
                           -> std::optional<rfl::rpc::Response> {
        auto* sess = _ctx.user_data_as<SessionState>();
        if (!sess || !sess->authenticated) {
          return rfl::rpc::jsonrpc::error(401, "Unauthorized");
        }
        return std::nullopt;
      })
      .before_dispatch([](const rfl::rpc::Context& _ctx)
                           -> std::optional<rfl::rpc::jsonrpc::Error> {
        if (_ctx.method == "AdminOp") {
          auto* sess = _ctx.user_data_as<SessionState>();
          if (!sess || sess->role != "admin") {
            return rfl::rpc::jsonrpc::Error{.code = 403, .message = "Forbidden"};
          }
        }
        return std::nullopt;
      })
      .on_decode_error([](const rfl::rpc::Context& _ctx, rfl::Error&& _err) {
        auto* sess = _ctx.user_data_as<SessionState>();
        const std::string role = sess ? sess->role : "anon";
        return rfl::rpc::jsonrpc::Error::make(
            -32602,
            "Invalid params for " + std::string(_ctx.method) + " (" + role +
                ")",
            _err.what());
      })
      .add<AddProc>(
          [](const rfl::rpc::Context& _ctx, const AddRequest& _req)
              -> AddSuccess {
            auto* sess = _ctx.user_data_as<SessionState>();
            if (sess) ++sess->calls;
            return AddSuccess{.sum_val = _req.left_val + _req.right_val};
          })
      .add<"AdminOp">([](const AddRequest& _req) -> AddSuccess {
        return AddSuccess{.sum_val = _req.left_val * _req.right_val};
      });

  SessionState unauth{.authenticated = false, .role = "guest", .calls = 0};
  SessionState user{.authenticated = true, .role = "user", .calls = 0};
  SessionState admin{.authenticated = true, .role = "admin", .calls = 0};

  // Unauthenticated caller with invalid/empty params MUST get 401 BEFORE
  // decode_params runs (no -32602 schema leak!).
  const auto r_unauth = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"Add","params":{}})", router,
      &unauth);
  ASSERT_TRUE(r_unauth.has_value());
  EXPECT_EQ(*r_unauth,
            R"({"jsonrpc":"2.0","id":1,"error":{"code":401,"message":"Unauthorized"}})");

  // Method lookup still runs BEFORE before_dispatch -> -32601.
  const auto r_unknown = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"NoSuchMethod","params":{}})", router,
      &unauth);
  ASSERT_TRUE(r_unknown.has_value());
  EXPECT_EQ(
      *r_unknown,
      R"({"jsonrpc":"2.0","id":2,"error":{"code":-32601,"message":"Unknown method: NoSuchMethod"}})");

  // Composable second before_dispatch hook enforces role on AdminOp.
  const auto r_forbid = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"AdminOp","params":{}})", router,
      &user);
  ASSERT_TRUE(r_forbid.has_value());
  EXPECT_EQ(*r_forbid,
            R"({"jsonrpc":"2.0","id":3,"error":{"code":403,"message":"Forbidden"}})");

  // Authenticated caller with bad params hits context-aware on_decode_error.
  const auto r_bad_params = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":4,"method":"Add","params":{"leftVal":1}})",
      router, &user);
  ASSERT_TRUE(r_bad_params.has_value());
  EXPECT_NE(r_bad_params->find(R"("code":-32602)"), std::string::npos);
  EXPECT_NE(
      r_bad_params->find(R"json("message":"Invalid params for Add (user)")json"),
      std::string::npos);
  EXPECT_NE(r_bad_params->find(R"("data":")"), std::string::npos);

  // Authenticated caller succeeds and mutates SessionState via user_data.
  const auto r_ok = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":5,"method":"Add","params":{"leftVal":10,"rightVal":20}})",
      router, &user);
  ASSERT_TRUE(r_ok.has_value());
  EXPECT_EQ(*r_ok, R"({"jsonrpc":"2.0","id":5,"result":{"sumVal":30}})");
  EXPECT_EQ(user.calls, 1);

  // Emit-callback overload with user_data + admin role passes both hooks.
  std::string emitted;
  rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":6,"method":"AdminOp","params":{"leftVal":6,"rightVal":7}})",
      router, [&](const std::string& _f) { emitted = _f; }, &admin);
  EXPECT_EQ(emitted, R"({"jsonrpc":"2.0","id":6,"result":{"sumVal":42}})");

  // Effect adapters also propagate user_data cleanly.
  const auto eff_ok = rfl::rpc::effect::json::handle_frame(
      R"({"_tag":"Request","id":7,"tag":"Add","payload":{"leftVal":1,"rightVal":2},"headers":[]})",
      router, &user);
  ASSERT_TRUE(eff_ok.has_value());
  EXPECT_EQ(user.calls, 2);
}

TEST(rpc, async_dispatch_and_mixed_batch_ordering) {
  std::vector<std::function<void()>> pending_jobs;
  int async_notifs = 0;

  WireRouter router;
  router
      .add<"SyncDouble">([](const AddRequest& _req) -> AddSuccess {
        return AddSuccess{.sum_val = (_req.left_val + _req.right_val) * 2};
      })
      .add_async<AddProc>([&](const rfl::rpc::Context& _ctx,
                              const AddRequest& _req, auto _respond) {
        auto* sess = _ctx.user_data_as<SessionState>();
        if (_req.left_val == 0 && _req.right_val == 0) {
          // Immediate synchronous completion inside an async handler.
          _respond(AddSuccess{.sum_val = 0});
          // Duplicate respond call must be safely ignored.
          _respond(AddSuccess{.sum_val = 999});
          return;
        }
        pending_jobs.push_back([_req, _respond, sess]() {
          if (sess) ++sess->calls;
          if (_req.left_val > 1000) {
            _respond(OverflowError{.message = "async overflow"});
          } else if (_req.left_val == -401) {
            _respond(rfl::rpc::jsonrpc::Error{.code = 401, .message = "nope"});
          } else if (_req.left_val == -500) {
            _respond(rfl::rpc::die("async defect"));
          } else if (_req.left_val == -600) {
            _respond(rfl::rpc::Interrupted{.fiber_id = 3});
          } else {
            _respond(AddSuccess{.sum_val = _req.left_val + _req.right_val});
          }
        });
      })
      .add_async<"AsyncPing">([&](auto _respond) {
        pending_jobs.push_back([_respond]() { _respond(rfl::Nothing{}); });
      })
      .add_async<"AsyncRaw">(
          [&](const AddRequest& _req, rfl::rpc::AsyncResponder _respond) {
            pending_jobs.push_back([_req, _respond = std::move(_respond)]() {
              _respond(WireRouter::succeed(
                  AddSuccess{.sum_val = _req.left_val - _req.right_val}));
            });
          })
      .add_async<"AsyncNotify">([&](auto _respond) {
        pending_jobs.push_back([&, _respond]() {
          ++async_notifs;
          _respond();
        });
      });

  // 1. Sync handle_frame on an async handler that completes immediately -> OK.
  const auto sync_imm = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"Add","params":{"leftVal":0,"rightVal":0}})",
      router);
  ASSERT_TRUE(sync_imm.has_value());
  EXPECT_EQ(*sync_imm, R"({"jsonrpc":"2.0","id":1,"result":{"sumVal":0}})");

  // 2. Sync handle_frame on a deferred async handler -> -32603 Defect.
  pending_jobs.clear();
  const auto sync_deferred = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"Add","params":{"leftVal":1,"rightVal":2}})",
      router);
  ASSERT_TRUE(sync_deferred.has_value());
  EXPECT_NE(sync_deferred->find(R"("code":-32603)"), std::string::npos);
  EXPECT_NE(sync_deferred->find("handle_frame_async"), std::string::npos);
  // Running the stale deferred job afterwards must be a safe no-op.
  ASSERT_EQ(pending_jobs.size(), 1u);
  pending_jobs[0]();
  pending_jobs.clear();

  // 3. Single sync handler via handle_frame_async.
  {
    std::string out;
    bool done = false;
    rfl::rpc::jsonrpc::handle_frame_async(
        R"({"jsonrpc":"2.0","id":3,"method":"SyncDouble","params":{"leftVal":3,"rightVal":4}})",
        router, [&](const std::string& _f) { out = _f; },
        [&]() { done = true; });
    EXPECT_TRUE(done);
    EXPECT_EQ(out, R"({"jsonrpc":"2.0","id":3,"result":{"sumVal":14}})");
  }

  // 4. Single notification via handle_frame_async (no emit, on_done fires).
  {
    int emit_count = 0;
    bool done = false;
    rfl::rpc::jsonrpc::handle_frame_async(
        R"({"jsonrpc":"2.0","method":"AsyncNotify"})", router,
        [&](const std::string&) { ++emit_count; }, [&]() { done = true; });
    EXPECT_FALSE(done);
    ASSERT_EQ(pending_jobs.size(), 1u);
    pending_jobs[0]();
    pending_jobs.clear();
    EXPECT_TRUE(done);
    EXPECT_EQ(emit_count, 0);
    EXPECT_EQ(async_notifs, 1);
  }

  // 5. Mixed sync + async batch array completed OUT OF ORDER -> preserved order!
  {
    SessionState sess{.authenticated = true, .role = "worker", .calls = 0};
    std::vector<std::string> emitted;
    bool done = false;
    rfl::rpc::jsonrpc::handle_frame_async(
        R"([{"jsonrpc":"2.0","id":10,"method":"Add","params":{"leftVal":1,"rightVal":2}},{"jsonrpc":"2.0","id":11,"method":"SyncDouble","params":{"leftVal":4,"rightVal":5}},{"jsonrpc":"2.0","method":"AsyncNotify"},{"jsonrpc":"2.0","id":12,"method":"Add","params":{"leftVal":2000,"rightVal":1}},{"jsonrpc":"2.0","id":13,"method":"AsyncRaw","params":{"leftVal":10,"rightVal":3}},{"jsonrpc":"2.0","id":14,"method":"Add","params":{"leftVal":-401,"rightVal":0}},{"jsonrpc":"2.0","id":15,"method":"AsyncPing"}])",
        router, [&](const std::string& _f) { emitted.push_back(_f); },
        [&]() { done = true; }, &sess);

    EXPECT_FALSE(done);
    EXPECT_TRUE(emitted.empty());
    // 6 async jobs queued: id:10, AsyncNotify, id:12, id:13, id:14, id:15.
    ASSERT_EQ(pending_jobs.size(), 6u);
    // Complete strictly in REVERSE order!
    for (std::size_t k = pending_jobs.size(); k > 0; --k) {
      EXPECT_FALSE(done);
      pending_jobs[k - 1]();
    }
    pending_jobs.clear();

    EXPECT_TRUE(done);
    EXPECT_EQ(sess.calls, 3);
    EXPECT_EQ(async_notifs, 2);
    ASSERT_EQ(emitted.size(), 1u);
    EXPECT_EQ(
        emitted[0],
        R"([{"jsonrpc":"2.0","id":10,"result":{"sumVal":3}},{"jsonrpc":"2.0","id":11,"result":{"sumVal":18}},{"jsonrpc":"2.0","id":12,"error":{"code":-32000,"message":"async overflow","data":{"_tag":"OverflowError","message":"async overflow"}}},{"jsonrpc":"2.0","id":13,"result":{"sumVal":7}},{"jsonrpc":"2.0","id":14,"error":{"code":401,"message":"nope"}},{"jsonrpc":"2.0","id":15,"result":null}])");
  }

  // 6. Real multi-threaded batch completion across worker std::threads.
  {
    std::mutex workers_mtx;
    std::vector<std::thread> workers;
    WireRouter mt_router;
    mt_router
        .add_async<"Slow", AddRequest>(
            [&](const AddRequest& _req, auto _respond) {
              std::lock_guard<std::mutex> lock(workers_mtx);
              workers.emplace_back([_req, _respond]() {
                _respond(AddSuccess{.sum_val = _req.left_val + _req.right_val});
              });
            })
        .add<"Fast">([](const AddRequest& _req) -> AddSuccess {
          return AddSuccess{.sum_val = _req.left_val * _req.right_val};
        });

    std::string batch_out;
    std::promise<void> done_promise;
    auto done_future = done_promise.get_future();
    rfl::rpc::jsonrpc::handle_frame_async(
        R"([{"jsonrpc":"2.0","id":"a","method":"Slow","params":{"leftVal":10,"rightVal":20}},{"jsonrpc":"2.0","id":"b","method":"Fast","params":{"leftVal":3,"rightVal":4}},{"jsonrpc":"2.0","id":"c","method":"Slow","params":{"leftVal":5,"rightVal":6}}])",
        mt_router, [&](std::string _f) { batch_out = std::move(_f); },
        [&]() { done_promise.set_value(); });

    done_future.get();
    for (auto& t : workers) {
      t.join();
    }
    EXPECT_EQ(
        batch_out,
        R"([{"jsonrpc":"2.0","id":"a","result":{"sumVal":30}},{"jsonrpc":"2.0","id":"b","result":{"sumVal":12}},{"jsonrpc":"2.0","id":"c","result":{"sumVal":11}}])");
  }

  // 7. Effect async dispatch (typed Fail + Interrupt).
  {
    std::string eff_fail;
    rfl::rpc::effect::jsonrpc::handle_frame_async(
        R"({"jsonrpc":"2.0","id":99,"method":"Add","params":{"leftVal":2000,"rightVal":0}})",
        router, [&](std::string _f) { eff_fail = std::move(_f); });
    ASSERT_EQ(pending_jobs.size(), 1u);
    pending_jobs[0]();
    pending_jobs.clear();
    EXPECT_EQ(
        eff_fail,
        R"({"jsonrpc":"2.0","id":99,"error":{"_tag":"Cause","code":0,"message":"async overflow","data":[{"_tag":"Fail","error":{"_tag":"OverflowError","message":"async overflow"}}]}})");

    std::string eff_intr;
    rfl::rpc::effect::json::handle_frame_async(
        R"({"_tag":"Request","id":100,"tag":"Add","payload":{"leftVal":-600,"rightVal":0},"headers":[]})",
        router, [&](std::string _f) { eff_intr = std::move(_f); });
    ASSERT_EQ(pending_jobs.size(), 1u);
    pending_jobs[0]();
    pending_jobs.clear();
    EXPECT_EQ(
        eff_intr,
        R"({"_tag":"Exit","requestId":100,"exit":{"_tag":"Failure","cause":[{"_tag":"Interrupt","fiberId":3}]}})");
  }
}

TEST(rpc, standard_untagged_jsonrpc_errors) {
  WireRouter router;
  router
      .on_exception<SecondaryException>([](const SecondaryException& _e) {
        return rfl::rpc::jsonrpc::Error{.code = _e.code, .message = _e.what()};
      })
      .on_decode_error([](rfl::Error&&) {
        return rfl::rpc::jsonrpc::Error::make(-32602, "Invalid input",
                                              "missing field");
      })
      .add<"ErrKinds">(
          [](const AddRequest& _req) -> rfl::rpc::Response {
            if (_req.left_val == 1) {
              return rfl::rpc::jsonrpc::error(401, "Unauthorized");
            }
            if (_req.left_val == 2) {
              return rfl::rpc::jsonrpc::error(-32001, "Bad state",
                                              "plain string");
            }
            if (_req.left_val == 3) {
              return rfl::rpc::jsonrpc::error(-32002, "Numeric detail", 42);
            }
            if (_req.left_val == 4) {
              return rfl::rpc::jsonrpc::error<rfl::SnakeCaseToCamelCase>(
                  -32003, "Struct detail", AddSuccess{.sum_val = 9});
            }
            if (_req.left_val == 5) {
              return rfl::rpc::jsonrpc::error(0, "Zero code");
            }
            if (_req.left_val == 6) {
              throw SecondaryException(409, "Conflict");
            }
            return WireRouter::succeed(
                AddSuccess{.sum_val = _req.left_val + _req.right_val});
          })
      .add<"OutcomeRpcErr">(
          [](const AddRequest& _req)
              -> rfl::rpc::Outcome<AddSuccess, CodedError> {
            if (_req.left_val == 0) {
              return CodedError{.code = 0, .message = "explicit zero"};
            }
            return rfl::rpc::jsonrpc::Error{.code = 429,
                                            .message = "Rate limited"};
          });

  // 1. Error with no data omits `"data"` completely.
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":1,"method":"ErrKinds","params":{"leftVal":1,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":1,"error":{"code":401,"message":"Unauthorized"}})");

  // 2. Untagged plain string data (no `_tag`).
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":2,"method":"ErrKinds","params":{"leftVal":2,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":2,"error":{"code":-32001,"message":"Bad state","data":"plain string"}})");

  // 3. Untagged numeric data.
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":3,"method":"ErrKinds","params":{"leftVal":3,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":3,"error":{"code":-32002,"message":"Numeric detail","data":42}})");

  // 4. Untagged struct data.
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":4,"method":"ErrKinds","params":{"leftVal":4,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":4,"error":{"code":-32003,"message":"Struct detail","data":{"sumVal":9}}})");

  // 5. Explicit code == 0 preserved (not rewritten to -32000).
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":5,"method":"ErrKinds","params":{"leftVal":5,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":5,"error":{"code":0,"message":"Zero code"}})");

  // 6. on_exception returning jsonrpc::Error emits untagged error without data.
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":6,"method":"ErrKinds","params":{"leftVal":6,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":6,"error":{"code":409,"message":"Conflict"}})");

  // 7. on_decode_error returning jsonrpc::Error::make emits untagged string data.
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":7,"method":"ErrKinds","params":{"leftVal":1}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":7,"error":{"code":-32602,"message":"Invalid input","data":"missing field"}})");

  // 8. CodedError with explicit `.code = 0` preserves code == 0.
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":8,"method":"OutcomeRpcErr","params":{"leftVal":0,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":8,"error":{"code":0,"message":"explicit zero","data":{"_tag":"CodedError","code":0,"message":"explicit zero"}}})");

  // 9. Outcome returning jsonrpc::Error emits untagged error without `_tag`.
  EXPECT_EQ(
      rfl::rpc::jsonrpc::handle_frame(
          R"({"jsonrpc":"2.0","id":9,"method":"OutcomeRpcErr","params":{"leftVal":1,"rightVal":0}})",
          router)
          .value(),
      R"({"jsonrpc":"2.0","id":9,"error":{"code":429,"message":"Rate limited"}})");
}

TEST(rpc, jsonrpc_encoding_and_bidirectional_peer) {
  // Public encode_response.
  EXPECT_EQ(rfl::rpc::jsonrpc::encode_response(
                rfl::rpc::RequestId(7),
                WireRouter::succeed(AddSuccess{.sum_val = 12})),
            R"({"jsonrpc":"2.0","id":7,"result":{"sumVal":12}})");
  EXPECT_EQ(
      rfl::rpc::jsonrpc::encode_response(
          rfl::rpc::RequestId("e1"), rfl::rpc::jsonrpc::error(404, "Not found")),
      R"({"jsonrpc":"2.0","id":"e1","error":{"code":404,"message":"Not found"}})");

  // No-params encode_request / encode_notification and rfl::Nothing omission.
  const auto req_no_params =
      rfl::rpc::jsonrpc::encode_request(rfl::rpc::RequestId(1), "Ping");
  EXPECT_EQ(req_no_params, R"({"jsonrpc":"2.0","id":1,"method":"Ping"})");
  EXPECT_EQ(rfl::rpc::jsonrpc::encode_request(rfl::rpc::RequestId(2), "Ping",
                                              rfl::Nothing{}),
            R"({"jsonrpc":"2.0","id":2,"method":"Ping"})");

  const auto notif_no_params = rfl::rpc::jsonrpc::encode_notification("Beat");
  EXPECT_EQ(notif_no_params, R"({"jsonrpc":"2.0","method":"Beat"})");
  EXPECT_EQ(rfl::rpc::jsonrpc::encode_notification("Beat", rfl::Nothing{}),
            R"({"jsonrpc":"2.0","method":"Beat"})");

  // encode_batch from std::vector<std::string> and initializer_list.
  const std::vector<std::string> frames = {req_no_params, notif_no_params};
  EXPECT_EQ(
      rfl::rpc::jsonrpc::encode_batch(frames),
      R"([{"jsonrpc":"2.0","id":1,"method":"Ping"},{"jsonrpc":"2.0","method":"Beat"}])");
  EXPECT_EQ(
      rfl::rpc::jsonrpc::encode_batch({req_no_params, notif_no_params}),
      R"([{"jsonrpc":"2.0","id":1,"method":"Ping"},{"jsonrpc":"2.0","method":"Beat"}])");

  // classify_frame across all PeerMessageKind values.
  using rfl::rpc::jsonrpc::PeerMessageKind;
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame(req_no_params),
            PeerMessageKind::Request);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame(
                R"({"jsonrpc":"2.0","id":1,"\u006dethod":"Ping"})"),
            PeerMessageKind::Request);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame(notif_no_params),
            PeerMessageKind::Notification);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame(
                R"({"jsonrpc":"2.0","id":1,"result":{"sumVal":5}})"),
            PeerMessageKind::Response);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame(
                R"({"jsonrpc":"2.0","id":1,"result":null})"),
            PeerMessageKind::Response);
  EXPECT_EQ(
      rfl::rpc::jsonrpc::classify_frame(
          R"({"jsonrpc":"2.0","id":1,"error":{"code":-32601,"message":"nope"}})"),
      PeerMessageKind::Response);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame(
                rfl::rpc::jsonrpc::encode_batch(frames)),
            PeerMessageKind::Batch);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame("[]"), PeerMessageKind::Invalid);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame("{bad"), PeerMessageKind::Invalid);
  EXPECT_EQ(
      rfl::rpc::jsonrpc::classify_frame(
          R"({"jsonrpc":"2.0","id":1,"result":1,"error":{"code":-1,"message":"x"}})"),
      PeerMessageKind::Invalid);
  EXPECT_EQ(rfl::rpc::jsonrpc::classify_frame(
                R"({"jsonrpc":"2.0","id":1,"method":"Add","params":123})"),
            PeerMessageKind::Invalid);

  // decode_response: object result + result_as.
  const auto res_obj = rfl::rpc::jsonrpc::decode_response(
      R"({"jsonrpc":"2.0","id":42,"result":{"sumVal":99}})");
  ASSERT_TRUE(res_obj.has_value()) << res_obj.error().what();
  EXPECT_EQ(res_obj->id, rfl::rpc::RequestId(42));
  EXPECT_TRUE(res_obj->has_result);
  ASSERT_TRUE(res_obj->result.has_value());
  EXPECT_FALSE(res_obj->error.has_value());
  const auto typed = res_obj->result_as<AddSuccess, rfl::SnakeCaseToCamelCase>();
  ASSERT_TRUE(typed.has_value()) << typed.error().what();
  EXPECT_EQ(typed->sum_val, 99);

  // decode_response: `"result": null` faithfully sets has_result == true.
  const auto res_null = rfl::rpc::jsonrpc::decode_response(
      R"({"jsonrpc":"2.0","id":"r-null","result":null})");
  ASSERT_TRUE(res_null.has_value()) << res_null.error().what();
  EXPECT_EQ(res_null->id, rfl::rpc::RequestId("r-null"));
  EXPECT_TRUE(res_null->has_result);
  ASSERT_TRUE(res_null->result.has_value());
  EXPECT_EQ(res_null->result->str(), "null");
  EXPECT_FALSE(res_null->error.has_value());

  // decode_response: error without data & error with plain string data + code 0.
  const auto err_plain = rfl::rpc::jsonrpc::decode_response(
      R"({"jsonrpc":"2.0","id":null,"error":{"code":-32601,"message":"Unknown"}})");
  ASSERT_TRUE(err_plain.has_value()) << err_plain.error().what();
  EXPECT_TRUE(err_plain->id.is_null());
  EXPECT_FALSE(err_plain->has_result);
  EXPECT_FALSE(err_plain->result.has_value());
  ASSERT_TRUE(err_plain->error.has_value());
  EXPECT_EQ(err_plain->error->code, -32601);
  EXPECT_EQ(err_plain->error->message, "Unknown");
  EXPECT_FALSE(err_plain->error->data.has_value());

  const auto err_data = rfl::rpc::jsonrpc::decode_response(
      R"({"jsonrpc":"2.0","id":0,"error":{"code":0,"message":"zero","data":"extra info"}})");
  ASSERT_TRUE(err_data.has_value()) << err_data.error().what();
  EXPECT_EQ(err_data->id, rfl::rpc::RequestId(0));
  EXPECT_FALSE(err_data->has_result);
  ASSERT_TRUE(err_data->error.has_value());
  EXPECT_EQ(err_data->error->code, 0);
  EXPECT_EQ(err_data->error->message, "zero");
  ASSERT_TRUE(err_data->error->data.has_value());
  EXPECT_EQ(err_data->error->data->str(), R"("extra info")");

  // decode_response rejects malformed / invalid responses.
  EXPECT_FALSE(rfl::rpc::jsonrpc::decode_response("{bad").has_value());
  EXPECT_FALSE(
      rfl::rpc::jsonrpc::decode_response(
          R"({"jsonrpc":"2.0","id":1,"result":1,"error":{"code":-1,"message":"x"}})")
          .has_value());
  EXPECT_FALSE(
      rfl::rpc::jsonrpc::decode_response(R"({"jsonrpc":"2.0","id":1})")
          .has_value());
  EXPECT_FALSE(
      rfl::rpc::jsonrpc::decode_response(R"({"jsonrpc":"2.0","result":1})")
          .has_value());
  EXPECT_FALSE(rfl::rpc::jsonrpc::decode_response(req_no_params).has_value());
  EXPECT_FALSE(
      rfl::rpc::jsonrpc::decode_response(
          R"({"jsonrpc":"2.0","id":1,"error":{"code":"bad","message":"x"}})")
          .has_value());

  // Single-buffer encode_request / encode_notification with rfl::Generic.
  rfl::Generic::Object gen_params;
  gen_params["k"] = "v";
  const auto gen_req = rfl::rpc::jsonrpc::encode_request(
      rfl::rpc::RequestId(99), "GenMethod", rfl::Generic(gen_params));
  EXPECT_EQ(gen_req,
            R"({"jsonrpc":"2.0","id":99,"method":"GenMethod","params":{"k":"v"}})");
  const auto gen_notif = rfl::rpc::jsonrpc::encode_notification(
      "GenNotify", rfl::Generic(gen_params));
  EXPECT_EQ(gen_notif,
            R"({"jsonrpc":"2.0","method":"GenNotify","params":{"k":"v"}})");
}

TEST(rpc, router_introspection_and_group_verification) {
  using FullApi = rfl::rpc::Group<AddProc, PlainMultiply, CountStream, PingProc>;

  WireRouter router;
  router
      .add<PlainMultiply>([](const AddRequest& _req) -> AddSuccess {
        return AddSuccess{.sum_val = _req.left_val * _req.right_val};
      })
      .add<AddProc>([](const AddRequest& _req) -> AddSuccess {
        return AddSuccess{.sum_val = _req.left_val + _req.right_val};
      });

  EXPECT_TRUE(router.has_method("Add"));
  EXPECT_TRUE(router.has_method("PlainMultiply"));
  EXPECT_FALSE(router.has_method("Count"));
  EXPECT_FALSE(router.has_method("Ping"));

  const auto registered = router.methods();
  ASSERT_EQ(registered.size(), 2u);
  EXPECT_EQ(registered[0], "Add");
  EXPECT_EQ(registered[1], "PlainMultiply");

  EXPECT_FALSE(router.has_all<FullApi>());
  EXPECT_TRUE(router.has_all<AddProc>());
  EXPECT_TRUE(router.has_all<rfl::rpc::Group<>>());
  EXPECT_TRUE(router.missing_methods<rfl::rpc::Group<>>().empty());

  const auto missing = router.missing_methods<FullApi>();
  ASSERT_EQ(missing.size(), 2u);
  EXPECT_EQ(missing[0], "Count");
  EXPECT_EQ(missing[1], "Ping");

  router
      .add_stream<CountStream>(
          [](const CountRequest&,
             rfl::rpc::ChunkSink<CountChunk, rfl::SnakeCaseToCamelCase,
                                 rfl::NoExtraFields>&) {})
      .add_async<PingProc>([](auto _respond) { _respond(); });

  EXPECT_TRUE(router.has_all<FullApi>());
  EXPECT_TRUE(router.missing_methods<FullApi>().empty());
  EXPECT_EQ(router.methods().size(), 4u);
}

struct CopyFileEntry {
  std::string input_file;
};

struct CopyOptions {
  int max_retries = 0;
};

struct CopyBatchRequest {
  std::vector<CopyFileEntry> files;
  std::optional<CopyOptions> copy_options;
  std::optional<std::vector<std::string>> extra_tags;
};

struct CopyBatchSuccess {
  int copied_count;
};

struct PermissionDenied {
  std::string message;
};

using CopyBatchProc =
    rfl::rpc::Procedure<"CopyBatch", CopyBatchRequest, CopyBatchSuccess,
                        rfl::rpc::InvalidParams, PermissionDenied>;

using CopyBatchStream =
    rfl::rpc::StreamProcedure<"CopyBatchStream", CopyBatchRequest, CountChunk,
                              rfl::rpc::InvalidParams, PermissionDenied>;

TEST(rpc, structured_validation_and_field_issues) {
  // Compile-time wire_name resolution with SnakeCaseToCamelCase + NoExtraFields.
  static_assert(
      rfl::rpc::wire_name<CopyBatchRequest, "copy_options",
                          rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>() ==
      "copyOptions");
  static_assert(
      rfl::rpc::wire_name<CopyFileEntry, "input_file",
                          rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>() ==
      "inputFile");

  // Nested FieldIssues builder: top-level, nested struct, array-of-struct,
  // array-of-primitive, and root.
  {
    auto issues = WireRouter::field_issues<CopyBatchRequest>();
    issues.add<"files">("must not be empty");
    issues.at<"files">(2).add<"input_file">("forbidden extension");
    issues.at<"copy_options">().add<"max_retries">("exceeds limit");
    issues.at<"extra_tags">(1).add("blank tag");
    issues.add_root("cross-field mismatch");

    const auto invalid = std::move(issues).to_invalid_params();
    const auto& list = invalid.issues.value();
    ASSERT_EQ(list.size(), 5u);
    EXPECT_EQ(list[0].path,
              (std::vector<rfl::rpc::PathSegment>{std::string("files")}));
    EXPECT_EQ(list[1].path, (std::vector<rfl::rpc::PathSegment>{
                                std::string("files"), std::size_t{2},
                                std::string("inputFile")}));
    EXPECT_EQ(list[2].path, (std::vector<rfl::rpc::PathSegment>{
                                std::string("copyOptions"),
                                std::string("maxRetries")}));
    EXPECT_EQ(list[3].path, (std::vector<rfl::rpc::PathSegment>{
                                std::string("extraTags"), std::size_t{1}}));
    EXPECT_TRUE(list[4].path.empty());
    EXPECT_EQ(rfl::rpc::ErrorTraits<rfl::rpc::InvalidParams>::code(invalid),
              -32602);
  }

  // Automatic InvalidParams decode mapping when declared on Procedure (no
  // router.on_decode_error(...) boilerplate needed).
  WireRouter router;
  router
      .add<CopyBatchProc>(
          [](const CopyBatchRequest& _req) -> CopyBatchProc::OutcomeType {
            auto issues = WireRouter::field_issues<CopyBatchRequest>();
            for (std::size_t i = 0; i < _req.files.size(); ++i) {
              if (_req.files[i].input_file == "secret.txt") {
                return PermissionDenied{.message = "Access denied"};
              }
              if (_req.files[i].input_file.empty()) {
                issues.at<"files">(i).add<"input_file">(
                    "Filename must not be empty.");
              }
            }
            if (!issues.empty()) {
              return std::move(issues).to_invalid_params();
            }
            return CopyBatchSuccess{
                .copied_count = static_cast<int>(_req.files.size())};
          })
      .add_stream<CopyBatchStream>(
          [](const CopyBatchRequest& _req,
             rfl::rpc::ChunkSink<CountChunk, rfl::SnakeCaseToCamelCase,
                                 rfl::NoExtraFields>& _sink) {
            for (std::size_t i = 0; i < _req.files.size(); ++i) {
              _sink.emit(CountChunk{.value = static_cast<int>(i + 1)});
            }
          });

  // 1. Nested type error at files[2].inputFile -> both JSON-RPC 2.0 and Effect
  // preserve exact path ["files", 2, "inputFile"] under _tag: "InvalidParams".
  const std::string bad_nested_frame =
      R"({"jsonrpc":"2.0","id":1,"method":"CopyBatch","params":{"files":[{"inputFile":"a.txt"},{"inputFile":"b.txt"},{"inputFile":123}]}})";
  {
    const auto jrpc = rfl::rpc::jsonrpc::handle_frame(bad_nested_frame, router);
    ASSERT_TRUE(jrpc.has_value());
    EXPECT_NE(jrpc->find(R"("code":-32602)"), std::string::npos);
    EXPECT_NE(jrpc->find(R"("_tag":"InvalidParams")"), std::string::npos);
    EXPECT_NE(jrpc->find(R"("path":["files",2,"inputFile"])"),
              std::string::npos);

    std::vector<std::string> eff_frames;
    rfl::rpc::effect::jsonrpc::handle_frame(
        bad_nested_frame, router,
        [&](const std::string& _f) { eff_frames.push_back(_f); });
    ASSERT_EQ(eff_frames.size(), 1u);
    EXPECT_NE(eff_frames[0].find(R"("_tag":"Fail")"), std::string::npos);
    EXPECT_NE(eff_frames[0].find(R"("_tag":"InvalidParams")"),
              std::string::npos);
    EXPECT_NE(eff_frames[0].find(R"("path":["files",2,"inputFile"])"),
              std::string::npos);
  }

  // 2. Unknown extra field ("typo") under NoExtraFields preserves ["typo"].
  {
    const auto unknown_field = rfl::rpc::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":2,"method":"CopyBatch","params":{"files":[],"typo":true}})",
        router);
    ASSERT_TRUE(unknown_field.has_value());
    EXPECT_NE(unknown_field->find(R"("_tag":"InvalidParams")"),
              std::string::npos);
    EXPECT_NE(unknown_field->find(R"("path":["typo"])"), std::string::npos);
  }

  // 3. Handler-emitted FieldIssues -> exact path ["files", 1, "inputFile"].
  {
    const auto biz_invalid = rfl::rpc::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":3,"method":"CopyBatch","params":{"files":[{"inputFile":"ok.txt"},{"inputFile":""}]}})",
        router);
    ASSERT_TRUE(biz_invalid.has_value());
    EXPECT_NE(biz_invalid->find(R"("code":-32602)"), std::string::npos);
    EXPECT_NE(biz_invalid->find(R"("_tag":"InvalidParams")"),
              std::string::npos);
    EXPECT_NE(biz_invalid->find(R"("path":["files",1,"inputFile"])"),
              std::string::npos);
  }

  // 4. Domain tagged error (PermissionDenied) still emits cleanly.
  {
    const auto denied = rfl::rpc::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":4,"method":"CopyBatch","params":{"files":[{"inputFile":"secret.txt"}]}})",
        router);
    ASSERT_TRUE(denied.has_value());
    EXPECT_EQ(
        *denied,
        R"({"jsonrpc":"2.0","id":4,"error":{"code":-32000,"message":"Access denied","data":{"_tag":"PermissionDenied","message":"Access denied"}}})");
  }

  // 5. StreamProcedure with InvalidParams also auto-maps decode failures.
  {
    std::vector<std::string> eff_frames;
    rfl::rpc::effect::json::handle_frame(
        R"({"_tag":"Request","id":5,"tag":"CopyBatchStream","payload":{"files":[{"inputFile":42}]},"headers":[]})",
        router, [&](const std::string& _f) { eff_frames.push_back(_f); });
    ASSERT_EQ(eff_frames.size(), 1u);
    EXPECT_NE(eff_frames[0].find(R"("_tag":"InvalidParams")"),
              std::string::npos);
    EXPECT_NE(eff_frames[0].find(R"("path":["files",0,"inputFile"])"),
              std::string::npos);
  }

  // 6. Two-stage checked handler with rfl::rpc::field_error auto-maps to
  // InvalidParams.
  {
    WireRouter checked_router;
    checked_router.add<CopyBatchProc>(
        [](const CopyBatchRequest& _req) -> rfl::Result<CopyBatchRequest> {
          if (_req.files.empty()) {
            return rfl::rpc::field_error<CopyBatchRequest, "files",
                                         rfl::SnakeCaseToCamelCase,
                                         rfl::NoExtraFields>(
                "At least one file required.");
          }
          return _req;
        },
        [](const CopyBatchRequest& _checked) -> CopyBatchSuccess {
          return CopyBatchSuccess{
              .copied_count = static_cast<int>(_checked.files.size())};
        });
    const auto check_fail = rfl::rpc::jsonrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":6,"method":"CopyBatch","params":{"files":[]}})",
        checked_router);
    ASSERT_TRUE(check_fail.has_value());
    EXPECT_NE(check_fail->find(R"("code":-32602)"), std::string::npos);
    EXPECT_NE(check_fail->find(R"("_tag":"InvalidParams")"), std::string::npos);
    EXPECT_NE(check_fail->find(R"("path":["files"])"), std::string::npos);
  }

  // 7. Manifest exports versioned schema with rfl__rpc__InvalidParams + Issue.
  {
    const auto manifest_str =
        rfl::rpc::to_manifest<rfl::rpc::Group<CopyBatchProc, CopyBatchStream>,
                              rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>();
    const auto parsed = rfl::json::read<rfl::Generic>(manifest_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    const auto root = parsed->to_object().value();
    EXPECT_EQ(root.get("manifestVersion").value().to_int().value(), 1);
    const auto defs = root.get("$defs").value().to_object().value();
    EXPECT_TRUE(defs.get("rfl__rpc__InvalidParams").has_value());
    EXPECT_TRUE(defs.get("rfl__rpc__Issue").has_value());
  }
}

TEST(rpc, jsonrpc_decode_message_and_responses) {
  namespace jrpc = rfl::rpc::jsonrpc;

  // 1. Request with params
  {
    const auto msg = jrpc::decode_message(
        R"({"jsonrpc":"2.0","id":7,"method":"Add","params":{"leftVal":2,"rightVal":3}})");
    ASSERT_TRUE(msg.has_value()) << msg.error().what();
    ASSERT_TRUE(std::holds_alternative<jrpc::ParsedRequest>(*msg));
    const auto& req = std::get<jrpc::ParsedRequest>(*msg);
    EXPECT_EQ(req.id, rfl::rpc::RequestId(7));
    EXPECT_EQ(req.method, "Add");
    const auto args =
        req.params_as<AddRequest, rfl::SnakeCaseToCamelCase>();
    ASSERT_TRUE(args.has_value()) << args.error().what();
    EXPECT_EQ(args->left_val, 2);
    EXPECT_EQ(args->right_val, 3);
  }

  // 2. Notification without params
  {
    const auto msg = jrpc::decode_message(
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
    ASSERT_TRUE(msg.has_value()) << msg.error().what();
    ASSERT_TRUE(std::holds_alternative<jrpc::ParsedNotification>(*msg));
    const auto& notif = std::get<jrpc::ParsedNotification>(*msg);
    EXPECT_EQ(notif.method, "notifications/initialized");
    EXPECT_FALSE(notif.params.has_value());
    const auto nothing = notif.params_as<rfl::Nothing>();
    EXPECT_TRUE(nothing.has_value());
  }

  // 3. Response with explicit `"result": null` preserves has_result == true.
  {
    const auto msg = jrpc::decode_message(
        R"({"jsonrpc":"2.0","id":"req-1","result":null})");
    ASSERT_TRUE(msg.has_value()) << msg.error().what();
    ASSERT_TRUE(std::holds_alternative<jrpc::ParsedResponse>(*msg));
    const auto& resp = std::get<jrpc::ParsedResponse>(*msg);
    EXPECT_TRUE(resp.is_ok());
    EXPECT_FALSE(resp.is_error());
    EXPECT_TRUE(resp.has_result);
    ASSERT_TRUE(resp.result.has_value());
    EXPECT_EQ(resp.result->str(), "null");
    EXPECT_TRUE(resp.result_as<rfl::Nothing>().has_value());
  }

  // 4. Cold DOM fallback (escaped method string & escaped key)
  {
    const auto msg = jrpc::decode_message(
        R"({"jsonrpc":"2.0","id":1,"meth\u006fd":"P\u0069ng"})");
    ASSERT_TRUE(msg.has_value()) << msg.error().what();
    ASSERT_TRUE(std::holds_alternative<jrpc::ParsedRequest>(*msg));
    EXPECT_EQ(std::get<jrpc::ParsedRequest>(*msg).method, "Ping");
  }

  // 5. Invalid frames rejected cleanly (batch array, params:null, mixed fields)
  EXPECT_FALSE(jrpc::decode_message(R"([{"jsonrpc":"2.0","id":1,"result":1}])")
                   .has_value());
  EXPECT_FALSE(
      jrpc::decode_message(
          R"({"jsonrpc":"2.0","id":1,"method":"Ping","params":null})")
          .has_value());
  EXPECT_FALSE(
      jrpc::decode_message(
          R"({"jsonrpc":"2.0","id":1,"method":"Ping","result":true})")
          .has_value());

  // 6. decode_responses handles both single response and batch response arrays
  {
    const auto single =
        jrpc::decode_responses(R"({"jsonrpc":"2.0","id":1,"result":42})");
    ASSERT_TRUE(single.has_value()) << single.error().what();
    ASSERT_EQ(single->size(), 1u);
    EXPECT_EQ((*single)[0].result_as<int>().value(), 42);

    const auto batch = jrpc::decode_responses(
        R"([{"jsonrpc":"2.0","id":1,"result":null},{"jsonrpc":"2.0","id":"two","error":{"code":-32001,"message":"Denied","data":{"reason":"expired"}}}])");
    ASSERT_TRUE(batch.has_value()) << batch.error().what();
    ASSERT_EQ(batch->size(), 2u);
    EXPECT_TRUE((*batch)[0].is_ok());
    EXPECT_EQ((*batch)[0].result->str(), "null");
    EXPECT_TRUE((*batch)[1].is_error());
    EXPECT_EQ((*batch)[1].error->code, -32001);
    const auto err_obj = (*batch)[1].error_data_as<rfl::Generic>();
    ASSERT_TRUE(err_obj.has_value());
    EXPECT_EQ(
        err_obj->to_object().value().get("reason").value().to_string().value(),
        "expired");

    // Empty batch & malformed item fail cleanly.
    EXPECT_FALSE(jrpc::decode_responses("[]").has_value());
    EXPECT_FALSE(
        jrpc::decode_responses(R"([{"jsonrpc":"2.0","id":1,"result":1},{}])")
            .has_value());
  }
}

TEST(rpc, jsonrpc_typed_procedure_encode_and_decode_outcome) {
  namespace jrpc = rfl::rpc::jsonrpc;

  // Procedure-contract encoding (with and without payload).
  const auto req_frame = jrpc::encode_request<AddProc, rfl::SnakeCaseToCamelCase>(
      rfl::rpc::RequestId(10), AddRequest{.left_val = 4, .right_val = 5});
  EXPECT_EQ(
      req_frame,
      R"({"jsonrpc":"2.0","id":10,"method":"Add","params":{"leftVal":4,"rightVal":5}})");

  const auto ping_req = jrpc::encode_request<PingProc>(rfl::rpc::RequestId(11));
  EXPECT_EQ(ping_req, R"({"jsonrpc":"2.0","id":11,"method":"Ping"})");

  const auto notif_frame =
      jrpc::encode_notification<AddProc, rfl::SnakeCaseToCamelCase>(
          AddRequest{.left_val = 1, .right_val = 2});
  EXPECT_EQ(
      notif_frame,
      R"({"jsonrpc":"2.0","method":"Add","params":{"leftVal":1,"rightVal":2}})");

  const auto ping_notif = jrpc::encode_notification<PingProc>();
  EXPECT_EQ(ping_notif, R"({"jsonrpc":"2.0","method":"Ping"})");

  // Full C++ server -> C++ client roundtrip via decode_outcome<CopyBatchProc>.
  using WireRouter =
      rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;
  WireRouter router;
  router.add<CopyBatchProc>(
      [](const CopyBatchRequest& _req) -> CopyBatchProc::OutcomeType {
        if (_req.files.empty()) {
          return jrpc::Error::make(401, "Unauthorized", "token expired");
        }
        if (_req.files[0].input_file == "secret.txt") {
          return PermissionDenied{.message = "No access"};
        }
        return CopyBatchSuccess{
            .copied_count = static_cast<int>(_req.files.size())};
      });

  // 1. Success -> CopyBatchSuccess
  {
    const auto wire_req =
        jrpc::encode_request<CopyBatchProc, rfl::SnakeCaseToCamelCase,
                             rfl::NoExtraFields>(
            rfl::rpc::RequestId(1),
            CopyBatchRequest{.files = {CopyFileEntry{.input_file = "ok.txt"}},
                             .copy_options = {},
                             .extra_tags = {}});
    const auto wire_reply = jrpc::handle_frame(wire_req, router);
    ASSERT_TRUE(wire_reply.has_value());
    const auto parsed = jrpc::decode_response(*wire_reply);
    ASSERT_TRUE(parsed.has_value());
    const auto outcome =
        parsed->decode_outcome<CopyBatchProc, rfl::SnakeCaseToCamelCase,
                               rfl::NoExtraFields>();
    ASSERT_TRUE(outcome.has_value()) << outcome.error().what();
    ASSERT_TRUE(outcome->is_success());
    EXPECT_EQ(std::get<CopyBatchSuccess>(outcome->storage()).copied_count, 1);
  }

  // 2. Auto-mapped InvalidParams -> typed rfl::rpc::InvalidParams
  {
    const auto wire_reply = jrpc::handle_frame(
        R"({"jsonrpc":"2.0","id":2,"method":"CopyBatch","params":{"files":[{"inputFile":123}]}})",
        router);
    ASSERT_TRUE(wire_reply.has_value());
    const auto parsed = jrpc::decode_response(*wire_reply);
    ASSERT_TRUE(parsed.has_value());
    const auto outcome =
        parsed->decode_outcome<CopyBatchProc, rfl::SnakeCaseToCamelCase,
                               rfl::NoExtraFields>();
    ASSERT_TRUE(outcome.has_value()) << outcome.error().what();
    ASSERT_TRUE(
        std::holds_alternative<rfl::rpc::InvalidParams>(outcome->storage()));
    const auto& inv = std::get<rfl::rpc::InvalidParams>(outcome->storage());
    ASSERT_FALSE(inv.issues.value().empty());
    ASSERT_EQ(inv.issues.value()[0].path.size(), 3u);
  }

  // 3. Domain error -> typed PermissionDenied
  {
    const auto wire_req =
        jrpc::encode_request<CopyBatchProc, rfl::SnakeCaseToCamelCase,
                             rfl::NoExtraFields>(
            rfl::rpc::RequestId(3),
            CopyBatchRequest{
                .files = {CopyFileEntry{.input_file = "secret.txt"}},
                .copy_options = {},
                .extra_tags = {}});
    const auto wire_reply = jrpc::handle_frame(wire_req, router);
    ASSERT_TRUE(wire_reply.has_value());
    const auto parsed = jrpc::decode_response(*wire_reply);
    ASSERT_TRUE(parsed.has_value());
    const auto outcome =
        parsed->decode_outcome<CopyBatchProc, rfl::SnakeCaseToCamelCase,
                               rfl::NoExtraFields>();
    ASSERT_TRUE(outcome.has_value());
    ASSERT_TRUE(std::holds_alternative<PermissionDenied>(outcome->storage()));
    EXPECT_EQ(std::get<PermissionDenied>(outcome->storage()).message,
              "No access");
  }

  // 4. Untagged JSON-RPC error -> lossless RpcError
  {
    const auto wire_req =
        jrpc::encode_request<CopyBatchProc, rfl::SnakeCaseToCamelCase,
                             rfl::NoExtraFields>(rfl::rpc::RequestId(4),
                                                 CopyBatchRequest{
                                                     .files = {},
                                                     .copy_options = {},
                                                     .extra_tags = {}});
    const auto wire_reply = jrpc::handle_frame(wire_req, router);
    ASSERT_TRUE(wire_reply.has_value());
    const auto parsed = jrpc::decode_response(*wire_reply);
    ASSERT_TRUE(parsed.has_value());
    const auto outcome =
        parsed->decode_outcome<CopyBatchProc, rfl::SnakeCaseToCamelCase,
                               rfl::NoExtraFields>();
    ASSERT_TRUE(outcome.has_value());
    ASSERT_TRUE(std::holds_alternative<rfl::rpc::RpcError>(outcome->storage()));
    const auto& err = std::get<rfl::rpc::RpcError>(outcome->storage());
    EXPECT_EQ(err.code, 401);
    EXPECT_EQ(err.message, "Unauthorized");
    ASSERT_TRUE(err.data.has_value());
    EXPECT_EQ(err.data->str(), R"("token expired")");
  }
}

TEST(rpc, jsonrpc_client_correlation_batches_and_lifecycle) {
  namespace jrpc = rfl::rpc::jsonrpc;

  // Without sender, send_request / call / notify fail cleanly without leaking
  // pending entries.
  {
    jrpc::Client no_sender;
    EXPECT_FALSE(
        no_sender.send_request("Ping", [](const jrpc::ParsedResponse&) {})
            .has_value());
    EXPECT_FALSE(
        no_sender.call<PingProc>([](rfl::Result<PingProc::OutcomeType>) {})
            .has_value());
    EXPECT_FALSE(no_sender.notify("Ping").has_value());
    EXPECT_EQ(no_sender.pending_count(), 0u);
  }

  // Out-of-order batch correlation via prepare_request + encode_batch +
  // handle_response_frame.
  {
    jrpc::Client client;
    int sum1 = 0;
    int sum2 = 0;
    const auto r1 = client.prepare_request<rfl::SnakeCaseToCamelCase>(
        "Add", AddRequest{.left_val = 2, .right_val = 3},
        [&](const jrpc::ParsedResponse& _resp) {
          sum1 = _resp.result_as<AddSuccess, rfl::SnakeCaseToCamelCase>()
                     .value()
                     .sum_val;
        });
    const auto r2 = client.prepare_request<rfl::SnakeCaseToCamelCase>(
        "Add", AddRequest{.left_val = 10, .right_val = 20},
        [&](const jrpc::ParsedResponse& _resp) {
          sum2 = _resp.result_as<AddSuccess, rfl::SnakeCaseToCamelCase>()
                     .value()
                     .sum_val;
        });
    EXPECT_EQ(client.pending_count(), 2u);
    const std::string batch_req = jrpc::encode_batch({r1.frame, r2.frame});
    EXPECT_EQ(jrpc::classify_frame(batch_req), jrpc::PeerMessageKind::Batch);

    // Deliver responses in reverse order!
    const auto matched = client.handle_response_frame(
        R"([{"jsonrpc":"2.0","id":2,"result":{"sumVal":30}},{"jsonrpc":"2.0","id":1,"result":{"sumVal":5}}])");
    ASSERT_TRUE(matched.has_value()) << matched.error().what();
    EXPECT_EQ(*matched, 2u);
    EXPECT_EQ(sum1, 5);
    EXPECT_EQ(sum2, 30);
    EXPECT_EQ(client.pending_count(), 0u);
  }

  // Reentrant callback (calling client methods from inside response callback)
  // plus cancel / fail_pending / fail_all_pending.
  {
    std::vector<std::string> sent;
    jrpc::Client client(
        [&](std::string _frame) { sent.push_back(std::move(_frame)); });

    bool follow_up_sent = false;
    const auto first_id = client.send_request(
        "Step1", [&](const jrpc::ParsedResponse& _resp) {
          ASSERT_TRUE(_resp.is_ok());
          // Mutex must already be released so reentrant send_request &
          // pending_count do not deadlock!
          EXPECT_EQ(client.pending_count(), 0u);
          auto next = client.send_request(
              "Step2", [](const jrpc::ParsedResponse&) {});
          follow_up_sent = next.has_value();
        });
    ASSERT_TRUE(first_id.has_value());
    EXPECT_EQ(sent.size(), 1u);

    const auto matched = client.handle_response_frame(
        R"({"jsonrpc":"2.0","id":1,"result":"ok"})");
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(*matched, 1u);
    EXPECT_TRUE(follow_up_sent);
    EXPECT_EQ(client.pending_count(), 1u);
    EXPECT_EQ(sent.size(), 2u);

    // Cancel Step2 -> pending_count drops to 0 without invoking callback.
    EXPECT_TRUE(client.cancel(rfl::rpc::RequestId(2)));
    EXPECT_FALSE(client.cancel(rfl::rpc::RequestId(2)));
    EXPECT_EQ(client.pending_count(), 0u);

    // fail_pending (timeout) & fail_all_pending (disconnect).
    int timeout_code = 0;
    int disconnect_count = 0;
    const auto id_a = client.send_request(
        "SlowA", [&](const jrpc::ParsedResponse& _resp) {
          ASSERT_TRUE(_resp.is_error());
          timeout_code = _resp.error->code;
        });
    const auto id_b = client.send_request(
        "SlowB", [&](const jrpc::ParsedResponse& _resp) {
          ASSERT_TRUE(_resp.is_error());
          ++disconnect_count;
        });
    const auto id_c = client.send_request(
        "SlowC", [&](const jrpc::ParsedResponse& _resp) {
          ASSERT_TRUE(_resp.is_error());
          ++disconnect_count;
        });
    ASSERT_TRUE(id_a && id_b && id_c);
    EXPECT_TRUE(client.fail_pending(*id_a, {-32000, "Timed out", std::nullopt}));
    EXPECT_EQ(timeout_code, -32000);
    EXPECT_EQ(client.pending_count(), 2u);

    const std::size_t drained =
        client.fail_all_pending({jrpc::kInternalError, "EOF", std::nullopt});
    EXPECT_EQ(drained, 2u);
    EXPECT_EQ(disconnect_count, 2);
    EXPECT_EQ(client.pending_count(), 0u);
  }
}

TEST(rpc, jsonrpc_bidirectional_peer_loopback_and_mixed_batches) {
  namespace jrpc = rfl::rpc::jsonrpc;
  using WireRouter =
      rfl::rpc::Router<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>;

  // 1. Two full-duplex Router-backed peers talking over an in-memory queue.
  {
    WireRouter router_a;
    router_a.add<PingProc>([]() {});

    WireRouter router_b;
    router_b.add<AddProc>([](const AddRequest& _req)
                              -> rfl::rpc::Outcome<AddSuccess, OverflowError> {
      if (_req.left_val > 100) return OverflowError{.message = "too big"};
      return AddSuccess{.sum_val = _req.left_val + _req.right_val};
    });
    int notif_count = 0;
    router_b.add<"Notify">([&]() { ++notif_count; });

    std::vector<std::string> a_to_b;
    std::vector<std::string> b_to_a;
    jrpc::Peer<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields> peer_a(
        router_a, [&](std::string _f) { a_to_b.push_back(std::move(_f)); });
    jrpc::Peer<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields> peer_b(
        router_b, [&](std::string _f) { b_to_a.push_back(std::move(_f)); });

    int unmatched = 0;
    peer_b.on_unmatched_response(
        [&](const jrpc::ParsedResponse&) { ++unmatched; });

    // Peer A calls AddProc on Peer B; Peer B calls PingProc on Peer A.
    int got_sum = 0;
    bool got_pong = false;
    ASSERT_TRUE(peer_a
                    .call<AddProc>(AddRequest{.left_val = 19, .right_val = 23},
                                   [&](rfl::Result<AddProc::OutcomeType> _res) {
                                     ASSERT_TRUE(_res.has_value());
                                     ASSERT_TRUE(_res->is_success());
                                     got_sum =
                                         std::get<AddSuccess>(_res->storage())
                                             .sum_val;
                                   })
                    .has_value());
    ASSERT_TRUE(
        peer_b
            .call<PingProc>([&](rfl::Result<PingProc::OutcomeType> _res) {
              ASSERT_TRUE(_res.has_value());
              got_pong = _res->is_success();
            })
            .has_value());

    ASSERT_EQ(a_to_b.size(), 1u);
    ASSERT_EQ(b_to_a.size(), 1u);

    // Peer B handles Peer A's Add request -> pushes reply onto b_to_a.
    peer_b.on_frame(a_to_b[0]);
    ASSERT_EQ(b_to_a.size(), 2u);

    // Peer A handles Peer B's Ping request (pushes reply onto a_to_b) AND
    // Peer B's Add response (resolves got_sum!).
    peer_a.on_frame(b_to_a[0]);
    peer_a.on_frame(b_to_a[1]);
    EXPECT_EQ(got_sum, 42);
    ASSERT_EQ(a_to_b.size(), 2u);

    // Send a MIXED batch to Peer B containing:
    //  [Peer A's Ping response for B, a new Add request for B, a Notify]
    const auto extra_add =
        peer_a.prepare_call<AddProc>(AddRequest{.left_val = 5, .right_val = 6},
                                     [&](rfl::Result<AddProc::OutcomeType> _r) {
                                       ASSERT_TRUE(_r.has_value());
                                       got_sum =
                                           std::get<AddSuccess>(_r->storage())
                                               .sum_val;
                                     });
    const std::string mixed_batch = jrpc::encode_batch(
        {a_to_b[1], extra_add.frame, jrpc::encode_notification("Notify")});

    std::vector<std::string> batch_replies;
    peer_b.handle_frame(
        mixed_batch, [&](std::string _f) { batch_replies.push_back(std::move(_f)); });
    EXPECT_TRUE(got_pong);
    EXPECT_EQ(notif_count, 1);
    ASSERT_EQ(batch_replies.size(), 1u);

    // Feed Peer B's batch reply back to Peer A -> resolves extra_add!
    peer_a.on_frame(batch_replies[0]);
    EXPECT_EQ(got_sum, 11);

    // Unmatched response triggers callback cleanly.
    peer_b.on_frame(R"({"jsonrpc":"2.0","id":999,"result":true})");
    EXPECT_EQ(unmatched, 1);
  }

  // 2. Async mixed batch on Peer (response + out-of-order async handlers).
  {
    WireRouter router;
    std::vector<std::function<void()>> deferred;
    router.add_async<AddProc>(
        [&](const rfl::rpc::Context&, const AddRequest& _req, auto _respond) {
          deferred.push_back([_req, _respond]() {
            _respond(AddSuccess{.sum_val = _req.left_val + _req.right_val});
          });
        });

    jrpc::Peer<rfl::SnakeCaseToCamelCase, rfl::NoExtraFields> peer(router);
    bool resp_resolved = false;
    (void)peer.prepare_request(
        rfl::rpc::RequestId(77), "Outgoing",
        [&](const jrpc::ParsedResponse& _r) { resp_resolved = _r.is_ok(); });

    std::string emitted;
    bool done_called = false;
    const std::string mixed =
        R"([{"jsonrpc":"2.0","id":77,"result":"done"},{"jsonrpc":"2.0","id":1,"method":"Add","params":{"leftVal":1,"rightVal":2}},{"jsonrpc":"2.0","id":2,"method":"Add","params":{"leftVal":10,"rightVal":20}}])";
    peer.handle_frame_async(
        mixed, [&](std::string _out) { emitted = std::move(_out); },
        [&]() { done_called = true; });
    EXPECT_TRUE(resp_resolved);
    ASSERT_EQ(deferred.size(), 2u);
    EXPECT_FALSE(done_called);

    // Complete out of order (second first, then first) -> reply preserves order!
    deferred[1]();
    EXPECT_FALSE(done_called);
    deferred[0]();
    EXPECT_TRUE(done_called);
    EXPECT_EQ(
        emitted,
        R"([{"jsonrpc":"2.0","id":1,"result":{"sumVal":3}},{"jsonrpc":"2.0","id":2,"result":{"sumVal":30}}])");
  }

  // 3. Raw callback Peer<> without a Router (Snapcast StreamControl pattern).
  {
    std::vector<std::string> wire_out;
    jrpc::Peer<> raw_peer(
        [&](std::string _f) { wire_out.push_back(std::move(_f)); });

    std::string seen_req_method;
    std::string seen_notif_method;
    bool seen_null_result = false;
    bool seen_invalid = false;

    raw_peer
        .on_request([&](const jrpc::ParsedRequest& _req) {
          seen_req_method = _req.method;
        })
        .on_notification([&](const jrpc::ParsedNotification& _n) {
          seen_notif_method = _n.method;
        })
        .on_invalid_frame(
            [&](std::string_view, const rfl::Error&) { seen_invalid = true; });

    ASSERT_TRUE(
        raw_peer
            .send_request("Plugin.Stream.Player.GetProperties",
                          [&](const jrpc::ParsedResponse& _resp) {
                            seen_null_result =
                                _resp.is_ok() && _resp.result->str() == "null";
                          })
            .has_value());
    ASSERT_EQ(wire_out.size(), 1u);
    EXPECT_EQ(
        wire_out[0],
        R"({"jsonrpc":"2.0","id":1,"method":"Plugin.Stream.Player.GetProperties"})");

    raw_peer.on_frame(R"({"jsonrpc":"2.0","id":1,"result":null})");
    raw_peer.on_frame(
        R"({"jsonrpc":"2.0","id":5,"method":"Plugin.Stream.Ready"})");
    raw_peer.on_frame(
        R"({"jsonrpc":"2.0","method":"Plugin.Stream.Log","params":{"level":"info"}})");
    raw_peer.on_frame("{broken json");

    EXPECT_TRUE(seen_null_result);
    EXPECT_EQ(seen_req_method, "Plugin.Stream.Ready");
    EXPECT_EQ(seen_notif_method, "Plugin.Stream.Log");
    EXPECT_TRUE(seen_invalid);
  }

#if __has_include(<rfl/json/SchemaOptions.hpp>)
  // 4. rfl::rpc::to_schema accepts SchemaOptions directly.
  {
    const auto flat_group =
        rfl::rpc::to_schema<rfl::rpc::Group<AddProc>, rfl::SnakeCaseToCamelCase>(
            rfl::json::SchemaOptions::mcp());
    EXPECT_EQ(flat_group.find("$schema"), std::string::npos);
    EXPECT_EQ(flat_group.find("$defs"), std::string::npos);
    EXPECT_NE(flat_group.find("leftVal"), std::string::npos);
  }
#endif
}

// ---------------------------------------------------------------------------
// Compile-time C++ field-name resolution & unknown-name rejection probes
// ---------------------------------------------------------------------------

template <class S, rfl::internal::StringLiteral F, class... Ps>
concept can_wire_name = requires { rfl::rpc::wire_name<S, F, Ps...>(); };

template <class S, rfl::internal::StringLiteral F, class... Ps>
concept can_field_issues_add =
    requires(rfl::rpc::FieldIssues<S, Ps...>& _issues) {
      _issues.template add<F>("bad");
    };

template <class S, rfl::internal::StringLiteral F, class... Ps>
concept can_field_issues_at =
    requires(rfl::rpc::FieldIssues<S, Ps...>& _issues) {
      _issues.template at<F>();
    };

template <class S, rfl::internal::StringLiteral F, class... Ps>
concept can_field_issues_at_idx =
    requires(rfl::rpc::FieldIssues<S, Ps...>& _issues) {
      _issues.template at<F>(0U);
    };

template <class S, rfl::internal::StringLiteral OuterF,
          rfl::internal::StringLiteral InnerF, class... Ps>
concept can_nested_add = requires(rfl::rpc::FieldIssues<S, Ps...>& _issues) {
  _issues.template at<OuterF>().template add<InnerF>("bad");
};

template <class S, rfl::internal::StringLiteral F, class... Ps>
concept can_field_error = requires { rfl::rpc::field_error<S, F, Ps...>("bad"); };

template <class S, rfl::internal::StringLiteral F, class... Ps>
concept can_invalid_field =
    requires { rfl::rpc::invalid_field<S, F, Ps...>("bad"); };

struct FlattenedBase {
  int base_timeout = 30;
};

struct FlattenedAndBoxedRequest {
  rfl::Flatten<FlattenedBase> base;
  rfl::Box<CopyOptions> boxed_options;
  const int max_clients = 8;
};

// Custom post-processor that overrides a specific field name after case
// conversion (mirrors out-of-band rename precedence over case processors).
struct OverrideMaxClientsWireName {
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    const auto rename_one = [](auto&& _f) {
      using FieldT = std::remove_cvref_t<decltype(_f)>;
      if constexpr (FieldT::name() == "maxClients" ||
                    FieldT::name() == "max_clients") {
        return rfl::make_field<"max-clients-v2">(std::move(_f.value()));
      } else {
        return std::forward<decltype(_f)>(_f);
      }
    };
    return _nt.transform(rename_one);
  }
};

TEST(rpc, validation_cpp_field_lookup_and_compile_time_rejection) {
  // Positive C++ member lookups across plain, flattened, boxed, const fields.
  static_assert(can_wire_name<CopyBatchRequest, "copy_options",
                              rfl::SnakeCaseToCamelCase>);
  static_assert(can_field_issues_add<CopyBatchRequest, "copy_options",
                                     rfl::SnakeCaseToCamelCase>);
  static_assert(can_field_issues_at<CopyBatchRequest, "copy_options",
                                    rfl::SnakeCaseToCamelCase>);
  static_assert(can_field_issues_at_idx<CopyBatchRequest, "files",
                                        rfl::SnakeCaseToCamelCase>);
  static_assert(can_nested_add<CopyBatchRequest, "copy_options", "max_retries",
                               rfl::SnakeCaseToCamelCase>);
  static_assert(can_field_error<CopyBatchRequest, "copy_options",
                                rfl::SnakeCaseToCamelCase>);
  static_assert(can_invalid_field<CopyBatchRequest, "copy_options",
                                  rfl::SnakeCaseToCamelCase>);

  // Unknown member names AND wire-cased spellings are rejected at compile time.
  static_assert(!can_wire_name<CopyBatchRequest, "no_such_field",
                               rfl::SnakeCaseToCamelCase>);
  static_assert(!can_wire_name<CopyBatchRequest, "copyOptions",
                               rfl::SnakeCaseToCamelCase>);
  static_assert(!can_field_issues_add<CopyBatchRequest, "no_such_field",
                                      rfl::SnakeCaseToCamelCase>);
  static_assert(!can_field_issues_add<CopyBatchRequest, "copyOptions",
                                      rfl::SnakeCaseToCamelCase>);
  static_assert(!can_field_issues_at<CopyBatchRequest, "copyOptions",
                                     rfl::SnakeCaseToCamelCase>);
  static_assert(!can_nested_add<CopyBatchRequest, "copy_options", "maxRetries",
                                rfl::SnakeCaseToCamelCase>);
  static_assert(!can_nested_add<CopyBatchRequest, "copy_options", "unknown",
                                rfl::SnakeCaseToCamelCase>);
  static_assert(!can_field_error<CopyBatchRequest, "copyOptions",
                                 rfl::SnakeCaseToCamelCase>);
  static_assert(!can_invalid_field<CopyBatchRequest, "unknown",
                                   rfl::SnakeCaseToCamelCase>);

  // Flattened, boxed, const fields + override precedence over case processor.
  static_assert(
      rfl::rpc::wire_name<FlattenedAndBoxedRequest, "base_timeout",
                          rfl::SnakeCaseToCamelCase,
                          OverrideMaxClientsWireName>() == "baseTimeout");
  static_assert(
      rfl::rpc::wire_name<FlattenedAndBoxedRequest, "max_clients",
                          rfl::SnakeCaseToCamelCase,
                          OverrideMaxClientsWireName>() == "max-clients-v2");
  static_assert(
      !can_wire_name<FlattenedAndBoxedRequest, "max-clients-v2",
                     rfl::SnakeCaseToCamelCase, OverrideMaxClientsWireName>);

  rfl::rpc::FieldIssues<FlattenedAndBoxedRequest, rfl::SnakeCaseToCamelCase,
                        OverrideMaxClientsWireName>
      issues;
  issues.add<"base_timeout">("too short");
  issues.add<"max_clients">("exceeds quota");
  issues.at<"boxed_options">().add<"max_retries">("must be >= 0");
  const auto invalid = std::move(issues).to_invalid_params();
  ASSERT_EQ(invalid.issues.value().size(), 3u);
  EXPECT_EQ(invalid.issues.value()[0].path,
            (std::vector<rfl::rpc::PathSegment>{std::string("baseTimeout")}));
  EXPECT_EQ(
      invalid.issues.value()[1].path,
      (std::vector<rfl::rpc::PathSegment>{std::string("max-clients-v2")}));
  EXPECT_EQ(invalid.issues.value()[2].path,
            (std::vector<rfl::rpc::PathSegment>{std::string("boxedOptions"),
                                                std::string("maxRetries")}));
}

#if __has_include(<rfl/Metadata.hpp>)

struct MetaServer {
  std::string name;
  int max_clients = 8;
  int runtime_id = 0;
};

struct MetaOverrideConfig {
  int max_clients = 8;
  int retry_delay = 5;
};

struct MetaClusterRequest {
  MetaServer primary_server;
  std::optional<MetaOverrideConfig> opt_config;
  std::vector<MetaServer> replica_servers;
  rfl::Box<MetaOverrideConfig> boxed_config;
};

struct MetaFlattenedService {
  rfl::Flatten<FlattenedBase> base;
  int max_clients = 8;
};

struct MetaSwapped {
  int alpha = 1;
  int beta = 2;
};

}  // namespace test_rpc

template <>
struct rfl::Metadata<test_rpc::MetaServer> {
  static constexpr std::array<rfl::FieldMeta, 2> fields{{
      {.name = "max_clients", .rename = "maxClients", .default_if_missing = true},
      {.name = "runtime_id", .skip_read = true, .skip_write = true},
  }};
};

template <>
struct rfl::Metadata<test_rpc::MetaOverrideConfig> {
  static constexpr std::array<rfl::FieldMeta, 1> fields{{
      {.name = "max_clients", .rename = "max-clients-v2"},
  }};
};

template <>
struct rfl::Metadata<test_rpc::MetaClusterRequest> {
  static constexpr std::array<rfl::FieldMeta, 4> fields{{
      {.name = "primary_server", .rename = "primaryNode"},
      {.name = "opt_config", .rename = "opt-config"},
      {.name = "replica_servers", .rename = "replicas"},
      {.name = "boxed_config", .rename = "boxed-cfg"},
  }};
};

template <>
struct rfl::Metadata<test_rpc::MetaFlattenedService> {
  static constexpr std::array<rfl::FieldMeta, 2> fields{{
      {.name = "base_timeout", .rename = "timeout-ms"},
      {.name = "max_clients", .rename = "maxClients"},
  }};
};

template <>
struct rfl::Metadata<test_rpc::MetaSwapped> {
  static constexpr std::array<rfl::FieldMeta, 2> fields{{
      {.name = "alpha", .rename = "beta"},
      {.name = "beta", .rename = "alpha"},
  }};
};

namespace test_rpc {

TEST(rpc, out_of_band_metadata_validation_and_wire_names) {
  // 1. Direct C++ member-name lookup with out-of-band rfl::Metadata renames,
  //    skip_read/skip_write, and default_if_missing.
  static_assert(rfl::rpc::wire_name<MetaServer, "name">() == "name");
  static_assert(rfl::rpc::wire_name<MetaServer, "max_clients">() ==
                "maxClients");
  static_assert(rfl::rpc::wire_name<MetaServer, "runtime_id">() ==
                "runtime_id");
  static_assert(
      rfl::rpc::wire_name<MetaServer, "max_clients", rfl::NoExtraFields>() ==
      "maxClients");

  // 2. Metadata rename takes precedence over case-transform processors while
  //    unrenamed fields still undergo case conversion.
  static_assert(
      rfl::rpc::wire_name<MetaOverrideConfig, "max_clients",
                          rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>() ==
      "max-clients-v2");
  static_assert(
      rfl::rpc::wire_name<MetaOverrideConfig, "retry_delay",
                          rfl::SnakeCaseToCamelCase, rfl::NoExtraFields>() ==
      "retryDelay");
  static_assert(
      rfl::rpc::wire_name<MetaServer, "max_clients",
                          rfl::SnakeCaseToCamelCase>() == "maxClients");
  static_assert(
      rfl::rpc::wire_name<MetaServer, "runtime_id",
                          rfl::SnakeCaseToCamelCase>() == "runtimeId");

  // 3. Flattened structs and swapped C++<->wire names.
  static_assert(
      rfl::rpc::wire_name<MetaFlattenedService, "base_timeout",
                          rfl::SnakeCaseToCamelCase>() == "timeout-ms");
  static_assert(
      rfl::rpc::wire_name<MetaFlattenedService, "max_clients",
                          rfl::SnakeCaseToCamelCase>() == "maxClients");
  static_assert(rfl::rpc::wire_name<MetaSwapped, "alpha">() == "beta");
  static_assert(rfl::rpc::wire_name<MetaSwapped, "beta">() == "alpha");

  // 4. Compile-time rejection of unknown names AND wire keys (must use C++ name).
  static_assert(!can_wire_name<MetaServer, "unknown_field">);
  static_assert(!can_wire_name<MetaServer, "maxClients">);
  static_assert(!can_wire_name<MetaOverrideConfig, "max-clients-v2",
                               rfl::SnakeCaseToCamelCase>);
  static_assert(!can_field_issues_add<MetaServer, "unknown_field">);
  static_assert(!can_field_issues_add<MetaServer, "maxClients">);
  static_assert(!can_field_issues_at<MetaClusterRequest, "primaryNode">);
  static_assert(!can_field_issues_at_idx<MetaClusterRequest, "replicas">);
  static_assert(!can_nested_add<MetaClusterRequest, "primary_server",
                                "maxClients">);
  static_assert(!can_nested_add<MetaClusterRequest, "primary_server",
                                "no_such_field">);
  static_assert(!can_field_error<MetaServer, "maxClients">);
  static_assert(!can_invalid_field<MetaServer, "no_such_field">);

  // 5. Direct and nested FieldIssues (no processors and with SnakeCaseToCamelCase).
  {
    rfl::rpc::FieldIssues<MetaClusterRequest> issues;
    issues.add<"primary_server">("unreachable");
    issues.at<"primary_server">().add<"max_clients">("must be positive");
    issues.at<"opt_config">().add<"max_clients">("out of range");
    issues.at<"opt_config">().add<"retry_delay">("negative");
    issues.at<"replica_servers">(1).add<"max_clients">("exceeds cap");
    issues.at<"boxed_config">().add<"max_clients">("invalid");

    const auto invalid = std::move(issues).to_invalid_params();
    const auto& list = invalid.issues.value();
    ASSERT_EQ(list.size(), 6u);
    EXPECT_EQ(list[0].path,
              (std::vector<rfl::rpc::PathSegment>{std::string("primaryNode")}));
    EXPECT_EQ(list[1].path,
              (std::vector<rfl::rpc::PathSegment>{std::string("primaryNode"),
                                                  std::string("maxClients")}));
    EXPECT_EQ(
        list[2].path,
        (std::vector<rfl::rpc::PathSegment>{std::string("opt-config"),
                                            std::string("max-clients-v2")}));
    EXPECT_EQ(list[3].path,
              (std::vector<rfl::rpc::PathSegment>{std::string("opt-config"),
                                                  std::string("retry_delay")}));
    EXPECT_EQ(list[4].path, (std::vector<rfl::rpc::PathSegment>{
                                std::string("replicas"), std::size_t{1},
                                std::string("maxClients")}));
    EXPECT_EQ(
        list[5].path,
        (std::vector<rfl::rpc::PathSegment>{std::string("boxed-cfg"),
                                            std::string("max-clients-v2")}));
  }

  {
    rfl::rpc::FieldIssues<MetaClusterRequest, rfl::SnakeCaseToCamelCase,
                          rfl::NoExtraFields>
        issues;
    issues.at<"opt_config">().add<"max_clients">("metadata wins");
    issues.at<"opt_config">().add<"retry_delay">("case transform applies");
    issues.at<"replica_servers">(2).add<"max_clients">("nested metadata");
    const auto invalid = std::move(issues).to_invalid_params();
    const auto& list = invalid.issues.value();
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(
        list[0].path,
        (std::vector<rfl::rpc::PathSegment>{std::string("opt-config"),
                                            std::string("max-clients-v2")}));
    EXPECT_EQ(list[1].path,
              (std::vector<rfl::rpc::PathSegment>{std::string("opt-config"),
                                                  std::string("retryDelay")}));
    EXPECT_EQ(list[2].path, (std::vector<rfl::rpc::PathSegment>{
                                std::string("replicas"), std::size_t{2},
                                std::string("maxClients")}));
  }

  // 6. Shorthands field_error / invalid_field agree on metadata wire names.
  {
    const auto err = rfl::rpc::field_error<MetaServer, "max_clients">("too low");
    ASSERT_EQ(err.error().details().size(), 1u);
    EXPECT_EQ(err.error().details()[0].path,
              (std::vector<rfl::rpc::PathSegment>{std::string("maxClients")}));

    const auto inv =
        rfl::rpc::invalid_field<MetaOverrideConfig, "max_clients",
                                rfl::SnakeCaseToCamelCase>("too high");
    ASSERT_EQ(inv.issues.value().size(), 1u);
    EXPECT_EQ(
        inv.issues.value()[0].path,
        (std::vector<rfl::rpc::PathSegment>{std::string("max-clients-v2")}));
  }

  // 7. End-to-end JSON-RPC 2.0 + manifest parity: decode error path and
  //    handler FieldIssues path agree on ["primaryNode", "maxClients"].
  using UpdateCluster =
      rfl::rpc::Procedure<"cluster.update", MetaClusterRequest, MetaServer,
                          rfl::rpc::InvalidParams>;
  const auto manifest = rfl::rpc::to_manifest<UpdateCluster>();
  EXPECT_NE(manifest.find("maxClients"), std::string::npos);
  EXPECT_NE(manifest.find("primaryNode"), std::string::npos);
  EXPECT_EQ(manifest.find("runtime_id"), std::string::npos);

  rfl::rpc::Router<> router;
  router.add<UpdateCluster>(
      [](const MetaClusterRequest& _req) -> UpdateCluster::OutcomeType {
        if (_req.primary_server.max_clients <= 0) {
          rfl::rpc::FieldIssues<MetaClusterRequest> issues;
          issues.at<"primary_server">().add<"max_clients">("must be > 0");
          return std::move(issues).to_invalid_params();
        }
        return _req.primary_server;
      });

  const std::string bad_val_frame =
      R"({"jsonrpc":"2.0","id":1,"method":"cluster.update","params":{"primaryNode":{"name":"A","maxClients":0},"replicas":[],"boxed-cfg":{"max-clients-v2":4,"retry_delay":1}}})";
  const auto handler_reply = rfl::rpc::jsonrpc::handle_frame(bad_val_frame, router);
  ASSERT_TRUE(handler_reply.has_value());
  EXPECT_NE(handler_reply->find(R"("path":["primaryNode","maxClients"])"),
            std::string::npos)
      << *handler_reply;

  const std::string bad_type_frame =
      R"({"jsonrpc":"2.0","id":2,"method":"cluster.update","params":{"primaryNode":{"name":"A","maxClients":"oops"},"replicas":[],"boxed-cfg":{"max-clients-v2":4,"retry_delay":1}}})";
  const auto decode_reply = rfl::rpc::jsonrpc::handle_frame(bad_type_frame, router);
  ASSERT_TRUE(decode_reply.has_value());
  EXPECT_NE(decode_reply->find(R"("path":["primaryNode","maxClients"])"),
            std::string::npos)
      << *decode_reply;
}

#endif  // __has_include(<rfl/Metadata.hpp>)

}  // namespace test_rpc
