#include <gtest/gtest.h>

#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>
#include <utility>

namespace test_case_transform_zero_copy {

struct Tracked {
  inline static int copies = 0;
  inline static int moves = 0;

  int value = 0;

  Tracked() = default;
  explicit Tracked(int _v) : value(_v) {}
  Tracked(const Tracked& _other) : value(_other.value) { ++copies; }
  Tracked(Tracked&& _other) noexcept : value(_other.value) {
    _other.value = -1;
    ++moves;
  }
  Tracked& operator=(const Tracked& _other) {
    value = _other.value;
    ++copies;
    return *this;
  }
  Tracked& operator=(Tracked&& _other) noexcept {
    value = _other.value;
    _other.value = -1;
    ++moves;
    return *this;
  }

  static void reset() {
    copies = 0;
    moves = 0;
  }
};

struct InnerNested {
  std::string inner_name;
  int inner_count;
};

struct OuterSnake {
  std::string first_name;
  int item_count;
  std::unique_ptr<int> owned_id;
  InnerNested nested_data;
  rfl::Rename<"CustomKeep", std::string> custom_field;
  std::string xml_content;
};

struct OuterCamel {
  std::string firstName;
  int itemCount;
  std::unique_ptr<int> ownedId;
  rfl::Rename<"CustomKeep", std::string> customField;
  std::string xml_content;
};

TEST(json, test_case_transform_processors_zero_copy_and_roundtrip) {
  using SnakeNT = rfl::NamedTuple<
      rfl::Field<"first_name", Tracked>, rfl::Field<"last_name", Tracked>,
      rfl::Field<"xml_content", Tracked>,
      rfl::Field<"keep_me", rfl::Rename<"CustomName", Tracked>>>;

  // Verify ALL 5 processors perform strictly 0 copies + 1 move per element on
  // rvalues, and 1 copy + 0 moves on lvalues.
  const auto check_processor = []<class Proc>() {
    SnakeNT nt(Tracked(1), Tracked(2), Tracked(3),
               rfl::Rename<"CustomName", Tracked>(Tracked(4)));

    Tracked::reset();
    const auto copied = Proc::template process<SnakeNT>(nt);
    EXPECT_EQ(Tracked::copies, 4);
    EXPECT_EQ(Tracked::moves, 0);
    EXPECT_EQ(copied.template get<"xml_content">().value, 3);
    EXPECT_EQ(copied.template get<"keep_me">().value().value, 4);

    Tracked::reset();
    const auto moved = Proc::template process<SnakeNT>(std::move(nt));
    EXPECT_EQ(Tracked::copies, 0);
    EXPECT_EQ(Tracked::moves, 4);
    EXPECT_EQ(moved.template get<"xml_content">().value, 3);
    EXPECT_EQ(moved.template get<"keep_me">().value().value, 4);

    // Empty NamedTuple<> works cleanly.
    const auto empty_res =
        Proc::template process<rfl::NamedTuple<>>(rfl::NamedTuple<>());
    static_assert(std::is_same_v<std::remove_cvref_t<decltype(empty_res)>,
                                 rfl::NamedTuple<>>);
  };

  check_processor.template operator()<rfl::SnakeCaseToCamelCase>();
  check_processor.template operator()<rfl::SnakeCaseToPascalCase>();
  check_processor.template operator()<rfl::SnakeCaseToKebabCase>();
  check_processor.template operator()<rfl::CamelCaseToSnakeCase>();
  check_processor.template operator()<rfl::ToAllCaps>();

  // Move-only unique_ptr NamedTuple through all 5 case-transform processors.
  auto make_unique_nt = []() {
    return rfl::NamedTuple<rfl::Field<"my_ptr", std::unique_ptr<int>>,
                           rfl::Field<"myValue", std::unique_ptr<int>>>(
        std::make_unique<int>(7), std::make_unique<int>(8));
  };
  {
    auto r1 = rfl::SnakeCaseToCamelCase::process<int>(make_unique_nt());
    EXPECT_EQ(*r1.get<"myPtr">(), 7);
    auto r2 = rfl::SnakeCaseToPascalCase::process<int>(make_unique_nt());
    EXPECT_EQ(*r2.get<"MyPtr">(), 7);
    auto r3 = rfl::SnakeCaseToKebabCase::process<int>(make_unique_nt());
    EXPECT_EQ(*r3.get<"my-ptr">(), 7);
    auto r4 = rfl::CamelCaseToSnakeCase::process<int>(make_unique_nt());
    EXPECT_EQ(*r4.get<"my_value">(), 8);
    auto r5 = rfl::ToAllCaps::process<int>(make_unique_nt());
    EXPECT_EQ(*r5.get<"MY_PTR">(), 7);
  }

  // Const-typed field and single-field nested NamedTuple (verifies
  // from_values_tuple avoids overload ambiguity and const-decay issues).
  {
    using InnerNT = rfl::NamedTuple<rfl::Field<"inner_val", int>>;
    using SingleNestedNT = rfl::NamedTuple<rfl::Field<"nested_nt", InnerNT>>;
    const SingleNestedNT single(InnerNT(42));
    const auto renamed = rfl::SnakeCaseToCamelCase::process<int>(single);
    EXPECT_EQ(renamed.get<"nestedNt">().get<"inner_val">(), 42);

    using ConstFieldNT =
        rfl::NamedTuple<rfl::Field<"first_name", const std::string>>;
    const ConstFieldNT cf(std::string("const_ok"));
    const auto cf_renamed = rfl::SnakeCaseToCamelCase::process<int>(cf);
    EXPECT_EQ(cf_renamed.get<"firstName">(), "const_ok");
  }

  // End-to-end JSON write + read with nested & move-only structs for all 5
  // processors.
  const auto make_snake = []() {
    return OuterSnake{
        .first_name = "Alice",
        .item_count = 3,
        .owned_id = std::make_unique<int>(42),
        .nested_data = InnerNested{.inner_name = "sub", .inner_count = 9},
        .custom_field = "kept",
        .xml_content = "raw"};
  };

  {
    const auto js = rfl::json::write<rfl::SnakeCaseToCamelCase>(make_snake());
    EXPECT_EQ(
        js,
        R"({"firstName":"Alice","itemCount":3,"ownedId":42,"nestedData":{"innerName":"sub","innerCount":9},"CustomKeep":"kept","xml_content":"raw"})");
    const auto res =
        rfl::json::read<OuterSnake, rfl::SnakeCaseToCamelCase>(js);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().first_name, "Alice");
    ASSERT_NE(res.value().owned_id, nullptr);
    EXPECT_EQ(*res.value().owned_id, 42);
    EXPECT_EQ(res.value().nested_data.inner_name, "sub");
    EXPECT_EQ(res.value().custom_field.value(), "kept");
    EXPECT_EQ(res.value().xml_content, "raw");
  }

