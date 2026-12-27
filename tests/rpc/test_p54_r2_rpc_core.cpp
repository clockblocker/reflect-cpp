#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <rfl.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/Literal.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/Bind.hpp>
#include <rfl/rpc/jsonrpc.hpp>

namespace test_p54_r2_rpc_core {

// ---------------------------------------------------------------------------
// SIMP-348: Optional / Omittable / null const char* error fields
// ---------------------------------------------------------------------------

struct OptFieldsError {
  std::optional<int> code = std::nullopt;
  std::optional<std::string> message = std::nullopt;
};

struct OmittableFieldsError {
  rfl::Omittable<int> code = rfl::omitted;
  rfl::Omittable<std::string> message = rfl::omitted;
};

struct NestedOptError {
  rfl::Omittable<std::optional<int>> code = rfl::omitted;
  rfl::Omittable<std::optional<std::string>> message = rfl::omitted;
};

struct DescribedOptError {
  rfl::Description<"numeric code", std::optional<int>> code = std::nullopt;
  rfl::Description<"human message", std::optional<std::string>> message =
      std::nullopt;
};

struct CStrError {
  const char* message = nullptr;
};

struct OptCStrError {
  std::optional<const char*> message = std::nullopt;
};

// ---------------------------------------------------------------------------
// SIMP-352: Free functions, noexcept pointers, ref-qualified functors, lvalues
// ---------------------------------------------------------------------------

struct AddReq {
  int a = 0;
  int b = 0;
};

struct AddResp {
  int sum = 0;
};

static AddResp free_sync_add(const AddReq& _req) {
  return AddResp{.sum = _req.a + _req.b};
}

static AddResp free_noexcept_add(const AddReq& _req) noexcept {
  return AddResp{.sum = _req.a + _req.b + 1};
}

static void free_noexcept_async_add(const AddReq& _req,
                                    rfl::rpc::Responder<> _respond) noexcept {
  _respond(AddResp{.sum = _req.a + _req.b + 10});
}

static void free_noexcept_async_ping(rfl::rpc::Responder<> _respond) noexcept {
  _respond(AddResp{.sum = 99});
}

struct NoexceptService {
  int bias = 5;

  AddResp add_noexcept(const AddReq& _req) const noexcept {
    return AddResp{.sum = _req.a + _req.b + bias};
  }
};

struct RefQualNoexceptFunctor {
  AddResp operator()(const AddReq& _req) const& noexcept {
    return AddResp{.sum = _req.a * _req.b};
  }
};

namespace dto_ns {
struct User {
  int id = 0;
};
}  // namespace dto_ns

namespace api_ns {
template <class T>
struct TemplatedPlainProc {
  T payload;
  AddResp output;
};
}  // namespace api_ns

// ---------------------------------------------------------------------------
// SIMP-354: Bind.hpp raw escape hatch disambiguation & Validation.hpp std::span
// ---------------------------------------------------------------------------

struct BindErr {
  int code = 1;
};

struct StrViewAdapter {
  using RawRequest = std::string_view;
  using RawResult = std::string;

  template <class Success>
  using TypedOutcome = rfl::rpc::TypedResult<Success, BindErr>;

  static inline int parse_calls = 0;
  static inline int encode_calls = 0;

  static void reset() {
    parse_calls = 0;
    encode_calls = 0;
  }

  template <class Params>
  static rfl::Result<Params> parse_params(const RawRequest& _req) {
    ++parse_calls;
    if constexpr (std::same_as<Params, std::string_view>) {
      if (_req.size() >= 2U && _req.front() == '"' && _req.back() == '"') {
        return _req.substr(1U, _req.size() - 2U);
      }
      return rfl::error("expected quoted JSON string");
    } else {
      return rfl::json::read<Params>(_req);
    }
  }

  static RawResult encode_parse_error(const RawRequest&, const rfl::Error&) {
    return "PARSE_ERR";
  }

