#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/schema/make.hpp>
#include <string>
#include <type_traits>
#include <vector>

namespace test_dto_readonly {

struct Volume {
  int percent;
  bool muted;
  std::vector<std::string> tags;
  int hidden;
};

struct OuterWithReadonly {
  std::string id;
  rfl::Readonly<rfl::Pick<Volume, "percent", "muted">> volume{
      rfl::make_field<"percent">(50), rfl::make_field<"muted">(false)};
};

struct PointerHolder {
  std::shared_ptr<int> shared_val;
  std::shared_ptr<const int> const_shared_val;
};

// Compile-time immutability checks: mutation through .get, rfl::get, .values(),
// and rfl::to_view() MUST be ill-formed even on a non-const Readonly variable.
template <class Ro>
concept CanMutateMemberGet =
    requires(Ro& _ro) { _ro.template get<"percent">() = 10; };

template <class Ro>
concept CanMutateFreeGet =
    requires(Ro& _ro) { rfl::get<"percent">(_ro) = 10; };

template <class Ro>
concept CanMutateVector =
    requires(Ro& _ro) { _ro.template get<"tags">().push_back("x"); };

template <class Ro>
concept CanMutateValues =
    requires(Ro& _ro) { rfl::get<0>(_ro.values()) = 10; };

template <class Ro>
concept CanMutateViaToView =
    requires(Ro& _ro) { *rfl::to_view(_ro).template get<"percent">() = 10; };

template <class Ro>
concept CanMutateViaMemberToView =
    requires(Ro& _ro) { *_ro.to_view().template get<"percent">() = 10; };

static const rfl::parsing::schema::Type::Object* resolve_schema_object(
    const rfl::parsing::schema::Definition& _def) {
  if (const auto* obj =
          rfl::get_if<rfl::parsing::schema::Type::Object>(&_def.root_.variant_)) {
    return obj;
  }
  if (const auto* ref = rfl::get_if<rfl::parsing::schema::Type::Reference>(
          &_def.root_.variant_)) {
    const auto it = _def.definitions_.find(ref->name_);
    if (it != _def.definitions_.end()) {
      return rfl::get_if<rfl::parsing::schema::Type::Object>(
          &it->second.variant_);
    }
  }
  return nullptr;
}

TEST(json, test_readonly_const_access_views_and_idempotence) {
  using FrozenVol = rfl::Readonly<Volume>;
  using FrozenPublic = rfl::Readonly<rfl::Omit<Volume, "hidden">>;

  // Idempotence & structural identity across projections.
  static_assert(std::is_same_v<rfl::Readonly<FrozenVol>, FrozenVol>);
  static_assert(
      std::is_same_v<FrozenPublic,
                     rfl::Readonly<rfl::Pick<Volume, "percent", "muted", "tags">>>);

  // Mutation attempts are rejected at compile time!
  static_assert(!CanMutateMemberGet<FrozenVol>);
  static_assert(!CanMutateFreeGet<FrozenVol>);
  static_assert(!CanMutateVector<FrozenVol>);
  static_assert(!CanMutateValues<FrozenVol>);
  static_assert(!CanMutateViaToView<FrozenVol>);
  static_assert(!CanMutateViaMemberToView<FrozenVol>);

  // Even on a non-const Readonly variable, accessors return const& and to_view
  // returns const*!
  Volume raw{.percent = 65, .muted = false, .tags = {"main", "desk"}, .hidden = 9};
  FrozenVol ro = rfl::readonly(raw);

  static_assert(std::is_same_v<decltype(ro.get<"percent">()), const int&>);
  static_assert(std::is_same_v<decltype(rfl::get<"percent">(ro)), const int&>);
  static_assert(
      std::is_same_v<decltype(ro.to_view().get<"percent">()), const int*&>);
  static_assert(
      std::is_same_v<decltype(rfl::to_view(ro).get<"percent">()), const int*&>);

  EXPECT_EQ(ro.get<"percent">(), 65);
  EXPECT_EQ(rfl::get<"muted">(ro), false);
  EXPECT_EQ(ro.get<"tags">().size(), 2U);
  EXPECT_EQ(*rfl::to_view(ro).get<"percent">(), 65);

  // Functional replace/add return new Readonly values without mutating `ro`.
  const auto ro2 = ro.replace(rfl::make_field<"percent">(90));
  EXPECT_EQ(ro.get<"percent">(), 65);
  EXPECT_EQ(ro2.get<"percent">(), 90);

  const auto ro3 = ro.add(rfl::make_field<"online">(true));
  EXPECT_EQ(ro3.get<"online">(), true);
  EXPECT_EQ(ro3.get<"percent">(), 65);

  // Zero-copy to_readonly_view on a mutable aggregate yields const pointers
  // and serializes without copying.
  const auto rov = rfl::to_readonly_view(raw);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(rov.get<"percent">())>,
                     const int*>);
  EXPECT_EQ(rov.get<"tags">(), &raw.tags);
  EXPECT_EQ(rfl::json::write(rov),
            R"({"percent":65,"muted":false,"tags":["main","desk"],"hidden":9})");

