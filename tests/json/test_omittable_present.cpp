#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/schema/make.hpp>
#include <string>
#include <type_traits>

namespace test_omittable_present {

struct CustomPresentBox {
  int raw = 0;
};

struct OmittableDefaultValRec {
  rfl::Omittable<rfl::DefaultVal<int>> count;
};

struct PresenceComboRec {
  rfl::Rename<"wire_flag", rfl::Omittable<bool>> flag;
  rfl::Description<"Optional label", rfl::Omittable<std::optional<std::string>>>
      label;
  rfl::Present<std::optional<int>> required_nullable;
};

struct PositionalPresenceRec {
  rfl::Omittable<int> a;
  rfl::Present<std::optional<int>> b;
};

}  // namespace test_omittable_present

template <class R, class W, class ProcessorsType>
struct rfl::parsing::Parser<R, W, test_omittable_present::CustomPresentBox,
                            ProcessorsType> {
  using InputVarType = typename R::InputVarType;

  static rfl::Result<test_omittable_present::CustomPresentBox> read(
      const R& _r, const InputVarType& _var) {
    auto p = rfl::parsing::Parser<R, W, rfl::Present<int>,
                                  ProcessorsType>::read(_r, _var);
    if (!p) return rfl::error(std::move(p).error());
    return test_omittable_present::CustomPresentBox{p->value()};
  }

  template <class P>
  static void write(const W& _w,
                    const test_omittable_present::CustomPresentBox& _b,
                    const P& _parent) {
    rfl::parsing::Parser<R, W, rfl::Present<int>, ProcessorsType>::write(
        _w, rfl::Present<int>{_b.raw}, _parent);
  }

  static rfl::parsing::schema::Type to_schema(
      std::map<std::string, rfl::parsing::schema::Type>* _definitions) {
    return rfl::parsing::Parser<R, W, rfl::Present<int>,
                                ProcessorsType>::to_schema(_definitions);
  }
};

