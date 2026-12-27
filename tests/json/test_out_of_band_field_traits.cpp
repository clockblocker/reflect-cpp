#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_out_of_band_field_traits {

// ---------------------------------------------------------------------------
// 1. NVIDIA/cuda-quantum pattern: scoped struct-level default_if_missing
//    (eliminates shadow Options structs & rfl::DefaultVal wrapping)
// ---------------------------------------------------------------------------
struct QuakeUnmappedProfile {
  bool supportResourceCounts = true;
  bool emitQir = false;
  int optimizationLevel = 2;
  std::optional<std::string> baseProfile = std::nullopt;
};

struct TargetConfigOuter {
  std::string targetName;
  QuakeUnmappedProfile profile;
};

// ---------------------------------------------------------------------------
// 2. NVIDIA/cuda-quantum pattern: per-field rename + default_if_missing +
//    description + CamelCaseToKebabCase (explicit rename beats casing!)
// ---------------------------------------------------------------------------
struct BackendFeatureMap {
  std::string backendName;
  bool isDefault = false;
  int maxQubits = 32;
  bool enableFastSim = true;
};

// ---------------------------------------------------------------------------
// 3. openmoq/moqx & slang-server pattern: skip_write secret redaction,
//    skip_read+skip_write non-serializable raw pointer / handle, and
//    skip_read output-only field
// ---------------------------------------------------------------------------
struct ServiceConnection {
  std::string endpoint;
  std::string apiSecret;
  int computedScore = 7;
  void* runtimeHandle = nullptr;
};

// ---------------------------------------------------------------------------
// 4. games-on-whales/wolf pattern: non-default-constructible struct with
//    required rfl::Ref + per-field default_if_missing & skip_read/skip_write
// ---------------------------------------------------------------------------
struct RequiredId {
  using ReflectionType = int;
  int value;
  RequiredId() = delete;
  explicit RequiredId(int _v) : value(_v) {}
  int reflection() const { return value; }
};

struct NonDefaultRunner {
  RequiredId runnerId;
  bool startVirtualCompositor = true;
  int cachedFd = 0;
};

// ---------------------------------------------------------------------------
// 5. TaggedUnion alternative with Metadata<Alt> (struct default_if_missing +
//    per-field rename + skip_write; discriminator stays required!)
// ---------------------------------------------------------------------------
struct QuantumProfileV2 {
  using Tag = rfl::Literal<"v2">;
  bool isDefault = true;
  int maxShots = 1024;
  std::string internalTag = "internal";
};

struct QuantumProfileV1 {
  using Tag = rfl::Literal<"v1">;
  std::string legacyName;
};

using QuantumProfileUnion =
    rfl::TaggedUnion<"version", QuantumProfileV1, QuantumProfileV2>;

// ---------------------------------------------------------------------------
// 6. Flatten<Sub> + AddStructName + NoFieldNames with Metadata<Outer>
// ---------------------------------------------------------------------------
struct CommonFields {
  std::string hostName;
  int portNum = 8080;
};

struct FlattenedService {
  rfl::Flatten<CommonFields> common;
  bool isPrimary = false;
};

struct PositionalRecord {
  int id = 1;
  int skippedCache = 42;
  std::string label = "default";
};

}  // namespace test_out_of_band_field_traits

template <>
struct rfl::Metadata<test_out_of_band_field_traits::QuakeUnmappedProfile> {
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::Metadata<test_out_of_band_field_traits::BackendFeatureMap> {
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "isDefault",
       .description = "Selects the default backend when unspecified.",
       .rename = "default",
       .default_if_missing = true},
      {.name = "maxQubits",
       .description = "Maximum qubit count supported.",
       .default_if_missing = true},
  }};
};

template <>
struct rfl::Metadata<test_out_of_band_field_traits::ServiceConnection> {
  static constexpr std::array<rfl::FieldMeta, 3> fields = {{
      {.name = "apiSecret", .skip_write = true},
      {.name = "computedScore", .skip_read = true},
      {.name = "runtimeHandle", .skip_read = true, .skip_write = true},
  }};
};

template <>
struct rfl::Metadata<test_out_of_band_field_traits::NonDefaultRunner> {
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "startVirtualCompositor",
       .rename = "start_virtual_compositor",
       .default_if_missing = true},
      {.name = "cachedFd", .skip_read = true, .skip_write = true},
  }};
};

