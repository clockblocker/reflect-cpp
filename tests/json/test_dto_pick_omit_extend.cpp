#include <gtest/gtest.h>

#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>

namespace test_dto_pick_omit_extend {

struct Volume {
  int percent;
  bool muted;
  int hidden;
};

struct ValidatedUser {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>> name;
  rfl::Validator<int, rfl::Minimum<0>, rfl::Maximum<100>> level;
  std::string secret_token;
};

struct AuditMeta {
  std::string updated_by;
  int revision;
};

struct RenamedRuntimeServer {
  std::string hostName;
  rfl::Rename<"max_clients", int> maxClients = 16;
  std::string apiSecret;
  void* runtimeHandle = nullptr;
};

struct DescribedVolume {
  rfl::Description<"Volume percentage 0..100", int> percent;
  rfl::Deprecated<"Use mute_state", "Legacy mute flag", bool> muted;
  int hidden;
};

struct UncopyableBag {
  std::string label;
  std::unique_ptr<int> handle;
};

struct EmptyDto {};

TEST(json, test_pick_omit_extend_types_and_roundtrip) {
  using Public = rfl::Omit<Volume, "hidden">;
  using Selected = rfl::Pick<Volume, "percent", "muted">;
  static_assert(std::is_same_v<Public, Selected>);

  // Caller-specified order in Pick is preserved.
  using Reordered = rfl::Pick<Volume, "muted", "percent">;
  static_assert(
      std::is_same_v<Reordered, rfl::NamedTuple<rfl::Field<"muted", bool>,
                                                rfl::Field<"percent", int>>>);

  // Extend with single Field, multiple Fields, NamedTuple, or another struct.
  using Status = rfl::Extend<Public, rfl::Field<"online", bool>>;
  using AuditedStatus = rfl::Extend<Status, AuditMeta>;
  static_assert(Status::size() == 3);
  static_assert(AuditedStatus::size() == 5);

  // Replace a field's type cleanly by composing Omit + Extend.
  using FloatPercent =
      rfl::Extend<rfl::Omit<Public, "percent">, rfl::Field<"percent", double>>;
  static_assert(
      std::is_same_v<FloatPercent,
                     rfl::NamedTuple<rfl::Field<"muted", bool>,
                                     rfl::Field<"percent", double>>>);

  // Empty edge cases.
  static_assert(std::is_same_v<rfl::Pick<Volume>, rfl::NamedTuple<>>);
  static_assert(std::is_same_v<rfl::Omit<Volume, "percent", "muted", "hidden">,
                               rfl::NamedTuple<>>);
  static_assert(
      std::is_same_v<rfl::Omit<Volume>, rfl::named_tuple_t<Volume>>);
  static_assert(
      std::is_same_v<rfl::Extend<Volume>, rfl::named_tuple_t<Volume>>);
  static_assert(
      std::is_same_v<rfl::Extend<EmptyDto, rfl::Field<"flag", bool>>,
                     rfl::NamedTuple<rfl::Field<"flag", bool>>>);

  // Runtime projection + extend + JSON roundtrip.
  const Volume vol{.percent = 75, .muted = false, .hidden = 999};
  const auto pub = rfl::omit<"hidden">(vol);
  const auto sel = rfl::pick<"percent", "muted">(vol);
  EXPECT_EQ(pub, sel);
  EXPECT_EQ(rfl::json::write(pub), R"({"percent":75,"muted":false})");

  const auto st = rfl::extend(pub, rfl::make_field<"online">(true));
  const std::string st_json = rfl::json::write(st);
  EXPECT_EQ(st_json, R"({"percent":75,"muted":false,"online":true})");

  const auto st_back = rfl::json::read<Status>(st_json);
  ASSERT_TRUE(st_back.has_value());
  EXPECT_EQ(st_back->get<"percent">(), 75);
  EXPECT_EQ(st_back->get<"muted">(), false);
  EXPECT_EQ(st_back->get<"online">(), true);

  const auto audited =
      rfl::extend(st, AuditMeta{.updated_by = "ada", .revision = 4});
  EXPECT_EQ(
      rfl::json::write(audited),
      R"({"percent":75,"muted":false,"online":true,"updated_by":"ada","revision":4})");

  // Reconstruct original struct with rfl::from_named_tuple / rfl::as.
  const auto restored =
      rfl::as<Volume>(pub, rfl::make_field<"hidden">(42));
  EXPECT_EQ(restored.percent, 75);
  EXPECT_EQ(restored.muted, false);
  EXPECT_EQ(restored.hidden, 42);
}

TEST(json, test_pick_omit_preserves_validators_and_zero_copy_views) {
  using PublicUser = rfl::Omit<ValidatedUser, "secret_token">;

  const auto ok =
      rfl::json::read<PublicUser>(R"({"name":"Ada","level":50})");
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(ok->get<"name">().value(), "Ada");
  EXPECT_EQ(ok->get<"level">().value(), 50);

  // Validator bounds stay enforced on projected DTOs.
  EXPECT_FALSE(
      rfl::json::read<PublicUser>(R"({"name":"","level":50})").has_value());
  EXPECT_FALSE(
      rfl::json::read<PublicUser>(R"({"name":"Ada","level":101})").has_value());

  const std::string user_schema = rfl::json::to_schema<PublicUser>();
  EXPECT_NE(user_schema.find(R"("minLength":1)"), std::string::npos)
      << user_schema;
  EXPECT_NE(user_schema.find(R"("maximum":100)"), std::string::npos)
      << user_schema;
  EXPECT_EQ(user_schema.find("secret_token"), std::string::npos) << user_schema;

  // Zero-copy pick_view / omit_view work even when unpicked fields are
  // move-only (std::unique_ptr) or non-serializable, and never copy strings.
  UncopyableBag bag{.label = "zero-copy", .handle = std::make_unique<int>(7)};
  const auto pv = rfl::pick_view<"label">(bag);
  EXPECT_EQ(pv.get<"label">(), &bag.label);
  EXPECT_EQ(rfl::json::write(pv), R"({"label":"zero-copy"})");

  const UncopyableBag& cbag = bag;
  const auto cpv = rfl::omit_view<"handle">(cbag);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(cpv.get<"label">())>,
                     const std::string*>);
  EXPECT_EQ(cpv.get<"label">(), &bag.label);
  EXPECT_EQ(rfl::json::write(cpv), R"({"label":"zero-copy"})");

