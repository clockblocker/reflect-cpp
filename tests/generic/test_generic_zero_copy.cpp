#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <rfl.hpp>
#include <rfl/Generic.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/generic/Reader.hpp>
#include <rfl/json.hpp>
#include <rfl/json/Raw.hpp>
#include <rfl/parsing/is_empty.hpp>
#include <rfl/to_generic.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace test_generic_zero_copy {

struct DeepNode {
  std::string label;
  int level;
  std::vector<int> tags;
  std::optional<rfl::Box<DeepNode>> next;
};

struct RawHolder {
  std::string name;
  rfl::json::Raw payload;
};

struct TaggedGenericHolder {
  rfl::Generic value;
};

struct TaggedOther {
  int id;
};

using TaggedVariant = std::variant<TaggedGenericHolder, TaggedOther>;

static DeepNode make_deep_node(const int _depth) {
  DeepNode node{.label = "level_" + std::to_string(_depth),
                .level = _depth,
                .tags = {_depth, _depth * 2},
                .next = std::nullopt};
  if (_depth > 0) {
    node.next = rfl::make_box<DeepNode>(make_deep_node(_depth - 1));
  }
  return node;
}

static rfl::Generic make_alternating_generic(const int _depth) {
  if (_depth == 0) {
    return rfl::Generic(std::string("leaf_payload_beyond_sso_threshold_12345"));
  }
  if (_depth % 2 == 0) {
    rfl::Generic::Object obj;
    obj.insert(std::string("depth"), rfl::Generic(static_cast<int64_t>(_depth)));
    obj.insert(std::string("flag"), rfl::Generic(_depth % 4 == 0));
    obj.insert(std::string("empty"), rfl::Generic());
    obj.insert(std::string("child"), make_alternating_generic(_depth - 1));
    return rfl::Generic(std::move(obj));
  }
  rfl::Generic::Array arr;
  arr.push_back(rfl::Generic(static_cast<double>(_depth) + 0.5));
  arr.push_back(make_alternating_generic(_depth - 1));
  return rfl::Generic(std::move(arr));
}

TEST(generic, test_generic_move_from_reflection_type_and_rvalues) {
  // Move-construct from ReflectionType holding a heap-allocated string.
  std::string long_str(128, 'x');
  const char* const orig_str_ptr = long_str.data();
  rfl::Generic::ReflectionType refl_str =
      std::variant<bool, int64_t, double, std::string, rfl::Generic::Object,
                   rfl::Generic::Array>(std::move(long_str));
  rfl::Generic g_str(std::move(refl_str));
  const auto* stored_str = std::get_if<std::string>(&g_str.variant());
  ASSERT_NE(stored_str, nullptr);
  EXPECT_EQ(stored_str->data(), orig_str_ptr);

  // Move-construct from ReflectionType holding an Array.
  rfl::Generic::Array arr;
  arr.push_back(rfl::Generic(int64_t{1}));
  arr.push_back(rfl::Generic(int64_t{2}));
  const rfl::Generic* const orig_arr_ptr = arr.data();
  rfl::Generic::ReflectionType refl_arr =
      std::variant<bool, int64_t, double, std::string, rfl::Generic::Object,
                   rfl::Generic::Array>(std::move(arr));
  rfl::Generic g_arr(std::move(refl_arr));
  const auto* stored_arr = std::get_if<rfl::Generic::Array>(&g_arr.variant());
  ASSERT_NE(stored_arr, nullptr);
  EXPECT_EQ(stored_arr->data(), orig_arr_ptr);

  // Move-assign from ReflectionType holding an Object.
  rfl::Generic::Object obj;
  obj.insert(std::string("k"), rfl::Generic(int64_t{99}));
  const auto* const orig_obj_first = &(*obj.begin());
  rfl::Generic::ReflectionType refl_obj =
      std::variant<bool, int64_t, double, std::string, rfl::Generic::Object,
                   rfl::Generic::Array>(std::move(obj));
  rfl::Generic g_obj;
  g_obj = std::move(refl_obj);
  const auto* stored_obj = std::get_if<rfl::Generic::Object>(&g_obj.variant());
  ASSERT_NE(stored_obj, nullptr);
  ASSERT_FALSE(stored_obj->empty());
  EXPECT_EQ(&(*stored_obj->begin()), orig_obj_first);

  // Move-assign empty ReflectionType sets null.
  rfl::Generic::ReflectionType empty_refl = std::nullopt;
  g_obj = std::move(empty_refl);
  EXPECT_TRUE(g_obj.is_null());

  // Copy-construct and copy-assign from const ReflectionType still work.
  const rfl::Generic::ReflectionType const_refl =
      std::variant<bool, int64_t, double, std::string, rfl::Generic::Object,
                   rfl::Generic::Array>(int64_t{7});
  const rfl::Generic copied_ctor(const_refl);
  const auto copied_int = copied_ctor.to_int64();
  ASSERT_TRUE(copied_int.has_value()) << copied_int.error().what();
  EXPECT_EQ(*copied_int, 7);

  rfl::Generic copied_assign;
  copied_assign = const_refl;
  EXPECT_EQ(copied_assign, copied_ctor);

  // Move-assign rvalue Array directly into Generic without copying buffer.
  rfl::Generic::Array arr2;
  arr2.push_back(rfl::Generic(true));
  const rfl::Generic* const orig_arr2_ptr = arr2.data();
  rfl::Generic g_assign_arr;
  g_assign_arr = std::move(arr2);
  const auto* stored_arr2 =
      std::get_if<rfl::Generic::Array>(&g_assign_arr.variant());
  ASSERT_NE(stored_arr2, nullptr);
  EXPECT_EQ(stored_arr2->data(), orig_arr2_ptr);
}