  // Shallow pointer-handle constness check (documented behavior).
  const auto ptr_ro = rfl::readonly(PointerHolder{
      .shared_val = std::make_shared<int>(1),
      .const_shared_val = std::make_shared<const int>(2)});
  static_assert(
      std::is_same_v<decltype(ptr_ro.get<"shared_val">()),
                     const std::shared_ptr<int>&>);
  static_assert(
      std::is_same_v<decltype(ptr_ro.get<"const_shared_val">()),
                     const std::shared_ptr<const int>&>);
  EXPECT_EQ(*ptr_ro.get<"shared_val">(), 1);
  EXPECT_EQ(*ptr_ro.get<"const_shared_val">(), 2);
}

TEST(json, test_readonly_serialization_schema_and_composition) {
  using FrozenPublic = rfl::Readonly<rfl::Omit<Volume, "hidden">>;

  const std::string json_in =
      R"({"percent":80,"muted":true,"tags":["living"]})";
  const auto parsed = rfl::json::read<FrozenPublic>(json_in);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->get<"percent">(), 80);
  EXPECT_EQ(parsed->get<"muted">(), true);
  EXPECT_EQ(rfl::json::write(*parsed), json_in);

  // Schema object matches the underlying NamedTuple (no OpenAPI readOnly),
  // supporting both standalone $ref/$defs and post-P5.3 inline emission.
  using PublicVol = rfl::Omit<Volume, "hidden">;
  const auto ro_def = rfl::schema::make<FrozenPublic>();
  const auto nt_def = rfl::schema::make<PublicVol>();
  const auto* ro_obj = resolve_schema_object(ro_def);
  const auto* nt_obj = resolve_schema_object(nt_def);
  ASSERT_NE(ro_obj, nullptr);
  ASSERT_NE(nt_obj, nullptr);
  EXPECT_EQ(ro_obj->types_.size(), nt_obj->types_.size());
  EXPECT_EQ(ro_obj->required_, nt_obj->required_);
  EXPECT_TRUE(ro_obj->types_.get("percent").has_value());
  EXPECT_TRUE(ro_obj->types_.get("muted").has_value());
  EXPECT_TRUE(ro_obj->types_.get("tags").has_value());

  const std::string ro_json_schema = rfl::json::to_schema<FrozenPublic>();
  EXPECT_NE(ro_json_schema.find(R"("required":["percent","muted","tags"])"),
            std::string::npos)
      << ro_json_schema;
  EXPECT_EQ(ro_json_schema.find("readOnly"), std::string::npos)
      << ro_json_schema;

  // Composes cleanly with Pick, Omit, Extend, Partial, Required, and rfl::as.
  using Repicked = rfl::Pick<FrozenPublic, "percent", "muted">;
  using PatchFromFrozen = rfl::Partial<Repicked>;
  using RequiredFromFrozen = rfl::Required<PatchFromFrozen>;
  static_assert(std::is_same_v<RequiredFromFrozen, Repicked>);

  const auto picked = rfl::pick<"percent", "muted">(*parsed);
  EXPECT_EQ(picked.get<"percent">(), 80);
  EXPECT_EQ(picked.get<"muted">(), true);

  const auto picked_v = rfl::pick_view<"percent">(*parsed);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(picked_v.get<"percent">())>,
                     const int*>);
  EXPECT_EQ(*picked_v.get<"percent">(), 80);

  const auto ext = rfl::extend(*parsed, rfl::make_field<"online">(true));
  EXPECT_EQ(ext.get<"online">(), true);
  EXPECT_EQ(ext.get<"percent">(), 80);

  const auto restored = rfl::as<Volume>(*parsed, rfl::make_field<"hidden">(7));
  EXPECT_EQ(restored.percent, 80);
  EXPECT_EQ(restored.hidden, 7);

  // Nested inside a plain aggregate struct (DirectJson + DefaultIfMissing).
  const auto outer = rfl::json::read<OuterWithReadonly>(
      R"({"id":"dev-1","volume":{"percent":33,"muted":true}})");
  ASSERT_TRUE(outer.has_value()) << outer.error().what();
  EXPECT_EQ(outer->id, "dev-1");
  EXPECT_EQ(outer->volume.get<"percent">(), 33);
  EXPECT_EQ(outer->volume.get<"muted">(), true);
  EXPECT_EQ(rfl::json::write(*outer),
            R"({"id":"dev-1","volume":{"percent":33,"muted":true}})");

  const auto outer_def =
      rfl::json::read<OuterWithReadonly, rfl::DefaultIfMissing>(
          R"({"id":"dev-2"})");
  ASSERT_TRUE(outer_def.has_value()) << outer_def.error().what();
  EXPECT_EQ(outer_def->volume.get<"percent">(), 50);
}

}  // namespace test_dto_readonly