  // Value pick on move-only struct touches only the picked field.
  const auto copied_label = rfl::pick<"label">(bag);
  EXPECT_EQ(copied_label.get<"label">(), "zero-copy");
}

TEST(json, test_pick_omit_renames_and_field_schema_docs) {
  // rfl::Rename renames maxClients -> max_clients; Pick/Omit and zero-copy
  // views operate on the resolved wire names seamlessly.
  using PublicServer = rfl::Pick<RenamedRuntimeServer, "hostName", "max_clients">;
  using AlsoPublicServer =
      rfl::Omit<RenamedRuntimeServer, "apiSecret", "runtimeHandle">;
  static_assert(std::is_same_v<PublicServer, AlsoPublicServer>);

  int dummy = 0;
  RenamedRuntimeServer srv{.hostName = "gpu-node-01",
                           .maxClients = 64,
                           .apiSecret = "top-secret",
                           .runtimeHandle = &dummy};

  const auto dto = rfl::pick<"hostName", "max_clients">(srv);
  EXPECT_EQ(rfl::json::write(dto),
            R"({"hostName":"gpu-node-01","max_clients":64})");

  const auto view = rfl::omit_view<"apiSecret", "runtimeHandle">(srv);
  EXPECT_EQ(rfl::json::write(view),
            R"({"hostName":"gpu-node-01","max_clients":64})");

  // Field-level Description & Deprecated wrappers survive Omit projection.
  using DescribedPublicVolume = rfl::Omit<DescribedVolume, "hidden">;
  const std::string schema = rfl::json::to_schema<DescribedPublicVolume>();
  EXPECT_NE(schema.find(R"("description":"Volume percentage 0..100")"),
            std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("deprecationMessage":"Use mute_state")"),
            std::string::npos)
      << schema;
  EXPECT_EQ(schema.find("hidden"), std::string::npos) << schema;
}

}  // namespace test_dto_pick_omit_extend
