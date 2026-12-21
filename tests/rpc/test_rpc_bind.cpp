#include <gtest/gtest.h>

#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/Bind.hpp>
#include <rfl/rpc/jsonrpc.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_rpc_bind {

// ---------------------------------------------------------------------------
// Test DTOs & Procedures (Protocol-Agnostic Custom Adapter Style)
// ---------------------------------------------------------------------------

struct EmptyPayload {};

struct PingResponse {
  std::string pong;
};

struct SetGainRequest {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel;
  double gain_db = 0.0;
};

struct GetGainRequest {
  std::string channel;
};

struct GetGainResponse {
  double gain_db = 0.0;
};

struct ResetResponse {
  int reset_count = 0;
};

struct RawEchoRequest {
  std::string raw_hint;
};

struct RawEchoResponse {
  std::string echoed;
};

using PingProc = rfl::rpc::Procedure<"Ping", EmptyPayload, PingResponse>;
using SetGainProc =
    rfl::rpc::Procedure<"SetGain", SetGainRequest, EmptyPayload>;
using GetGainProc =
    rfl::rpc::Procedure<"GetGain", GetGainRequest, GetGainResponse>;
using ResetProc = rfl::rpc::Procedure<"Reset", EmptyPayload, ResetResponse>;
using RawEchoProc =
    rfl::rpc::Procedure<"RawEcho", RawEchoRequest, RawEchoResponse>;
using RawSessionProc =
    rfl::rpc::Procedure<"RawSession", EmptyPayload, RawEchoResponse>;

// Plain contract struct without explicit StringLiteral `name`
struct PlainHealthCheck {
  rfl::Nothing payload;
  rfl::TaggedUnion<"_tag", PingResponse> output;
};

// Duplicate-name test groups
using DupProcA = rfl::rpc::Procedure<"SameWireName", EmptyPayload, EmptyPayload>;
using DupProcB = rfl::rpc::Procedure<"SameWireName", GetGainRequest, PingResponse>;
using UniqueGroup = rfl::rpc::Group<PingProc, SetGainProc, GetGainProc>;
using NestedUniqueGroup =
    rfl::rpc::Group<UniqueGroup, rfl::rpc::Group<ResetProc, RawEchoProc>>;
using DupFlatGroup = rfl::rpc::Group<PingProc, DupProcA, DupProcB>;
using DupNestedGroup =
    rfl::rpc::Group<rfl::rpc::Group<PingProc, DupProcA>,
                    rfl::rpc::Group<GetGainProc, DupProcB>>;

static_assert(!rfl::rpc::has_duplicate_procedure_names_v<rfl::rpc::Group<>>);
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<PingProc>);
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<UniqueGroup>);
static_assert(!rfl::rpc::has_duplicate_procedure_names_v<NestedUniqueGroup>);
static_assert(rfl::rpc::has_duplicate_procedure_names_v<DupFlatGroup>);
static_assert(rfl::rpc::has_duplicate_procedure_names_v<DupNestedGroup>);

// ---------------------------------------------------------------------------
// Custom Host Protocol Adapter (Session + Context + Custom EmptyPayload)
// ---------------------------------------------------------------------------

struct CustomError {
  int code = 500;
  std::string message;
};

template <class T>
using CustomOutcome = rfl::rpc::TypedResult<T, CustomError, EmptyPayload>;

struct CustomRawRequest {
  std::string body;
  bool has_body = false;
  int trace_id = 0;
};

struct CustomSession {
  std::string user;
};

struct CustomContext {
  const CustomSession& session;
  int trace_id = 0;
};

struct CustomRawResult {
  int status = 200;
  std::string body;
  std::string error_message;
};

struct CustomAdapter {
  using RawRequest = CustomRawRequest;
  using RawSession = CustomSession;
  using RawResult = CustomRawResult;
  using Context = CustomContext;
  using EmptyPayload = test_rpc_bind::EmptyPayload;

  template <class Success>
  using TypedOutcome = CustomOutcome<Success>;

  static Context make_context(const RawRequest& _req,
                              const RawSession& _session) noexcept {
    return Context{_session, _req.trace_id};
  }

  template <class Params>
  static rfl::Result<Params> parse_params(const RawRequest& _req) {
    const std::string_view src =
        _req.has_body ? std::string_view(_req.body) : std::string_view("{}");
    return rfl::json::read<Params>(src);
  }

  static RawResult encode_parse_error(const RawRequest&,
                                      const rfl::Error& _err) {
    return RawResult{400, {}, _err.what()};
  }

  template <class Success>
  static RawResult encode_outcome(TypedOutcome<Success>&& _outcome) {
    if (!_outcome) {
      return RawResult{_outcome.error().code, {},
                       std::move(_outcome).error().message};
    }
    if constexpr (std::is_same_v<Success, EmptyPayload>) {
      return RawResult{200, {}, {}};
    } else {
      return RawResult{200, rfl::json::write(*_outcome), {}};
    }
  }

  static RawResult invalid_handler_result() {
    return RawResult{500, {}, "invalid"};
  }
};

// Local Handle(rfl::rpc::Of<Proc>, ...) overloads
static CustomOutcome<PingResponse> HandleCustom(rfl::rpc::Of<PingProc>) {
  return PingResponse{.pong = "ok"};
}