  {
    const auto js = rfl::json::write<rfl::SnakeCaseToPascalCase>(make_snake());
    EXPECT_EQ(
        js,
        R"({"FirstName":"Alice","ItemCount":3,"OwnedId":42,"NestedData":{"InnerName":"sub","InnerCount":9},"CustomKeep":"kept","xml_content":"raw"})");
    const auto res =
        rfl::json::read<OuterSnake, rfl::SnakeCaseToPascalCase>(js);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().first_name, "Alice");
    EXPECT_EQ(*res.value().owned_id, 42);
  }

  {
    const auto js = rfl::json::write<rfl::SnakeCaseToKebabCase>(make_snake());
    EXPECT_EQ(
        js,
        R"({"first-name":"Alice","item-count":3,"owned-id":42,"nested-data":{"inner-name":"sub","inner-count":9},"CustomKeep":"kept","xml_content":"raw"})");
    const auto res =
        rfl::json::read<OuterSnake, rfl::SnakeCaseToKebabCase>(js);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().first_name, "Alice");
    EXPECT_EQ(*res.value().owned_id, 42);
  }

  {
    const auto js = rfl::json::write<rfl::ToAllCaps>(make_snake());
    EXPECT_EQ(
        js,
        R"({"FIRST_NAME":"Alice","ITEM_COUNT":3,"OWNED_ID":42,"NESTED_DATA":{"INNER_NAME":"sub","INNER_COUNT":9},"CustomKeep":"kept","xml_content":"raw"})");
    const auto res = rfl::json::read<OuterSnake, rfl::ToAllCaps>(js);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().first_name, "Alice");
    EXPECT_EQ(*res.value().owned_id, 42);
  }

  {
    const auto camel = OuterCamel{.firstName = "Bob",
                                  .itemCount = 5,
                                  .ownedId = std::make_unique<int>(77),
                                  .customField = "stay",
                                  .xml_content = "body"};
    const auto js = rfl::json::write<rfl::CamelCaseToSnakeCase>(camel);
    EXPECT_EQ(
        js,
        R"({"first_name":"Bob","item_count":5,"owned_id":77,"CustomKeep":"stay","xml_content":"body"})");
    const auto res =
        rfl::json::read<OuterCamel, rfl::CamelCaseToSnakeCase>(js);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res.value().firstName, "Bob");
    ASSERT_NE(res.value().ownedId, nullptr);
    EXPECT_EQ(*res.value().ownedId, 77);
    EXPECT_EQ(res.value().customField.value(), "stay");
    EXPECT_EQ(res.value().xml_content, "body");
  }
}

}  // namespace test_case_transform_zero_copy
