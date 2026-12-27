#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/DocCatalog.hpp>
#include <rfl/Documentation.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/WireMetadata.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace test_p53_r1_introspect_docs {

// ---------------------------------------------------------------------------
// 1. SIMP-263: Recursive container/map ReflectionType and Reflector types
// ---------------------------------------------------------------------------

struct TrieNode {
  using ReflectionType = std::map<std::string, TrieNode>;
  std::map<std::string, TrieNode> children;
  const ReflectionType& reflection() const noexcept { return children; }
};

struct TreeList {
  using ReflectionType = std::vector<TreeList>;
  std::vector<TreeList> items;
  const ReflectionType& reflection() const noexcept { return items; }
};

struct PtrTree {
  using ReflectionType = std::vector<std::unique_ptr<PtrTree>>;
  std::vector<std::unique_ptr<PtrTree>> items;
  const ReflectionType& reflection() const noexcept { return items; }
};

struct ReflTrie {
  std::map<std::string, ReflTrie> children;
};

struct ReflTree {
  std::vector<ReflTree> items;
};

struct MutB;
struct MutA {
  using ReflectionType = std::map<std::string, MutB>;
  std::map<std::string, MutB> bs;
  const ReflectionType& reflection() const noexcept { return bs; }
};

struct MutB {
  using ReflectionType = std::vector<MutA>;
  std::vector<MutA> as;
  const ReflectionType& reflection() const noexcept { return as; }
};

struct RecursiveHolder {
  TrieNode trie;
  TreeList tree;
  PtrTree ptr_tree;
  ReflTrie refl_trie;
  ReflTree refl_tree;
  MutA mut_a;
};

// ---------------------------------------------------------------------------
// 2. SIMP-270: FieldTypeInfo requiredness vs wire::Rules + InlineFieldMeta
//    reflector guards + WireTypeClassify<std::span<char, E>>
// ---------------------------------------------------------------------------

struct NullableCustom {
  int v = 0;
};

struct RequiredNullableDto {
  rfl::Box<std::optional<int>> boxed_opt;
  rfl::Ref<std::optional<int>> ref_opt;
  NullableCustom custom_opt;
};

struct RefWrapperNullableDto {
  std::reference_wrapper<std::optional<int>> ref_opt;
};

struct CustomBoxPayload {
  int x = 0;
};

// ---------------------------------------------------------------------------
// 3. SIMP-271: Readonly<NT> struct-doc fallback under MetadataDocs/CatalogDocs
// ---------------------------------------------------------------------------

struct RoDocBase {
  int count = 0;
};
using RoDocBaseNT = rfl::named_tuple_t<RoDocBase>;
using RoDocView = rfl::Readonly<RoDocBase>;

struct EmptySection {
  static constexpr auto entries =
      rfl::doc_section(rfl::type_doc<RoDocBase>("unrelated"));
};

struct EmptyCatalog : rfl::DocCatalog<EmptySection> {};

// ---------------------------------------------------------------------------
// 4. Research P1-3 & P2: HasReadonlyNamedTuple structural views
// ---------------------------------------------------------------------------

class AliasFreeView {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"first_name", std::string>,
                                 rfl::Field<"item_count", int>>;

  AliasFreeView()
      : values_(rfl::make_field<"first_name">(std::string("alice")),
                rfl::make_field<"item_count">(3)) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};
static_assert(!std::is_aggregate_v<AliasFreeView>);

class ReflectedView {
 public:
  struct RflReadonlyTag {};
  using ImplNT = rfl::NamedTuple<rfl::Field<"internal_raw", int>>;
  ReflectedView() : values_(rfl::make_field<"internal_raw">(5)) {}
  const ImplNT& named_tuple() const noexcept { return values_; }

 private:
  ImplNT values_;
};

class ReflTypeView {
 public:
  struct RflReadonlyTag {};
  using ReflectionType = std::string;
  using ImplNT = rfl::NamedTuple<rfl::Field<"internal_raw", int>>;
  ReflTypeView() : values_(rfl::make_field<"internal_raw">(7)) {}
  const ImplNT& named_tuple() const noexcept { return values_; }
  std::string reflection() const { return "reflected-text"; }

 private:
  ImplNT values_;
};

struct AggReadonlyView {
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<rfl::Field<"a", int>>;
  NT nt_{rfl::make_field<"a">(3)};
  const NT& named_tuple() const noexcept { return nt_; }
};
static_assert(std::is_aggregate_v<AggReadonlyView>);

struct PtrReturningView {
  struct RflReadonlyTag {};
  int raw_val = 42;
  const rfl::NamedTuple<rfl::Field<"x", int>>* named_tuple() const noexcept {
    return nullptr;
  }
};

struct TagOnlyView {
  struct RflReadonlyTag {};
  int v = 1;
};

struct FlattenAliasFreeHolder {
  rfl::Flatten<AliasFreeView> sub{};
  int extra = 1;
};

struct FlattenPtrReturningHolder {
  rfl::Flatten<PtrReturningView> sub{};
  int extra = 2;
};