static CustomOutcome<EmptyPayload> HandleCustom(rfl::rpc::Of<SetGainProc>,
                                                const SetGainRequest& _req) {
  if (_req.gain_db > 20.0) {
    return CustomError{422, "gain too high"};
  }
  return {};
}

static CustomOutcome<GetGainResponse> HandleCustom(rfl::rpc::Of<GetGainProc>,
                                                   const GetGainRequest& _req,
                                                   CustomContext& _ctx) {
  if (_req.channel == "missing") {
    return CustomError{404, "not found for " + _ctx.session.user};
  }
  return GetGainResponse{.gain_db = static_cast<double>(_ctx.trace_id) * 0.5};
}

static CustomOutcome<ResetResponse> HandleCustom(rfl::rpc::Of<ResetProc>,
                                                 CustomContext& _ctx) {
  return ResetResponse{.reset_count = _ctx.trace_id + 1};
}

static CustomRawResult HandleCustom(rfl::rpc::Of<RawEchoProc>,
                                    const CustomRawRequest& _req) {
  return CustomRawResult{201, "raw:" + _req.body, {}};
}

static CustomRawResult HandleCustom(rfl::rpc::Of<RawSessionProc>,
                                    const CustomRawRequest& _req,
                                    const CustomSession& _session) {
  return CustomRawResult{202, _session.user + ":" + _req.body, {}};
}

// ---------------------------------------------------------------------------
// Minimal Host Adapter (No Session, No Context, Default rfl::Nothing)
// ---------------------------------------------------------------------------

struct MinimalError {
  int code = 1;
};

struct MinimalAdapter {
  using RawRequest = std::string_view;
  using RawResult = std::string;

  template <class Success>
  using TypedOutcome = rfl::rpc::TypedResult<Success, MinimalError>;

  template <class Params>
  static rfl::Result<Params> parse_params(const RawRequest& _req) {
    return rfl::json::read<Params>(_req);
  }

  static RawResult encode_parse_error(const RawRequest&, const rfl::Error&) {
    return "PARSE_ERR";
  }

  template <class Success>
  static RawResult encode_outcome(TypedOutcome<Success>&& _outcome) {
    if (!_outcome) {
      return "ERR:" + std::to_string(_outcome.error().code);
    }
    if constexpr (std::is_same_v<Success, rfl::Nothing>) {
      return "OK";
    } else {
      return rfl::json::write(*_outcome);
    }
  }
};

using MinimalNoopProc =
    rfl::rpc::Procedure<"Noop", rfl::Nothing, rfl::Nothing>;
using MinimalEchoProc =
    rfl::rpc::Procedure<"Echo", GetGainRequest, GetGainResponse>;

static rfl::rpc::TypedResult<rfl::Nothing, MinimalError> HandleMinimal(
    rfl::rpc::Of<MinimalNoopProc>) {
  return {};
}

static rfl::rpc::TypedResult<GetGainResponse, MinimalError> HandleMinimal(
    rfl::rpc::Of<MinimalEchoProc>, const GetGainRequest& _req) {
  if (_req.channel.empty()) {
    return MinimalError{7};
  }
  return GetGainResponse{.gain_db = static_cast<double>(_req.channel.size())};
}

static rfl::rpc::TypedResult<PingResponse, MinimalError> HandleMinimal(
    rfl::rpc::Of<PlainHealthCheck>) {
  return PingResponse{.pong = "healthy"};
}

// ---------------------------------------------------------------------------
// Router Procedures for bind_router
// ---------------------------------------------------------------------------

struct NotFoundErr {
  std::string key;
};

struct AddReq {
  int a = 0;
  int b = 0;
};

struct AddResp {
  int sum = 0;
};

struct LookupReq {
  std::string key;
};

struct LookupResp {
  std::string val;
};

using RouterPingProc = rfl::rpc::Procedure<"sys.ping", rfl::Nothing, PingResponse>;
using RouterNotifyProc = rfl::rpc::Procedure<"sys.notify", rfl::Nothing, rfl::Nothing>;
using RouterAddProc = rfl::rpc::Procedure<"math.add", AddReq, AddResp>;
using RouterLookupProc =
    rfl::rpc::Procedure<"kv.lookup", LookupReq, LookupResp, NotFoundErr>;
using RouterRawRespProc =
    rfl::rpc::Procedure<"sys.raw", rfl::Nothing, PingResponse>;

using RouterGroup =
    rfl::rpc::Group<RouterPingProc, RouterNotifyProc, RouterRawRespProc,
                    rfl::rpc::Group<RouterAddProc, RouterLookupProc>>;

struct RouterService {
  int* notify_counter = nullptr;

  PingResponse operator()(rfl::rpc::Of<RouterPingProc>,
                          const rfl::rpc::Context& _ctx) const {
    return PingResponse{.pong = std::string(_ctx.method)};
  }

  void operator()(rfl::rpc::Of<RouterNotifyProc>) const {
    ++(*notify_counter);
  }

  rfl::rpc::Response operator()(rfl::rpc::Of<RouterRawRespProc>) const {
    return rfl::rpc::Response::ok(
        rfl::json::Raw::from_trusted_string(R"({"pong":"raw-ok"})"));
  }

