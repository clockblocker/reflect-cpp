// Stage 3: Migrate handlers in a category to typed `rfl::rpc::bind_group` +
// direct tagged-union `rfl::rpc::TypedResult` (with a raw escape hatch).
//
// Key properties demonstrated:
// - Host-specific status codes, session/context types, and resource errors stay
//   strictly local in a small ~45-line `HostAdapter`.
// - `rfl::rpc::bind_group` generates a compact pure-`.rodata` `BindingTable`
//   (zero per-procedure name-pointer PIE relocations) and enforces compile-time
//   exhaustiveness, duplicate-name rejection, and actionable signature errors.
// - `rfl::rpc::TypedResult<T, E, EmptyPayload>` is a direct tagged union (zero
//   `std::__do_visit`, zero double-moves, `ok(std::in_place, ...)` support).
// - Infallible handlers can return `Success` or `void` directly via
//   `HostAdapter::encode_success`, skipping `TypedResult` wrapping altogether.
// - `HostAdapter::make_context` is invoked lazily ONLY for handlers accepting
//   `HostContext&`.
// - Untyped / streaming / binary escape-hatch handlers coexist in the SAME
//   procedure group via `Handle(Of<Proc>, const RawRequest&, const RawSession&)`.

#include <cstdio>
#include <cstdlib>
#include <map>
#include <rfl.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc/Bind.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace stage3 {

// ---------------------------------------------------------------------------
// 1. Category contracts
// ---------------------------------------------------------------------------

struct EmptyPayload {};

struct ChannelSelector {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel;
};

struct VolumeState {
  double gain_db = 0.0;
  bool muted = false;
};

struct SetVolumeReq {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel;
  rfl::Validator<double, rfl::Minimum<-100.0>, rfl::Maximum<20.0>> gain_db;
};

struct ListChannelsResp {
  std::vector<std::string> channels;
};

struct RawBlobReq {
  std::string opaque;
};

}  // namespace stage3

template <>
struct rfl::WireMetadata<stage3::VolumeState> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "gain_db", .rename = "gainDb"},
  };
};

template <>
struct rfl::WireMetadata<stage3::SetVolumeReq> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "gain_db", .rename = "gainDb"},
  };
};

namespace stage3 {

using GetVolumeProc =
    rfl::rpc::Procedure<"GetVolume", ChannelSelector, VolumeState>;
using SetVolumeProc =
    rfl::rpc::Procedure<"SetVolume", SetVolumeReq, EmptyPayload>;
using ResetAllProc =
    rfl::rpc::Procedure<"ResetAll", EmptyPayload, EmptyPayload>;
using ListChannelsProc =
    rfl::rpc::Procedure<"ListChannels", EmptyPayload, ListChannelsResp>;
using LegacyRawBlobProc =
    rfl::rpc::Procedure<"LegacyRawBlob", RawBlobReq, EmptyPayload>;

struct AudioGroupTag {
  using Procedures = rfl::rpc::Group<GetVolumeProc, SetVolumeProc, ResetAllProc,
                                     ListChannelsProc, LegacyRawBlobProc>;
};

// ---------------------------------------------------------------------------
// 2. Host-local protocol adapter (domain errors & status codes stay local)
// ---------------------------------------------------------------------------

enum class HostStatus : int {
  Ok = 200,
  InvalidParams = 400,
  Unauthorized = 403,
  NotFound = 404,
};

struct HostError {
  HostStatus status = HostStatus::InvalidParams;
  std::string message;
};

template <class T>
using HostResult = rfl::rpc::TypedResult<T, HostError, EmptyPayload>;

struct HostRawRequest {
  std::string body;
  int request_id = 0;
};

struct HostSession {
  std::string user;
  bool can_write = true;
};

struct HostContext {
  const HostSession& session;
  int request_id = 0;
};

struct HostRawResult {
  HostStatus status = HostStatus::Ok;
  std::string json_body;
  std::string error_message;
};

struct HostAdapter {
  using RawRequest = HostRawRequest;
  using RawSession = HostSession;
  using RawResult = HostRawResult;
  using Context = HostContext;
  using EmptyPayload = stage3::EmptyPayload;

  template <class Success>
  using TypedOutcome = HostResult<Success>;

  static inline int make_context_calls = 0;

  static Context make_context(const RawRequest& _req,
                              const RawSession& _session) noexcept {
    ++make_context_calls;
    return Context{_session, _req.request_id};
  }

  template <class Params>
  static rfl::Result<Params> parse_params(const RawRequest& _req) {
    return rfl::json::read<Params>(
        _req.body.empty() ? std::string_view("{}") : std::string_view(_req.body));
  }

  static RawResult encode_parse_error(const RawRequest&,
                                      const rfl::Error& _err) {
    return RawResult{HostStatus::InvalidParams, {}, _err.what()};
  }

  // Optional fast path for infallible handlers returning `Success` or `void`.
  template <class Success>
  static RawResult encode_success(Success&& _val) {
    if constexpr (std::is_same_v<Success, EmptyPayload>) {
      return RawResult{HostStatus::Ok, "{}", {}};
    } else {
      return RawResult{HostStatus::Ok, rfl::json::write(_val), {}};
    }
  }

