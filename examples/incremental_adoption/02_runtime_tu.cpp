// Runtime translation unit for Stage 2.
// Includes ONLY the lightweight runtime contracts + `<rfl/json/read.hpp>` and
// `<rfl/json/write.hpp>` — never `<rfl/DocCatalog.hpp>`, `<rfl/introspect.hpp>`,
// `<rfl/rpc/Manifest.hpp>`, or any application doc catalog header.
// Prose-only edits in `02_exporter_only_docs.cpp` never rebuild this TU.

#include "02_contracts.hpp"

#include <rfl/json/read.hpp>
#include <rfl/json/write.hpp>
#include <string>
#include <string_view>

#if defined(RFL_DOCUMENTATION_HPP_) || \
    defined(RFL_INTERNAL_FLATTENED_FIELD_DOCS_HPP_) || \
    defined(RFL_DOC_CATALOG_HPP_) || defined(RFL_INTROSPECT_HPP_) || \
    defined(RFL_RPC_MANIFEST_HPP_)
#error "Runtime TU must not include exporter documentation, catalog, introspection, or manifest headers."
#endif

namespace stage2 {

std::string runtime_handle_get_volume(const std::string_view _request_json) {
  const auto req = rfl::json::read<ChannelSelector>(_request_json);
  if (!req) {
    return {};
  }
  const VolumeState state{
      .gain_db = (req->channel.value() == "mic") ? -6.0 : 0.0,
      .muted = false,
      .scale = rfl::Literal<"linear", "logarithmic">::make<"logarithmic">(),
  };
  return rfl::json::write(state);
}

}  // namespace stage2