  rfl::Result<AddResp> operator()(rfl::rpc::Of<RouterAddProc>,
                                  const AddReq& _req) const {
    return AddResp{.sum = _req.a + _req.b};
  }

  RouterLookupProc::OutcomeType operator()(
      rfl::rpc::Of<RouterLookupProc>, const LookupReq& _req,
      const rfl::rpc::Context& _ctx) const {
    if (_req.key == "k1") {
      return LookupResp{.val = std::string(_ctx.method) + ":v1"};
    }
    return NotFoundErr{.key = _req.key};
  }
};

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

TEST(rpc_bind, typed_result_value_error_move_only_and_same_type) {
  // Move-only value type
  rfl::rpc::TypedResult<std::unique_ptr<int>, CustomError> mv(
      std::make_unique<int>(42));
  ASSERT_TRUE(mv.has_value());
  ASSERT_TRUE(static_cast<bool>(mv));
  EXPECT_EQ(**mv, 42);
  auto ptr = std::move(mv).value();
  EXPECT_EQ(*ptr, 42);

  // Default-constructed EmptyTag
  CustomOutcome<EmptyPayload> empty_ok{};
  EXPECT_TRUE(empty_ok.has_value());

  // Error construction and rvalue move
  CustomOutcome<PingResponse> err_res(CustomError{403, "denied"});
  EXPECT_FALSE(err_res.has_value());
  EXPECT_EQ(err_res.error().code, 403);
  auto moved_err = std::move(err_res).error();
  EXPECT_EQ(moved_err.message, "denied");

  // Same T and E via explicit ok() / err() factories
  auto same_ok = rfl::rpc::TypedResult<int, int>::ok(10);
  auto same_err = rfl::rpc::TypedResult<int, int>::err(99);
  EXPECT_TRUE(same_ok.has_value());
  EXPECT_EQ(*same_ok, 10);
  EXPECT_FALSE(same_err.has_value());
  EXPECT_EQ(same_err.error(), 99);
}

TEST(rpc_bind, bind_group_custom_adapter_packed_table_and_dispatch) {
  struct LocalGroup {
    using Procedures [[maybe_unused]] =
        rfl::rpc::Group<NestedUniqueGroup, RawSessionProc>;
  };

  const auto table = rfl::rpc::bind_group<LocalGroup, CustomAdapter>(
      RFL_RPC_OVERLOAD_SET(HandleCustom));

  ASSERT_EQ(table.size(), 6U);
  EXPECT_FALSE(table.empty());
  EXPECT_EQ(table.name_at(0), "Ping");
  EXPECT_EQ(table.name_at(1), "SetGain");
  EXPECT_EQ(table.name_at(2), "GetGain");
  EXPECT_EQ(table.name_at(3), "Reset");
  EXPECT_EQ(table.name_at(4), "RawEcho");
  EXPECT_EQ(table.name_at(5), "RawSession");
  EXPECT_EQ(table.name_at(6), "");
  EXPECT_EQ(table.find("UnknownProc"), nullptr);

  std::vector<std::string_view> seen;
  table.for_each([&](const std::string_view _name, const auto _fn) {
    EXPECT_NE(_fn, nullptr);
    seen.push_back(_name);
  });
  ASSERT_EQ(seen.size(), 6U);
  EXPECT_EQ(seen[0], "Ping");
  EXPECT_EQ(seen[5], "RawSession");

  const CustomSession sess{.user = "alice"};

  // 1. Empty-payload typed handler
  {
    const auto fn = table.find("Ping");
    ASSERT_NE(fn, nullptr);
    const auto res = fn(CustomRawRequest{}, sess);
    EXPECT_EQ(res.status, 200);
    EXPECT_EQ(res.body, R"({"pong":"ok"})");
  }

  // 2. Typed payload -> empty success, domain error, and parse error
  {
    const auto fn = table.find("SetGain");
    ASSERT_NE(fn, nullptr);

    const auto ok =
        fn(CustomRawRequest{R"({"channel":"mic","gain_db":3.5})", true, 1}, sess);
    EXPECT_EQ(ok.status, 200);
    EXPECT_TRUE(ok.body.empty());

    const auto domain_err =
        fn(CustomRawRequest{R"({"channel":"mic","gain_db":40.0})", true, 1},
           sess);
    EXPECT_EQ(domain_err.status, 422);
    EXPECT_EQ(domain_err.error_message, "gain too high");

    const auto parse_err =
        fn(CustomRawRequest{R"({"channel":"","gain_db":0.0})", true, 1}, sess);
    EXPECT_EQ(parse_err.status, 400);
    EXPECT_FALSE(parse_err.error_message.empty());
  }

  // 3. Typed payload + context
  {
    const auto fn = table.find("GetGain");
    ASSERT_NE(fn, nullptr);

    const auto ok =
        fn(CustomRawRequest{R"({"channel":"main"})", true, 10}, sess);
    EXPECT_EQ(ok.status, 200);
    EXPECT_EQ(ok.body, R"({"gain_db":5.0})");

    const auto nf =
        fn(CustomRawRequest{R"({"channel":"missing"})", true, 10}, sess);
    EXPECT_EQ(nf.status, 404);
    EXPECT_EQ(nf.error_message, "not found for alice");
  }

  // 4. Empty payload + context
  {
    const auto fn = table.find("Reset");
    ASSERT_NE(fn, nullptr);
    const auto ok = fn(CustomRawRequest{{}, false, 41}, sess);
    EXPECT_EQ(ok.status, 200);
    EXPECT_EQ(ok.body, R"({"reset_count":42})");
  }

  // 5. Raw escape-hatch handlers (without & with session)
  {
    const auto fn1 = table.find("RawEcho");
    ASSERT_NE(fn1, nullptr);
    const auto r1 = fn1(CustomRawRequest{"verbatim", true, 0}, sess);
    EXPECT_EQ(r1.status, 201);
    EXPECT_EQ(r1.body, "raw:verbatim");

    const auto fn2 = table.find("RawSession");
    ASSERT_NE(fn2, nullptr);
    const auto r2 = fn2(CustomRawRequest{"hello", true, 0}, sess);
    EXPECT_EQ(r2.status, 202);
    EXPECT_EQ(r2.body, "alice:hello");
  }
}

