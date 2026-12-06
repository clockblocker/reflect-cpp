#include <capnp/message.h>
#include <capnp/schema.h>
#include <capnp/serialize.h>
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/capnproto.hpp>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace test_direct_codec {

enum class Color : std::int32_t { red = 0, green = 1, blue = 2 };
enum class BigEnum : std::uint64_t { a = 0, b = 1 };

using StatusLit = rfl::Literal<"ok", "warn", "fail">;

struct Empty {};

struct HolePackingStress {
  bool b0 = false;
  std::uint64_t u64_0 = 0;
  bool b1 = false;
  StatusLit lit0 = StatusLit::make<"ok">();
  std::int8_t i8_0 = 0;
  std::uint32_t u32_0 = 0;
  std::uint16_t u16_0 = 0;
  std::int64_t i64_0 = 0;
  float f32_0 = 0.0f;
  double f64_0 = 0.0;
  Color color = Color::red;
  std::string text;
  rfl::Bytestring bytes;
  rfl::Vectorstring vstr;
  std::optional<std::uint64_t> opt_u64;
  std::optional<bool> opt_bool;
  std::optional<std::string> opt_str;
  std::variant<bool, std::uint32_t, std::uint64_t, std::int32_t, std::string,
               rfl::Bytestring>
      upgrade_var;
  std::variant<std::uint64_t, std::uint32_t, StatusLit, bool> shrink_var;
  rfl::Variant<std::int32_t, std::string, Empty> rfl_var;
  std::array<float, 4> arr_f{};
  std::vector<std::uint32_t> vec_u32;
  std::vector<bool> vec_bool;
  std::vector<std::optional<std::string>> vec_opt_str;
  std::vector<std::variant<std::int32_t, std::string>> vec_var;
  std::map<std::string, std::int32_t> scalar_map;
  std::map<std::string, std::string> str_map;
  std::map<std::string, std::optional<std::uint64_t>> opt_map;
  std::unordered_map<std::string, double> umap_double;
  std::shared_ptr<Empty> shared_empty;
};

struct TreeNode {
  std::uint64_t id = 0;
  std::string label;
  std::optional<std::string> note;
  std::vector<TreeNode> children;
  std::unique_ptr<TreeNode> next;

  bool operator==(const TreeNode& _other) const {
    if (id != _other.id || label != _other.label || note != _other.note ||
        children != _other.children) {
      return false;
    }
    if (static_cast<bool>(next) != static_cast<bool>(_other.next)) {
      return false;
    }
    return !next || (*next == *_other.next);
  }
};

struct MutualB;
struct MutualA {
  std::int32_t a = 0;
  std::vector<MutualB> bs;
};
struct MutualB {
  std::string name;
  std::unique_ptr<MutualA> parent;
};

// Fallback types (must NOT take direct codec)
struct WithValidator {
  rfl::Validator<int, rfl::Minimum<0>> v = 0;
};
struct WithConst {
  const int x = 1;
};
struct NonDefault {
  int x;
  explicit NonDefault(int _x) : x(_x) {}
};
struct WithNestedOpt {
  std::optional<std::optional<std::int32_t>> nested;
};
struct WithNestedOptVar {
  std::optional<std::variant<std::int32_t, std::string>> nested;
};
struct WithVariantOfOpt {
  std::variant<std::optional<std::int32_t>, std::string> item;
  std::vector<std::variant<std::optional<std::int32_t>, std::string>> vec_items;
  std::vector<std::optional<std::variant<std::int32_t, std::string>>>
      vec_opt_var;
  std::vector<std::optional<std::optional<std::int32_t>>> vec_nested_opt;
};
struct WithMultiWrappedFields {
  rfl::Rename<"renamedOpt", rfl::Description<"doc", std::optional<std::uint64_t>>>
      opt_id;
  rfl::Description<"outer",
                   rfl::Deprecated<"legacy", "inner",
                                   rfl::Rename<"blobs", std::vector<rfl::Bytestring>>>>
      blobs;
  rfl::Short<"v", rfl::Description<"vstrs", std::vector<rfl::Vectorstring>>>
      vstrs;
  rfl::Rename<"wrappedVar",
              rfl::Description<"nested",
                               std::variant<std::optional<std::string>, std::uint64_t>>>
      wrapped_var;
};
struct WithSingleVariant {
  std::variant<int> v;
};
struct WithBigEnum {
  BigEnum e = BigEnum::a;
};
struct WithReflectionType {
  using ReflectionType = int;
  int v = 0;
  const int& reflection() const { return v; }
};
struct WithRawByte {
  std::byte b{};
};

// Compile-time eligibility checks
static_assert(rfl::internal::capnproto::can_use_direct_codec_v<Empty>);
static_assert(
    rfl::internal::capnproto::can_use_direct_codec_v<HolePackingStress>);
static_assert(rfl::internal::capnproto::can_use_direct_codec_v<TreeNode>);
static_assert(rfl::internal::capnproto::can_use_direct_codec_v<MutualA>);
static_assert(rfl::internal::capnproto::can_use_direct_codec_v<WithNestedOpt>);
static_assert(
    rfl::internal::capnproto::can_use_direct_codec_v<WithNestedOptVar>);
static_assert(
    rfl::internal::capnproto::can_use_direct_codec_v<WithVariantOfOpt>);
static_assert(
    rfl::internal::capnproto::can_use_direct_codec_v<WithMultiWrappedFields>);

static_assert(!rfl::internal::capnproto::is_direct_enum_v<std::byte>);
static_assert(rfl::internal::capnproto::value_category_v<std::byte> ==
              rfl::internal::capnproto::ValueCategory::Unsupported);
static_assert(!rfl::internal::capnproto::can_use_direct_codec_v<WithRawByte>);
static_assert(!rfl::internal::capnproto::can_use_direct_codec_v<
              HolePackingStress, rfl::AddStructName<"type">>);
static_assert(!rfl::internal::capnproto::can_use_direct_codec_v<WithValidator>);
static_assert(!rfl::internal::capnproto::can_use_direct_codec_v<WithConst>);
static_assert(!rfl::internal::capnproto::can_use_direct_codec_v<NonDefault>);
static_assert(
    !rfl::internal::capnproto::can_use_direct_codec_v<WithSingleVariant>);
static_assert(!rfl::internal::capnproto::can_use_direct_codec_v<WithBigEnum>);
static_assert(
    !rfl::internal::capnproto::can_use_direct_codec_v<WithReflectionType>);

template <class T>
void verify_plan_matches_capnp_schema() {
  const auto schema = rfl::capnproto::to_schema<T>();
  const auto* plan = rfl::internal::capnproto::DirectPlanAccess::get<T>(schema);
  ASSERT_NE(plan, nullptr);
  ASSERT_FALSE(plan->nodes.empty());

  const auto root_name = rfl::capnproto::get_root_name<T>();
  const auto struct_schema =
      schema.value().getNested(root_name.c_str()).asStruct();
  const auto proto = struct_schema.getProto().getStruct();
  const auto& root_node = plan->nodes[0];

  EXPECT_EQ(root_node.data_words, proto.getDataWordCount());
  EXPECT_EQ(root_node.pointer_count, proto.getPointerCount());

  const auto capnp_fields = struct_schema.getFields();
  ASSERT_EQ(root_node.slot_count, capnp_fields.size());
  for (const auto f : capnp_fields) {
    const auto fproto = f.getProto();
    const auto idx = static_cast<std::size_t>(fproto.getCodeOrder());
    const auto& fslot = plan->slots[root_node.slot_start + idx];
    if (fproto.isGroup()) {
      const auto group_schema = f.getType().asStruct();
      const auto gproto = group_schema.getProto().getStruct();
      EXPECT_EQ(fslot.disc_offset, gproto.getDiscriminantOffset())
          << "field index " << idx;
      const auto ufields = group_schema.getUnionFields();
      for (std::size_t m = 0; m < ufields.size(); ++m) {
        const auto mproto = ufields[static_cast<capnp::uint>(m)].getProto();
        ASSERT_TRUE(mproto.isSlot());
        EXPECT_EQ(plan->union_slots[fslot.union_start + m].offset,
                  mproto.getSlot().getOffset())
            << "field " << idx << " union member " << m;
      }
    } else {
      ASSERT_TRUE(fproto.isSlot());
      EXPECT_EQ(fslot.offset, fproto.getSlot().getOffset())
          << "field index " << idx;
    }
  }
}

TEST(capnproto, direct_codec_schema_plan_matches_capnp_schema) {
  verify_plan_matches_capnp_schema<Empty>();
  verify_plan_matches_capnp_schema<HolePackingStress>();
  verify_plan_matches_capnp_schema<TreeNode>();
  verify_plan_matches_capnp_schema<MutualA>();
}

TEST(capnproto, direct_codec_wire_identity_and_cross_decode) {
  HolePackingStress obj;
  obj.b0 = true;
  obj.u64_0 = 0x123456789abcdef0ULL;
  obj.b1 = false;
  obj.lit0 = StatusLit::make<"warn">();
  obj.i8_0 = -42;
  obj.u32_0 = 987654321U;
  obj.u16_0 = 54321U;
  obj.i64_0 = -123456789012345LL;
  obj.f32_0 = 3.25f;
  obj.f64_0 = -2.718281828459;
  obj.color = Color::blue;
  obj.text = "hello capnp direct";
  obj.bytes = {std::byte{0xde}, std::byte{0xad}, std::byte{0xbe},
               std::byte{0xef}};
  obj.vstr = {'a', '\0', 'b', 'z'};
  obj.opt_u64 = 777777ULL;
  obj.opt_bool = std::nullopt;
  obj.opt_str = "present";
  obj.upgrade_var = std::string("variant text");
  obj.shrink_var = StatusLit::make<"fail">();
  obj.rfl_var = std::string("rfl variant");
  obj.arr_f = {1.0f, -2.5f, 3.75f, 0.0f};
  obj.vec_u32 = {10U, 20U, 30U, 40U};
  obj.vec_bool = {true, false, true, true, false};
  obj.vec_opt_str = {std::string("x"), std::nullopt, std::string("yz")};
  obj.vec_var = {std::int32_t{7}, std::string("eight")};
  obj.scalar_map = {{"alpha", 1}, {"beta", -2}, {"gamma", 3}};
  obj.str_map = {{"k1", "v1"}, {"k2", ""}};
  obj.opt_map = {{"none", std::nullopt}, {"some", 42ULL}};
  obj.umap_double = {{"pi", 3.14159}};
  obj.shared_empty = std::make_shared<Empty>();

  // External schema copy forces DynamicStruct fallback.
  const auto auto_schema = rfl::capnproto::to_schema<HolePackingStress>();
  const auto ext_schema =
      rfl::capnproto::Schema<HolePackingStress>::from_string(auto_schema.str())
          .value();
  EXPECT_EQ(
      rfl::internal::capnproto::DirectPlanAccess::get<HolePackingStress>(
          ext_schema),
      nullptr);

  // Packed: direct vs dynamic must be byte-for-byte identical.
  const auto direct_packed = rfl::capnproto::write(obj);
  const auto auto_schema_packed = rfl::capnproto::write(obj, auto_schema);
  const auto dynamic_packed = rfl::capnproto::write(obj, ext_schema);
  EXPECT_EQ(direct_packed, auto_schema_packed);
  EXPECT_EQ(direct_packed, dynamic_packed);

  // Unpacked: direct vs dynamic must be word-for-word identical.
  const auto direct_unpacked = rfl::capnproto::write_unpacked(obj);
  const auto dynamic_unpacked = rfl::capnproto::write_unpacked(obj, ext_schema);
  ASSERT_EQ(direct_unpacked.size(), dynamic_unpacked.size());
  EXPECT_EQ(std::memcmp(direct_unpacked.begin(), dynamic_unpacked.begin(),
                        direct_unpacked.size() * sizeof(capnp::word)),
            0);

  // Cross-decode: Direct read of Dynamic bytes, Dynamic read of Direct bytes.
  const auto r1 = rfl::capnproto::read<HolePackingStress>(dynamic_packed);
  ASSERT_TRUE(r1.has_value()) << r1.error().what();
  const auto r2 =
      rfl::capnproto::read<HolePackingStress>(direct_packed, ext_schema);
  ASSERT_TRUE(r2.has_value()) << r2.error().what();
  const auto r3 =
      rfl::capnproto::read_unpacked<HolePackingStress>(dynamic_unpacked);
  ASSERT_TRUE(r3.has_value()) << r3.error().what();
  const auto r4 = rfl::capnproto::read_unpacked<HolePackingStress>(
      direct_unpacked, ext_schema);
  ASSERT_TRUE(r4.has_value()) << r4.error().what();

  // Re-serialize all decoded copies and verify byte-exact equality.
  EXPECT_EQ(rfl::capnproto::write(*r1), direct_packed);
  EXPECT_EQ(rfl::capnproto::write(*r2), direct_packed);
  EXPECT_EQ(rfl::capnproto::write(*r3), direct_packed);
  EXPECT_EQ(rfl::capnproto::write(*r4), direct_packed);
  EXPECT_EQ(r1->umap_double.at("pi"), 3.14159);
  EXPECT_TRUE(static_cast<bool>(r1->shared_empty));
}

TEST(capnproto, direct_codec_recursive_tree) {
  TreeNode root;
  root.id = 1;
  root.label = "root";
  root.note = "top";
  TreeNode c1;
  c1.id = 2;
  c1.label = "child-1";
  c1.next = std::make_unique<TreeNode>();
  c1.next->id = 3;
  c1.next->label = "grandchild";
  root.children.push_back(std::move(c1));
  TreeNode c2;
  c2.id = 4;
  c2.label = "child-2";
  root.children.push_back(std::move(c2));

  const auto auto_schema = rfl::capnproto::to_schema<TreeNode>();
  const auto ext_schema =
      rfl::capnproto::Schema<TreeNode>::from_string(auto_schema.str()).value();

  const auto direct_bytes = rfl::capnproto::write(root);
  const auto dynamic_bytes = rfl::capnproto::write(root, ext_schema);
  EXPECT_EQ(direct_bytes, dynamic_bytes);

  const auto decoded = rfl::capnproto::read<TreeNode>(direct_bytes);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  EXPECT_EQ(*decoded, root);
}

struct ErrorTargets {
  std::optional<std::uint32_t> opt_val;
  std::variant<std::int32_t, std::string> var_val;
  StatusLit lit_val = StatusLit::make<"ok">();
  std::array<std::uint32_t, 3> fixed_arr{};
};

struct WrongArrayLenWire {
  std::optional<std::uint32_t> opt_val;
  std::variant<std::int32_t, std::string> var_val;
  StatusLit lit_val = StatusLit::make<"ok">();
  std::vector<std::uint32_t> fixed_arr;
};

TEST(capnproto, direct_codec_error_handling) {
  const auto schema = rfl::capnproto::to_schema<ErrorTargets>();
  const auto* plan =
      rfl::internal::capnproto::DirectPlanAccess::get<ErrorTargets>(schema);
  ASSERT_NE(plan, nullptr);
  const auto& root = plan->nodes[0];
  const auto* slots = plan->slots.data() + root.slot_start;

  // Null pointer with non-zero size
  const char* null_p = nullptr;
  EXPECT_FALSE(rfl::capnproto::read<ErrorTargets>(null_p, 8).has_value());

  // Truncated / corrupt packed bytes
  const std::vector<char> corrupt = {0x01, 0x02, 0x03};
  EXPECT_FALSE(rfl::capnproto::read<ErrorTargets>(corrupt).has_value());

  // Wrong std::array length on wire
  WrongArrayLenWire wrong_len;
  wrong_len.fixed_arr = {1U, 2U};  // expected 3
  const auto wrong_bytes = rfl::capnproto::write(wrong_len);
  const auto wrong_res = rfl::capnproto::read<ErrorTargets>(wrong_bytes);
  EXPECT_FALSE(wrong_res.has_value());

  // Invalid optional discriminant on wire
  {
    capnp::MallocMessageBuilder mb;
    auto root_ptr =
        capnp::_::PointerHelpers<capnp::AnyPointer>::getInternalBuilder(
            mb.initRoot<capnp::AnyPointer>());
    auto sb = root_ptr.initStruct(
        rfl::internal::capnproto::direct_node_size(root));
    sb.setDataField<std::uint16_t>(
        capnp::assumeDataOffset(slots[0].disc_offset), std::uint16_t{2});
    const auto words = capnp::messageToFlatArray(mb);
    EXPECT_FALSE(
        rfl::capnproto::read_unpacked<ErrorTargets>(words).has_value());
  }

  // Invalid variant discriminant on wire
  {
    capnp::MallocMessageBuilder mb;
    auto root_ptr =
        capnp::_::PointerHelpers<capnp::AnyPointer>::getInternalBuilder(
            mb.initRoot<capnp::AnyPointer>());
    auto sb = root_ptr.initStruct(
        rfl::internal::capnproto::direct_node_size(root));
    sb.setDataField<std::uint16_t>(
        capnp::assumeDataOffset(slots[0].disc_offset), std::uint16_t{1});
    sb.setDataField<std::uint16_t>(
        capnp::assumeDataOffset(slots[1].disc_offset), std::uint16_t{99});
    const auto words = capnp::messageToFlatArray(mb);
    EXPECT_FALSE(
        rfl::capnproto::read_unpacked<ErrorTargets>(words).has_value());
  }

  // Invalid Literal enum raw value on wire
  {
    capnp::MallocMessageBuilder mb;
    auto root_ptr =
        capnp::_::PointerHelpers<capnp::AnyPointer>::getInternalBuilder(
            mb.initRoot<capnp::AnyPointer>());
    auto sb = root_ptr.initStruct(
        rfl::internal::capnproto::direct_node_size(root));
    sb.setDataField<std::uint16_t>(
        capnp::assumeDataOffset(slots[0].disc_offset), std::uint16_t{1});
    sb.setDataField<std::uint16_t>(capnp::assumeDataOffset(slots[2].offset),
                                   std::uint16_t{99});
    const auto words = capnp::messageToFlatArray(mb);
    EXPECT_FALSE(
        rfl::capnproto::read_unpacked<ErrorTargets>(words).has_value());
  }

  // ReaderOptions traversal limit honored by DirectCodec
  {
    TreeNode big;
    big.id = 1;
    big.label = std::string(4096, 'x');
    const auto bytes = rfl::capnproto::write(big);
    capnp::ReaderOptions tiny_opts;
    tiny_opts.traversalLimitInWords = 4;
    EXPECT_FALSE(rfl::capnproto::read<TreeNode>(bytes, tiny_opts).has_value());
  }
}

TEST(capnproto, direct_codec_multi_wrapped_and_byte_blob_lists) {
  const auto auto_schema = rfl::capnproto::to_schema<WithMultiWrappedFields>();
  ASSERT_NE(rfl::internal::capnproto::DirectPlanAccess::get<
                WithMultiWrappedFields>(auto_schema),
            nullptr);
  const auto ext_schema =
      rfl::capnproto::Schema<WithMultiWrappedFields>::from_string(
          auto_schema.str())
          .value();

  const std::vector<WithMultiWrappedFields> cases = {
      WithMultiWrappedFields{
          .opt_id = std::uint64_t{9007199254740993ULL},
          .blobs = std::vector<rfl::Bytestring>{
              rfl::Bytestring{},
              rfl::Bytestring{std::byte{0x00}, std::byte{0xff}, std::byte{0x42}}},
          .vstrs = std::vector<rfl::Vectorstring>{
              rfl::Vectorstring{},
              rfl::Vectorstring{'a', '\0', 'z'}},
          .wrapped_var = std::optional<std::string>{"hello"},
      },
      WithMultiWrappedFields{
          .opt_id = std::nullopt,
          .blobs = std::vector<rfl::Bytestring>{},
          .vstrs = std::vector<rfl::Vectorstring>{rfl::Vectorstring{'x'}},
          .wrapped_var = std::optional<std::string>{std::nullopt},
      },
      WithMultiWrappedFields{
          .opt_id = std::uint64_t{0},
          .blobs = std::vector<rfl::Bytestring>{rfl::Bytestring{std::byte{7}}},
          .vstrs = std::vector<rfl::Vectorstring>{},
          .wrapped_var = std::uint64_t{42},
      },
  };

  for (const auto& obj : cases) {
    const auto direct_bytes = rfl::capnproto::write(obj);
    const auto dynamic_bytes = rfl::capnproto::write(obj, ext_schema);
    EXPECT_EQ(direct_bytes, dynamic_bytes);

    const auto dec_direct =
        rfl::capnproto::read<WithMultiWrappedFields>(dynamic_bytes);
    ASSERT_TRUE(dec_direct.has_value()) << dec_direct.error().what();
    EXPECT_EQ(rfl::capnproto::write(*dec_direct), direct_bytes);
    EXPECT_EQ(dec_direct->opt_id.value().value(), obj.opt_id.value().value());
    EXPECT_EQ(dec_direct->blobs.value().value().value(),
              obj.blobs.value().value().value());
    EXPECT_EQ(dec_direct->vstrs.value().value(), obj.vstrs.value().value());
    EXPECT_EQ(dec_direct->wrapped_var.value().value(),
              obj.wrapped_var.value().value());
  }
}

TEST(capnproto, direct_codec_nested_unions_wire_identity) {
  // 1. variant<optional<int32>, string> as struct field and in vectors
  {
    const auto auto_schema = rfl::capnproto::to_schema<WithVariantOfOpt>();
    ASSERT_NE(
        rfl::internal::capnproto::DirectPlanAccess::get<WithVariantOfOpt>(
            auto_schema),
        nullptr);
    const auto ext_schema =
        rfl::capnproto::Schema<WithVariantOfOpt>::from_string(auto_schema.str())
            .value();

    const std::vector<WithVariantOfOpt> cases = {
        WithVariantOfOpt{
            .item = std::optional<std::int32_t>{123},
            .vec_items = {std::optional<std::int32_t>{1},
                          std::optional<std::int32_t>{std::nullopt},
                          std::string{"text"}},
            .vec_opt_var = {std::nullopt,
                            std::variant<std::int32_t, std::string>{7},
                            std::variant<std::int32_t, std::string>{"ok"}},
            .vec_nested_opt = {std::nullopt,
                               std::optional<std::int32_t>{std::nullopt},
                               std::optional<std::int32_t>{99}},
        },
        WithVariantOfOpt{
            .item = std::optional<std::int32_t>{std::nullopt},
            .vec_items = {},
            .vec_opt_var = {},
            .vec_nested_opt = {},
        },
        WithVariantOfOpt{
            .item = std::string{"branch2"},
            .vec_items = {std::string{""}},
            .vec_opt_var = {std::nullopt},
            .vec_nested_opt = {std::optional<std::int32_t>{-5}},
        },
    };

    for (const auto& obj : cases) {
      const auto direct_bytes = rfl::capnproto::write(obj);
      const auto dynamic_bytes = rfl::capnproto::write(obj, ext_schema);
      EXPECT_EQ(direct_bytes, dynamic_bytes);

      const auto dec = rfl::capnproto::read<WithVariantOfOpt>(dynamic_bytes);
      ASSERT_TRUE(dec.has_value()) << dec.error().what();
      EXPECT_EQ(dec->item, obj.item);
      EXPECT_EQ(dec->vec_items, obj.vec_items);
      EXPECT_EQ(dec->vec_opt_var, obj.vec_opt_var);
      EXPECT_EQ(dec->vec_nested_opt, obj.vec_nested_opt);
    }
  }

  // 2. optional<optional<int32>> and optional<variant<int32, string>>
  {
    const auto s1 = rfl::capnproto::to_schema<WithNestedOpt>();
    ASSERT_NE(
        rfl::internal::capnproto::DirectPlanAccess::get<WithNestedOpt>(s1),
        nullptr);
    const auto ext1 =
        rfl::capnproto::Schema<WithNestedOpt>::from_string(s1.str()).value();
    for (const WithNestedOpt& obj :
         {WithNestedOpt{std::nullopt},
          WithNestedOpt{std::optional<std::int32_t>{std::nullopt}},
          WithNestedOpt{std::optional<std::int32_t>{-77}}}) {
      const auto db = rfl::capnproto::write(obj);
      EXPECT_EQ(db, rfl::capnproto::write(obj, ext1));
      const auto dec = rfl::capnproto::read<WithNestedOpt>(db);
      ASSERT_TRUE(dec.has_value()) << dec.error().what();
      EXPECT_EQ(dec->nested, obj.nested);
    }

    const auto s2 = rfl::capnproto::to_schema<WithNestedOptVar>();
    ASSERT_NE(
        rfl::internal::capnproto::DirectPlanAccess::get<WithNestedOptVar>(s2),
        nullptr);
    const auto ext2 =
        rfl::capnproto::Schema<WithNestedOptVar>::from_string(s2.str()).value();
    for (const WithNestedOptVar& obj :
         {WithNestedOptVar{std::nullopt},
          WithNestedOptVar{std::variant<std::int32_t, std::string>{42}},
          WithNestedOptVar{std::variant<std::int32_t, std::string>{"hi"}}}) {
      const auto db = rfl::capnproto::write(obj);
      EXPECT_EQ(db, rfl::capnproto::write(obj, ext2));
      const auto dec = rfl::capnproto::read<WithNestedOptVar>(db);
      ASSERT_TRUE(dec.has_value()) << dec.error().what();
      EXPECT_EQ(dec->nested, obj.nested);
    }
  }
}

TEST(capnproto, direct_codec_setup_time_schema_mismatch_errors) {
  struct Expected {
    std::int32_t count = 0;
    std::vector<std::uint64_t> ids;
    StatusLit status = StatusLit::make<"ok">();
  };

  auto check_mismatch = [](const char* _schema_text,
                           const char* _expected_substr) {
    const auto schema =
        rfl::capnproto::Schema<Expected>::from_string(_schema_text).value();
    const auto root_schema = schema.value().getNested("Expected").asStruct();
    const auto res =
        rfl::internal::capnproto::compile_and_validate_direct_plan<Expected>(
            root_schema);
    ASSERT_FALSE(res.has_value()) << "Expected mismatch for:\n" << _schema_text;
    EXPECT_NE(res.error().what().find(_expected_substr), std::string::npos)
        << "Actual error: " << res.error().what();
  };

  // Field count mismatch
  check_mismatch(R"(
@0xdbb9ad1f14bf0b36;
struct Expected {
  count @0 :Int32;
}
)",
                 "schema fields");

  // Field scalar type mismatch (Text vs Int32)
  check_mismatch(R"(
@0xdbb9ad1f14bf0b36;
enum E { ok @0; warn @1; fail @2; }
struct Expected {
  count @0 :Text;
  ids @1 :List(UInt64);
  status @2 :E;
}
)",
                 "Text");

  // List element type mismatch (Int32 vs UInt64)
  check_mismatch(R"(
@0xdbb9ad1f14bf0b36;
enum E { ok @0; warn @1; fail @2; }
struct Expected {
  count @0 :Int32;
  ids @1 :List(Int32);
  status @2 :E;
}
)",
                 "list element kind");

  // Enum enumerant count mismatch (2 vs 3)
  check_mismatch(R"(
@0xdbb9ad1f14bf0b36;
enum E { ok @0; warn @1; }
struct Expected {
  count @0 :Int32;
  ids @1 :List(UInt64);
  status @2 :E;
}
)",
                 "enum count");
}

}  // namespace test_direct_codec
