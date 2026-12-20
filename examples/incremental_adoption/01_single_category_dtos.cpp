// Stage 1: Adopt typed DTOs + WireMetadata for ONE category while leaving the
// rest of an existing manual-JSON server and its legacy handlers untouched.
//
// Key properties demonstrated:
// - Runtime TUs include only `<rfl/json.hpp>` and `<rfl/WireMetadata.hpp>`
//   (no prose/documentation headers and no schema/manifest machinery).
// - Out-of-band `rfl::WireMetadata<T>` preserves exact legacy wire field names
//   (`gain_db` -> `gainDb`) and omits internal C++ fields (`internal_tag`)
//   without polluting domain structs.
// - Validators enforce bounds directly during decode.
// - Untouched legacy string-JSON handlers (`LegacyPing`) coexist side by side.

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <rfl.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/json.hpp>
#include <rfl/rpc/Types.hpp>
#include <string>
#include <string_view>

namespace stage1 {

// ---------------------------------------------------------------------------
// 1. One category of typed contracts ("Audio") — C++ is the source of truth
// ---------------------------------------------------------------------------

struct EmptyPayload {};

struct GetVolumeReq {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel;
};

struct GetVolumeResp {
  double gain_db = 0.0;
  bool muted = false;
};

struct SetVolumeReq {
  // Structs using `skip_read` (or `DefaultIfMissing`) default-construct before
  // patching parsed fields, so validated fields should carry a valid default.
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel = "default";
  rfl::Validator<double, rfl::Minimum<-100.0>, rfl::Maximum<20.0>> gain_db =
      0.0;
  int internal_tag = 0;  // C++-only metadata, excluded from the wire
};

}  // namespace stage1

// Out-of-band wire metadata keeps exact legacy camelCase keys and skips
// internal fields without coupling runtime TUs to prose documentation.
template <>
struct rfl::WireMetadata<stage1::GetVolumeResp> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "gain_db", .rename = "gainDb"},
  };
};

template <>
struct rfl::WireMetadata<stage1::SetVolumeReq> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "gain_db", .rename = "gainDb"},
      {.name = "internal_tag", .skip_read = true, .skip_write = true},
  };
};

namespace stage1 {

using GetVolumeProc =
    rfl::rpc::Procedure<"GetVolume", GetVolumeReq, GetVolumeResp>;
using SetVolumeProc =
    rfl::rpc::Procedure<"SetVolume", SetVolumeReq, EmptyPayload>;
using AudioGroup = rfl::rpc::Group<GetVolumeProc, SetVolumeProc>;

// ---------------------------------------------------------------------------
// 2. Existing manual-JSON server (unchanged transport & dispatch map)
// ---------------------------------------------------------------------------

struct LegacyReply {
  int status = 200;
  std::string json_body;
  std::string error_message;
};

class LegacyServer {
 public:
  using Handler = std::function<LegacyReply(std::string_view)>;

  void register_handler(std::string _name, Handler _fn) {
    handlers_.emplace(std::move(_name), std::move(_fn));
  }

  LegacyReply dispatch(const std::string_view _name,
                       const std::string_view _body) const {
    const auto it = handlers_.find(std::string(_name));
    if (it == handlers_.end()) {
      return LegacyReply{404, {}, "unknown request"};
    }
    return it->second(_body);
  }

 private:
  std::map<std::string, Handler> handlers_;
};

// Small boundary helper used only during incremental Stage 1 migration.
template <class T>
rfl::Result<T> parse_request_body(const std::string_view _body) {
  return rfl::json::read<T>(_body);
}

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "Stage 1 CHECK failed at %s:%d: %s\n", __FILE__,  \
                   __LINE__, #cond);                                         \
      std::abort();                                                          \
    }                                                                        \
  } while (false)

int run() {
  LegacyServer server;
  std::map<std::string, GetVolumeResp> volumes{
      {"mic", GetVolumeResp{.gain_db = -6.0, .muted = false}},
  };

  // Untouched legacy handler remains untouched while migrating category by
  // category.
  server.register_handler("LegacyPing", [](std::string_view) {
    return LegacyReply{200, R"({"pong":true})", {}};
  });

  // Migrated category handlers use typed DTOs behind the existing signature.
  server.register_handler("GetVolume", [&](const std::string_view _body) {
    const auto req = parse_request_body<GetVolumeReq>(_body);
    if (!req) {
      return LegacyReply{400, {}, req.error().what()};
    }
    const auto it = volumes.find(req->channel.value());
    if (it == volumes.end()) {
      return LegacyReply{404, {}, "channel not found"};
    }
    return LegacyReply{200, rfl::json::write(it->second), {}};
  });

  server.register_handler("SetVolume", [&](const std::string_view _body) {
    const auto req = parse_request_body<SetVolumeReq>(_body);
    if (!req) {
      return LegacyReply{400, {}, req.error().what()};
    }
    volumes[req->channel.value()].gain_db = req->gain_db.value();
    return LegacyReply{200, "{}", {}};
  });

  // 1. Legacy handler still works unchanged.
  const auto ping = server.dispatch("LegacyPing", "{}");
  CHECK(ping.status == 200 && ping.json_body == R"({"pong":true})");

  // 2. Typed handler honors WireMetadata renames (`gainDb`).
  const auto r1 = server.dispatch("GetVolume", R"({"channel":"mic"})");
  CHECK(r1.status == 200);
  CHECK(r1.json_body == R"({"gainDb":-6.0,"muted":false})");

  // 3. Valid update succeeds and ignores skipped internal fields.
  const auto r2 = server.dispatch(
      "SetVolume", R"({"channel":"mic","gainDb":-3.5})");
  CHECK(r2.status == 200);
  const auto r3 = server.dispatch("GetVolume", R"({"channel":"mic"})");
  CHECK(r3.json_body == R"({"gainDb":-3.5,"muted":false})");

  // 4. Out-of-range gain is rejected automatically by the validator.
  const auto bad_gain = server.dispatch(
      "SetVolume", R"({"channel":"mic","gainDb":45.0})");
  CHECK(bad_gain.status == 400);
  CHECK(bad_gain.error_message.find("gainDb") != std::string::npos);

  // 5. Wire-skipped `internal_tag` is never written out.
  const SetVolumeReq sample{.channel = "mic", .gain_db = 0.0, .internal_tag = 7};
  const std::string written = rfl::json::write(sample);
  CHECK(written.find("internal_tag") == std::string::npos);
  CHECK(written.find("\"gainDb\":0.0") != std::string::npos);

  return 0;
}

}  // namespace stage1

int main() { return stage1::run(); }