TEST(rpc_bind, bind_procedures_minimal_adapter_without_session_or_context) {
  using MinimalGroup =
      rfl::rpc::Group<MinimalNoopProc, MinimalEchoProc, PlainHealthCheck>;
  const auto table = rfl::rpc::bind_procedures<MinimalGroup, MinimalAdapter>(
      RFL_RPC_OVERLOAD_SET(HandleMinimal));

  ASSERT_EQ(table.size(), 3U);
  EXPECT_EQ(table.name_at(0), "Noop");
  EXPECT_EQ(table.name_at(1), "Echo");
  EXPECT_EQ(table.name_at(2), "PlainHealthCheck");

  EXPECT_EQ(table.find("Noop")("{}"), "OK");
  EXPECT_EQ(table.find("Echo")(R"({"channel":"abc"})"), R"({"gain_db":3.0})");
  EXPECT_EQ(table.find("Echo")(R"({"channel":""})"), "ERR:7");
  EXPECT_EQ(table.find("Echo")("{bad"), "PARSE_ERR");
  EXPECT_EQ(table.find("PlainHealthCheck")("{}"), R"({"pong":"healthy"})");

  // Empty group produces an empty table cleanly
  const auto empty_table =
      rfl::rpc::bind_procedures<rfl::rpc::Group<>, MinimalAdapter>(
          RFL_RPC_OVERLOAD_SET(HandleMinimal));
  EXPECT_TRUE(empty_table.empty());
  EXPECT_EQ(empty_table.size(), 0U);
  EXPECT_EQ(empty_table.find("Noop"), nullptr);
}

TEST(rpc_bind, bind_router_registers_group_in_single_call) {
  rfl::rpc::Router<> router;
  int notify_calls = 0;
  rfl::rpc::bind_router<RouterGroup>(router, RouterService{&notify_calls});

  EXPECT_TRUE(router.has_all<RouterGroup>());
  EXPECT_TRUE(router.missing_methods<RouterGroup>().empty());

  const auto r_ping = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":1,"method":"sys.ping"})", router);
  ASSERT_TRUE(r_ping.has_value());
  EXPECT_NE(r_ping->find(R"("pong":"sys.ping")"), std::string::npos);

  const auto r_notify = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":2,"method":"sys.notify"})", router);
  ASSERT_TRUE(r_notify.has_value());
  EXPECT_EQ(notify_calls, 1);

  const auto r_add = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":3,"method":"math.add","params":{"a":19,"b":23}})",
      router);
  ASSERT_TRUE(r_add.has_value());
  EXPECT_NE(r_add->find(R"("sum":42)"), std::string::npos);

  const auto r_ok = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":4,"method":"kv.lookup","params":{"key":"k1"}})",
      router);
  ASSERT_TRUE(r_ok.has_value());
  EXPECT_NE(r_ok->find(R"("val":"kv.lookup:v1")"), std::string::npos);

  const auto r_err = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":5,"method":"kv.lookup","params":{"key":"nope"}})",
      router);
  ASSERT_TRUE(r_err.has_value());
  EXPECT_NE(r_err->find(R"("NotFoundErr")"), std::string::npos);

  const auto r_raw = rfl::rpc::jsonrpc::handle_frame(
      R"({"jsonrpc":"2.0","id":6,"method":"sys.raw"})", router);
  ASSERT_TRUE(r_raw.has_value());
  EXPECT_NE(r_raw->find(R"("pong":"raw-ok")"), std::string::npos);
}

// ---------------------------------------------------------------------------
// Tagged-Union TypedResult Traits, Move Accounting & Lifecycle Tests
// ---------------------------------------------------------------------------

struct NonAssignableVal {
  const int x;
};

struct OnlyCopyableVal {
  int x = 0;
  OnlyCopyableVal(int _x) : x(_x) {}
  OnlyCopyableVal(const OnlyCopyableVal&) = default;
  OnlyCopyableVal(OnlyCopyableVal&&) = delete;
  OnlyCopyableVal& operator=(const OnlyCopyableVal&) = default;
  OnlyCopyableVal& operator=(OnlyCopyableVal&&) = delete;
};

struct NoDefaultVal {
  int x;
  explicit NoDefaultVal(int _x) : x(_x) {}
};

struct NoDefaultErr {
  int code;
  explicit NoDefaultErr(int _code) : code(_code) {}
};