struct FlattenTagOnlyHolder {
  rfl::Flatten<TagOnlyView> sub{};
  int extra = 3;
};

// ---------------------------------------------------------------------------
// 5. SIMP-272 & SIMP-273: rfl::Rename aliases, Flatten<Readonly/AliasFree>
//    alias offsets, borrowed ADL extra key, and NoDocPayload contract
// ---------------------------------------------------------------------------

struct RenamedDto {
  rfl::Rename<"wire_x", int> cpp_x = 1;
};

struct RenamedSub {
  rfl::Rename<"sub_wire", int> sub_cpp = 2;
};

struct FlattenedRenamedOuter {
  rfl::Flatten<RenamedSub> sub;
  int tail = 3;
};

struct FlatTwoFieldBase {
  int a = 1;
  std::string b;
};

struct AfterFlatAggRename {
  rfl::Flatten<FlatTwoFieldBase> base;
  rfl::Rename<"wire_after_agg", int> cpp_after_agg = 8;
};

using TwoFieldNT =
    rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", std::string>>;
using RoTwoField = rfl::Readonly<TwoFieldNT>;

struct AfterReadonlyRename {
  rfl::Flatten<RoTwoField> ro;
  rfl::Rename<"wire_after", int> cpp_after = 9;
};

struct AfterAliasFreeRename {
  rfl::Flatten<AliasFreeView> view{};
  rfl::Rename<"wire_after2", int> cpp_after2 = 10;
};

struct TagExtra {
  std::string_view name;
  int tag = 0;
};

struct NonAggDto {
  NonAggDto() {}
  int id = 0;
};
static_assert(!std::is_aggregate_v<NonAggDto>);

struct BorrowedRefExtra {
  int tag = 0;
};

inline const std::string& rfl_doc_extra_field_name(
    const BorrowedRefExtra&) noexcept {
  static const std::string kKey = "id";
  return kKey;
}

template <class T>
struct ArrayArgBox {
  int payload = 0;
};

struct EventPayload {
  int a = 0;
};

struct EventOnlyNoSuccess {
  using Data = EventPayload;
};

struct MarkerOnlyProc {};

}  // namespace test_p53_r1_introspect_docs

template <>
struct rfl::Reflector<test_p53_r1_introspect_docs::ReflTrie> {
  using ReflType = std::map<std::string, test_p53_r1_introspect_docs::ReflTrie>;
  static ReflType from(const test_p53_r1_introspect_docs::ReflTrie& _t) {
    return _t.children;
  }
  static test_p53_r1_introspect_docs::ReflTrie to(const ReflType& _r) {
    return {_r};
  }
};

template <>
struct rfl::Reflector<test_p53_r1_introspect_docs::ReflTree> {
  using ReflType = std::vector<test_p53_r1_introspect_docs::ReflTree>;
  static ReflType from(const test_p53_r1_introspect_docs::ReflTree& _t) {
    return _t.items;
  }
  static test_p53_r1_introspect_docs::ReflTree to(const ReflType& _r) {
    return {_r};
  }
};

template <>
struct rfl::Reflector<test_p53_r1_introspect_docs::NullableCustom> {
  using ReflType = std::optional<int>;
  static test_p53_r1_introspect_docs::NullableCustom to(
      const ReflType& _x) noexcept {
    return {_x.value_or(0)};
  }
  static ReflType from(
      const test_p53_r1_introspect_docs::NullableCustom& _c) noexcept {
    return _c.v;
  }
};

template <>
struct rfl::Reflector<rfl::Box<test_p53_r1_introspect_docs::CustomBoxPayload>> {
  using ReflType = std::string;
  static ReflType from(
      const rfl::Box<test_p53_r1_introspect_docs::CustomBoxPayload>&) {
    return "custom-box";
  }
  static rfl::Box<test_p53_r1_introspect_docs::CustomBoxPayload> to(
      const ReflType&) {
    return rfl::Box<test_p53_r1_introspect_docs::CustomBoxPayload>::make();
  }
};

template <>
struct rfl::Reflector<test_p53_r1_introspect_docs::ReflectedView> {
  using ReflType = std::string;
  static std::string from(const test_p53_r1_introspect_docs::ReflectedView&) {
    return "from-reflector";
  }
  static test_p53_r1_introspect_docs::ReflectedView to(const std::string&) {
    return test_p53_r1_introspect_docs::ReflectedView{};
  }
};

template <>
struct rfl::Metadata<test_p53_r1_introspect_docs::RoDocBaseNT> {
  static constexpr std::string_view description = "RoDocBaseNT fallback desc";
};

template <>
struct rfl::Metadata<test_p53_r1_introspect_docs::RoDocView> {
  static constexpr rfl::FieldMeta fields[] = {
      {.name = "count", .description = "Direct count doc"},
  };
};