  template <class Success>
  static RawResult encode_outcome(TypedOutcome<Success>&& _outcome) {
    ++encode_calls;
    if (!_outcome) {
      return "ERR:" + std::to_string(_outcome.error().code);
    }
    if constexpr (std::same_as<Success, rfl::Nothing>) {
      return "OK";
    } else {
      return "TYPED:" + rfl::json::write(*_outcome);
    }
  }
};

struct ChannelReq {
  std::string channel;
};

struct ChannelResp {
  std::size_t len = 0;
};

using EchoSvInfallibleProc =
    rfl::rpc::Procedure<"EchoSvInf", std::string_view, std::string>;
using EchoSvFallibleProc =
    rfl::rpc::Procedure<"EchoSvFall", std::string_view, std::string>;
using EchoSvExplicitRawProc =
    rfl::rpc::Procedure<"EchoSvRaw", std::string_view, std::string>;
using LegacyRawProc =
    rfl::rpc::Procedure<"LegacyRaw", ChannelReq, ChannelResp>;
using GenericChannelProc =
    rfl::rpc::Procedure<"GenChan", ChannelReq, ChannelResp>;

static std::string HandleOverlap(rfl::rpc::Of<EchoSvInfallibleProc>,
                                 const std::string_view _s) {
  return std::string(_s) + "!";
}

static rfl::rpc::TypedResult<std::string, BindErr> HandleOverlap(
    rfl::rpc::Of<EchoSvFallibleProc>, const std::string_view _s) {
  if (_s.empty()) {
    return BindErr{42};
  }
  return std::string(_s) + "?";
}

static std::string HandleOverlap(rfl::rpc::RawOf<EchoSvExplicitRawProc>,
                                 const std::string_view _raw) {
  return "RAW_OPTIN:" + std::string(_raw);
}

static std::string HandleOverlap(rfl::rpc::Of<LegacyRawProc>,
                                 const std::string_view _raw) {
  return "LEGACY_RAW:" + std::string(_raw);
}

struct GenericConstAutoHandler {
  template <class Proc>
  ChannelResp operator()(rfl::rpc::Of<Proc>, const auto& _req) const {
    return ChannelResp{.len = _req.channel.size()};
  }
};

struct UnconstrainedAutoHandler {
  auto operator()(auto, const auto& _req) const {
    return ChannelResp{.len = _req.channel.size() + 100U};
  }
};

struct SpanItem {
  std::string input_file;
};

struct SpanRequest {
  std::span<const SpanItem> items;
  std::span<const std::string> tags;
  std::unique_ptr<SpanItem> primary_item;
  std::shared_ptr<SpanItem> backup_item;
};

// ---------------------------------------------------------------------------
// SIMP-355 & B-P2-2: Manifest LegacyParserHook, TaggedUnion errors, non-Literal
// _tag guard, non-finite WriteFlags
// ---------------------------------------------------------------------------

class CustomLegacyId {
  int raw_ = 0;

 public:
  explicit CustomLegacyId(int _v = 0) : raw_(_v) {}
  int raw() const noexcept { return raw_; }
};

struct CustomIdReq {
  CustomLegacyId id;
};

struct CustomIdResp {
  CustomLegacyId id;
};

struct SubErrA {
  std::string message;
};

struct SubErrB {
  int code = 0;
  std::string message;
};

struct SubErrC {
  rfl::Literal<"ExplicitC"> _tag{};
  std::string message;
};

struct DynTagErr {
  std::string _tag;
  std::string message;
};

using InnerSubUnion = rfl::TaggedUnion<"_tag", SubErrB, SubErrC>;
using OuterSubUnion = rfl::TaggedUnion<"_tag", SubErrA, InnerSubUnion>;

struct InfDefaultReq {
  rfl::DefaultVal<double> limit = std::numeric_limits<double>::infinity();
};

}  // namespace test_p54_r2_rpc_core

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
struct Parser<R, W, test_p54_r2_rpc_core::CustomLegacyId, ProcessorsType> {
  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::String{}};
  }
};

}  // namespace rfl::parsing