// Triviality & special-member preservation
using TrivResult = rfl::rpc::TypedResult<int, int>;
static_assert(std::is_trivially_destructible_v<TrivResult>);
static_assert(std::is_trivially_copy_constructible_v<TrivResult>);
static_assert(std::is_trivially_move_constructible_v<TrivResult>);
static_assert(std::is_trivially_copy_assignable_v<TrivResult>);
static_assert(std::is_trivially_move_assignable_v<TrivResult>);
static_assert(std::is_trivially_copyable_v<TrivResult>);
static_assert(std::is_nothrow_move_constructible_v<TrivResult>);

using MoveOnlyResult = rfl::rpc::TypedResult<std::unique_ptr<int>, CustomError>;
static_assert(!std::is_copy_constructible_v<MoveOnlyResult>);
static_assert(!std::is_copy_assignable_v<MoveOnlyResult>);
static_assert(std::is_move_constructible_v<MoveOnlyResult>);
static_assert(std::is_move_assignable_v<MoveOnlyResult>);
static_assert(std::is_nothrow_move_constructible_v<MoveOnlyResult>);

using NonAssignResult = rfl::rpc::TypedResult<NonAssignableVal, int>;
static_assert(std::is_trivially_copy_constructible_v<NonAssignResult>);
static_assert(std::is_trivially_move_constructible_v<NonAssignResult>);
static_assert(std::is_trivially_copyable_v<NonAssignResult>);
static_assert(!std::is_copy_assignable_v<NonAssignResult>);
static_assert(!std::is_move_assignable_v<NonAssignResult>);

using OnlyCopyResult = rfl::rpc::TypedResult<OnlyCopyableVal, int>;
static_assert(std::is_copy_constructible_v<OnlyCopyResult>);
static_assert(std::is_move_constructible_v<OnlyCopyResult>);  // falls back to copy

struct LifetimeStats {
  int ctors = 0;
  int copies = 0;
  int moves = 0;
  int copy_assigns = 0;
  int move_assigns = 0;
  int dtors = 0;
  int live = 0;
  bool throw_on_copy = false;

  void reset() { *this = LifetimeStats{}; }
};

template <int _tag>
struct Tracked {
  static inline LifetimeStats stats{};
  int id = 0;

  explicit Tracked(int _id) : id(_id) {
    ++stats.ctors;
    ++stats.live;
  }

  Tracked(const Tracked& _other) : id(_other.id) {
#if defined(__cpp_exceptions)
    if (stats.throw_on_copy) {
      throw 123;
    }
#endif
    ++stats.copies;
    ++stats.live;
  }

  Tracked(Tracked&& _other) noexcept : id(_other.id) {
    _other.id = -1;
    ++stats.moves;
    ++stats.live;
  }

  Tracked& operator=(const Tracked& _other) {
#if defined(__cpp_exceptions)
    if (stats.throw_on_copy) {
      throw 123;
    }
#endif
    id = _other.id;
    ++stats.copy_assigns;
    return *this;
  }

  Tracked& operator=(Tracked&& _other) noexcept {
    id = _other.id;
    _other.id = -1;
    ++stats.move_assigns;
    return *this;
  }

  ~Tracked() {
    ++stats.dtors;
    --stats.live;
  }
};

using TrackedVal = Tracked<0>;
using TrackedErr = Tracked<1>;
using TrackedRes = rfl::rpc::TypedResult<TrackedVal, TrackedErr>;

static TrackedRes make_implicit_rvalue_val(int _v) { return TrackedVal(_v); }
static TrackedRes make_in_place_val(int _v) {
  return TrackedRes::ok(std::in_place, _v);
}
static TrackedRes make_in_place_err(int _e) {
  return TrackedRes::err(std::in_place, _e);
}
static CustomOutcome<PingResponse> make_brace_init_val() {
  return {PingResponse{"braced"}};
}