namespace test_p53_r1_introspect_docs {

struct P53Section {
  static constexpr auto entries = rfl::doc_section(
      rfl::type_doc<AliasFreeView>(
          "AliasFreeView desc",
          rfl::fields({
              {"first_name", "AF first name"},
              {"item_count", "AF item count"},
          }),
          rfl::extras<TagExtra>({{"first_name", 11}})),
      rfl::type_doc<PtrReturningView>(
          "PtrReturningView desc", rfl::fields({{"raw_val", "PTR raw val"}})),
      rfl::type_doc<TagOnlyView>("TagOnlyView desc",
                                 rfl::fields({{"v", "TAG v"}})),
      rfl::type_doc<RenamedDto>(
          "RenamedDto desc",
          rfl::fields({{rfl::field_key<&RenamedDto::cpp_x>(), "Doc X"}}),
          rfl::extras<TagExtra>(
              {{rfl::field_key<&RenamedDto::cpp_x>(), 42}})),
      rfl::type_doc<RenamedSub>(
          "RenamedSub desc",
          rfl::fields({{rfl::field_key<&RenamedSub::sub_cpp>(), "Sub Doc"}}),
          rfl::extras<TagExtra>(
              {{rfl::field_key<&RenamedSub::sub_cpp>(), 77}})),
      rfl::type_doc<AfterFlatAggRename>(
          "AfterFlatAggRename desc",
          rfl::fields({{rfl::field_key<&AfterFlatAggRename::cpp_after_agg>(),
                        "After Flat Agg"}}),
          rfl::extras<TagExtra>(
              {{rfl::field_key<&AfterFlatAggRename::cpp_after_agg>(), 50}})),
      rfl::extras_doc<NonAggDto>(
          rfl::extras<BorrowedRefExtra>({BorrowedRefExtra{.tag = 99}})),
      rfl::proc_doc<EventOnlyNoSuccess>(
          0, rfl::data_fields({{"a", "Event field A"}})),
      rfl::proc_doc<MarkerOnlyProc>(1));
};

struct P53Catalog : rfl::DocCatalog<P53Section> {};
using P53Docs = rfl::CatalogDocs<P53Catalog>;

// ---------------------------------------------------------------------------
// Compile-time assertions
// ---------------------------------------------------------------------------

// SIMP-263: Recursive container/map WireTypeInfo::kind and ::element_kind
static_assert(rfl::WireTypeInfo<TrieNode>::kind == rfl::WireTypeKind::Map);
static_assert(rfl::WireTypeInfo<TrieNode>::element_kind ==
              rfl::WireTypeKind::Map);
static_assert(
    std::is_same_v<rfl::WireTypeInfo<TrieNode>::ElementType, TrieNode>);
static_assert(
    std::is_same_v<rfl::WireTypeInfo<TrieNode>::ElementValueType, TrieNode>);
static_assert(rfl::WireTypeInfo<TrieNode>::uses_custom_reflection);

static_assert(rfl::WireTypeInfo<TreeList>::kind == rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<TreeList>::element_kind ==
              rfl::WireTypeKind::Array);

static_assert(rfl::WireTypeInfo<PtrTree>::kind == rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<PtrTree>::element_kind ==
              rfl::WireTypeKind::Array);
static_assert(
    std::is_same_v<rfl::WireTypeInfo<PtrTree>::ElementValueType, PtrTree>);

static_assert(rfl::WireTypeInfo<ReflTrie>::kind == rfl::WireTypeKind::Map);
static_assert(rfl::WireTypeInfo<ReflTrie>::element_kind ==
              rfl::WireTypeKind::Map);
static_assert(rfl::WireTypeInfo<ReflTrie>::uses_custom_reflection);

static_assert(rfl::WireTypeInfo<ReflTree>::kind == rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<ReflTree>::element_kind ==
              rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<ReflTree>::uses_custom_reflection);

static_assert(rfl::WireTypeInfo<MutA>::kind == rfl::WireTypeKind::Map);
static_assert(rfl::WireTypeInfo<MutA>::element_kind ==
              rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<MutB>::kind == rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<MutB>::element_kind == rfl::WireTypeKind::Map);

static_assert(rfl::WireTypeInfo<std::vector<TrieNode>>::kind ==
              rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<std::vector<TrieNode>>::element_kind ==
              rfl::WireTypeKind::Map);

// SIMP-270(1): FieldTypeInfo requiredness matches wire::Rules
static_assert(rfl::FieldTypeInfo<rfl::Box<std::optional<int>>>::presence ==
              rfl::FieldPresence::Required);
static_assert(rfl::FieldTypeInfo<rfl::Box<std::optional<int>>>::nullable);
static_assert(
    std::is_same_v<rfl::FieldTypeInfo<rfl::Box<std::optional<int>>>::ValueType,
                   int>);

static_assert(rfl::FieldTypeInfo<rfl::Ref<std::optional<int>>>::presence ==
              rfl::FieldPresence::Required);
static_assert(rfl::FieldTypeInfo<rfl::Ref<std::optional<int>>>::nullable);

static_assert(
    rfl::FieldTypeInfo<std::reference_wrapper<std::optional<int>>>::presence ==
    rfl::FieldPresence::Required);
static_assert(
    rfl::FieldTypeInfo<std::reference_wrapper<std::optional<int>>>::nullable);

static_assert(rfl::FieldTypeInfo<NullableCustom>::presence ==
              rfl::FieldPresence::Required);
static_assert(rfl::FieldTypeInfo<NullableCustom>::nullable);

static_assert(rfl::FieldTypeInfo<rfl::Box<NullableCustom>>::presence ==
              rfl::FieldPresence::Required);
static_assert(rfl::FieldTypeInfo<rfl::Box<NullableCustom>>::nullable);

static_assert(rfl::FieldTypeInfo<rfl::Box<rfl::Omittable<int>>>::presence ==
              rfl::FieldPresence::Required);
static_assert(!rfl::FieldTypeInfo<rfl::Box<rfl::Omittable<int>>>::nullable);
static_assert(rfl::FieldTypeInfo<rfl::Box<rfl::DefaultVal<int>>>::presence ==
              rfl::FieldPresence::Required);
static_assert(
    rfl::FieldTypeInfo<rfl::Box<rfl::SkipDeserialization<int>>>::presence ==
    rfl::FieldPresence::Required);
static_assert(
    !rfl::FieldTypeInfo<rfl::Box<rfl::SkipDeserialization<int>>>::skip_read);
static_assert(
    !rfl::FieldTypeInfo<rfl::Box<rfl::SkipSerialization<int>>>::skip_write);

// InlineFieldMeta reflector guard: direct Reflector<Box<CustomBoxPayload>> wins
static_assert(std::is_same_v<
              rfl::FieldTypeInfo<rfl::Box<CustomBoxPayload>>::ValueType,
              rfl::Box<CustomBoxPayload>>);
static_assert(rfl::WireTypeInfo<rfl::Box<CustomBoxPayload>>::kind ==
              rfl::WireTypeKind::String);
static_assert(
    rfl::WireTypeInfo<rfl::Box<CustomBoxPayload>>::uses_custom_reflection);

// SIMP-270(2): std::span<char> / std::span<const char> -> String
static_assert(rfl::WireTypeInfo<std::span<char>>::kind ==
              rfl::WireTypeKind::String);
static_assert(rfl::WireTypeInfo<std::span<char>>::is_string);
static_assert(!rfl::WireTypeInfo<std::span<char>>::is_bytes);
static_assert(!rfl::WireTypeInfo<std::span<char>>::is_vectorstring);
static_assert(!rfl::WireTypeInfo<std::span<char>>::is_array);
static_assert(rfl::WireTypeInfo<std::span<char>>::element_kind ==
              rfl::WireTypeKind::Unknown);

static_assert(rfl::WireTypeInfo<std::span<const char>>::kind ==
              rfl::WireTypeKind::String);
static_assert(rfl::WireTypeInfo<std::span<const char>>::is_string);
static_assert(!rfl::WireTypeInfo<std::span<const char>>::is_vectorstring);
static_assert(!rfl::WireTypeInfo<std::span<const char>>::has_fixed_size);

static_assert(rfl::WireTypeInfo<std::span<const char, 4>>::kind ==
              rfl::WireTypeKind::String);
static_assert(rfl::WireTypeInfo<std::span<const char, 4>>::has_fixed_size);
static_assert(rfl::WireTypeInfo<std::span<const char, 4>>::fixed_size == 4u);

static_assert(rfl::WireTypeInfo<std::span<std::byte>>::kind ==
              rfl::WireTypeKind::Bytes);
static_assert(rfl::WireTypeInfo<std::span<std::byte>>::is_bytestring);
static_assert(!rfl::WireTypeInfo<std::span<std::byte>>::is_vectorstring);
static_assert(rfl::WireTypeInfo<std::span<const std::byte>>::kind ==
              rfl::WireTypeKind::Bytes);
static_assert(rfl::WireTypeInfo<std::span<const std::byte>>::is_bytestring);

static_assert(rfl::WireTypeInfo<std::span<unsigned char>>::kind ==
              rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<std::span<unsigned char>>::element_kind ==
              rfl::WireTypeKind::Integer);
static_assert(rfl::WireTypeInfo<std::span<int>>::kind ==
              rfl::WireTypeKind::Array);
static_assert(rfl::WireTypeInfo<std::span<int>>::element_kind ==
              rfl::WireTypeKind::Integer);

// SIMP-271: Readonly<NT> struct-doc fallback under MetadataDocs & CatalogDocs
static_assert(rfl::has_struct_doc_v<RoDocView, rfl::MetadataDocs>);
static_assert(rfl::has_struct_doc_v<RoDocView, rfl::CatalogDocs<EmptyCatalog>>);
static_assert(
    !rfl::has_struct_doc_v<RoDocView, rfl::CatalogDocsOnly<EmptyCatalog>>);

// Research P1-3 & P2: HasReadonlyNamedTuple alignment in flattened_field_docs
// and introspect (preserving Reflector / ReflectionType precedence)
static_assert(rfl::WireTypeInfo<AliasFreeView>::is_struct);
static_assert(rfl::WireTypeInfo<AliasFreeView>::is_named_tuple);
static_assert(rfl::WireTypeInfo<AliasFreeView>::is_readonly);
static_assert(std::is_same_v<rfl::WireTypeInfo<AliasFreeView>::ReflectedType,
                             AliasFreeView::ImplNT>);
static_assert(rfl::WireTypeInfo<AggReadonlyView>::is_struct);
static_assert(rfl::WireTypeInfo<AggReadonlyView>::is_named_tuple);
static_assert(rfl::WireTypeInfo<AggReadonlyView>::is_readonly);
static_assert(rfl::WireTypeInfo<ReflectedView>::is_string);
static_assert(rfl::WireTypeInfo<ReflectedView>::uses_custom_reflection);
static_assert(!rfl::WireTypeInfo<ReflectedView>::is_readonly);
static_assert(rfl::WireTypeInfo<ReflTypeView>::is_string);
static_assert(rfl::WireTypeInfo<ReflTypeView>::uses_custom_reflection);
static_assert(!rfl::WireTypeInfo<ReflTypeView>::is_readonly);
static_assert(rfl::WireTypeInfo<TagOnlyView>::is_struct);
static_assert(!rfl::WireTypeInfo<TagOnlyView>::is_named_tuple);
static_assert(!rfl::WireTypeInfo<TagOnlyView>::is_readonly);
static_assert(rfl::WireTypeInfo<PtrReturningView>::is_struct);
static_assert(!rfl::WireTypeInfo<PtrReturningView>::is_readonly);

static_assert(rfl::internal::flattened_doc_struct_count<AliasFreeView>() == 2u);
static_assert(
    rfl::internal::flattened_doc_struct_count<FlattenAliasFreeHolder>() == 3u);
static_assert(rfl::internal::flattened_doc_struct_count<RoTwoField>() == 2u);
static_assert(rfl::internal::flattened_doc_struct_count<AggReadonlyView>() ==
              1u);
static_assert(rfl::internal::flattened_doc_struct_count<PtrReturningView>() ==
              1u);
static_assert(rfl::internal::flattened_doc_struct_count<TagOnlyView>() == 1u);
static_assert(
    rfl::internal::struct_can_extract_doc_field_names<PtrReturningView>());
static_assert(rfl::internal::struct_can_extract_doc_field_names<TagOnlyView>());
static_assert(
    !rfl::internal::struct_can_extract_doc_field_names<AggReadonlyView>());
static_assert(rfl::is_valid_field_doc_name<AliasFreeView>("first_name"));
static_assert(!rfl::is_valid_field_doc_name<AliasFreeView>("nonexistent"));
static_assert(
    rfl::internal::resolve_flattened_substruct_doc_at<FlattenAliasFreeHolder,
                                                      P53Docs>(
        0, "first_name", "first_name")
        ->description == "AF first name");
static_assert(
    rfl::internal::resolve_flattened_substruct_doc_at<FlattenAliasFreeHolder,
                                                      P53Docs>(
        1, "item_count", "item_count")
        ->description == "AF item count");

// SIMP-272(1) trait checks
static_assert(rfl::internal::is_borrowed_doc_key_result_v<std::string_view>);
static_assert(
    rfl::internal::is_borrowed_doc_key_result_v<const std::string_view&>);
static_assert(rfl::internal::is_borrowed_doc_key_result_v<const char*>);
static_assert(rfl::internal::is_borrowed_doc_key_result_v<const std::string&>);
static_assert(rfl::internal::is_borrowed_doc_key_result_v<const char (&)[4]>);
static_assert(!rfl::internal::is_borrowed_doc_key_result_v<std::string>);
static_assert(!rfl::internal::is_borrowed_doc_key_result_v<const std::string>);
static_assert(!rfl::internal::is_borrowed_doc_key_result_v<std::string&&>);

// SIMP-272(2) & (3): Rename aliases, flattened Rename fallback, and alias
// indices after Flatten<Readonly> / Flatten<AliasFreeView>
static_assert(rfl::field_key<&ArrayArgBox<int[4]>::payload>() == "payload");
static_assert(P53Catalog::find_field_extra<RenamedDto, TagExtra>(
                  "wire_x", "wire_x")
                  .has_value());
static_assert(
    P53Catalog::find_field_extra<RenamedDto, TagExtra>("wire_x", "wire_x")
        ->tag == 42);
static_assert(
    P53Catalog::find_field_extra<RenamedDto, TagExtra>("wire_x")->tag == 42);
static_assert(
    rfl::constexpr_field_doc<RenamedDto, P53Docs>(0, "wire_x", "wire_x")
        ->description == "Doc X");
static_assert(
    rfl::constexpr_field_doc<RenamedDto, P53Docs, 0>("wire_x", "wire_x")
        ->description == "Doc X");
static_assert(
    rfl::constexpr_field_doc<FlattenedRenamedOuter, P53Docs>(0, "sub_wire",
                                                             "sub_wire")
        ->description == "Sub Doc");
static_assert(
    P53Catalog::find_field_extra<FlattenedRenamedOuter, TagExtra>("sub_wire")
        ->tag == 77);
static_assert(
    rfl::constexpr_field_doc<AfterFlatAggRename, P53Docs>(2, "wire_after_agg",
                                                          "wire_after_agg")
        ->description == "After Flat Agg");
static_assert(
    P53Catalog::find_field_extra<AfterFlatAggRename, TagExtra>("wire_after_agg")
        ->tag == 50);

consteval bool verify_readonly_and_alias_free_rename_alias_offsets() noexcept {
  std::array<std::string_view, 3> ro_aliases{};
  std::size_t ro_pos = 0U;
  rfl::internal::fill_doc_rename_aliases<AfterReadonlyRename, 3>(ro_aliases,
                                                                 ro_pos);

  std::array<std::string_view, 3> af_aliases{};
  std::size_t af_pos = 0U;
  rfl::internal::fill_doc_rename_aliases<AfterAliasFreeRename, 3>(af_aliases,
                                                                  af_pos);

  return ro_pos == 3U && ro_aliases[0].empty() && ro_aliases[1].empty() &&
         ro_aliases[2] == "cpp_after" && af_pos == 3U &&
         af_aliases[0].empty() && af_aliases[1].empty() &&
         af_aliases[2] == "cpp_after2";
}
static_assert(verify_readonly_and_alias_free_rename_alias_offsets());

// SIMP-273: Valid event/marker procs never bind NoDocPayload
static_assert(P53Catalog::validate_unique_keys());
static_assert(P53Catalog::has_proc<EventOnlyNoSuccess>());
static_assert(P53Catalog::has_proc<MarkerOnlyProc>());
static_assert(P53Catalog::has_type_doc<EventPayload>());
static_assert(!P53Catalog::has_type_doc<rfl::internal::NoDocPayload>());

// ---------------------------------------------------------------------------
// Runtime tests
// ---------------------------------------------------------------------------

TEST(json, p53_r1_simp263_recursive_wire_type_info_and_for_each_field) {
  std::vector<std::pair<rfl::WireTypeKind, rfl::WireTypeKind>> kinds;
  rfl::for_each_field<RecursiveHolder>([&](const auto& _fd) {
    using Desc = std::remove_cvref_t<decltype(_fd)>;
    EXPECT_EQ(_fd.wire_type.kind, Desc::wire_type_kind);
    EXPECT_EQ(_fd.wire_type.element_kind, Desc::element_wire_type_kind);
    kinds.emplace_back(_fd.wire_type.kind, _fd.wire_type.element_kind);
  });

  ASSERT_EQ(kinds.size(), 6u);
  EXPECT_EQ(kinds[0], std::make_pair(rfl::WireTypeKind::Map,
                                     rfl::WireTypeKind::Map));
  EXPECT_EQ(kinds[1], std::make_pair(rfl::WireTypeKind::Array,
                                     rfl::WireTypeKind::Array));
  EXPECT_EQ(kinds[2], std::make_pair(rfl::WireTypeKind::Array,
                                     rfl::WireTypeKind::Array));
  EXPECT_EQ(kinds[3], std::make_pair(rfl::WireTypeKind::Map,
                                     rfl::WireTypeKind::Map));
  EXPECT_EQ(kinds[4], std::make_pair(rfl::WireTypeKind::Array,
                                     rfl::WireTypeKind::Array));
  EXPECT_EQ(kinds[5], std::make_pair(rfl::WireTypeKind::Map,
                                     rfl::WireTypeKind::Array));
}

TEST(json, p53_r1_simp270_required_nullable_parity_and_span_char) {
  // json::read requires all three keys, yet accepts explicit null values.
  const auto empty_res = rfl::json::read<RequiredNullableDto>("{}");
  EXPECT_FALSE(empty_res.has_value());

  const auto null_res = rfl::json::read<RequiredNullableDto>(
      R"({"boxed_opt":null,"ref_opt":null,"custom_opt":null})");
  ASSERT_TRUE(null_res.has_value());
  EXPECT_FALSE(null_res->boxed_opt->has_value());
  EXPECT_FALSE(null_res->ref_opt->has_value());
  EXPECT_EQ(null_res->custom_opt.v, 0);

  // to_schema lists all three keys in "required".
  const std::string schema = rfl::json::to_schema<RequiredNullableDto>();
  EXPECT_NE(schema.find(R"("required":["boxed_opt","ref_opt","custom_opt"])"),
            std::string::npos);

  // for_each_field agrees: required == true and nullable == true.
  int count = 0;
  rfl::for_each_field<RequiredNullableDto>([&](const auto& _fd) {
    ++count;
    EXPECT_EQ(_fd.presence, rfl::FieldPresence::Required);
    EXPECT_TRUE(_fd.is_required());
    EXPECT_TRUE(_fd.nullable);
  });
  EXPECT_EQ(count, 3);

  int ref_wrap_count = 0;
  rfl::for_each_field<RefWrapperNullableDto>([&](const auto& _fd) {
    ++ref_wrap_count;
    EXPECT_EQ(_fd.presence, rfl::FieldPresence::Required);
    EXPECT_TRUE(_fd.is_required());
    EXPECT_TRUE(_fd.nullable);
  });
  EXPECT_EQ(ref_wrap_count, 1);
}

TEST(json, p53_r1_simp271_readonly_struct_doc_fallback_under_policies) {
  EXPECT_EQ((rfl::struct_doc<RoDocView, rfl::MetadataDocs>()),
            "RoDocBaseNT fallback desc");
  EXPECT_EQ((rfl::struct_doc<RoDocView, rfl::CatalogDocs<EmptyCatalog>>()),
            "RoDocBaseNT fallback desc");

  const std::string default_schema = rfl::json::to_schema<RoDocView>();
  const std::string meta_schema =
      rfl::json::to_schema<RoDocView, rfl::MetadataDocs>();
  const std::string cat_schema =
      rfl::json::to_schema<RoDocView, rfl::CatalogDocs<EmptyCatalog>>();

  for (const auto& s : {default_schema, meta_schema, cat_schema}) {
    EXPECT_NE(s.find("RoDocBaseNT fallback desc"), std::string::npos);
    EXPECT_NE(s.find("Direct count doc"), std::string::npos);
  }
}

TEST(json, p53_r1_research_p1_3_flattened_structural_views_under_catalog_docs) {
  std::vector<std::pair<std::string, std::string>> ptr_fields;
  rfl::for_each_field<FlattenPtrReturningHolder, P53Docs>([&](const auto& _fd) {
    ptr_fields.emplace_back(std::string(_fd.name),
                            std::string(_fd.description));
  });
  ASSERT_EQ(ptr_fields.size(), 2u);
  EXPECT_EQ(ptr_fields[0], std::make_pair(std::string("raw_val"),
                                          std::string("PTR raw val")));
  EXPECT_EQ(ptr_fields[1], std::make_pair(std::string("extra"), std::string{}));

  std::vector<std::pair<std::string, std::string>> tag_fields;
  rfl::for_each_field<FlattenTagOnlyHolder, P53Docs>([&](const auto& _fd) {
    tag_fields.emplace_back(std::string(_fd.name),
                            std::string(_fd.description));
  });
  ASSERT_EQ(tag_fields.size(), 2u);
  EXPECT_EQ(tag_fields[0],
            std::make_pair(std::string("v"), std::string("TAG v")));
  EXPECT_EQ(tag_fields[1], std::make_pair(std::string("extra"), std::string{}));

  const std::string ptr_schema =
      rfl::json::to_schema<FlattenPtrReturningHolder, P53Docs>();
  EXPECT_NE(ptr_schema.find("PTR raw val"), std::string::npos);

  const std::string tag_schema =
      rfl::json::to_schema<FlattenTagOnlyHolder, P53Docs>();
  EXPECT_NE(tag_schema.find("TAG v"), std::string::npos);

  // Direct AliasFreeView traversal under for_each_field & to_schema
  int direct_af_count = 0;
  rfl::for_each_field<AliasFreeView, P53Docs>([&](const auto& _fd) {
    ++direct_af_count;
    if (_fd.name == "first_name") {
      EXPECT_EQ(_fd.description, "AF first name");
    } else if (_fd.name == "item_count") {
      EXPECT_EQ(_fd.description, "AF item count");
    }
  });
  EXPECT_EQ(direct_af_count, 2);

  const std::string af_schema = rfl::json::to_schema<AliasFreeView, P53Docs>();
  EXPECT_NE(af_schema.find("AliasFreeView desc"), std::string::npos);
  EXPECT_NE(af_schema.find("AF first name"), std::string::npos);
  EXPECT_NE(af_schema.find("AF item count"), std::string::npos);
}

TEST(json, p53_r1_simp272_rename_aliases_flatten_offsets_and_borrowed_adl) {
  // Flattened Rename substruct fallback via for_each_field & to_schema
  rfl::for_each_field<FlattenedRenamedOuter, P53Docs>([](const auto& _fd) {
    if (_fd.name == "sub_wire") {
      EXPECT_EQ(_fd.description, "Sub Doc");
    }
  });

  rfl::for_each_field<FlattenedRenamedOuter, rfl::SnakeCaseToCamelCase,
                      P53Docs>([](const auto& _fd) {
    if (_fd.name == "subWire") {
      EXPECT_EQ(_fd.description, "Sub Doc");
    }
  });

  const std::string flat_schema =
      rfl::json::to_schema<FlattenedRenamedOuter, P53Docs>();
  EXPECT_NE(flat_schema.find("Sub Doc"), std::string::npos);

  // Rename alias after Flatten<Aggregate>
  rfl::for_each_field<AfterFlatAggRename, P53Docs>([](const auto& _fd) {
    if (_fd.name == "wire_after_agg") {
      EXPECT_EQ(_fd.description, "After Flat Agg");
    }
  });
  const std::string after_agg_schema =
      rfl::json::to_schema<AfterFlatAggRename, P53Docs>();
  EXPECT_NE(after_agg_schema.find("After Flat Agg"), std::string::npos);

  // Borrowed lvalue-reference ADL rfl_doc_extra_field_name works ASan-cleanly
  const auto borrowed_hit =
      P53Catalog::find_field_extra<NonAggDto, BorrowedRefExtra>("id");
  ASSERT_TRUE(borrowed_hit.has_value());
  EXPECT_EQ(borrowed_hit->tag, 99);
}

// ============================================================================
// P5.3 R3 regressions: SIMP-342 (swap-safe Rename docs) & SIMP-343 (Generic)
// ============================================================================

struct R3SwapRenameDoc {
  rfl::Rename<"x", int> cpp_a = 1;
  int y = 2;
};

struct R3SwapDocCat {};

struct R3NoPreservePassProc {
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    return std::forward<NamedTupleType>(_nt);
  }
};

}  // namespace test_p53_r1_introspect_docs