namespace test_p54_r2_rpc_core {

using CustomLegacyProc =
    rfl::rpc::Procedure<"CustomLegacy", CustomIdReq, CustomIdResp>;
using UnionErrProc =
    rfl::rpc::Procedure<"UnionErr", rfl::Nothing, rfl::Nothing, OuterSubUnion>;
using InfDefaultProc =
    rfl::rpc::Procedure<"InfDefault", InfDefaultReq, rfl::Nothing>;

// Compile-time checks for SIMP-355 non-Literal _tag guard & SIMP-359 template
// procedure name extraction
static_assert(
    !rfl::rpc::internal::has_manifest_error_tag_v<"_tag", DynTagErr>);
static_assert(rfl::rpc::internal::has_manifest_error_tag_v<"_tag", SubErrA>);
static_assert(rfl::rpc::internal::has_manifest_error_tag_v<"_tag", SubErrC>);
static_assert(
    rfl::rpc::ProcedureTraits<
        api_ns::TemplatedPlainProc<dto_ns::User>>::name()
        .starts_with("TemplatedPlainProc<"));

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

TEST(p54_r2_rpc_core, simp348_optional_omittable_and_null_cstr_error_fields) {
  // 1. Disengaged std::optional code & message do not throw bad_optional_access
  {
    const auto resp =
        rfl::rpc::Outcome<int, OptFieldsError>::encode_failure(OptFieldsError{});
    const auto* fail = std::get_if<rfl::rpc::Response::Failure>(&resp.body);
    ASSERT_NE(fail, nullptr);
    EXPECT_FALSE(fail->failure.has_code);
    EXPECT_FALSE(fail->failure.message.empty());
    ASSERT_TRUE(fail->failure.error.has_value());
    EXPECT_EQ(fail->failure.message, fail->failure.error->str());
  }

  // 2. Engaged std::optional code & message are extracted accurately
  {
    const auto resp = rfl::rpc::Outcome<int, OptFieldsError>::encode_failure(
        OptFieldsError{.code = 418, .message = std::string("teapot")});
    const auto* fail = std::get_if<rfl::rpc::Response::Failure>(&resp.body);
    ASSERT_NE(fail, nullptr);
    EXPECT_TRUE(fail->failure.has_code);
    EXPECT_EQ(fail->failure.code, 418);
    EXPECT_EQ(fail->failure.message, "teapot");
  }

  // 3. Disengaged & engaged rfl::Omittable code & message
  {
    const auto resp =
        rfl::rpc::Outcome<int, OmittableFieldsError>::encode_failure(
            OmittableFieldsError{});
    const auto* fail = std::get_if<rfl::rpc::Response::Failure>(&resp.body);
    ASSERT_NE(fail, nullptr);
    EXPECT_FALSE(fail->failure.has_code);
    ASSERT_TRUE(fail->failure.error.has_value());
    EXPECT_EQ(fail->failure.message, fail->failure.error->str());
  }
  {
    const auto resp =
        rfl::rpc::Outcome<int, OmittableFieldsError>::encode_failure(
            OmittableFieldsError{.code = 0, .message = std::string("zero")});
    const auto* fail = std::get_if<rfl::rpc::Response::Failure>(&resp.body);
    ASSERT_NE(fail, nullptr);
    EXPECT_TRUE(fail->failure.has_code);
    EXPECT_EQ(fail->failure.code, 0);
    EXPECT_EQ(fail->failure.message, "zero");
  }

  // 4. Nested Omittable<std::optional<...>> and Description<..., std::optional>
  {
    const auto resp1 = rfl::rpc::Outcome<int, NestedOptError>::encode_failure(
        NestedOptError{.code = std::optional<int>(std::nullopt),
                       .message = std::optional<std::string>(std::nullopt)});
    const auto* f1 = std::get_if<rfl::rpc::Response::Failure>(&resp1.body);
    ASSERT_NE(f1, nullptr);
    EXPECT_FALSE(f1->failure.has_code);

    const auto resp2 =
        rfl::rpc::Outcome<int, DescribedOptError>::encode_failure(
            DescribedOptError{});
    const auto* f2 = std::get_if<rfl::rpc::Response::Failure>(&resp2.body);
    ASSERT_NE(f2, nullptr);
    EXPECT_FALSE(f2->failure.has_code);

    const auto resp3 =
        rfl::rpc::Outcome<int, DescribedOptError>::encode_failure(
            DescribedOptError{.code = std::optional<int>(503),
                              .message = std::optional<std::string>("busy")});
    const auto* f3 = std::get_if<rfl::rpc::Response::Failure>(&resp3.body);
    ASSERT_NE(f3, nullptr);
    EXPECT_TRUE(f3->failure.has_code);
    EXPECT_EQ(f3->failure.code, 503);
    EXPECT_EQ(f3->failure.message, "busy");
  }

  // 5. Null const char* message never constructs std::string_view(nullptr)
  {
    const CStrError null_err{.message = nullptr};
    EXPECT_EQ(
        rfl::rpc::internal::extract_error_message(null_err, "fallback"),
        "fallback");

    const CStrError ok_err{.message = "direct-cstr"};
    EXPECT_EQ(
        rfl::rpc::internal::extract_error_message(ok_err, "fallback"),
        "direct-cstr");

    const OptCStrError opt_null_err{.message = nullptr};
    EXPECT_EQ(
        rfl::rpc::internal::extract_error_message(opt_null_err, "fallback"),
        "fallback");

    const OptCStrError opt_ok_err{.message = "opt-cstr"};
    EXPECT_EQ(
        rfl::rpc::internal::extract_error_message(opt_ok_err, "fallback"),
        "opt-cstr");
  }

  // 6. SIMP-359 TypedResult::has_error() observer
  {
    auto ok = rfl::rpc::TypedResult<int, std::string>::ok(7);
    auto err = rfl::rpc::TypedResult<int, std::string>::err("bad");
    EXPECT_TRUE(ok.has_value());
    EXPECT_FALSE(ok.has_error());
    EXPECT_FALSE(err.has_value());
    EXPECT_TRUE(err.has_error());
  }
}

TEST(p54_r2_rpc_core, simp352_free_functions_noexcept_and_lvalue_integrity) {
  rfl::rpc::Router<> router;
  NoexceptService svc{};

  router.add<"FreeSync">(free_sync_add);
  router.add<"FreeNoexcept">(free_noexcept_add);
  router.add<"PtrNoexcept">(&free_noexcept_add);
  router.add<"MemNoexcept">(&NoexceptService::add_noexcept, &svc);
  router.add<"RefFunctor">(RefQualNoexceptFunctor{});
  router.add_async<"FreeAsync">(free_noexcept_async_add);
  router.add_async<"FreeAsyncPing">(free_noexcept_async_ping);

#if defined(REFLECTCPP_USE_STD_EXPECTED)
  router.add<"ExpectedVoid">([]() -> rfl::Result<void> { return {}; });
  {
    const auto r = router.dispatch(
        rfl::rpc::Context{.method = "ExpectedVoid"}, std::nullopt);
    const auto* ok = std::get_if<rfl::rpc::Response::Success>(&r.body);
    ASSERT_NE(ok, nullptr);
    EXPECT_EQ(ok->value.str(), "null");
  }
#endif

  const std::string_view params = R"({"a":2,"b":3})";
  auto expect_sum = [&](const std::string_view _method, const int _expected) {
    const auto r = router.dispatch(rfl::rpc::Context{.method = _method}, params);
    const auto* ok = std::get_if<rfl::rpc::Response::Success>(&r.body);
    ASSERT_NE(ok, nullptr) << "method=" << _method;
    EXPECT_EQ(ok->value.str(), "{\"sum\":" + std::to_string(_expected) + "}");
  };

  expect_sum("FreeSync", 5);
  expect_sum("FreeNoexcept", 6);
  expect_sum("PtrNoexcept", 6);
  expect_sum("MemNoexcept", 10);
  expect_sum("RefFunctor", 6);
  expect_sum("FreeAsync", 15);

  {
    const auto r = router.dispatch(
        rfl::rpc::Context{.method = "FreeAsyncPing"}, std::nullopt);
    const auto* ok = std::get_if<rfl::rpc::Response::Success>(&r.body);
    ASSERT_NE(ok, nullptr);
    EXPECT_EQ(ok->value.str(), R"({"sum":99})");
  }

  // Non-const lvalue RpcError is never moved from by Responder / helpers
  rfl::rpc::RpcError shared_err{
      .code = 403,
      .message = "Forbidden",
      .data = rfl::json::Raw::from_trusted_string(R"({"reason":"acl"})"),
  };

  std::optional<rfl::rpc::Response> r1;
  std::optional<rfl::rpc::Response> r2;
  rfl::rpc::Responder<> resp1(
      [&](rfl::rpc::Response _r) { r1.emplace(std::move(_r)); });
  rfl::rpc::Responder<> resp2(
      [&](rfl::rpc::Response _r) { r2.emplace(std::move(_r)); });
  resp1(shared_err);
  resp2(shared_err);

  EXPECT_EQ(shared_err.message, "Forbidden");
  ASSERT_TRUE(shared_err.data.has_value());
  EXPECT_EQ(shared_err.data->str(), R"({"reason":"acl"})");

  ASSERT_TRUE(r1.has_value());
  ASSERT_TRUE(r2.has_value());
  const auto* f1 = std::get_if<rfl::rpc::Response::Failure>(&r1->body);
  const auto* f2 = std::get_if<rfl::rpc::Response::Failure>(&r2->body);
  ASSERT_NE(f1, nullptr);
  ASSERT_NE(f2, nullptr);
  EXPECT_EQ(f1->failure.message, "Forbidden");
  EXPECT_EQ(f2->failure.message, "Forbidden");
  ASSERT_TRUE(f2->failure.error.has_value());
  EXPECT_EQ(f2->failure.error->str(), R"({"reason":"acl"})");

  // Non-const lvalue std::optional<RpcError> returned by reference from
  // before_dispatch / on_exception is not moved from
  std::optional<rfl::rpc::RpcError> cached_opt = shared_err;
  rfl::rpc::Router<> guard_router;
  guard_router.before_dispatch(
      [&](const rfl::rpc::Context&) -> std::optional<rfl::rpc::RpcError>& {
        return cached_opt;
      });
  guard_router.add<"Ok">([]() { return 1; });
  const auto g1 =
      guard_router.dispatch(rfl::rpc::Context{.method = "Ok"}, std::nullopt);
  const auto g2 =
      guard_router.dispatch(rfl::rpc::Context{.method = "Ok"}, std::nullopt);
  ASSERT_TRUE(cached_opt.has_value());
  EXPECT_EQ(cached_opt->message, "Forbidden");
  const auto* gf1 = std::get_if<rfl::rpc::Response::Failure>(&g1.body);
  const auto* gf2 = std::get_if<rfl::rpc::Response::Failure>(&g2.body);
  ASSERT_NE(gf1, nullptr);
  ASSERT_NE(gf2, nullptr);
  EXPECT_EQ(gf1->failure.message, "Forbidden");
  EXPECT_EQ(gf2->failure.message, "Forbidden");
}

#if RFL_HAS_EXCEPTIONS
TEST(p54_r2_rpc_core, simp353_responder_propagates_deliver_callback_exceptions) {
  rfl::rpc::Router<> router;
  router.add_async<"Ping">([](auto _respond) { _respond(42); });
  router.add_async<"FailOp">([](auto _respond) {
    _respond.fail(SubErrA{.message = "domain-fail"});
  });
  router.add_async<"BadDouble">([](auto _respond) {
    _respond(std::numeric_limits<double>::quiet_NaN());
  });

  // 1. Responder::operator() propagates deliver callback exception (once only)
  int deliver_calls = 0;
  EXPECT_THROW(
      router.dispatch_async(
          rfl::rpc::Context{.method = "Ping"}, std::nullopt,
          [&](rfl::rpc::Response) {
            ++deliver_calls;
            throw std::runtime_error("socket closed");
          }),
      std::runtime_error);
  EXPECT_EQ(deliver_calls, 1);

  // 2. Responder::fail() propagates deliver callback exception (once only)
  int fail_deliver_calls = 0;
  EXPECT_THROW(
      router.dispatch_async(
          rfl::rpc::Context{.method = "FailOp"}, std::nullopt,
          [&](rfl::rpc::Response) {
            ++fail_deliver_calls;
            throw std::runtime_error("transport broken");
          }),
      std::runtime_error);
  EXPECT_EQ(fail_deliver_calls, 1);

  // 3. Encoding exception (NaN) is still caught and delivered as Die
  std::optional<rfl::rpc::Response> bad_resp;
  int bad_deliver_calls = 0;
  EXPECT_NO_THROW(router.dispatch_async(
      rfl::rpc::Context{.method = "BadDouble"}, std::nullopt,
      [&](rfl::rpc::Response _r) {
        ++bad_deliver_calls;
        bad_resp.emplace(std::move(_r));
      }));
  EXPECT_EQ(bad_deliver_calls, 1);
  ASSERT_TRUE(bad_resp.has_value());
  EXPECT_TRUE(std::holds_alternative<rfl::rpc::Response::Die>(bad_resp->body));
}
#endif

TEST(p54_r2_rpc_core, simp354_bind_disambiguation_and_validation_span) {
  // 1. Bind.hpp: typed handlers whose Payload == RawRequest are NOT hijacked
  using OverlapGroup =
      rfl::rpc::Group<EchoSvInfallibleProc, EchoSvFallibleProc,
                      EchoSvExplicitRawProc, LegacyRawProc>;
  const auto table =
      rfl::rpc::bind_procedures<OverlapGroup, StrViewAdapter>(
          RFL_RPC_OVERLOAD_SET(HandleOverlap));

  StrViewAdapter::reset();
  EXPECT_EQ(table.find("EchoSvInf")("\"hi\""), "TYPED:\"hi!\"");
  EXPECT_EQ(StrViewAdapter::parse_calls, 1);
  EXPECT_EQ(StrViewAdapter::encode_calls, 1);

  StrViewAdapter::reset();
  EXPECT_EQ(table.find("EchoSvFall")("\"ok\""), "TYPED:\"ok?\"");
  EXPECT_EQ(StrViewAdapter::parse_calls, 1);
  EXPECT_EQ(StrViewAdapter::encode_calls, 1);

  StrViewAdapter::reset();
  EXPECT_EQ(table.find("EchoSvFall")("\"\""), "ERR:42");
  EXPECT_EQ(StrViewAdapter::parse_calls, 1);
  EXPECT_EQ(StrViewAdapter::encode_calls, 1);

  // Explicit RawOf<Proc> opt-in skips parse_params and encode_outcome
  StrViewAdapter::reset();
  EXPECT_EQ(table.find("EchoSvRaw")("verbatim"), "RAW_OPTIN:verbatim");
  EXPECT_EQ(StrViewAdapter::parse_calls, 0);
  EXPECT_EQ(StrViewAdapter::encode_calls, 0);

  // Legacy Of<Proc> raw escape hatch continues working when Payload != RawRequest
  StrViewAdapter::reset();
  EXPECT_EQ(table.find("LegacyRaw")("raw-bytes"), "LEGACY_RAW:raw-bytes");
  EXPECT_EQ(StrViewAdapter::parse_calls, 0);
  EXPECT_EQ(StrViewAdapter::encode_calls, 0);

  // Generic const auto& lambda and unconstrained auto lambda run typed path
  const auto gen_table =
      rfl::rpc::bind_procedures<GenericChannelProc, StrViewAdapter>(
          GenericConstAutoHandler{});
  StrViewAdapter::reset();
  EXPECT_EQ(gen_table.find("GenChan")(R"({"channel":"abc"})"),
            R"(TYPED:{"len":3})");
  EXPECT_EQ(StrViewAdapter::parse_calls, 1);
  EXPECT_EQ(StrViewAdapter::encode_calls, 1);

  const auto unc_table =
      rfl::rpc::bind_procedures<GenericChannelProc, StrViewAdapter>(
          UnconstrainedAutoHandler{});
  StrViewAdapter::reset();
  EXPECT_EQ(unc_table.find("GenChan")(R"({"channel":"ab"})"),
            R"(TYPED:{"len":102})");
  EXPECT_EQ(StrViewAdapter::parse_calls, 1);
  EXPECT_EQ(StrViewAdapter::encode_calls, 1);

  // 2. Validation.hpp: FieldIssues::at works cleanly on std::span<T> and smart
  // pointers
  rfl::rpc::FieldIssues<SpanRequest, rfl::SnakeCaseToCamelCase> issues;
  issues.at<"items">(2).add<"input_file">("missing file");
  issues.at<"tags">(0).add("blank tag");
  issues.at<"primary_item">().add<"input_file">("bad primary");
  issues.at<"backup_item">().add<"input_file">("bad backup");

  const auto out = std::move(issues).to_issues();
  ASSERT_EQ(out.size(), 4U);

  ASSERT_EQ(out[0].path.size(), 3U);
  EXPECT_EQ(std::get<std::string>(out[0].path[0]), "items");
  EXPECT_EQ(std::get<std::size_t>(out[0].path[1]), 2U);
  EXPECT_EQ(std::get<std::string>(out[0].path[2]), "inputFile");

  ASSERT_EQ(out[1].path.size(), 2U);
  EXPECT_EQ(std::get<std::string>(out[1].path[0]), "tags");
  EXPECT_EQ(std::get<std::size_t>(out[1].path[1]), 0U);

  ASSERT_EQ(out[2].path.size(), 2U);
  EXPECT_EQ(std::get<std::string>(out[2].path[0]), "primaryItem");
  EXPECT_EQ(std::get<std::string>(out[2].path[1]), "inputFile");

  ASSERT_EQ(out[3].path.size(), 2U);
  EXPECT_EQ(std::get<std::string>(out[3].path[0]), "backupItem");
  EXPECT_EQ(std::get<std::string>(out[3].path[1]), "inputFile");
}

TEST(p54_r2_rpc_core, simp355_manifest_legacy_parser_tagged_union_and_flags) {
  // 1. LegacyParserHook parity with rfl::rpc::to_schema
  const std::string legacy_manifest =
      rfl::rpc::to_manifest<CustomLegacyProc>();
  EXPECT_NE(legacy_manifest.find(R"("name":"CustomLegacy")"),
            std::string::npos);
  EXPECT_NE(legacy_manifest.find(R"("type":"string")"), std::string::npos);

  const std::string legacy_schema = rfl::rpc::to_schema<CustomLegacyProc>();
  EXPECT_NE(legacy_schema.find(R"("type":"string")"), std::string::npos);

  const std::string legacy_mcp_schema =
      rfl::rpc::to_schema<CustomLegacyProc>(rfl::json::SchemaOptions::mcp());
  EXPECT_NE(legacy_mcp_schema.find(R"("type":"string")"), std::string::npos);

  // 2. Recursive TaggedUnion error expansion (no garbled "TaggedUnion<...>")
  const std::string union_manifest = rfl::rpc::to_manifest<UnionErrProc>();
  EXPECT_EQ(union_manifest.find("TaggedUnion"), std::string::npos)
      << union_manifest;
  EXPECT_NE(union_manifest.find(R"("tag":"SubErrA")"), std::string::npos)
      << union_manifest;
  EXPECT_NE(union_manifest.find(R"("tag":"SubErrB")"), std::string::npos)
      << union_manifest;
  EXPECT_NE(union_manifest.find(R"("tag":"ExplicitC")"), std::string::npos)
      << union_manifest;

  // 3. B-P2-2: Non-finite WriteFlags forwarded through to_manifest
  const std::string null_inf_manifest =
      rfl::rpc::to_manifest<InfDefaultProc>(rfl::json::inf_and_nan_as_null);
  EXPECT_NE(null_inf_manifest.find(R"("default":null)"), std::string::npos)
      << null_inf_manifest;

  const std::string allow_inf_manifest =
      rfl::rpc::to_manifest<InfDefaultProc>(rfl::json::allow_inf_and_nan);
  EXPECT_NE(allow_inf_manifest.find(R"("default":Infinity)"), std::string::npos)
      << allow_inf_manifest;
}

// ---------------------------------------------------------------------------
// SIMP-360: Mixed concrete Of<Proc> + generic auto handler sets (Triggers A,
// A2, and B across both no-session and with-session adapters)
// ---------------------------------------------------------------------------

struct Simp360PingResp {
  std::string pong;
};

struct Simp360AlphaReq {
  int code = 0;
};

struct Simp360AlphaResp {
  int doubled = 0;
};

using Simp360PingProc =
    rfl::rpc::Procedure<"Simp360Ping", rfl::Nothing, Simp360PingResp>;
using Simp360AlphaProc =
    rfl::rpc::Procedure<"Simp360Alpha", Simp360AlphaReq, Simp360AlphaResp>;

struct Simp360SessAdapter : StrViewAdapter {
  using RawSession = int;
};

struct Simp360TriggerAHandler {
  Simp360PingResp operator()(rfl::rpc::Of<Simp360PingProc>) const {
    return {"ok"};
  }