TEST(rpc_bind, typed_result_move_counts_and_in_place) {
  // 1. in_place factories construct directly with 0 copies and 0 moves
  TrackedVal::stats.reset();
  TrackedErr::stats.reset();
  {
    auto ok = make_in_place_val(42);
    ASSERT_TRUE(ok.has_value());
    EXPECT_EQ(ok->id, 42);
    EXPECT_EQ(TrackedVal::stats.ctors, 1);
    EXPECT_EQ(TrackedVal::stats.copies, 0);
    EXPECT_EQ(TrackedVal::stats.moves, 0);
    EXPECT_EQ(TrackedVal::stats.live, 1);

    auto err = make_in_place_err(99);
    ASSERT_FALSE(err.has_value());
    EXPECT_EQ(err.error().id, 99);
    EXPECT_EQ(TrackedErr::stats.ctors, 1);
    EXPECT_EQ(TrackedErr::stats.copies, 0);
    EXPECT_EQ(TrackedErr::stats.moves, 0);
    EXPECT_EQ(TrackedErr::stats.live, 1);
  }
  EXPECT_EQ(TrackedVal::stats.live, 0);
  EXPECT_EQ(TrackedErr::stats.live, 0);

  // 2. Implicit return of rvalue T performs 1 move (not 2) and 0 copies
  TrackedVal::stats.reset();
  {
    auto ok = make_implicit_rvalue_val(7);
    ASSERT_TRUE(ok.has_value());
    EXPECT_EQ(ok.value().id, 7);
    EXPECT_EQ(TrackedVal::stats.ctors, 1);
    EXPECT_EQ(TrackedVal::stats.copies, 0);
    EXPECT_EQ(TrackedVal::stats.moves, 1);
  }
  EXPECT_EQ(TrackedVal::stats.live, 0);

  // 3. ok(T&&) / err(E&&) perform 1 move and 0 copies
  TrackedVal::stats.reset();
  TrackedErr::stats.reset();
  {
    auto ok = TrackedRes::ok(TrackedVal(11));
    EXPECT_EQ(ok->id, 11);
    EXPECT_EQ(TrackedVal::stats.copies, 0);
    EXPECT_EQ(TrackedVal::stats.moves, 1);

    auto err = TrackedRes::err(TrackedErr(22));
    EXPECT_EQ(err.error().id, 22);
    EXPECT_EQ(TrackedErr::stats.copies, 0);
    EXPECT_EQ(TrackedErr::stats.moves, 1);
  }
  EXPECT_EQ(TrackedVal::stats.live, 0);
  EXPECT_EQ(TrackedErr::stats.live, 0);

  // 4. ok(const T&) / err(const E&) perform 1 copy and 0 moves
  TrackedVal::stats.reset();
  TrackedErr::stats.reset();
  {
    const TrackedVal v(33);
    const TrackedErr e(44);
    auto ok = TrackedRes::ok(v);
    auto err = TrackedRes::err(e);
    EXPECT_EQ(ok->id, 33);
    EXPECT_EQ(err.error().id, 44);
    EXPECT_EQ(TrackedVal::stats.copies, 1);
    EXPECT_EQ(TrackedVal::stats.moves, 0);
    EXPECT_EQ(TrackedErr::stats.copies, 1);
    EXPECT_EQ(TrackedErr::stats.moves, 0);
  }
  EXPECT_EQ(TrackedVal::stats.live, 0);
  EXPECT_EQ(TrackedErr::stats.live, 0);

  // 5. Same T and E via in_place / in_place_index, brace-init, NoDefault, OnlyCopyable
  rfl::rpc::TypedResult<int, int> ip_val(std::in_place, 5);
  rfl::rpc::TypedResult<int, int> ip0(std::in_place_index<0>, 6);
  rfl::rpc::TypedResult<int, int> ip1(std::in_place_index<1>, 7);
  EXPECT_TRUE(ip_val.has_value() && *ip_val == 5);
  EXPECT_TRUE(ip0.has_value() && *ip0 == 6);
  EXPECT_FALSE(ip1.has_value());
  EXPECT_EQ(ip1.error(), 7);

  auto braced = make_brace_init_val();
  ASSERT_TRUE(braced.has_value());
  EXPECT_EQ(braced->pong, "braced");
  auto braced_ok = CustomOutcome<PingResponse>::ok({"braced2"});
  EXPECT_EQ(braced_ok->pong, "braced2");

  rfl::rpc::TypedResult<NoDefaultVal, NoDefaultErr> nd_ok(std::in_place, 12);
  rfl::rpc::TypedResult<NoDefaultVal, NoDefaultErr> nd_err(
      std::in_place_index<1>, 34);
  EXPECT_EQ(nd_ok->x, 12);
  EXPECT_EQ(nd_err.error().code, 34);

  OnlyCopyResult oc1(OnlyCopyableVal(88));
  OnlyCopyResult oc2(std::move(oc1));
  EXPECT_EQ(oc2->x, 88);
}

TEST(rpc_bind, typed_result_copy_and_move_assignment_all_transitions) {
  TrackedVal::stats.reset();
  TrackedErr::stats.reset();
  {
    auto v1 = TrackedRes::ok(std::in_place, 1);
    auto v2 = TrackedRes::ok(std::in_place, 2);
    auto e1 = TrackedRes::err(std::in_place, 10);
    auto e2 = TrackedRes::err(std::in_place, 20);

    // Copy transitions: val->val, val->err, err->err, err->val
    v1 = v2;
    ASSERT_TRUE(v1.has_value());
    EXPECT_EQ(v1->id, 2);

    v1 = e1;
    ASSERT_FALSE(v1.has_value());
    EXPECT_EQ(v1.error().id, 10);

    v1 = e2;
    ASSERT_FALSE(v1.has_value());
    EXPECT_EQ(v1.error().id, 20);

    v1 = v2;
    ASSERT_TRUE(v1.has_value());
    EXPECT_EQ(v1->id, 2);

    // Self copy-assignment (both value and error states)
    auto& v1_ref = v1;
    v1 = v1_ref;
    ASSERT_TRUE(v1.has_value());
    EXPECT_EQ(v1->id, 2);
    auto& e1_ref = e1;
    e1 = e1_ref;
    ASSERT_FALSE(e1.has_value());
    EXPECT_EQ(e1.error().id, 10);

    // Move transitions: val->val, val->err, err->err, err->val
    auto mv_a = TrackedRes::ok(std::in_place, 100);
    auto mv_b = TrackedRes::ok(std::in_place, 200);
    auto me_a = TrackedRes::err(std::in_place, 300);
    auto me_b = TrackedRes::err(std::in_place, 400);

    mv_a = std::move(mv_b);
    ASSERT_TRUE(mv_a.has_value());
    EXPECT_EQ(mv_a->id, 200);

    mv_a = std::move(me_a);
    ASSERT_FALSE(mv_a.has_value());
    EXPECT_EQ(mv_a.error().id, 300);

    mv_a = std::move(me_b);
    ASSERT_FALSE(mv_a.has_value());
    EXPECT_EQ(mv_a.error().id, 400);

    mv_a = TrackedRes::ok(std::in_place, 500);
    ASSERT_TRUE(mv_a.has_value());
    EXPECT_EQ(mv_a->id, 500);

    // Self move-assignment
    auto& mv_a_ref = mv_a;
    mv_a = std::move(mv_a_ref);
    ASSERT_TRUE(mv_a.has_value());
    EXPECT_EQ(mv_a->id, 500);
  }
  EXPECT_EQ(TrackedVal::stats.live, 0);
  EXPECT_EQ(TrackedErr::stats.live, 0);

#if defined(__cpp_exceptions)
  // Strong exception safety when cross-state copy-assignment throws
  TrackedVal::stats.reset();
  TrackedErr::stats.reset();
  {
    auto dst = TrackedRes::ok(std::in_place, 77);
    const auto src_err = TrackedRes::err(std::in_place, 88);
    TrackedErr::stats.throw_on_copy = true;
    EXPECT_THROW(dst = src_err, int);
    TrackedErr::stats.throw_on_copy = false;
    ASSERT_TRUE(dst.has_value());
    EXPECT_EQ(dst->id, 77);
  }
  EXPECT_EQ(TrackedVal::stats.live, 0);
  EXPECT_EQ(TrackedErr::stats.live, 0);
#endif
}

