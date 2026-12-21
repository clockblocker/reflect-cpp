#include <gtest/gtest.h>

#include <array>
#include <map>
#include <rfl/Flatten.hpp>
#include <rfl/Rename.hpp>
#include <rfl/internal/cpp20/FieldNameCache.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_field_name_cache {

struct Empty {};

struct Single {
  int only_field = 0;
};

struct AddrTrap {
  int v = 0;
  void operator&() const = delete;
};

struct Plain {
  int alpha = 0;
  double beta = 0.0;
  std::array<int, 4> arr{};
  AddrTrap trap{};
};

struct Outer {
  struct Inner {
    struct Leaf {
      int leaf_a = 0;
      int leaf_b = 0;
      int leaf_c = 0;
    };
  };
};

namespace {
struct AnonStruct {
  int anon_first = 0;
  std::string anon_second;
  double anon_third = 0.0;
};
}  // namespace

template <class T>
struct Box {
  T boxed_value{};
  int boxed_tag = 0;
};

template <class K, class V>
struct MapPair {
  K map_key{};
  V map_value{};
  int map_version = 0;
};

struct BaseAgg {
  int base_x = 0;
  int base_y = 0;
};

struct MixedRename {
  int raw_first = 0;
  rfl::Rename<"wireSecond", int> renamed_second{0};
  int raw_third = 0;
};

struct AllRenamed {
  rfl::Rename<"k1", int> a{0};
  rfl::Rename<"k2", std::string> b{};
};

struct FlatLeaf {
  int leaf_x = 0;
  rfl::Rename<"leafWireY", int> leaf_y{0};
};

struct FlatMid {
  int mid_a = 0;
  rfl::Flatten<FlatLeaf> nested;
};

struct MixedFlatten {
  int top_before = 0;
  rfl::Flatten<FlatMid> mid;
  rfl::Rename<"topWireAfter", int> top_after{0};
};

struct AllFlattened {
  rfl::Flatten<BaseAgg> first;
  rfl::Flatten<AllRenamed> second;
};

#define RFL_TEST_DECL_10(P, B) \
  int P##B##0 = 0;             \
  int P##B##1 = 0;             \
  int P##B##2 = 0;             \
  int P##B##3 = 0;             \
  int P##B##4 = 0;             \
  int P##B##5 = 0;             \
  int P##B##6 = 0;             \
  int P##B##7 = 0;             \
  int P##B##8 = 0;             \
  int P##B##9 = 0;

struct Wide240 {
  RFL_TEST_DECL_10(w, 00) RFL_TEST_DECL_10(w, 01) RFL_TEST_DECL_10(w, 02)
  RFL_TEST_DECL_10(w, 03) RFL_TEST_DECL_10(w, 04) RFL_TEST_DECL_10(w, 05)
  RFL_TEST_DECL_10(w, 06) RFL_TEST_DECL_10(w, 07) RFL_TEST_DECL_10(w, 08)
  RFL_TEST_DECL_10(w, 09) RFL_TEST_DECL_10(w, 10) RFL_TEST_DECL_10(w, 11)
  RFL_TEST_DECL_10(w, 12) RFL_TEST_DECL_10(w, 13) RFL_TEST_DECL_10(w, 14)
  RFL_TEST_DECL_10(w, 15) RFL_TEST_DECL_10(w, 16) RFL_TEST_DECL_10(w, 17)
  RFL_TEST_DECL_10(w, 18) RFL_TEST_DECL_10(w, 19) RFL_TEST_DECL_10(w, 20)
  RFL_TEST_DECL_10(w, 21) RFL_TEST_DECL_10(w, 22) RFL_TEST_DECL_10(w, 23)
};

template <class A, class B>
struct WideTemplated256 {
  RFL_TEST_DECL_10(f, 00) RFL_TEST_DECL_10(f, 01) RFL_TEST_DECL_10(f, 02)
  RFL_TEST_DECL_10(f, 03) RFL_TEST_DECL_10(f, 04) RFL_TEST_DECL_10(f, 05)
  RFL_TEST_DECL_10(f, 06) RFL_TEST_DECL_10(f, 07) RFL_TEST_DECL_10(f, 08)
  RFL_TEST_DECL_10(f, 09) RFL_TEST_DECL_10(f, 10) RFL_TEST_DECL_10(f, 11)
  RFL_TEST_DECL_10(f, 12) RFL_TEST_DECL_10(f, 13) RFL_TEST_DECL_10(f, 14)
  RFL_TEST_DECL_10(f, 15) RFL_TEST_DECL_10(f, 16) RFL_TEST_DECL_10(f, 17)
  RFL_TEST_DECL_10(f, 18) RFL_TEST_DECL_10(f, 19) RFL_TEST_DECL_10(f, 20)
  RFL_TEST_DECL_10(f, 21) RFL_TEST_DECL_10(f, 22) RFL_TEST_DECL_10(f, 23)
  RFL_TEST_DECL_10(f, 24)
  int f250 = 0;
  int f251 = 0;
  int f252 = 0;
  int f253 = 0;
  int f254 = 0;
  int f255 = 0;
};