  auto operator()(auto, const auto& _req) const {
    return ChannelResp{.len = _req.channel.size()};
  }
};

struct Simp360TriggerA2Handler {
  Simp360PingResp operator()(rfl::rpc::Of<Simp360PingProc>) const {
    return {"typed_pong"};
  }

  std::string operator()(auto, const auto&) const {
    return "WRONG_RAW_FALLBACK";
  }
};

struct Simp360TriggerBHandler {
  Simp360AlphaResp operator()(rfl::rpc::Of<Simp360AlphaProc>,
                              const Simp360AlphaReq& _req) const {
    return Simp360AlphaResp{.doubled = _req.code * 2};
  }

  auto operator()(auto, const auto& _req) const {
    return ChannelResp{.len = _req.channel.size()};
  }
};

TEST(p54_r2_rpc_core, simp360_mixed_concrete_and_generic_handlers) {
  // Trigger A: empty-payload Of<Ping> + 2-arg generic deduced-return fallback
  {
    using G = rfl::rpc::Group<Simp360PingProc, GenericChannelProc>;
    const auto tbl_ns =
        rfl::rpc::bind_procedures<G, StrViewAdapter>(Simp360TriggerAHandler{});
    const auto tbl_s =
        rfl::rpc::bind_procedures<G, Simp360SessAdapter>(
            Simp360TriggerAHandler{});

    EXPECT_EQ(tbl_ns.find("Simp360Ping")(""), R"(TYPED:{"pong":"ok"})");
    EXPECT_EQ(tbl_ns.find("GenChan")(R"({"channel":"abc"})"),
              R"(TYPED:{"len":3})");
    EXPECT_EQ(tbl_s.find("Simp360Ping")("", 7), R"(TYPED:{"pong":"ok"})");
    EXPECT_EQ(tbl_s.find("GenChan")(R"({"channel":"wxyz"})", 7),
              R"(TYPED:{"len":4})");
  }

  // Trigger A2: empty-payload Of<Ping> + 2-arg generic fallback returning
  // RawResult must dispatch to Typed Of<Ping>, never ExplicitRaw
  {
    using G = rfl::rpc::Group<Simp360PingProc>;
    const auto tbl_ns =
        rfl::rpc::bind_procedures<G, StrViewAdapter>(Simp360TriggerA2Handler{});
    const auto tbl_s =
        rfl::rpc::bind_procedures<G, Simp360SessAdapter>(
            Simp360TriggerA2Handler{});

    EXPECT_EQ(tbl_ns.find("Simp360Ping")(""), R"(TYPED:{"pong":"typed_pong"})");
    EXPECT_EQ(tbl_s.find("Simp360Ping")("", 9),
              R"(TYPED:{"pong":"typed_pong"})");
  }

  // Trigger B: concrete Of<Alpha> + 2-arg generic deduced-return fallback for
  // GenChan must not instantiate the fallback on AlphaReq
  {
    using G = rfl::rpc::Group<Simp360AlphaProc, GenericChannelProc>;
    const auto tbl_ns =
        rfl::rpc::bind_procedures<G, StrViewAdapter>(Simp360TriggerBHandler{});
    const auto tbl_s =
        rfl::rpc::bind_procedures<G, Simp360SessAdapter>(
            Simp360TriggerBHandler{});

    EXPECT_EQ(tbl_ns.find("Simp360Alpha")(R"({"code":21})"),
              R"(TYPED:{"doubled":42})");
    EXPECT_EQ(tbl_ns.find("GenChan")(R"({"channel":"hello"})"),
              R"(TYPED:{"len":5})");
    EXPECT_EQ(tbl_s.find("Simp360Alpha")(R"({"code":11})", 5),
              R"(TYPED:{"doubled":22})");
    EXPECT_EQ(tbl_s.find("GenChan")(R"({"channel":"hi"})", 5),
              R"(TYPED:{"len":2})");
  }
}

// ---------------------------------------------------------------------------
// SIMP-362: Context-bearing adapter parity for SIMP-360, documented precedence
// when both contextless and context-taking overloads are callable, and
// context-only lazy make_context counts.
// ---------------------------------------------------------------------------

struct Simp362Ctx {
  int trace_id = 0;
};

struct Simp362CtxAdapter : StrViewAdapter {
  using Context = Simp362Ctx;
  static inline int make_context_calls = 0;