// ---------------------------------------------------------------------------
// Lazy make_context & Infallible Direct Return Tests
// ---------------------------------------------------------------------------

struct PerfAdapter {
  using RawRequest = CustomRawRequest;
  using RawSession = CustomSession;
  using RawResult = CustomRawResult;
  using Context = CustomContext;
  using EmptyPayload = test_rpc_bind::EmptyPayload;

  template <class Success>
  using TypedOutcome = CustomOutcome<Success>;

  static inline int make_context_calls = 0;
  static inline int encode_outcome_calls = 0;
  static inline int encode_success_calls = 0;

  static void reset_counters() {
    make_context_calls = 0;
    encode_outcome_calls = 0;
    encode_success_calls = 0;
  }

  static Context make_context(const RawRequest& _req,
                              const RawSession& _session) noexcept {
    ++make_context_calls;
    return Context{_session, _req.trace_id};
  }

  template <class Params>
  static rfl::Result<Params> parse_params(const RawRequest& _req) {
    const std::string_view src =
        _req.has_body ? std::string_view(_req.body) : std::string_view("{}");
    return rfl::json::read<Params>(src);
  }

  static RawResult encode_parse_error(const RawRequest&,
                                      const rfl::Error& _err) {
    return RawResult{400, {}, _err.what()};
  }

  template <class Success>
  static RawResult encode_success(Success&& _val) {
    ++encode_success_calls;
    if constexpr (std::is_same_v<Success, EmptyPayload>) {
      return RawResult{200, "DIRECT_EMPTY", {}};
    } else {
      return RawResult{200, "DIRECT:" + rfl::json::write(_val), {}};
    }
  }

  template <class Success>
  static RawResult encode_outcome(TypedOutcome<Success>&& _outcome) {
    ++encode_outcome_calls;
    if (!_outcome) {
      return RawResult{_outcome.error().code, {},
                       std::move(_outcome).error().message};
    }
    if constexpr (std::is_same_v<Success, EmptyPayload>) {
      return RawResult{200, "OUTCOME_EMPTY", {}};
    } else {
      return RawResult{200, "OUTCOME:" + rfl::json::write(*_outcome), {}};
    }
  }
};

using InfalliblePingProc =
    rfl::rpc::Procedure<"InfalliblePing", EmptyPayload, PingResponse>;
using InfallibleVoidProc =
    rfl::rpc::Procedure<"InfallibleVoid", SetGainRequest, EmptyPayload>;
using InfallibleCtxValProc =
    rfl::rpc::Procedure<"InfallibleCtxVal", GetGainRequest, GetGainResponse>;
using InfallibleCtxVoidProc =
    rfl::rpc::Procedure<"InfallibleCtxVoid", EmptyPayload, EmptyPayload>;
using FallibleNoCtxProc =
    rfl::rpc::Procedure<"FallibleNoCtx", GetGainRequest, GetGainResponse>;

static int g_void_calls = 0;

static PingResponse HandlePerf(rfl::rpc::Of<InfalliblePingProc>) {
  return PingResponse{.pong = "fast"};
}

static void HandlePerf(rfl::rpc::Of<InfallibleVoidProc>,
                       const SetGainRequest&) {
  ++g_void_calls;
}

static GetGainResponse HandlePerf(rfl::rpc::Of<InfallibleCtxValProc>,
                                  const GetGainRequest&,
                                  CustomContext& _ctx) {
  return GetGainResponse{.gain_db = static_cast<double>(_ctx.trace_id)};
}

static void HandlePerf(rfl::rpc::Of<InfallibleCtxVoidProc>,
                       CustomContext& _ctx) {
  g_void_calls += _ctx.trace_id;
}

