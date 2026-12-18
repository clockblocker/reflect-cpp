// Reverse include-order TU: includes <rfl/json.hpp> and <rfl/introspect.hpp>
// FIRST, then the DTO header, then the exporter documentation header. Proves
// neither include order nor specialization visibility changes shared
// undocumented definitions or documented catalog results.

#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>

#include "wire_meta_docs_fixture_dto.hpp"
#include "wire_meta_docs_fixture_docs.hpp"

#include <string>

namespace test_wire_meta_docs {

namespace {

template <class... Ps>
std::string summarize_shared() {
  std::string out;
  rfl::for_each_field<SharedWireDto, Ps...>([&](const auto& fd) {
    out += std::string(fd.name);
    out += "|";
    out += std::string(fd.raw_name);
    out += "|";
    out += std::to_string(static_cast<int>(fd.presence));
    out += "|";
    out += fd.skip_read ? "1" : "0";
    out += fd.skip_write ? "1" : "0";
    out += "|";
    out += std::string(fd.description);
    out += "|";
    out += std::string(fd.deprecation_message);
    out += ";";
  });
  return out;
}

}  // namespace

OrderTuSnapshot collect_reverse_include_order_snapshot() {
  OrderTuSnapshot snap;
  snap.shared_undoc_schema = rfl::json::to_schema<SharedWireDto>();
  snap.shared_doc_schema =
      rfl::json::to_schema<SharedWireDto, rfl::CatalogDocs<FixtureCatalog>>();
  snap.swap_doc_schema =
      rfl::json::to_schema<SwapRenameDto, rfl::CatalogDocs<FixtureCatalog>>();
  snap.out_of_line_doc_schema =
      rfl::json::to_schema<OutOfLineProseDto,
                           rfl::CatalogDocs<FixtureCatalog>>();
  snap.shared_undoc_introspect = summarize_shared();
  snap.shared_doc_introspect =
      summarize_shared<rfl::CatalogDocs<FixtureCatalog>>();
  return snap;
}

}  // namespace test_wire_meta_docs