#undef RFL_TEST_DECL_10

using rfl::internal::cpp20::FieldNameCache;

// Compile-time verification across every category
static_assert(FieldNameCache<Empty>::views.empty());

static_assert(FieldNameCache<Single>::views.size() == 1);
static_assert(FieldNameCache<Single>::views[0] == "only_field");

static_assert(FieldNameCache<Plain>::views.size() == 4);
static_assert(FieldNameCache<Plain>::views[0] == "alpha");
static_assert(FieldNameCache<Plain>::views[1] == "beta");
static_assert(FieldNameCache<Plain>::views[2] == "arr");
static_assert(FieldNameCache<Plain>::views[3] == "trap");

static_assert(FieldNameCache<const Plain&>::views.size() == 4);
static_assert(FieldNameCache<Plain*>::views.size() == 4);
static_assert(FieldNameCache<Plain*>::views[2] == "arr");

static_assert(FieldNameCache<Outer::Inner::Leaf>::views.size() == 3);
static_assert(FieldNameCache<Outer::Inner::Leaf>::views[0] == "leaf_a");
static_assert(FieldNameCache<Outer::Inner::Leaf>::views[2] == "leaf_c");

static_assert(FieldNameCache<AnonStruct>::views.size() == 3);
static_assert(FieldNameCache<AnonStruct>::views[0] == "anon_first");
static_assert(FieldNameCache<AnonStruct>::views[1] == "anon_second");
static_assert(FieldNameCache<AnonStruct>::views[2] == "anon_third");

static_assert(FieldNameCache<Box<std::string>>::views.size() == 2);
static_assert(FieldNameCache<Box<std::string>>::views[0] == "boxed_value");
static_assert(FieldNameCache<Box<std::string>>::views[1] == "boxed_tag");

using ComplexMapPair =
    MapPair<std::map<std::string, std::vector<int>>, std::pair<double, char>>;
static_assert(FieldNameCache<ComplexMapPair>::views.size() == 3);
static_assert(FieldNameCache<ComplexMapPair>::views[0] == "map_key");
static_assert(FieldNameCache<ComplexMapPair>::views[1] == "map_value");
static_assert(FieldNameCache<ComplexMapPair>::views[2] == "map_version");

static_assert(FieldNameCache<MixedRename>::views.size() == 3);
static_assert(FieldNameCache<MixedRename>::views[0] == "raw_first");
static_assert(FieldNameCache<MixedRename>::views[1] == "wireSecond");
static_assert(FieldNameCache<MixedRename>::views[2] == "raw_third");

static_assert(FieldNameCache<AllRenamed>::views.size() == 2);
static_assert(FieldNameCache<AllRenamed>::views[0] == "k1");
static_assert(FieldNameCache<AllRenamed>::views[1] == "k2");

static_assert(FieldNameCache<MixedFlatten>::views.size() == 5);
static_assert(FieldNameCache<MixedFlatten>::views[0] == "top_before");
static_assert(FieldNameCache<MixedFlatten>::views[1] == "mid_a");
static_assert(FieldNameCache<MixedFlatten>::views[2] == "leaf_x");
static_assert(FieldNameCache<MixedFlatten>::views[3] == "leafWireY");
static_assert(FieldNameCache<MixedFlatten>::views[4] == "topWireAfter");

static_assert(FieldNameCache<AllFlattened>::views.size() == 4);
static_assert(FieldNameCache<AllFlattened>::views[0] == "base_x");
static_assert(FieldNameCache<AllFlattened>::views[1] == "base_y");
static_assert(FieldNameCache<AllFlattened>::views[2] == "k1");
static_assert(FieldNameCache<AllFlattened>::views[3] == "k2");

static_assert(FieldNameCache<Wide240>::views.size() == 240);
static_assert(FieldNameCache<Wide240>::views[0] == "w000");
static_assert(FieldNameCache<Wide240>::views[127] == "w127");
static_assert(FieldNameCache<Wide240>::views[128] == "w128");
static_assert(FieldNameCache<Wide240>::views[239] == "w239");

using WideTmpl = WideTemplated256<std::map<std::string, int>, std::vector<int>>;
static_assert(FieldNameCache<WideTmpl>::views.size() == 256);
static_assert(FieldNameCache<WideTmpl>::views[0] == "f000");
static_assert(FieldNameCache<WideTmpl>::views[128] == "f128");
static_assert(FieldNameCache<WideTmpl>::views[255] == "f255");

