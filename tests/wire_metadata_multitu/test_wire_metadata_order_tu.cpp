// Reverse include-order TU: includes <rfl/json.hpp> FIRST, then the DTO header,
// then the exporter documentation header (<rfl/Documentation.hpp>). Proves
// neither include order nor specialization visibility changes shared
// undocumented definitions or documented catalog results.

#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/json.hpp>

#include "wire_meta_docs_fixture_dto.hpp"
#include "wire_meta_docs_fixture_docs.hpp"

#include <string>

namespace test_wire_meta_docs {

OrderTuSnapshot collect_reverse_include_order_snapshot() {
  // Explicitly touch WireMetadata<PartialWireDto<int>>::fields[0] BEFORE
  // calling wire_metadata / json::write so this TU contrasts with
  // test_wire_metadata_runtime_tu.cpp (which does not).
  static_assert(
      rfl::WireMetadata<PartialWireDto<int>>::fields[0].rename == "word");
  OrderTuSnapshot snap;
  snap.shared_undoc_schema = rfl::json::to_schema<SharedWireDto>();
  snap.shared_doc_schema =
      rfl::json::to_schema<SharedWireDto, rfl::CatalogDocs<FixtureCatalog>>();
  snap.swap_doc_schema =
      rfl::json::to_schema<SwapRenameDto, rfl::CatalogDocs<FixtureCatalog>>();
  snap.out_of_line_doc_schema =
      rfl::json::to_schema<OutOfLineProseDto,
                           rfl::CatalogDocs<FixtureCatalog>>();
  constexpr std::size_t kPartialCount =
      rfl::wire_metadata<PartialWireDto<int>>().size();
  snap.partial_wire_meta_count = kPartialCount;
  const PartialWireDto<int> partial_item{.value = 42, .local = 17};
  snap.partial_wire_json = rfl::json::write(partial_item);
  return snap;
}

}  // namespace test_wire_meta_docs
