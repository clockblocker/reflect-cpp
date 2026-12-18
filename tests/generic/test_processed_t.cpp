#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/Metadata.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace test_processed_t {

// Reference implementations computing the exact value-based view types via
// to_ptr_named_tuple so every fast path is verified against the general path.
template <class T>
using ref_ptr_named_tuple_t =
    decltype(rfl::internal::to_ptr_named_tuple<T>(std::declval<T>()));

template <class T, class... Ps>
using ref_processed_t = typename rfl::internal::remove_ptrs_nt<
    decltype(rfl::Processors<Ps...>::template process<
             T, ref_ptr_named_tuple_t<T>>(
        std::declval<ref_ptr_named_tuple_t<T>>()))>::NamedTupleType;

template <class T>
constexpr bool ptr_matches_v =
    std::is_same_v<rfl::internal::ptr_named_tuple_t<T>,
                   ref_ptr_named_tuple_t<T>>;

template <class T, class... Ps>
constexpr bool processed_matches_v =
    std::is_same_v<rfl::internal::processed_t<T, rfl::Processors<Ps...>>,
                   ref_processed_t<T, Ps...>> &&
    std::is_same_v<rfl::named_tuple_t<T, Ps...>, ref_processed_t<T, Ps...>>;

struct Empty {};

struct Plain {
  const int count;
  rfl::Rename<"wireName", std::string> original;
  std::array<int, 2> values;
  std::optional<double> ratio;
  rfl::Description<"extra note", std::vector<int>> notes;
  rfl::DefaultVal<int> fallback = 7;
};

struct SnakeDto {
  int first_val;
  std::string second_val;
  rfl::Rename<"keptExact", int> renamed_field;
};

struct WithPointers {
  int* mutable_ptr;
  const int* const_target_ptr;
  int* const const_ptr;
  const int* const both_const_ptr;
};

struct Immobile {
  explicit Immobile(int) {}
  Immobile(const Immobile&) = delete;
  Immobile(Immobile&&) = delete;
};

struct WithImmobileAndMoveOnly {
  Immobile immobile;
  std::unique_ptr<int> unique_val;
};

struct WithWrappers {
  rfl::Deprecated<"old", "legacy field", std::string> legacy;
  rfl::Validator<int, rfl::Minimum<0>> non_neg;
  rfl::Skip<int> skipped;
  rfl::NamedTuple<rfl::Field<"k", int>> nested_nt;
  rfl::ExtraFields<std::string> extra;
};

struct Annotated {
  rfl::Field<"count", int> count;
  const rfl::Field<"label", std::string> label;
};

struct Flattened {
  rfl::Flatten<Plain> nested;
  int tail;
};

struct FlatSubA {
  std::optional<std::string> inputName;
  std::optional<std::string> inputUuid;
};

struct FlatSubB {
  std::array<int, 2> arr;
  rfl::Omittable<bool> enabled;
};

struct FlatMid {
  int head;
  rfl::Flatten<FlatSubA> sel;
  double tail;
};

struct FlatTrail {
  int head;
  rfl::Flatten<FlatSubB> sub;
};

struct FlatMulti {
  rfl::Flatten<FlatSubA> a;
  int mid;
  rfl::Flatten<FlatSubB> b;
};

struct FlatNestedOuter {
  rfl::Flatten<FlatMid> inner;
  std::string extra_label;
};

struct FlatWithPtr {
  rfl::Flatten<FlatSubA*> sub_ptr;
  int tail;
};

struct FlatWithNamedTuple {
  rfl::Flatten<rfl::NamedTuple<rfl::Field<"nt_a", int>>> nt;
  rfl::Field<"tail", int> tail;
};

struct FlatWithAnnotated {
  rfl::Flatten<Annotated> ann;
  rfl::Field<"tail", int> tail;
};

struct FlatWithEmpty {
  rfl::Flatten<Empty> empty;
  int tail;
};

struct FlatWithConst {
  const rfl::Flatten<FlatSubA> sub;
  int tail;
};

struct NonAggregate {
  explicit NonAggregate(int _x) : x(_x) {}
  rfl::Field<"x", int> x;
};

struct CustomNonMarkerFlagFalse {
  static constexpr bool is_marker_processor = false;

  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    return rfl::SnakeCaseToCamelCase::template process<StructType>(
        std::forward<NamedTupleType>(_nt));
  }
};

struct CustomNoFlagProcessor {
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    return rfl::AddStructName<"kind">::template process<StructType>(
        std::forward<NamedTupleType>(_nt));
  }
};

namespace {
struct AnonNamespaceStruct {
  int first_item;
  std::string second_item;
};
}  // namespace

struct MetaRenamedDto {
  int maxClients = 16;
  bool enabled = true;
};

struct MetaFieldDefaultDto {
  int retries = 3;
  std::string host = "localhost";
};

struct MetaDocOnlyDto {
  int maxClients = 16;
  std::string name;
};

struct MetaStructDefaultOnlyDto {
  int maxClients = 16;
};

struct PresenceDto {
  rfl::Omittable<bool> muted;
  rfl::Present<std::optional<int>> limit;
};

}  // namespace test_processed_t