#if defined(__clang__) || defined(__GNUC__)
// Direct synthetic parser checks (Clang-style, GCC-style, mixed prefix
// fallback, nested member fallback, operator tokens, and invalid signatures).
constexpr auto kSynthGccMixedPrefix =
    rfl::internal::cpp20::parse_void_ptr_array_field_names<4>(
        "fn [with auto _ptrs = VoidPtrArray<4>{const volatile void* [4]{"
        "((const volatile void*)(& fake_object<D>.object_.Base::b0)), "
        "((const volatile void*)(& fake_object<D>.object_.Derived::d0)), "
        "((const volatile void*)(& fake_object<D>.object_.Derived::d1)), "
        "((const volatile void*)(& fake_object<D>.object_.Derived::sub.d2))}}]");
static_assert(kSynthGccMixedPrefix[0] == "b0");
static_assert(kSynthGccMixedPrefix[1] == "d0");
static_assert(kSynthGccMixedPrefix[2] == "d1");
static_assert(kSynthGccMixedPrefix[3] == "d2");
static_assert(rfl::internal::cpp20::all_field_names_valid(kSynthGccMixedPrefix));

constexpr auto kSynthClangTemplateOp =
    rfl::internal::cpp20::parse_void_ptr_array_field_names<3>(
        "fn [_ptrs = VoidPtrArray<3>{{&fake_object<H::operator,(int)::L<A, B>>.object_.first, "
        "&fake_object<H::operator,(int)::L<A, B>>.object_.second, "
        "&fake_object<H::operator,(int)::L<A, B>>.object_.third}}]");
static_assert(kSynthClangTemplateOp[0] == "first");
static_assert(kSynthClangTemplateOp[1] == "second");
static_assert(kSynthClangTemplateOp[2] == "third");
static_assert(
    rfl::internal::cpp20::all_field_names_valid(kSynthClangTemplateOp));

constexpr auto kSynthInvalid =
    rfl::internal::cpp20::parse_void_ptr_array_field_names<2>(
        "fn [_ptrs = VoidPtrArray<2>{{no_separator_here, &obj.123bad}}]");
static_assert(!rfl::internal::cpp20::all_field_names_valid(kSynthInvalid));

// Verify direct extract_and_validate_field_names<ptrs, N>() entry point
// preserved for opt-in callers (e.g., <rfl/members.hpp>).
consteval auto test_direct_extract_api() {
  constexpr auto kMeta =
      rfl::internal::cpp20::apply_to_fields_impl<const Plain, 4>(
          rfl::internal::cpp20::get_fake_object<Plain>(),
          rfl::internal::cpp20::MakeFieldMetaPack{});
  return rfl::internal::cpp20::extract_and_validate_field_names<kMeta.ptrs,
                                                                4>();
}
constexpr auto kDirectPlainNames = test_direct_extract_api();
static_assert(kDirectPlainNames.size() == 4);
static_assert(kDirectPlainNames[0] == "alpha");
static_assert(kDirectPlainNames[3] == "trap");
#endif

TEST(generic, field_name_cache_categories_and_wide_structs) {
  const auto& w240 = FieldNameCache<Wide240>::views;
  ASSERT_EQ(w240.size(), 240u);
  for (std::size_t i = 0; i < 240; ++i) {
    char buf[8];
    buf[0] = 'w';
    buf[1] = static_cast<char>('0' + (i / 100));
    buf[2] = static_cast<char>('0' + ((i / 10) % 10));
    buf[3] = static_cast<char>('0' + (i % 10));
    buf[4] = '\0';
    EXPECT_EQ(w240[i], std::string_view(buf));
  }

  const auto& w256 = FieldNameCache<WideTmpl>::views;
  ASSERT_EQ(w256.size(), 256u);
  for (std::size_t i = 0; i < 256; ++i) {
    char buf[8];
    buf[0] = 'f';
    buf[1] = static_cast<char>('0' + (i / 100));
    buf[2] = static_cast<char>('0' + ((i / 10) % 10));
    buf[3] = static_cast<char>('0' + (i % 10));
    buf[4] = '\0';
    EXPECT_EQ(w256[i], std::string_view(buf));
  }

  // Runtime check on Rename / Flatten / Anon / Template / Nested
  EXPECT_EQ(FieldNameCache<Plain>::views[0], "alpha");
  EXPECT_EQ(FieldNameCache<AnonStruct>::views[1], "anon_second");
  EXPECT_EQ(FieldNameCache<ComplexMapPair>::views[2], "map_version");
  EXPECT_EQ(FieldNameCache<MixedFlatten>::views[3], "leafWireY");
  EXPECT_EQ(FieldNameCache<AllFlattened>::views[3], "k2");

  EXPECT_EQ(FieldNameCache<BaseAgg>::views[0], "base_x");
  EXPECT_EQ(FieldNameCache<BaseAgg>::views[1], "base_y");
}

}  // namespace test_field_name_cache