template <>
struct rfl::WireMetadata<test_p53_r1_introspect_docs::R3SwapRenameDoc> {
  static constexpr std::array<rfl::FieldWireMeta, 2> fields = {{
      {.name = "x", .rename = "y"},
      {.name = "y", .rename = "x"},
  }};
};

template <>
struct rfl::Documentation<test_p53_r1_introspect_docs::R3SwapRenameDoc,
                          test_p53_r1_introspect_docs::R3SwapDocCat> {
  static constexpr std::array<rfl::FieldDoc, 1> fields = {{
      {.name = "cpp_a", .description = "Doc for cpp_a only"},
  }};
};

namespace test_p53_r1_introspect_docs {

TEST(json, p53_r3_simp342_and_simp343_swap_safe_docs_and_generic_nullable) {
  // SIMP-342: Wire-swapped Rename<"x", int> cpp_a <-> int y must never leak
  // cpp_a's doc onto wire 'x' (slot 1, member y) across introspect,
  // constexpr_field_doc, and to_schema (both preserving and non-preserving).
  std::string doc_x, doc_y;
  rfl::for_each_field<R3SwapRenameDoc, rfl::CatalogDocs<R3SwapDocCat>>(
      [&](const auto& f) {
        if (f.info().name == "x") doc_x = std::string(f.info().description);
        if (f.info().name == "y") doc_y = std::string(f.info().description);
      });
  EXPECT_EQ(doc_y, "Doc for cpp_a only");
  EXPECT_TRUE(doc_x.empty());

  std::string np_doc_x, np_doc_y;
  rfl::for_each_field<R3SwapRenameDoc, R3NoPreservePassProc,
                      rfl::CatalogDocs<R3SwapDocCat>>([&](const auto& f) {
    if (f.info().name == "x") np_doc_x = std::string(f.info().description);
    if (f.info().name == "y") np_doc_y = std::string(f.info().description);
  });
  EXPECT_EQ(np_doc_y, "Doc for cpp_a only");
  EXPECT_TRUE(np_doc_x.empty());

  const auto cf_y =
      rfl::constexpr_field_doc<R3SwapRenameDoc,
                               rfl::CatalogDocs<R3SwapDocCat>>(0, "y", "x");
  const auto cf_x =
      rfl::constexpr_field_doc<R3SwapRenameDoc,
                               rfl::CatalogDocs<R3SwapDocCat>>(1, "x", "y");
  ASSERT_TRUE(cf_y.has_value());
  EXPECT_EQ(cf_y->description, "Doc for cpp_a only");
  EXPECT_TRUE(!cf_x.has_value() || cf_x->description.empty());

  const auto js_schema =
      rfl::json::to_schema<R3SwapRenameDoc, rfl::CatalogDocs<R3SwapDocCat>>();
  const auto first_hit = js_schema.find("Doc for cpp_a only");
  ASSERT_NE(first_hit, std::string::npos);
  EXPECT_EQ(js_schema.find("Doc for cpp_a only", first_hit + 1),
            std::string::npos);

  const auto np_schema =
      rfl::json::to_schema<R3SwapRenameDoc, R3NoPreservePassProc,
                           rfl::CatalogDocs<R3SwapDocCat>>();
  const auto np_hit = np_schema.find("Doc for cpp_a only");
  ASSERT_NE(np_hit, std::string::npos);
  EXPECT_EQ(np_schema.find("Doc for cpp_a only", np_hit + 1),
            std::string::npos);

  // SIMP-343: FieldTypeInfo<Wrapper<rfl::Generic>>::nullable must be false
  // while optional<Generic> and Wrapper<optional<Generic>> remain true.
  static_assert(!rfl::FieldTypeInfo<rfl::Generic>::nullable);
  static_assert(!rfl::FieldTypeInfo<rfl::Description<"d", rfl::Generic>>::nullable);
  static_assert(!rfl::FieldTypeInfo<rfl::Rename<"k", rfl::Generic>>::nullable);
  static_assert(!rfl::FieldTypeInfo<rfl::Omittable<rfl::Generic>>::nullable);
  static_assert(
      !rfl::FieldTypeInfo<rfl::Deprecated<"msg", "d", rfl::Generic>>::nullable);
  static_assert(!rfl::FieldTypeInfo<rfl::Skip<rfl::Generic>>::nullable);
  static_assert(rfl::FieldTypeInfo<std::optional<rfl::Generic>>::nullable);
  static_assert(
      rfl::FieldTypeInfo<
          rfl::Description<"d", std::optional<rfl::Generic>>>::nullable);
}

}  // namespace test_p53_r1_introspect_docs