TEST(generic, test_parsing_is_empty_generic) {
  const rfl::Generic null_val;
  const rfl::Generic bool_false(false);
  const rfl::Generic bool_true(true);
  const rfl::Generic int_zero(int64_t{0});
  const rfl::Generic int_nonzero(int64_t{42});
  const rfl::Generic dbl_zero(0.0);
  const rfl::Generic dbl_nonzero(3.25);
  const rfl::Generic str_empty(std::string(""));
  const rfl::Generic str_nonempty(std::string("hello"));
  const rfl::Generic obj_empty(rfl::Generic::Object{});
  const rfl::Generic arr_empty(rfl::Generic::Array{});

  rfl::Generic::Object non_empty_obj;
  non_empty_obj.insert(std::string("a"), rfl::Generic(int64_t{1}));
  const rfl::Generic obj_nonempty(std::move(non_empty_obj));

  rfl::Generic::Array non_empty_arr;
  non_empty_arr.push_back(rfl::Generic(int64_t{1}));
  const rfl::Generic arr_nonempty(std::move(non_empty_arr));

  EXPECT_TRUE(rfl::parsing::is_empty(null_val));
  EXPECT_FALSE(rfl::parsing::is_empty(bool_false));
  EXPECT_FALSE(rfl::parsing::is_empty(bool_true));
  EXPECT_FALSE(rfl::parsing::is_empty(int_zero));
  EXPECT_FALSE(rfl::parsing::is_empty(int_nonzero));
  EXPECT_FALSE(rfl::parsing::is_empty(dbl_zero));
  EXPECT_FALSE(rfl::parsing::is_empty(dbl_nonzero));
  EXPECT_FALSE(rfl::parsing::is_empty(str_empty));
  EXPECT_FALSE(rfl::parsing::is_empty(str_nonempty));
  EXPECT_FALSE(rfl::parsing::is_empty(obj_empty));
  EXPECT_FALSE(rfl::parsing::is_empty(obj_nonempty));
  EXPECT_FALSE(rfl::parsing::is_empty(arr_empty));
  EXPECT_FALSE(rfl::parsing::is_empty(arr_nonempty));

  // Pointer and wrapper forwarding match Generic::is_null().
  const rfl::Generic* const null_ptr = nullptr;
  EXPECT_TRUE(rfl::parsing::is_empty(null_ptr));
  EXPECT_TRUE(rfl::parsing::is_empty(&null_val));
  EXPECT_FALSE(rfl::parsing::is_empty(&int_zero));

  const rfl::Rename<"field", rfl::Generic> renamed_null(rfl::Generic{});
  const rfl::Rename<"field", rfl::Generic> renamed_val(rfl::Generic(false));
  EXPECT_TRUE(rfl::parsing::is_empty(renamed_null));
  EXPECT_FALSE(rfl::parsing::is_empty(renamed_val));

  const std::optional<rfl::Generic> empty_opt = std::nullopt;
  const std::optional<rfl::Generic> engaged_null_opt = rfl::Generic{};
  EXPECT_TRUE(rfl::parsing::is_empty(empty_opt));
  EXPECT_FALSE(rfl::parsing::is_empty(engaged_null_opt));
}

