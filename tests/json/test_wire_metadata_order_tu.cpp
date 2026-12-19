// Reverse include-order TU: includes <rfl/json.hpp> and <rfl/introspect.hpp>
// FIRST, then the DTO header, then the exporter documentation header. Proves
// neither include order nor specialization visibility changes shared
// undocumented definitions or documented catalog results.

#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#ifdef REFLECTCPP_NATIVE_MSGPACK
#include <rfl/msgpack/native.hpp>
#endif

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
  // Explicitly touch WireMetadata<PartialWireDto<int>>::fields[0] BEFORE
  // calling wire_metadata / json::write / msgpack::native::write_into so this
  // TU contrasts with test_wire_metadata_runtime_tu.cpp (which does not).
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
  snap.shared_undoc_introspect = summarize_shared();
  snap.shared_doc_introspect =
      summarize_shared<rfl::CatalogDocs<FixtureCatalog>>();
  constexpr std::size_t kPartialCount =
      rfl::wire_metadata<PartialWireDto<int>>().size();
  snap.partial_wire_meta_count = kPartialCount;
  const PartialWireDto<int> partial_item{.value = 42, .local = 17};
  snap.partial_wire_json = rfl::json::write(partial_item);
#ifdef REFLECTCPP_NATIVE_MSGPACK
  std::string partial_mp;
  rfl::msgpack::native::write_into(partial_item, partial_mp);
  snap.partial_wire_mp_ok = (partial_mp == "\x81\xa4word\x2a");
#else
  snap.partial_wire_mp_ok = true;
#endif
  return snap;
}

}  // namespace test_wire_meta_docs