namespace test_omittable_present {

TEST(json, omittable_and_present_value_semantics) {
  rfl::Omittable<int> o;
  EXPECT_FALSE(o.has_value());
  EXPECT_FALSE(static_cast<bool>(o));
  EXPECT_EQ(o, rfl::omitted);
  EXPECT_EQ(o.value_or(99), 99);

  o = 42;
  EXPECT_TRUE(o.has_value());
  EXPECT_EQ(*o, 42);
  EXPECT_EQ(o.value(), 42);
  EXPECT_EQ(o, 42);
  EXPECT_EQ(o.value_or(99), 42);

  o.emplace(77);
  EXPECT_EQ(*o, 77);
  o = rfl::omitted;
  EXPECT_FALSE(o.has_value());
  EXPECT_EQ(o, rfl::omitted);

  rfl::Omittable<std::optional<int>> tri_omit = rfl::omitted;
  rfl::Omittable<std::optional<int>> tri_null = std::nullopt;
  rfl::Omittable<std::optional<int>> tri_val = std::optional<int>(5);
  EXPECT_FALSE(tri_omit.has_value());
  ASSERT_TRUE(tri_null.has_value());
  EXPECT_FALSE(tri_null->has_value());
  ASSERT_TRUE(tri_val.has_value());
  EXPECT_EQ(**tri_val, 5);
  EXPECT_NE(tri_omit, tri_null);
  EXPECT_NE(tri_null, tri_val);

  rfl::Present<std::optional<int>> p_null{std::nullopt};
  EXPECT_FALSE(p_null->has_value());
  p_null = 13;
  ASSERT_TRUE(p_null.get().has_value());
  EXPECT_EQ(*p_null.value(), 13);
  EXPECT_EQ(p_null(), std::optional<int>(13));
}

TEST(json, omittable_present_const_types_and_direct_parser_to_schema) {
  auto r_oc = rfl::json::read<rfl::Omittable<const int>>("42");
  ASSERT_TRUE(r_oc.has_value()) << r_oc.error().what();
  ASSERT_TRUE(r_oc->has_value());
  EXPECT_EQ(**r_oc, 42);
  EXPECT_EQ(rfl::json::write(*r_oc), "42");

  auto r_pc = rfl::json::read<rfl::Present<const int>>("55");
  ASSERT_TRUE(r_pc.has_value()) << r_pc.error().what();
  EXPECT_EQ(r_pc->value(), 55);
  EXPECT_EQ(rfl::json::write(*r_pc), "55");

  // Direct Parser<..., [const] Omittable/Present>::to_schema (SIMP-228).
  using IntType = rfl::parsing::schema::Type::Int32;
  std::map<std::string, rfl::parsing::schema::Type> defs;
  const auto t_om =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           rfl::Omittable<int>,
                           rfl::Processors<>>::to_schema(&defs);
  const auto t_com =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           const rfl::Omittable<int>,
                           rfl::Processors<>>::to_schema(&defs);
  const auto t_pr =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           rfl::Present<int>,
                           rfl::Processors<>>::to_schema(&defs);
  const auto t_cpr =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           const rfl::Present<int>,
                           rfl::Processors<>>::to_schema(&defs);
  EXPECT_TRUE(rfl::holds_alternative<IntType>(t_om.variant_));
  EXPECT_TRUE(rfl::holds_alternative<IntType>(t_com.variant_));
  EXPECT_TRUE(rfl::holds_alternative<IntType>(t_pr.variant_));
  EXPECT_TRUE(rfl::holds_alternative<IntType>(t_cpr.variant_));

  const auto custom_schema = rfl::json::to_schema<CustomPresentBox>();
  EXPECT_NE(custom_schema.find("integer"), std::string::npos) << custom_schema;
  auto cb = rfl::json::read<CustomPresentBox>("123");
  ASSERT_TRUE(cb.has_value()) << cb.error().what();
  EXPECT_EQ(cb->raw, 123);
  EXPECT_EQ(rfl::json::write(*cb), "123");
}

TEST(json, omittable_present_generic_schema_and_processors) {
  // Omittable<DefaultVal<int>> schema must never throw/terminate on empty value.
  const auto dv_schema = rfl::json::to_schema<OmittableDefaultValRec>();
  EXPECT_NE(dv_schema.find(R"("count":{"type":"integer"})"), std::string::npos)
      << dv_schema;
  EXPECT_NE(dv_schema.find(R"("required":[])"), std::string::npos) << dv_schema;

  // Rename + Description wrappers around Omittable & Present.
  const auto r1 = rfl::json::read<PresenceComboRec>(
      R"({"wire_flag":true,"label":null,"required_nullable":null})");
  ASSERT_TRUE(r1.has_value()) << r1.error().what();
  ASSERT_TRUE(r1->flag.value().has_value());
  EXPECT_TRUE(*r1->flag.value());
  ASSERT_TRUE(r1->label.value().has_value());
  EXPECT_FALSE(r1->label.value()->has_value());
  EXPECT_FALSE(r1->required_nullable->has_value());
  EXPECT_EQ(rfl::json::write(*r1),
            R"({"wire_flag":true,"label":null,"required_nullable":null})");

  // Roundtrip through rfl::Generic (rfl::to_generic / rfl::from_generic).
  const auto g = rfl::to_generic(*r1);
  const auto back = rfl::from_generic<PresenceComboRec>(g);
  ASSERT_TRUE(back.has_value()) << back.error().what();
  EXPECT_EQ(rfl::json::write(*back),
            R"({"wire_flag":true,"label":null,"required_nullable":null})");

  // Codec-free schema::make matches JSON schema presence/required rules.
  const auto def = rfl::schema::make<PresenceComboRec>();
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      def.root_.variant_));
  const auto& ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(def.root_.variant_);
  const auto it = def.definitions_.find(ref.name_);
  ASSERT_NE(it, def.definitions_.end());
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Object>(
      it->second.variant_));
  const auto& obj =
      rfl::get<rfl::parsing::schema::Type::Object>(it->second.variant_);
  EXPECT_EQ(obj.types_.size(), 3U);
  EXPECT_TRUE(obj.types_.get("wire_flag").has_value());
  EXPECT_TRUE(obj.types_.get("label").has_value());
  EXPECT_TRUE(obj.types_.get("required_nullable").has_value());
  ASSERT_EQ(obj.required_.size(), 1U);
  EXPECT_EQ(obj.required_[0], "required_nullable");

  // Positional NoFieldNames: preserves all slots (omitted emits null).
  PositionalPresenceRec pos{.a = rfl::omitted, .b = std::nullopt};
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(pos), "[null,null]");
  pos.a = 9;
  pos.b = 10;
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(pos), "[9,10]");
}

}  // namespace test_omittable_present