  template <class Success>
  static RawResult encode_outcome(TypedOutcome<Success>&& _outcome) {
    if (!_outcome) {
      return RawResult{_outcome.error().status, {},
                       std::move(_outcome).error().message};
    }
    return encode_success<Success>(std::move(_outcome).value());
  }
};

// ---------------------------------------------------------------------------
// 3. Category state & overloaded handlers — zero manual dispatch registration
// ---------------------------------------------------------------------------

static std::map<std::string, VolumeState>& mixer_state() {
  static std::map<std::string, VolumeState> state{
      {"mic", VolumeState{.gain_db = -6.0, .muted = false}},
      {"desk", VolumeState{.gain_db = 0.0, .muted = true}},
  };
  return state;
}

// Fallible handler returning Tagged-Union HostResult (no Context& -> lazy skip)
static HostResult<VolumeState> HandleAudio(rfl::rpc::Of<GetVolumeProc>,
                                           const ChannelSelector& _req) {
  const auto& state = mixer_state();
  const auto it = state.find(_req.channel.value());
  if (it == state.end()) {
    return HostError{HostStatus::NotFound,
                     "unknown channel: " + _req.channel.value()};
  }
  return HostResult<VolumeState>::ok(it->second);
}

// Fallible handler needing HostContext& for authorization
static HostResult<EmptyPayload> HandleAudio(rfl::rpc::Of<SetVolumeProc>,
                                            const SetVolumeReq& _req,
                                            HostContext& _ctx) {
  if (!_ctx.session.can_write) {
    return HostError{HostStatus::Unauthorized,
                     "read-only session for " + _ctx.session.user};
  }
  auto& state = mixer_state();
  const auto it = state.find(_req.channel.value());
  if (it == state.end()) {
    return HostError{HostStatus::NotFound, "channel not found"};
  }
  it->second.gain_db = _req.gain_db.value();
  return {};
}

// Infallible `void` handler for empty-success procedure
static void HandleAudio(rfl::rpc::Of<ResetAllProc>) {
  for (auto& [_, vol] : mixer_state()) {
    vol.gain_db = 0.0;
    vol.muted = false;
  }
}

// Infallible direct `Success` return (no HostResult wrapper needed)
static ListChannelsResp HandleAudio(rfl::rpc::Of<ListChannelsProc>) {
  ListChannelsResp out;
  for (const auto& [name, _] : mixer_state()) {
    out.channels.push_back(name);
  }
  return out;
}

// Raw escape-hatch handler coexisting in the exact same group
static HostRawResult HandleAudio(rfl::rpc::Of<LegacyRawBlobProc>,
                                 const HostRawRequest& _req,
                                 const HostSession& _session) {
  return HostRawResult{HostStatus::Ok,
                       R"({"rawBy":")" + _session.user + R"(","len":)" +
                           std::to_string(_req.body.size()) + "}",
                       {}};
}

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "Stage 3 CHECK failed at %s:%d: %s\n", __FILE__,  \
                   __LINE__, #cond);                                         \
      std::abort();                                                          \
    }                                                                        \
  } while (false)

int run() {
  // Single group-derived registration into a pure-`.rodata` BindingTable.
  const auto table = rfl::rpc::bind_group<AudioGroupTag, HostAdapter>(
      RFL_RPC_OVERLOAD_SET(HandleAudio));
  CHECK(table.size() == 5U);

  const HostSession admin{.user = "admin", .can_write = true};
  const HostSession guest{.user = "guest", .can_write = false};

  // 1. Typed fallible handler without Context& -> make_context NOT called!
  HostAdapter::make_context_calls = 0;
  {
    const auto res =
        table.find("GetVolume")(HostRawRequest{R"({"channel":"mic"})", 1}, admin);
    CHECK(res.status == HostStatus::Ok);
    CHECK(res.json_body == R"({"gainDb":-6.0,"muted":false})");
    CHECK(HostAdapter::make_context_calls == 0);

    const auto missing = table.find("GetVolume")(
        HostRawRequest{R"({"channel":"aux"})", 2}, admin);
    CHECK(missing.status == HostStatus::NotFound);
  }

  // 2. Typed handler with Context& -> make_context called once; auth enforced.
  HostAdapter::make_context_calls = 0;
  {
    const auto denied = table.find("SetVolume")(
        HostRawRequest{R"({"channel":"mic","gainDb":-1.0})", 3}, guest);
    CHECK(denied.status == HostStatus::Unauthorized);
    CHECK(HostAdapter::make_context_calls == 1);

    const auto ok = table.find("SetVolume")(
        HostRawRequest{R"({"channel":"mic","gainDb":-1.0})", 4}, admin);
    CHECK(ok.status == HostStatus::Ok);
    CHECK(HostAdapter::make_context_calls == 2);

    const auto bad = table.find("SetVolume")(
        HostRawRequest{R"({"channel":"mic","gainDb":99.0})", 5}, admin);
    CHECK(bad.status == HostStatus::InvalidParams);
  }

  // 3. Infallible direct `Success` and `void` handlers (no Context&).
  HostAdapter::make_context_calls = 0;
  {
    const auto listed =
        table.find("ListChannels")(HostRawRequest{"{}", 6}, admin);
    CHECK(listed.status == HostStatus::Ok);
    CHECK(listed.json_body == R"({"channels":["desk","mic"]})");

    const auto reset = table.find("ResetAll")(HostRawRequest{"{}", 7}, admin);
    CHECK(reset.status == HostStatus::Ok);
    CHECK(HostAdapter::make_context_calls == 0);

    const auto after =
        table.find("GetVolume")(HostRawRequest{R"({"channel":"mic"})", 8}, admin);
    CHECK(after.json_body == R"({"gainDb":0.0,"muted":false})");
  }

  // 4. Raw escape hatch works inside the same packed BindingTable.
  {
    const auto raw = table.find("LegacyRawBlob")(
        HostRawRequest{"opaque-bytes", 9}, guest);
    CHECK(raw.status == HostStatus::Ok);
    CHECK(raw.json_body == R"({"rawBy":"guest","len":12})");
  }

  return 0;
}

}  // namespace stage3

int main() { return stage3::run(); }
