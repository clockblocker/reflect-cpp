#ifndef RFL_EXAMPLE_STAGE2_CONTRACTS_HPP_
#define RFL_EXAMPLE_STAGE2_CONTRACTS_HPP_

// Shared runtime contract header for Stage 2.
//
// Notice what is NOT included here:
// - NO `<rfl/DocCatalog.hpp>`
// - NO `<rfl/introspect.hpp>`
// - NO `<rfl/rpc/Manifest.hpp>`
// - NO prose descriptions or exporter doc headers
//
// Editing documentation prose in `02_exporter_only_docs.cpp` therefore causes
// ZERO recompilations of `02_runtime_tu.cpp` (or any runtime handler TU).

#include <optional>
#include <rfl/Literal.hpp>
#include <rfl/Validator.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/Size.hpp>
#include <rfl/rpc/Types.hpp>
#include <string>
#include <vector>

namespace stage2 {

struct EmptyPayload {};

// Shared selector DTO reused by multiple procedures (documented once as a
// type_doc or per-procedure with `rfl::req_overrides(...)`).
struct ChannelSelector {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel;
};

struct VolumeState {
  double gain_db = 0.0;
  bool muted = false;
  rfl::Literal<"linear", "logarithmic"> scale =
      rfl::Literal<"linear", "logarithmic">::make<"logarithmic">();
};

struct SetVolumeReq {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> channel = "default";
  rfl::Validator<double, rfl::Minimum<-100.0>, rfl::Maximum<20.0>> gain_db =
      0.0;
  std::optional<bool> muted;
  int internal_debug_cookie = 0;
};

struct ListChannelsResp {
  std::vector<std::string> channels;
};

}  // namespace stage2

template <>
struct rfl::WireMetadata<stage2::VolumeState> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "gain_db", .rename = "gainDb"},
  };
};

template <>
struct rfl::WireMetadata<stage2::SetVolumeReq> {
  static constexpr rfl::FieldWireMeta fields[] = {
      {.name = "gain_db", .rename = "gainDb"},
      {.name = "internal_debug_cookie", .skip_read = true, .skip_write = true},
  };
};

namespace stage2 {

using GetVolumeProc =
    rfl::rpc::Procedure<"GetVolume", ChannelSelector, VolumeState>;
using SetVolumeProc =
    rfl::rpc::Procedure<"SetVolume", SetVolumeReq, EmptyPayload>;
using MuteChannelProc =
    rfl::rpc::Procedure<"MuteChannel", ChannelSelector, EmptyPayload>;
using ListChannelsProc =
    rfl::rpc::Procedure<"ListChannels", EmptyPayload, ListChannelsResp>;

using AudioGroup = rfl::rpc::Group<GetVolumeProc, SetVolumeProc,
                                   MuteChannelProc, ListChannelsProc>;

// Runtime TU function implemented in `02_runtime_tu.cpp` without any doc
// headers in its include graph.
std::string runtime_handle_get_volume(std::string_view _request_json);

}  // namespace stage2

#endif