  static void reset_ctx() {
    StrViewAdapter::reset();
    make_context_calls = 0;
  }

  static Context make_context(const RawRequest) {
    ++make_context_calls;
    return Simp362Ctx{77};
  }
};

struct Simp362TriggerA2Handler {
  Simp360PingResp operator()(rfl::rpc::Of<Simp360PingProc>) const {
    return {"typed_pong"};
  }

  Simp360PingResp operator()(auto, const auto&) const {
    return {"WRONG_CTX_FALLBACK"};
  }
};

struct Simp362DualOverloadHandler {
  Simp360PingResp operator()(rfl::rpc::Of<Simp360PingProc>) const {
    return {"contextless_wins"};
  }

  Simp360PingResp operator()(rfl::rpc::Of<Simp360PingProc>,
                             Simp362Ctx&) const {
    return {"ctx_loses"};
  }
};

struct Simp362ContextOnlyHandler {
  Simp360PingResp operator()(rfl::rpc::Of<Simp360PingProc>,
                             Simp362Ctx& _ctx) const {
    return {"ctx_" + std::to_string(_ctx.trace_id)};
  }

  Simp360AlphaResp operator()(rfl::rpc::Of<Simp360AlphaProc>,
                              const Simp360AlphaReq& _req,
                              Simp362Ctx& _ctx) const {
    return Simp360AlphaResp{.doubled = _req.code + _ctx.trace_id};
  }
};

TEST(p54_r2_rpc_core, simp362_context_adapter_precedence_and_lazy_make_context) {
  // 1. Trigger A on Context-bearing adapter (empty-payload Of<Ping> + generic
  //    2-arg deduced-return fallback)
  {
    using G = rfl::rpc::Group<Simp360PingProc, GenericChannelProc>;
    const auto tbl = rfl::rpc::bind_procedures<G, Simp362CtxAdapter>(
        Simp360TriggerAHandler{});
    Simp362CtxAdapter::reset_ctx();
    EXPECT_EQ(tbl.find("Simp360Ping")(""), R"(TYPED:{"pong":"ok"})");
    EXPECT_EQ(tbl.find("GenChan")(R"({"channel":"abc"})"),
              R"(TYPED:{"len":3})");
    EXPECT_EQ(Simp362CtxAdapter::make_context_calls, 0);
  }

  // 2. Trigger A2 on Context-bearing adapter (must dispatch to contextless
  //    Of<Ping>, never the 2-arg generic fallback)
  {
    using G = rfl::rpc::Group<Simp360PingProc>;
    const auto tbl = rfl::rpc::bind_procedures<G, Simp362CtxAdapter>(
        Simp362TriggerA2Handler{});
    Simp362CtxAdapter::reset_ctx();
    EXPECT_EQ(tbl.find("Simp360Ping")(""), R"(TYPED:{"pong":"typed_pong"})");
    EXPECT_EQ(Simp362CtxAdapter::make_context_calls, 0);
  }

  // 3. Documented precedence when BOTH contextless and context-taking typed
  //    overloads are callable: contextless wins and make_context is not called
  {
    using G = rfl::rpc::Group<Simp360PingProc>;
    const auto tbl = rfl::rpc::bind_procedures<G, Simp362CtxAdapter>(
        Simp362DualOverloadHandler{});
    Simp362CtxAdapter::reset_ctx();
    EXPECT_EQ(tbl.find("Simp360Ping")(""),
              R"(TYPED:{"pong":"contextless_wins"})");
    EXPECT_EQ(Simp362CtxAdapter::make_context_calls, 0);
  }

  // 4. Context-only handlers invoke make_context lazily (once per valid call,
  //    zero times on parameter parse failure)
  {
    using G = rfl::rpc::Group<Simp360PingProc, Simp360AlphaProc>;
    const auto tbl = rfl::rpc::bind_procedures<G, Simp362CtxAdapter>(
        Simp362ContextOnlyHandler{});

    Simp362CtxAdapter::reset_ctx();
    EXPECT_EQ(tbl.find("Simp360Ping")(""), R"(TYPED:{"pong":"ctx_77"})");
    EXPECT_EQ(Simp362CtxAdapter::make_context_calls, 1);

    Simp362CtxAdapter::reset_ctx();
    EXPECT_EQ(tbl.find("Simp360Alpha")(R"({"code":23})"),
              R"(TYPED:{"doubled":100})");
    EXPECT_EQ(Simp362CtxAdapter::make_context_calls, 1);

    Simp362CtxAdapter::reset_ctx();
    const std::string bad = tbl.find("Simp360Alpha")("{bad json");
    EXPECT_EQ(bad, "PARSE_ERR");
    EXPECT_EQ(Simp362CtxAdapter::make_context_calls, 0);
  }
}

}  // namespace test_p54_r2_rpc_core