template <>
struct rfl::Metadata<test_processed_t::MetaRenamedDto> {
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "maxClients", .rename = "max_clients"},
  }};
};

template <>
struct rfl::Metadata<test_processed_t::MetaFieldDefaultDto> {
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "retries", .default_if_missing = true},
  }};
};

template <>
struct rfl::Metadata<test_processed_t::MetaDocOnlyDto> {
  static constexpr std::string_view description = "Doc-only metadata DTO";
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "maxClients", .description = "Max concurrent clients"},
  }};
};

template <>
struct rfl::Metadata<test_processed_t::MetaStructDefaultOnlyDto> {
  static constexpr bool default_if_missing = true;
};

namespace test_processed_t {

struct FlatWithMetaSub {
  rfl::Flatten<MetaRenamedDto> sub;
  int tail;
};

// 1. ptr_named_tuple_t parity across plain, cv-qualified, empty, pointer,
// immobile, wrapper, and fallback types.
static_assert(ptr_matches_v<Empty>);
static_assert(ptr_matches_v<const Empty>);
static_assert(ptr_matches_v<Plain>);
static_assert(ptr_matches_v<const Plain>);
static_assert(ptr_matches_v<SnakeDto>);
static_assert(ptr_matches_v<WithPointers>);
static_assert(ptr_matches_v<const WithPointers>);
static_assert(ptr_matches_v<WithImmobileAndMoveOnly>);
static_assert(ptr_matches_v<WithWrappers>);
static_assert(ptr_matches_v<Annotated>);
static_assert(ptr_matches_v<Flattened>);
static_assert(ptr_matches_v<NonAggregate>);
static_assert(ptr_matches_v<rfl::NamedTuple<rfl::Field<"a", int>>>);
static_assert(ptr_matches_v<const rfl::NamedTuple<rfl::Field<"a", int>>>);
static_assert(ptr_matches_v<Plain*>);
static_assert(ptr_matches_v<const Plain*>);
static_assert(ptr_matches_v<Plain&>);
static_assert(ptr_matches_v<const Plain&>);
static_assert(ptr_matches_v<AnonNamespaceStruct>);

// 2. processed_t & named_tuple_t parity with no processors and marker
// processors (including nested Processors<...> packs).
static_assert(processed_matches_v<Empty>);
static_assert(processed_matches_v<Empty, rfl::NoExtraFields>);
static_assert(processed_matches_v<const Empty, rfl::DefaultIfMissing>);
static_assert(processed_matches_v<Plain>);
static_assert(processed_matches_v<const Plain, rfl::NoExtraFields>);
static_assert(
    processed_matches_v<Plain, rfl::NoExtraFields, rfl::DefaultIfMissing,
                        rfl::UnderlyingEnums, rfl::VariantsAsOneOf,
                        rfl::IntegerBounds, rfl::FailFast, rfl::NoFieldNames,
                        rfl::NoOptionals, rfl::AllowRawPtrs,
                        rfl::EnumNamesOnly, rfl::StringifyMapKeys,
                        rfl::DurationsAsCount, rfl::AddTagsToVariants>);
static_assert(
    processed_matches_v<Plain,
                        rfl::Processors<rfl::NoExtraFields,
                                        rfl::UnderlyingEnums>,
                        rfl::DefaultIfMissing>);
static_assert(processed_matches_v<WithPointers, rfl::AllowRawPtrs>);
static_assert(processed_matches_v<const WithPointers, rfl::AllowRawPtrs>);
static_assert(processed_matches_v<WithImmobileAndMoveOnly, rfl::NoExtraFields>);
static_assert(processed_matches_v<WithWrappers, rfl::NoExtraFields>);
static_assert(processed_matches_v<Annotated, rfl::NoExtraFields>);
static_assert(processed_matches_v<Flattened, rfl::NoExtraFields>);
static_assert(processed_matches_v<Flattened, rfl::UnqualifiedSchemaNames>);
static_assert(processed_matches_v<FlatMid>);
static_assert(processed_matches_v<FlatMid, rfl::NoExtraFields,
                                  rfl::EnumNamesOnly,
                                  rfl::UnqualifiedSchemaNames>);
static_assert(processed_matches_v<FlatTrail>);
static_assert(processed_matches_v<FlatMulti>);
static_assert(processed_matches_v<FlatMulti, rfl::NoExtraFields>);
static_assert(processed_matches_v<FlatNestedOuter>);
static_assert(processed_matches_v<FlatNestedOuter, rfl::EnumNamesOnly>);
static_assert(processed_matches_v<FlatMid, rfl::SnakeCaseToCamelCase>);
static_assert(processed_matches_v<FlatWithPtr>);
// FlatWithNamedTuple is asserted !DirectFlattenMembers::ok below (reflect-cpp's
// own to_ptr_named_tuple does not support flattening a NamedTuple directly).
static_assert(processed_matches_v<FlatWithAnnotated>);
static_assert(processed_matches_v<FlatWithEmpty>);
static_assert(processed_matches_v<FlatWithConst>);
static_assert(processed_matches_v<FlatWithMetaSub>);
// Verify direct flatten fast path actually triggers on plain flattened structs
// and falls back cleanly on unsupported shapes.
static_assert(
    rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatMid>>::ok);
static_assert(
    rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatMulti>>::ok);
static_assert(
    rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatNestedOuter>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatWithPtr>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatWithNamedTuple>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatWithAnnotated>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatWithEmpty>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatWithConst>>::ok);
static_assert(
    !rfl::internal::DirectFlattenMembers<
        rfl::internal::member_type_list_t<FlatWithMetaSub>>::ok);
static_assert(processed_matches_v<NonAggregate, rfl::NoExtraFields>);
static_assert(
    processed_matches_v<rfl::NamedTuple<rfl::Field<"a", int>>,
                        rfl::NoExtraFields>);
static_assert(processed_matches_v<Plain*, rfl::NoExtraFields>);
static_assert(processed_matches_v<const Plain&, rfl::NoExtraFields>);
static_assert(processed_matches_v<AnonNamespaceStruct, rfl::NoExtraFields>);

// 3. Non-marker & mixed processor parity (case transforms, AddStructName,
// nested non-marker packs, and custom user processors).
static_assert(processed_matches_v<SnakeDto, rfl::SnakeCaseToCamelCase>);
static_assert(
    processed_matches_v<SnakeDto, rfl::SnakeCaseToCamelCase,
                        rfl::NoExtraFields>);
static_assert(processed_matches_v<SnakeDto, rfl::SnakeCaseToKebabCase>);
static_assert(processed_matches_v<SnakeDto, rfl::SnakeCaseToPascalCase>);
static_assert(processed_matches_v<SnakeDto, rfl::ToAllCaps>);
static_assert(processed_matches_v<Plain, rfl::CamelCaseToSnakeCase>);
static_assert(processed_matches_v<Plain, rfl::AddStructName<"type">>);
static_assert(
    processed_matches_v<SnakeDto, rfl::Processors<rfl::SnakeCaseToCamelCase>,
                        rfl::NoExtraFields>);
static_assert(processed_matches_v<SnakeDto, CustomNonMarkerFlagFalse>);
static_assert(processed_matches_v<Plain, CustomNoFlagProcessor>);
static_assert(processed_matches_v<Empty, rfl::AddStructName<"type">>);
static_assert(processed_matches_v<Flattened, rfl::SnakeCaseToCamelCase>);
static_assert(processed_matches_v<Annotated, rfl::SnakeCaseToCamelCase>);
static_assert(processed_matches_v<Plain, rfl::CamelCaseToKebabCase>);

// 4. Out-of-band rfl::Metadata<T> guard and DTO/presence utility parity.
static_assert(ptr_matches_v<MetaRenamedDto>);
static_assert(processed_matches_v<MetaRenamedDto>);
static_assert(processed_matches_v<const MetaRenamedDto>);
static_assert(processed_matches_v<MetaRenamedDto, rfl::NoExtraFields>);
static_assert(processed_matches_v<MetaRenamedDto, rfl::DefaultIfMissing>);
static_assert(processed_matches_v<MetaRenamedDto, rfl::NoOptionals>);
static_assert(processed_matches_v<MetaRenamedDto, rfl::CamelCaseToKebabCase>);
static_assert(
    std::is_same_v<rfl::named_tuple_t<MetaRenamedDto>,
                   rfl::NamedTuple<rfl::Field<"max_clients", int>,
                                   rfl::Field<"enabled", bool>>>);

static_assert(processed_matches_v<MetaFieldDefaultDto>);
static_assert(processed_matches_v<MetaFieldDefaultDto, rfl::NoExtraFields>);
static_assert(processed_matches_v<MetaDocOnlyDto>);
static_assert(processed_matches_v<MetaDocOnlyDto, rfl::NoExtraFields>);
static_assert(processed_matches_v<MetaStructDefaultOnlyDto>);
static_assert(
    processed_matches_v<MetaStructDefaultOnlyDto, rfl::NoExtraFields>);
static_assert(ptr_matches_v<PresenceDto>);
static_assert(processed_matches_v<PresenceDto>);
static_assert(processed_matches_v<PresenceDto, rfl::NoExtraFields>);
static_assert(processed_matches_v<rfl::Partial<MetaRenamedDto>>);
static_assert(processed_matches_v<rfl::Required<rfl::Partial<MetaRenamedDto>>>);
static_assert(processed_matches_v<rfl::Readonly<MetaRenamedDto>>);
static_assert(
    std::is_same_v<rfl::Pick<MetaRenamedDto, "max_clients">,
                   rfl::NamedTuple<rfl::Field<"max_clients", int>>>);

TEST(generic, test_processed_t_local_struct) {
  struct LocalPlain {
    int a_val;
    rfl::Rename<"bWire", std::string> b_val;
  };

  static_assert(ptr_matches_v<LocalPlain>);
  static_assert(processed_matches_v<LocalPlain, rfl::NoExtraFields>);
  static_assert(processed_matches_v<LocalPlain, rfl::SnakeCaseToCamelCase>);
  SUCCEED();
}

}  // namespace test_processed_t