static CustomOutcome<GetGainResponse> HandlePerf(
    rfl::rpc::Of<FallibleNoCtxProc>, const GetGainRequest& _req) {
  if (_req.channel.empty()) {
    return CustomError{400, "empty"};
  }
  return GetGainResponse{.gain_db = 9.0};
}

// Fallback infallible handlers on MinimalAdapter (no encode_success method)
static PingResponse HandleMinimalInfallible(
    rfl::rpc::Of<PlainHealthCheck>) {
  return PingResponse{.pong = "fallback-ok"};
}

static void HandleMinimalInfallible(rfl::rpc::Of<MinimalNoopProc>) {
  ++g_void_calls;
}

TEST(rpc_bind, bind_group_lazy_context_and_infallible_direct_returns) {
  struct PerfGroup {
    using Procedures [[maybe_unused]] =
        rfl::rpc::Group<InfalliblePingProc, InfallibleVoidProc,
                        InfallibleCtxValProc, InfallibleCtxVoidProc,
                        FallibleNoCtxProc>;
  };

  const auto table = rfl::rpc::bind_group<PerfGroup, PerfAdapter>(
      RFL_RPC_OVERLOAD_SET(HandlePerf));
  const CustomSession sess{.user = "bob"};
  g_void_calls = 0;

  // 1. Infallible value return without Context&: make_context NOT called, encode_success IS called
  PerfAdapter::reset_counters();
  {
    const auto res = table.find("InfalliblePing")(CustomRawRequest{}, sess);
    EXPECT_EQ(res.status, 200);
    EXPECT_EQ(res.body, R"(DIRECT:{"pong":"fast"})");
    EXPECT_EQ(PerfAdapter::make_context_calls, 0);
    EXPECT_EQ(PerfAdapter::encode_success_calls, 1);
    EXPECT_EQ(PerfAdapter::encode_outcome_calls, 0);
  }

  // 2. Infallible void return without Context&: make_context NOT called, encode_success IS called
  PerfAdapter::reset_counters();
  {
    const auto res = table.find("InfallibleVoid")(
        CustomRawRequest{R"({"channel":"ch1","gain_db":1.0})", true, 5}, sess);
    EXPECT_EQ(res.status, 200);
    EXPECT_EQ(res.body, "DIRECT_EMPTY");
    EXPECT_EQ(g_void_calls, 1);
    EXPECT_EQ(PerfAdapter::make_context_calls, 0);
    EXPECT_EQ(PerfAdapter::encode_success_calls, 1);
    EXPECT_EQ(PerfAdapter::encode_outcome_calls, 0);
  }

  // 3. Infallible value return WITH Context&: make_context called once, encode_success called
  PerfAdapter::reset_counters();
  {
    const auto res = table.find("InfallibleCtxVal")(
        CustomRawRequest{R"({"channel":"ch1"})", true, 12}, sess);
    EXPECT_EQ(res.status, 200);
    EXPECT_EQ(res.body, R"(DIRECT:{"gain_db":12.0})");
    EXPECT_EQ(PerfAdapter::make_context_calls, 1);
    EXPECT_EQ(PerfAdapter::encode_success_calls, 1);
    EXPECT_EQ(PerfAdapter::encode_outcome_calls, 0);
  }

  // 4. Infallible void return WITH Context&: make_context called once, encode_success called
  PerfAdapter::reset_counters();
  {
    const auto res = table.find("InfallibleCtxVoid")(
        CustomRawRequest{{}, false, 7}, sess);
    EXPECT_EQ(res.status, 200);
    EXPECT_EQ(res.body, "DIRECT_EMPTY");
    EXPECT_EQ(g_void_calls, 8);
    EXPECT_EQ(PerfAdapter::make_context_calls, 1);
    EXPECT_EQ(PerfAdapter::encode_success_calls, 1);
    EXPECT_EQ(PerfAdapter::encode_outcome_calls, 0);
  }

  // 5. Fallible outcome return without Context&: make_context NOT called, encode_outcome called
  PerfAdapter::reset_counters();
  {
    const auto res = table.find("FallibleNoCtx")(
        CustomRawRequest{R"({"channel":"ch1"})", true, 3}, sess);
    EXPECT_EQ(res.status, 200);
    EXPECT_EQ(res.body, R"(OUTCOME:{"gain_db":9.0})");
    EXPECT_EQ(PerfAdapter::make_context_calls, 0);
    EXPECT_EQ(PerfAdapter::encode_success_calls, 0);
    EXPECT_EQ(PerfAdapter::encode_outcome_calls, 1);
  }

  // 6. Fallback to encode_outcome when Adapter omits encode_success
  using MinimalInfGroup = rfl::rpc::Group<PlainHealthCheck, MinimalNoopProc>;
  const auto min_table =
      rfl::rpc::bind_procedures<MinimalInfGroup, MinimalAdapter>(
          RFL_RPC_OVERLOAD_SET(HandleMinimalInfallible));
  EXPECT_EQ(min_table.find("PlainHealthCheck")("{}"),
            R"({"pong":"fallback-ok"})");
  EXPECT_EQ(min_table.find("Noop")("{}"), "OK");
  EXPECT_EQ(g_void_calls, 9);
}

}  // namespace test_rpc_bind