TEST(generic, test_generic_reader_zero_copy_and_null_safety) {
  const rfl::generic::Reader reader;

  // Null pointer safety across all Reader operations.
  EXPECT_TRUE(reader.is_empty(nullptr));
  EXPECT_FALSE(reader.to_array(nullptr).has_value());
  EXPECT_FALSE(reader.to_object(nullptr).has_value());
  EXPECT_FALSE(reader.to_basic_type<int>(nullptr).has_value());
  EXPECT_FALSE(reader.to_basic_type<std::string>(nullptr).has_value());
  EXPECT_FALSE(reader.get_field_from_array(0, nullptr).has_value());
  EXPECT_FALSE(reader.get_field_from_object("x", nullptr).has_value());

  struct DummyArrayReader {
    std::optional<rfl::Error> read(const rfl::Generic*) const {
      return std::nullopt;
    }
  };
  struct DummyObjectReader {
    void read(const std::string_view&, const rfl::Generic*) const {}
  };
  EXPECT_TRUE(reader.read_array(DummyArrayReader{}, nullptr).has_value());
  EXPECT_TRUE(reader.read_object(DummyObjectReader{}, nullptr).has_value());

  // Zero-copy pointer identity for object and array traversal.
  rfl::Generic::Array inner_arr;
  inner_arr.push_back(rfl::Generic(int64_t{10}));
  inner_arr.push_back(rfl::Generic(int64_t{20}));

  rfl::Generic::Object root_obj;
  root_obj.insert(std::string("items"), rfl::Generic(std::move(inner_arr)));
  const rfl::Generic root(std::move(root_obj));

  const auto obj_res = reader.to_object(&root);
  ASSERT_TRUE(obj_res.has_value()) << obj_res.error().what();
  EXPECT_EQ(*obj_res, std::get_if<rfl::Generic::Object>(&root.variant()));

  const auto field_res = reader.get_field_from_object("items", *obj_res);
  ASSERT_TRUE(field_res.has_value()) << field_res.error().what();
  EXPECT_EQ(*field_res, &((*obj_res)->begin()->second));

  const auto arr_res = reader.to_array(*field_res);
  ASSERT_TRUE(arr_res.has_value()) << arr_res.error().what();
  EXPECT_EQ(*arr_res, std::get_if<rfl::Generic::Array>(&(*field_res)->variant()));

  const auto elem_res = reader.get_field_from_array(1, *arr_res);
  ASSERT_TRUE(elem_res.has_value()) << elem_res.error().what();
  EXPECT_EQ(*elem_res, &((**arr_res)[1]));

  EXPECT_FALSE(reader.get_field_from_array(2, *arr_res).has_value());
  EXPECT_FALSE(reader.get_field_from_object("missing", *obj_res).has_value());
}

TEST(generic, test_deep_nested_generic_round_trip) {
  // Depth-80 alternating object/array Generic tree.
  const rfl::Generic original = make_alternating_generic(80);
  const std::string json_str = rfl::json::write(original);

  const auto parsed = rfl::json::read<rfl::Generic>(json_str);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(*parsed, original);
  EXPECT_EQ(rfl::json::write(*parsed), json_str);

  const auto via_generic = rfl::from_generic<rfl::Generic>(*parsed);
  ASSERT_TRUE(via_generic.has_value()) << via_generic.error().what();
  EXPECT_EQ(*via_generic, original);

  // Depth-80 typed recursive struct through to_generic / from_generic / json.
  const DeepNode typed_tree = make_deep_node(80);
  const std::string typed_json = rfl::json::write(typed_tree);
  const rfl::Generic as_generic = rfl::to_generic(typed_tree);
  EXPECT_EQ(rfl::json::write(as_generic), typed_json);

  const auto back_to_typed = rfl::from_generic<DeepNode>(as_generic);
  ASSERT_TRUE(back_to_typed.has_value()) << back_to_typed.error().what();
  EXPECT_EQ(rfl::json::write(*back_to_typed), typed_json);
}