template <>
struct rfl::Metadata<test_out_of_band_field_traits::QuantumProfileV2> {
  static constexpr bool default_if_missing = true;
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "isDefault", .rename = "default"},
      {.name = "internalTag", .skip_write = true},
  }};
};

template <>
struct rfl::Metadata<test_out_of_band_field_traits::FlattenedService> {
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "portNum", .rename = "port", .default_if_missing = true},
      {.name = "isPrimary", .default_if_missing = true},
  }};
};

template <>
struct rfl::Metadata<test_out_of_band_field_traits::PositionalRecord> {
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "skippedCache", .skip_read = true, .skip_write = true},
      {.name = "label", .default_if_missing = true},
  }};
};

namespace test_out_of_band_field_traits {

namespace {

rfl::Generic::Object sole_def_object(const std::string& _schema_json,
                                     const std::string& _def_name) {
  const auto doc = rfl::json::read<rfl::Generic>(_schema_json).value();
  const auto defs =
      doc.to_object().value().get("$defs").value().to_object().value();
  if (const auto direct = defs.get(_def_name)) {
    return direct.value().to_object().value();
  }
  const std::string fq = "test_out_of_band_field_traits__" + _def_name;
  return defs.get(fq).value().to_object().value();
}

}  // namespace

TEST(json, test_oob_scoped_struct_default_if_missing) {
  // Inner QuakeUnmappedProfile defaults all omitted fields via Metadata,
  // while TargetConfigOuter keeps its own fields strictly required!
  const std::string input =
      R"({"target-name":"nvidia","profile":{"emit-qir":true}})";

  // Direct JSON fast path
  const auto direct =
      rfl::json::read<TargetConfigOuter, rfl::CamelCaseToKebabCase>(input);
  ASSERT_TRUE(direct) << direct.error().what();
  EXPECT_EQ(direct->targetName, "nvidia");
  EXPECT_TRUE(direct->profile.supportResourceCounts);
  EXPECT_TRUE(direct->profile.emitQir);
  EXPECT_EQ(direct->profile.optimizationLevel, 2);
  EXPECT_FALSE(direct->profile.baseProfile.has_value());

  // DOM fallback path (via NoDuplicateKeys) must match 100%
  const auto dom =
      rfl::json::read<TargetConfigOuter, rfl::CamelCaseToKebabCase,
                      rfl::NoDuplicateKeys>(input);
  ASSERT_TRUE(dom) << dom.error().what();
  EXPECT_EQ(dom->targetName, "nvidia");
  EXPECT_TRUE(dom->profile.supportResourceCounts);
  EXPECT_TRUE(dom->profile.emitQir);
  EXPECT_EQ(dom->profile.optimizationLevel, 2);

  // Outer required fields must STILL fail when missing!
  const auto missing_outer_direct =
      rfl::json::read<TargetConfigOuter, rfl::CamelCaseToKebabCase>(
          R"({"profile":{}})");
  ASSERT_FALSE(missing_outer_direct);
  EXPECT_NE(missing_outer_direct.error().what().find("target-name"),
            std::string::npos);

  const auto missing_outer_dom =
      rfl::json::read<TargetConfigOuter, rfl::CamelCaseToKebabCase,
                      rfl::NoDuplicateKeys>(R"({"profile":{}})");
  ASSERT_FALSE(missing_outer_dom);
  EXPECT_NE(missing_outer_dom.error().what().find("target-name"),
            std::string::npos);

  // Empty profile object succeeds and preserves all C++ defaults.
  const auto empty_profile =
      rfl::json::read<QuakeUnmappedProfile, rfl::CamelCaseToKebabCase>("{}");
  ASSERT_TRUE(empty_profile) << empty_profile.error().what();
  EXPECT_TRUE(empty_profile->supportResourceCounts);
  EXPECT_FALSE(empty_profile->emitQir);
  EXPECT_EQ(empty_profile->optimizationLevel, 2);

  // Schema: Outer requires ["target-name", "profile"], Inner requires [] and
  // emits default values for non-optional fields.
  const auto schema_str =
      rfl::json::to_schema<TargetConfigOuter, rfl::CamelCaseToKebabCase>();
  const auto outer_def = sole_def_object(schema_str, "TargetConfigOuter");
  const auto outer_req = outer_def.get("required").value().to_array().value();
  EXPECT_EQ(outer_req.size(), 2U);

  const auto inner_def = sole_def_object(schema_str, "QuakeUnmappedProfile");
  const auto inner_req = inner_def.get("required").value().to_array().value();
  EXPECT_TRUE(inner_req.empty());
  const auto inner_props =
      inner_def.get("properties").value().to_object().value();
  EXPECT_EQ(inner_props.get("support-resource-counts")
                .value()
                .to_object()
                .value()
                .get("default")
                .value()
                .to_bool()
                .value(),
            true);
  EXPECT_EQ(inner_props.get("optimization-level")
                .value()
                .to_object()
                .value()
                .get("default")
                .value()
                .to_int()
                .value(),
            2);
}

TEST(json, test_oob_per_field_rename_default_and_casing_parity) {
  // Only required fields provided ("backend-name", "enable-fast-sim").
  // Omitted defaulted fields ("default", "max-qubits") keep C++ initializers.
  const std::string minimal =
      R"({"backend-name":"custatevec","enable-fast-sim":false})";

  const auto direct =
      rfl::json::read<BackendFeatureMap, rfl::CamelCaseToKebabCase>(minimal);
  ASSERT_TRUE(direct) << direct.error().what();
  EXPECT_EQ(direct->backendName, "custatevec");
  EXPECT_FALSE(direct->isDefault);
  EXPECT_EQ(direct->maxQubits, 32);
  EXPECT_FALSE(direct->enableFastSim);

  const auto dom =
      rfl::json::read<BackendFeatureMap, rfl::CamelCaseToKebabCase,
                      rfl::NoDuplicateKeys>(minimal);
  ASSERT_TRUE(dom) << dom.error().what();
  EXPECT_EQ(dom->backendName, "custatevec");
  EXPECT_FALSE(dom->isDefault);
  EXPECT_EQ(dom->maxQubits, 32);
  EXPECT_FALSE(dom->enableFastSim);

  // Explicit rename "default" is written and read without case mangling.
  const std::string full =
      R"({"backend-name":"mqpu","default":true,"max-qubits":64,"enable-fast-sim":true})";
  const auto direct_full =
      rfl::json::read<BackendFeatureMap, rfl::CamelCaseToKebabCase,
                      rfl::NoExtraFields>(full);
  ASSERT_TRUE(direct_full) << direct_full.error().what();
  EXPECT_TRUE(direct_full->isDefault);
  EXPECT_EQ(direct_full->maxQubits, 64);

  const std::string written_direct =
      rfl::json::write<rfl::CamelCaseToKebabCase>(*direct_full);
  EXPECT_EQ(written_direct, full);

  // Missing required field ("enable-fast-sim") still fails on both paths!
  const auto missing_req_direct =
      rfl::json::read<BackendFeatureMap, rfl::CamelCaseToKebabCase>(
          R"({"backend-name":"mqpu"})");
  ASSERT_FALSE(missing_req_direct);
  EXPECT_NE(missing_req_direct.error().what().find("enable-fast-sim"),
            std::string::npos);

  const auto missing_req_dom =
      rfl::json::read<BackendFeatureMap, rfl::CamelCaseToKebabCase,
                      rfl::NoDuplicateKeys>(R"({"backend-name":"mqpu"})");
  ASSERT_FALSE(missing_req_dom);
  EXPECT_NE(missing_req_dom.error().what().find("enable-fast-sim"),
            std::string::npos);

  // Schema checks: wire name "default" carries BOTH description and default,
  // and only "backend-name" & "enable-fast-sim" are required.
  const auto schema_str =
      rfl::json::to_schema<BackendFeatureMap, rfl::CamelCaseToKebabCase>();
  const auto def = sole_def_object(schema_str, "BackendFeatureMap");
  const auto props = def.get("properties").value().to_object().value();
  const auto def_prop = props.get("default").value().to_object().value();
  EXPECT_EQ(def_prop.get("description").value().to_string().value(),
            "Selects the default backend when unspecified.");
  EXPECT_EQ(def_prop.get("default").value().to_bool().value(), false);
  const auto maxq_prop = props.get("max-qubits").value().to_object().value();
  EXPECT_EQ(maxq_prop.get("default").value().to_int().value(), 32);

  const auto req = def.get("required").value().to_array().value();
  ASSERT_EQ(req.size(), 2U);
  EXPECT_EQ(req[0].to_string().value(), "backend-name");
  EXPECT_EQ(req[1].to_string().value(), "enable-fast-sim");

  // Even without any processors, Metadata rename + description stays matched!
  const auto plain_schema = rfl::json::to_schema<BackendFeatureMap>();
  const auto plain_def = sole_def_object(plain_schema, "BackendFeatureMap");
  const auto plain_props =
      plain_def.get("properties").value().to_object().value();
  EXPECT_EQ(plain_props.get("default")
                .value()
                .to_object()
                .value()
                .get("description")
                .value()
                .to_string()
                .value(),
            "Selects the default backend when unspecified.");
}

TEST(json, test_oob_skip_read_and_skip_write_including_non_serializable) {
  int dummy_resource = 123;
  ServiceConnection conn{.endpoint = "https://api.example",
                         .apiSecret = "super-secret-token",
                         .computedScore = 99,
                         .runtimeHandle = &dummy_resource};

  // Write omits apiSecret (skip_write) and runtimeHandle (skip_read+skip_write)
  // while keeping endpoint and computedScore (skip_read only).
  const std::string written = rfl::json::write(conn);
  EXPECT_EQ(written,
            R"({"endpoint":"https://api.example","computedScore":99})");
  EXPECT_EQ(written.find("super-secret-token"), std::string::npos);
  EXPECT_EQ(written.find("runtimeHandle"), std::string::npos);

  // Read parses apiSecret, ignores computedScore & runtimeHandle (preserving
  // C++ in-class defaults 7 and nullptr), on BOTH Direct and DOM paths!
  const std::string wire =
      R"({"endpoint":"https://rpc.local","apiSecret":"tok","computedScore":999,"runtimeHandle":{"ignored":true}})";

  const auto direct = rfl::json::read<ServiceConnection, rfl::NoExtraFields>(wire);
  ASSERT_TRUE(direct) << direct.error().what();
  EXPECT_EQ(direct->endpoint, "https://rpc.local");
  EXPECT_EQ(direct->apiSecret, "tok");
  EXPECT_EQ(direct->computedScore, 7);
  EXPECT_EQ(direct->runtimeHandle, nullptr);

  const auto dom =
      rfl::json::read<ServiceConnection, rfl::NoExtraFields,
                      rfl::NoDuplicateKeys>(wire);
  ASSERT_TRUE(dom) << dom.error().what();
  EXPECT_EQ(dom->endpoint, "https://rpc.local");
  EXPECT_EQ(dom->apiSecret, "tok");
  EXPECT_EQ(dom->computedScore, 7);
  EXPECT_EQ(dom->runtimeHandle, nullptr);

  // Read with skip_read fields completely omitted also succeeds.
  const auto minimal = rfl::json::read<ServiceConnection>(
      R"({"endpoint":"https://rpc.local","apiSecret":"tok"})");
  ASSERT_TRUE(minimal) << minimal.error().what();
  EXPECT_EQ(minimal->computedScore, 7);
  EXPECT_EQ(minimal->runtimeHandle, nullptr);

  // apiSecret is still REQUIRED on read (skip_write only, not skip_read!).
  const auto missing_secret =
      rfl::json::read<ServiceConnection>(R"({"endpoint":"https://rpc.local"})");
  ASSERT_FALSE(missing_secret);
  EXPECT_NE(missing_secret.error().what().find("apiSecret"), std::string::npos);

  // Default DirectionMode::input schema includes apiSecret (required on read)
  // and omits computedScore (skip_read) & runtimeHandle (skip_read+skip_write).
  const auto input_schema_str = rfl::json::to_schema<ServiceConnection>();
  const auto input_def = sole_def_object(input_schema_str, "ServiceConnection");
  const auto input_props =
      input_def.get("properties").value().to_object().value();
  EXPECT_TRUE(input_props.get("endpoint").has_value());
  EXPECT_TRUE(input_props.get("apiSecret").has_value());
  EXPECT_FALSE(input_props.get("computedScore").has_value());
  EXPECT_FALSE(input_props.get("runtimeHandle").has_value());
  const auto input_req = input_def.get("required").value().to_array().value();
  ASSERT_EQ(input_req.size(), 2U);
  EXPECT_EQ(input_req[0].to_string().value(), "endpoint");
  EXPECT_EQ(input_req[1].to_string().value(), "apiSecret");

  // DirectionMode::output schema omits apiSecret (skip_write) & runtimeHandle
  // and includes endpoint & computedScore (both required on output).
  constexpr auto kOutputPolicy = rfl::parsing::schema::Policy{
      .direction = rfl::parsing::schema::DirectionMode::output};
  const auto out_def_obj =
      rfl::schema::make_with_policy<kOutputPolicy, ServiceConnection>();
  const auto output_schema_str = rfl::json::to_schema_internal_schema(
      out_def_obj, rfl::json::WriteFlags{});
  const auto output_def =
      sole_def_object(output_schema_str, "ServiceConnection");
  const auto output_props =
      output_def.get("properties").value().to_object().value();
  EXPECT_TRUE(output_props.get("endpoint").has_value());
  EXPECT_TRUE(output_props.get("computedScore").has_value());
  EXPECT_FALSE(output_props.get("apiSecret").has_value());
  EXPECT_FALSE(output_props.get("runtimeHandle").has_value());
  const auto output_req = output_def.get("required").value().to_array().value();
  ASSERT_EQ(output_req.size(), 2U);
  EXPECT_EQ(output_req[0].to_string().value(), "endpoint");
  EXPECT_EQ(output_req[1].to_string().value(), "computedScore");
}

TEST(json, test_oob_non_default_constructible_struct_per_field_defaults) {
  static_assert(!std::is_default_constructible_v<NonDefaultRunner>);

  // Omitted default_if_missing and skip_read fields value-initialize cleanly!
  const auto direct =
      rfl::json::read<NonDefaultRunner>(R"({"runnerId":42})");
  ASSERT_TRUE(direct) << direct.error().what();
  EXPECT_EQ(direct->runnerId.value, 42);
  EXPECT_FALSE(direct->startVirtualCompositor);
  EXPECT_EQ(direct->cachedFd, 0);

  const auto dom =
      rfl::json::read<NonDefaultRunner, rfl::NoDuplicateKeys>(
          R"({"runnerId":42})");
  ASSERT_TRUE(dom) << dom.error().what();
  EXPECT_EQ(dom->runnerId.value, 42);
  EXPECT_FALSE(dom->startVirtualCompositor);
  EXPECT_EQ(dom->cachedFd, 0);

  // Present skip_read key on non-default-constructible struct must NOT trigger
  // UB or overwrite the slot — both Direct and DOM!
  const auto direct_with_skip =
      rfl::json::read<NonDefaultRunner, rfl::NoExtraFields>(
          R"({"runnerId":7,"start_virtual_compositor":true,"cachedFd":999})");
  ASSERT_TRUE(direct_with_skip) << direct_with_skip.error().what();
  EXPECT_EQ(direct_with_skip->runnerId.value, 7);
  EXPECT_TRUE(direct_with_skip->startVirtualCompositor);
  EXPECT_EQ(direct_with_skip->cachedFd, 0);

  const auto dom_with_skip =
      rfl::json::read<NonDefaultRunner, rfl::NoExtraFields,
                      rfl::NoDuplicateKeys>(
          R"({"runnerId":7,"start_virtual_compositor":true,"cachedFd":999})");
  ASSERT_TRUE(dom_with_skip) << dom_with_skip.error().what();
  EXPECT_EQ(dom_with_skip->runnerId.value, 7);
  EXPECT_TRUE(dom_with_skip->startVirtualCompositor);
  EXPECT_EQ(dom_with_skip->cachedFd, 0);

  // Write uses renamed wire key and omits cachedFd.
  EXPECT_EQ(rfl::json::write(*direct_with_skip),
            R"({"runnerId":7,"start_virtual_compositor":true})");

  // Schema keeps runnerId required and marks start_virtual_compositor optional.
  const auto schema_str = rfl::json::to_schema<NonDefaultRunner>();
  const auto def = sole_def_object(schema_str, "NonDefaultRunner");
  const auto req = def.get("required").value().to_array().value();
  ASSERT_EQ(req.size(), 1U);
  EXPECT_EQ(req[0].to_string().value(), "runnerId");
}

TEST(json, test_oob_tagged_union_and_flatten_and_add_struct_name) {
  // TaggedUnion alternative with Metadata<QuantumProfileV2>:
  // empty body (just discriminator) fills defaults; write omits internalTag
  // and uses renamed "default" key.
  const auto direct_tu =
      rfl::json::read<QuantumProfileUnion, rfl::CamelCaseToKebabCase>(
          R"({"version":"v2"})");
  ASSERT_TRUE(direct_tu) << direct_tu.error().what();
  const auto* v2 = rfl::get_if<QuantumProfileV2>(&direct_tu->variant());
  ASSERT_NE(v2, nullptr);
  EXPECT_TRUE(v2->isDefault);
  EXPECT_EQ(v2->maxShots, 1024);
  EXPECT_EQ(v2->internalTag, "internal");

  const std::string tu_written =
      rfl::json::write<rfl::CamelCaseToKebabCase>(*direct_tu);
  EXPECT_EQ(tu_written, R"({"version":"v2","default":true,"max-shots":1024})");

  // Input schema for TaggedUnion keeps discriminator "version" required on V2
  // while defaulting V2's fields; Output schema omits internal-tag (skip_write).
  const auto tu_schema =
      rfl::json::to_schema<QuantumProfileUnion, rfl::CamelCaseToKebabCase>();
  EXPECT_NE(tu_schema.find("\"default\""), std::string::npos);
  EXPECT_NE(tu_schema.find("\"required\":[\"version\"]"), std::string::npos);
  constexpr auto kTuOutPolicy = rfl::parsing::schema::Policy{
      .direction = rfl::parsing::schema::DirectionMode::output};
  const auto tu_out_schema = rfl::json::to_schema_internal_schema(
      rfl::schema::make_with_policy<kTuOutPolicy, QuantumProfileUnion,
                                    rfl::CamelCaseToKebabCase>(),
      rfl::json::WriteFlags{});
  EXPECT_EQ(tu_out_schema.find("internal-tag"), std::string::npos)
      << tu_out_schema;

  // Flatten<Sub> + AddStructName + CamelCaseToKebabCase:
  const auto flat_res =
      rfl::json::read<FlattenedService, rfl::AddStructName<"kind">,
                      rfl::CamelCaseToKebabCase>(
          R"({"kind":"FlattenedService","host-name":"localhost"})");
  ASSERT_TRUE(flat_res) << flat_res.error().what();
  EXPECT_EQ(flat_res->common.value().hostName, "localhost");
  EXPECT_EQ(flat_res->common.value().portNum, 8080);
  EXPECT_FALSE(flat_res->isPrimary);

  const std::string flat_written =
      rfl::json::write<rfl::AddStructName<"kind">, rfl::CamelCaseToKebabCase>(
          *flat_res);
  EXPECT_EQ(
      flat_written,
      R"({"kind":"FlattenedService","host-name":"localhost","port":8080,"is-primary":false})");

  // NoFieldNames write preserves positional slot with null (without serializing
  // the skipped value) and round-trips cleanly on read (A-P0-2).
  PositionalRecord rec{.id = 9, .skippedCache = 999, .label = "custom"};
  const auto pos_wire = rfl::json::write<rfl::NoFieldNames>(rec);
  EXPECT_EQ(pos_wire, R"([9,null,"custom"])");
  const auto pos_back =
      rfl::json::read<PositionalRecord, rfl::NoFieldNames>(pos_wire);
  ASSERT_TRUE(pos_back) << pos_back.error().what();
  EXPECT_EQ(pos_back->id, 9);
  EXPECT_EQ(pos_back->skippedCache, 42);
  EXPECT_EQ(pos_back->label, "custom");
}

}  // namespace test_out_of_band_field_traits

namespace test_out_of_band_field_traits {
struct OrderedProjection {
  int hidden = 17;
  int visible;
};
}  // namespace test_out_of_band_field_traits

template <>
struct rfl::Metadata<test_out_of_band_field_traits::OrderedProjection> {
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "hidden", .skip_read = true, .skip_write = true},
  }};
};

TEST(WireMetadata, OrderedProjectionRespectsFirstFieldSkip) {
  using Row = test_out_of_band_field_traits::OrderedProjection;
  const auto rows = rfl::json::read<std::vector<Row>>(
      R"([{"hidden":99,"visible":1},{"hidden":98,"visible":2}])");
  ASSERT_TRUE(rows);
  ASSERT_EQ(rows->size(), 2U);
  EXPECT_EQ(rows->at(0).hidden, 17);
  EXPECT_EQ(rows->at(1).hidden, 17);
  EXPECT_EQ(rfl::json::write(*rows), R"([{"visible":1},{"visible":2}])");
}
