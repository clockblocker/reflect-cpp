// Runtime-only TU: deliberately does NOT include wire_meta_docs_fixture_docs.hpp,
// <rfl/Documentation.hpp>, or <rfl/SchemaName.hpp>. Exercises all codecs and
// projections with <rfl/WireMetadata.hpp> only, and snapshots undocumented
// schemas/introspection to prove ODR parity with linked exporter TUs.

#include "wire_meta_docs_fixture_dto.hpp"

#include <rfl/AddStructName.hpp>
#include <rfl/Extend.hpp>
#include <rfl/NoDuplicateKeys.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Required.hpp>
#include <rfl/SnakeCaseToCamelCase.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#ifdef REFLECTCPP_NATIVE_MSGPACK
#include <rfl/msgpack/native.hpp>
#endif
#include <rfl/to_generic.hpp>
#include <string>

namespace test_wire_meta_docs {

namespace {

std::string summarize_shared_introspect() {
  std::string out;
  rfl::for_each_field<SharedWireDto>([&](const auto& fd) {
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

bool exercise_all_codecs_and_projections() {
  // 1. Direct JSON fast path + DOM fallback (NoDuplicateKeys) + MsgPack
  //    (standard maps and msgpackr records) + Generic for SharedWireDto.
  const SharedWireDto src{
      .max_clients = 64,
      .display_name = "alpha",
      .write_secret = "never-on-wire",
      .runtime_counter = 1234,
      .nullable_port = 8080,
      .optional_flag = true,
      .required_nullable = std::nullopt,
  };

  const std::string j = rfl::json::write(src);
  if (j.find("maxClients") == std::string::npos ||
      j.find("max_clients") != std::string::npos ||
      j.find("write_secret") != std::string::npos ||
      j.find("runtime_counter") != std::string::npos) {
    return false;
  }

  // Omitting maxClients (default_if_missing) + passing runtime_counter
  // (skip_read) + passing write_secret (not skip_read) + explicit null
  // required_nullable.
  const std::string wire_in =
      R"({"display_name":"beta","write_secret":"from-wire","runtime_counter":777,"required_nullable":null})";

  const auto from_direct = rfl::json::read<SharedWireDto>(wire_in);
  if (!from_direct || from_direct->max_clients != 32 ||
      from_direct->display_name != "beta" ||
      from_direct->write_secret != "from-wire" ||
      from_direct->runtime_counter != 99 ||
      from_direct->nullable_port.has_value() ||
      from_direct->optional_flag.has_value() ||
      from_direct->required_nullable.value().has_value()) {
    return false;
  }

  // DOM fallback path (NoDuplicateKeys forces Parser_default/NamedTupleParser).
  const auto from_dom =
      rfl::json::read<SharedWireDto, rfl::NoDuplicateKeys>(wire_in);
  if (!from_dom || from_dom->max_clients != 32 ||
      from_dom->write_secret != "from-wire" ||
      from_dom->runtime_counter != 99) {
    return false;
  }

  // Missing Present<optional> must fail on BOTH direct JSON and MsgPack.
  const std::string missing_present = R"({"display_name":"beta"})";
  if (rfl::json::read<SharedWireDto>(missing_present).has_value()) {
    return false;
  }

#ifdef REFLECTCPP_NATIVE_MSGPACK
  // Native MessagePack (standard maps + msgpackr records).
  // `write_secret` has skip_write=true only, so `mp_std` omits `write_secret`;
  // reading `mp_std` strictly fails for missing `write_secret`, while reading
  // with DefaultIfMissing (or reading an input containing `write_secret`)
  // succeeds identically to JSON.
  const auto mp_std = rfl::msgpack::native::write(src);
  if (rfl::msgpack::native::read<SharedWireDto>(mp_std).has_value()) {
    return false;
  }
  const auto from_mp_std =
      rfl::msgpack::native::read<SharedWireDto, rfl::DefaultIfMissing>(mp_std);
  if (!from_mp_std || from_mp_std->max_clients != 64 ||
      from_mp_std->display_name != "alpha" ||
      from_mp_std->write_secret != "hidden" ||
      from_mp_std->runtime_counter != 99 ||
      from_mp_std->nullable_port != 8080 ||
      from_mp_std->optional_flag.value() != true) {
    return false;
  }

  // Also test MsgPack read WITHOUT DefaultIfMissing when write_secret IS
  // present on the wire (omitting default_if_missing maxClients and passing
  // skip_read runtime_counter).
  const auto wire_in_gen = rfl::json::read<rfl::Generic>(wire_in);
  if (!wire_in_gen) return false;
  const auto mp_wire_in = rfl::msgpack::native::write(*wire_in_gen);
  const auto from_mp_strict =
      rfl::msgpack::native::read<SharedWireDto>(mp_wire_in);
  if (!from_mp_strict || from_mp_strict->max_clients != 32 ||
      from_mp_strict->display_name != "beta" ||
      from_mp_strict->write_secret != "from-wire" ||
      from_mp_strict->runtime_counter != 99) {
    return false;
  }

  const auto mp_rec = rfl::msgpack::native::write(
      src, rfl::msgpack::native::WriteOptions{.msgpackr_records = true});
  const auto from_mp_rec =
      rfl::msgpack::native::read<SharedWireDto, rfl::DefaultIfMissing>(mp_rec);
  if (!from_mp_rec || from_mp_rec->max_clients != 64 ||
      from_mp_rec->runtime_counter != 99) {
    return false;
  }
#endif

  // Generic codec parity.
  const auto gen = rfl::to_generic(src);
  if (rfl::from_generic<SharedWireDto>(gen).has_value()) return false;
  const auto from_gen =
      rfl::from_generic<SharedWireDto, rfl::DefaultIfMissing>(gen);
  if (!from_gen || from_gen->max_clients != 64 ||
      from_gen->write_secret != "hidden" || from_gen->runtime_counter != 99) {
    return false;
  }

  // 2. SwapRenameDto across JSON + MsgPack + Generic.
  const SwapRenameDto sw{.a = 10, .b = 20};
  const std::string sw_json = rfl::json::write(sw);
  if (sw_json != R"({"b":10,"a":20})") return false;
  const auto sw_back = rfl::json::read<SwapRenameDto>(sw_json);
  if (!sw_back || sw_back->a != 10 || sw_back->b != 20) return false;
#ifdef REFLECTCPP_NATIVE_MSGPACK
  const auto sw_mp = rfl::msgpack::native::read<SwapRenameDto>(
      rfl::msgpack::native::write(sw));
  if (!sw_mp || sw_mp->a != 10 || sw_mp->b != 20) return false;
#endif

  // 3. StructDefaultDto (struct-level default_if_missing + field rename) across
  //    JSON + MsgPack + Generic.
  const auto def_j = rfl::json::read<StructDefaultDto>("{}");
  if (!def_j || def_j->width != 1920 || def_j->height != 1080 ||
      def_j->label != "hd") {
    return false;
  }
  const auto def_j2 =
      rfl::json::read<StructDefaultDto>(R"({"presetLabel":"4k"})");
  if (!def_j2 || def_j2->width != 1920 || def_j2->label != "4k") return false;
#ifdef REFLECTCPP_NATIVE_MSGPACK
  const auto empty_mp = rfl::msgpack::native::write(rfl::NamedTuple<>{});
  const auto def_mp = rfl::msgpack::native::read<StructDefaultDto>(empty_mp);
  if (!def_mp || def_mp->width != 1920 || def_mp->label != "hd") return false;
#endif

  // 4. Projections: Partial, Required, Readonly, Pick, Omit, Extend honor
  //    WireMetadata renames.
  using PartialTracks = rfl::Partial<ReadonlyWireTarget>;
  using RequiredTracks = rfl::Required<PartialTracks>;
  using PickedTrack1 = rfl::Pick<ReadonlyWireTarget, "1">;
  using OmittedTrack2 = rfl::Omit<ReadonlyWireTarget, "2">;
  using ExtendedTracks =
      rfl::Extend<PickedTrack1, rfl::Field<"extra", int>>;
  static_assert(std::is_same_v<PickedTrack1, OmittedTrack2>);

  const auto p_tracks = rfl::json::read<PartialTracks>(R"({"1":false})");
  if (!p_tracks || !p_tracks->get<"1">().has_value() ||
      p_tracks->get<"1">().value() != false ||
      p_tracks->get<"2">().has_value()) {
    return false;
  }
  if (rfl::json::read<RequiredTracks>(R"({"1":false})").has_value()) {
    return false;
  }
  const auto r_tracks =
      rfl::json::read<RequiredTracks>(R"({"1":false,"2":true})");
  if (!r_tracks || r_tracks->get<"1">() != false ||
      r_tracks->get<"2">() != true) {
    return false;
  }

  const ReadonlyWireTarget raw_tracks{.track1 = true, .track2 = false};
  const rfl::Readonly<ReadonlyWireTarget> ro_tracks(raw_tracks);
  if (rfl::json::write(ro_tracks) != R"({"1":true,"2":false})") return false;
  const auto picked = rfl::pick<"1">(raw_tracks);
  if (rfl::json::write(picked) != R"({"1":true})") return false;
  const auto ext = rfl::extend(picked, rfl::make_field<"extra">(5));
  static_assert(std::is_same_v<decltype(ext), const ExtendedTracks>);
  if (rfl::json::write(ext) != R"({"1":true,"extra":5})") return false;

  // 5. TaggedUnion alternative with WireMetadata.
  using TaggedChoice = rfl::TaggedUnion<"kind", TaggedAltA, TaggedAltB>;
  const auto tu_read =
      rfl::json::read<TaggedChoice>(R"({"kind":"TaggedAltA"})");
  if (!tu_read) return false;
  const auto* alt_a = rfl::get_if<TaggedAltA>(&tu_read->variant());
  if (!alt_a || alt_a->alpha_count != 7) return false;
  if (rfl::json::write(*tu_read) != R"({"kind":"TaggedAltA","alphaCount":7})") {
    return false;
  }

  // 6. WireMetadata rename takes precedence over SnakeCaseToCamelCase.
  const auto camel_written =
      rfl::json::write<rfl::SnakeCaseToCamelCase>(src);
  if (camel_written.find(R"("maxClients":64)") == std::string::npos ||
      camel_written.find(R"("displayName":"alpha")") == std::string::npos) {
    return false;
  }

  return true;
}

}  // namespace

RuntimeTuSnapshot collect_runtime_tu_snapshot() {
  RuntimeTuSnapshot snap;
  snap.shared_json = rfl::json::write(SharedWireDto{});
  snap.shared_schema = rfl::json::to_schema<SharedWireDto>();
  snap.swap_json = rfl::json::write(SwapRenameDto{});
  snap.swap_schema = rfl::json::to_schema<SwapRenameDto>();
  snap.flattened_schema =
      rfl::json::to_schema<FlattenedRequestDto, rfl::SnakeCaseToCamelCase>();
  snap.out_of_line_schema = rfl::json::to_schema<OutOfLineProseDto>();
  snap.shared_introspect_summary = summarize_shared_introspect();
  // Deliberately inspect PartialWireDto<int> WITHOUT touching
  // WireMetadata<PartialWireDto<int>>::fields[0] first.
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
  snap.codecs_and_projections_ok = exercise_all_codecs_and_projections();
  return snap;
}

}  // namespace test_wire_meta_docs