TEST(generic, test_json_raw_with_generic_reader) {
  const auto raw_res =
      rfl::json::Raw::from_string(R"({"nested":[1,true,"ok",null]})");
  ASSERT_TRUE(raw_res.has_value()) << raw_res.error().what();

  const RawHolder holder{.name = "event", .payload = *raw_res};
  const rfl::Generic g = rfl::to_generic(holder);
  const auto round_tripped = rfl::from_generic<RawHolder>(g);
  ASSERT_TRUE(round_tripped.has_value()) << round_tripped.error().what();
  EXPECT_EQ(round_tripped->name, holder.name);
  EXPECT_EQ(round_tripped->payload, holder.payload);

  // Null Generic pointer must return an error rather than dereferencing null.
  const rfl::generic::Reader reader;
  const auto null_raw =
      rfl::parsing::Parser<rfl::generic::Reader, rfl::generic::Writer,
                           rfl::json::Raw, rfl::Processors<>>::read(reader,
                                                                    nullptr);
  EXPECT_FALSE(null_raw.has_value());
}

TEST(generic, test_generic_with_namespaced_variant_tags_and_schema) {
  // Nested Generic inside AddNamespacedTagsToVariants (null and non-null).
  rfl::Generic::Object nested;
  nested.insert(std::string("x"), rfl::Generic(int64_t{5}));
  nested.insert(std::string("y"), rfl::Generic());
  const TaggedVariant non_null_var =
      TaggedGenericHolder{.value = rfl::Generic(std::move(nested))};
  const std::string tagged_json =
      rfl::json::write<rfl::AddNamespacedTagsToVariants>(non_null_var);
  const auto read_back =
      rfl::json::read<TaggedVariant, rfl::AddNamespacedTagsToVariants>(
          tagged_json);
  ASSERT_TRUE(read_back.has_value()) << read_back.error().what();
  EXPECT_EQ(
      rfl::json::write<rfl::AddNamespacedTagsToVariants>(*read_back),
      tagged_json);

  const TaggedVariant null_var = TaggedGenericHolder{.value = rfl::Generic()};
  const std::string null_tagged_json =
      rfl::json::write<rfl::AddNamespacedTagsToVariants>(null_var);
  EXPECT_EQ(
      null_tagged_json,
      R"({"test_generic_zero_copy::TaggedGenericHolder":{"value":null}})");
  const auto read_back_null =
      rfl::json::read<TaggedVariant, rfl::AddNamespacedTagsToVariants>(
          null_tagged_json);
  ASSERT_TRUE(read_back_null.has_value()) << read_back_null.error().what();
  EXPECT_EQ(
      rfl::json::write<rfl::AddNamespacedTagsToVariants>(*read_back_null),
      null_tagged_json);

  // Schema parity for rfl::Generic (including flattened anyOf and VariantsAsOneOf).
  const std::string expected_schema =
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","$ref":"#/$defs/rfl__Generic","$defs":{"rfl__Generic":{"anyOf":[{"type":"boolean"},{"type":"integer"},{"type":"number"},{"type":"string"},{"type":"object","additionalProperties":{"$ref":"#/$defs/rfl__Generic"}},{"type":"array","items":{"$ref":"#/$defs/rfl__Generic"}},{"type":"null"}]}}})";
  EXPECT_EQ(rfl::json::to_schema<rfl::Generic>(), expected_schema);
  EXPECT_EQ((rfl::json::to_schema<rfl::Generic, rfl::VariantsAsOneOf>()),
            expected_schema);
}

}  // namespace test_generic_zero_copy
