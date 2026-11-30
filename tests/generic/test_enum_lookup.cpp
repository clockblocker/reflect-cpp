#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <rfl.hpp>
#include <rfl/internal/enums/lookup.hpp>
#include <string>
#include <string_view>

namespace test_enum_lookup {

using namespace std::string_view_literals;

// 1. Small contiguous enum (<= 8 enumerators).
enum class SmallContig { alpha = -2, beta = -1, gamma = 0, delta = 1, eps = 2 };

// 2. Large contiguous enum (64 enumerators, negative start, unsorted names of
// varied lengths so binary search table is built for from_string while
// to_string uses O(1) direct indexing).
enum class Contig64 {
  zeta_0 = -32,
  a_1,
  middle_name_2,
  b_3,
  y_4,
  long_enumerator_five,
  c_6,
  x_7,
  d_8,
  w_9,
  e_10,
  v_11,
  f_12,
  u_13,
  g_14,
  t_15,
  h_16,
  s_17,
  i_18,
  r_19,
  j_20,
  q_21,
  k_22,
  p_23,
  l_24,
  o_25,
  m_26,
  n_27,
  n_28,
  m_29,
  o_30,
  l_31,
  p_32,
  k_33,
  q_34,
  j_35,
  r_36,
  i_37,
  s_38,
  h_39,
  t_40,
  g_41,
  u_42,
  f_43,
  v_44,
  e_45,
  w_46,
  d_47,
  x_48,
  c_49,
  y_50,
  b_51,
  z_52,
  a_53,
  aa_54,
  zz_55,
  ab_56,
  zy_57,
  ac_58,
  zx_59,
  ad_60,
  zw_61,
  ae_62,
  omega_63
};

// 3. Large non-contiguous / sparse enum (64 enumerators, negative + positive).
enum class Sparse64 {
  sp_n250 = -250,
  sp_n241 = -241,
  sp_n233 = -233,
  sp_n220 = -220,
  sp_n211 = -211,
  sp_n205 = -205,
  sp_n197 = -197,
  sp_n188 = -188,
  sp_n176 = -176,
  sp_n164 = -164,
  sp_n155 = -155,
  sp_n143 = -143,
  sp_n131 = -131,
  sp_n120 = -120,
  sp_n113 = -113,
  sp_n101 = -101,
  sp_n94 = -94,
  sp_n87 = -87,
  sp_n76 = -76,
  sp_n68 = -68,
  sp_n59 = -59,
  sp_n47 = -47,
  sp_n38 = -38,
  sp_n29 = -29,
  sp_n21 = -21,
  sp_n14 = -14,
  sp_n9 = -9,
  sp_n5 = -5,
  sp_n2 = -2,
  sp_0 = 0,
  sp_3 = 3,
  sp_7 = 7,
  sp_11 = 11,
  sp_16 = 16,
  sp_22 = 22,
  sp_28 = 28,
  sp_35 = 35,
  sp_42 = 42,
  sp_49 = 49,
  sp_57 = 57,
  sp_64 = 64,
  sp_73 = 73,
  sp_81 = 81,
  sp_90 = 90,
  sp_98 = 98,
  sp_107 = 107,
  sp_116 = 116,
  sp_125 = 125,
  sp_134 = 134,
  sp_142 = 142,
  sp_151 = 151,
  sp_160 = 160,
  sp_169 = 169,
  sp_177 = 177,
  sp_186 = 186,
  sp_194 = 194,
  sp_203 = 203,
  sp_212 = 212,
  sp_221 = 221,
  sp_229 = 229,
  sp_237 = 237,
  sp_244 = 244,
  sp_249 = 249,
  sp_255 = 255
};

// 4. 64-bit sparse enums with values beyond 32-bit range.
enum class Sparse64Bit : int64_t {
  s_z = 1000000000000LL,
  s_a = 1000000000017LL,
  s_m = 1000000000033LL,
  s_c = 1000000000051LL,
  s_x = 1000000000077LL,
  s_b = 1000000000099LL,
  s_q = 1000000000123LL,
  s_e = 1000000000149LL,
  s_w = 1000000000171LL,
  s_d = 1000000000199LL,
  s_p = 1000000000222LL,
  s_f = 1000000000255LL
};

enum class NegSparse64Bit : int64_t {
  n_0 = -1000000000250LL,
  n_1 = -1000000000220LL,
  n_2 = -1000000000195LL,
  n_3 = -1000000000170LL,
  n_4 = -1000000000140LL,
  n_5 = -1000000000110LL,
  n_6 = -1000000000085LL,
  n_7 = -1000000000060LL,
  n_8 = -1000000000035LL,
  n_9 = -1000000000010LL,
  n_10 = -1000000000001LL
};

// 5. Unscoped sparse enum (> 8 enumerators).
enum UnscopedSparse {
  us_zeta = -40,
  us_alpha = -30,
  us_theta = -20,
  us_beta = -10,
  us_zero = 0,
  us_gamma = 7,
  us_delta = 15,
  us_epsilon = 24,
  us_eta = 33,
  us_iota = 42,
  us_kappa = 55,
  us_omega = 99
};

// 6. Empty enum.
enum class EmptyEnum {};

// 7. Aliased enum (C++20 canonical first enumerator + direct lookup table
// testing for C++26/general multi-alias tables).
enum class AliasedEnum {
  primary_a = 10,
  alias_a = 10,
  primary_b = 20,
  alias_b = 20,
  v3 = 30,
  v4 = 40,
  v5 = 50,
  v6 = 60,
  v7 = 70,
  v8 = 80,
  v9 = 90,
  v10 = 100
};

// 8. Large 64-bit unsigned flag enum (35+ single-bit flags + zero + compound).
enum class LargeFlags64 : uint64_t {
  none = 0,
  f0 = 1ULL << 0,
  f1 = 1ULL << 1,
  f2 = 1ULL << 2,
  f3 = 1ULL << 3,
  f4 = 1ULL << 4,
  f5 = 1ULL << 5,
  f6 = 1ULL << 6,
  f7 = 1ULL << 7,
  f8 = 1ULL << 8,
  f9 = 1ULL << 9,
  f10 = 1ULL << 10,
  f11 = 1ULL << 11,
  f12 = 1ULL << 12,
  f13 = 1ULL << 13,
  f14 = 1ULL << 14,
  f15 = 1ULL << 15,
  f16 = 1ULL << 16,
  f17 = 1ULL << 17,
  f18 = 1ULL << 18,
  f19 = 1ULL << 19,
  f20 = 1ULL << 20,
  f21 = 1ULL << 21,
  f22 = 1ULL << 22,
  f23 = 1ULL << 23,
  f24 = 1ULL << 24,
  f25 = 1ULL << 25,
  f26 = 1ULL << 26,
  f27 = 1ULL << 27,
  f28 = 1ULL << 28,
  f29 = 1ULL << 29,
  f30 = 1ULL << 30,
  f31 = 1ULL << 31,
  f40 = 1ULL << 40,
  f62 = 1ULL << 62,
  f63 = 1ULL << 63,
  combo = (1ULL << 0) | (1ULL << 15) | (1ULL << 62)
};

inline LargeFlags64 operator|(const LargeFlags64 _a,
                              const LargeFlags64 _b) noexcept {
  return static_cast<LargeFlags64>(static_cast<uint64_t>(_a) |
                                   static_cast<uint64_t>(_b));
}

// 9. Signed 64-bit flag enum with MSB (INT64_MIN) set so enchantum::entries is
// NOT sorted by signed underlying value, exercising value-heapsort in C++20.
enum class SignedFlags64 : int64_t {
  sf_none = 0,
  sf_0 = 1LL << 0,
  sf_1 = 1LL << 1,
  sf_2 = 1LL << 2,
  sf_3 = 1LL << 3,
  sf_4 = 1LL << 4,
  sf_5 = 1LL << 5,
  sf_6 = 1LL << 6,
  sf_7 = 1LL << 7,
  sf_8 = 1LL << 8,
  sf_9 = 1LL << 9,
  sf_msb = std::numeric_limits<int64_t>::min()
};

inline SignedFlags64 operator|(const SignedFlags64 _a,
                               const SignedFlags64 _b) noexcept {
  return static_cast<SignedFlags64>(
      static_cast<int64_t>(static_cast<uint64_t>(_a) |
                           static_cast<uint64_t>(_b)));
}

}  // namespace test_enum_lookup

template <>
struct rfl::config::enum_range<test_enum_lookup::Sparse64Bit> {
  static constexpr int64_t min = 1000000000000LL;
  static constexpr int64_t max = 1000000000260LL;
};

template <>
struct rfl::config::enum_range<test_enum_lookup::NegSparse64Bit> {
  static constexpr int64_t min = -1000000000260LL;
  static constexpr int64_t max = -1000000000000LL;
};

namespace test_enum_lookup {

TEST(generic, test_enum_lookup_contiguous_small_and_large) {
  // Small contiguous enum round-trip.
  for (const auto& [name, val] : rfl::get_enumerator_array<SmallContig>()) {
    EXPECT_EQ(rfl::enum_to_string(val), name);
    const auto parsed = rfl::string_to_enum<SmallContig, true>(name);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }
  EXPECT_EQ(rfl::enum_to_string(static_cast<SmallContig>(-3)), "-3");
  EXPECT_EQ(rfl::enum_to_string(static_cast<SmallContig>(3)), "3");

  // Large 64-enumerator contiguous enum.
  constexpr auto entries = rfl::get_enumerator_array<Contig64>();
  static_assert(entries.size() == 64);

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  static_assert(rfl::internal::enums::is_contiguous_ascending<int>(
      rfl::internal::enums::cpp20::EnchantumEntries<Contig64>::get()));
  static_assert(rfl::internal::enums::cpp20::from_string<Contig64>("zeta_0") ==
                Contig64::zeta_0);
  static_assert(
      rfl::internal::enums::cpp20::from_string<Contig64>("omega_63") ==
      Contig64::omega_63);
  static_assert(
      !rfl::internal::enums::cpp20::from_string<Contig64>("missing").has_value());
#endif

  for (const auto& [name, val] : entries) {
    EXPECT_EQ(rfl::enum_to_string(val), name);
    const auto parsed = rfl::string_to_enum<Contig64, true>(name);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }

  // Non-null-terminated slice lookup into binary-searched table.
  const std::string_view slice_buf = "XXlong_enumerator_fiveYY";
  const auto parsed_slice =
      rfl::string_to_enum<Contig64, true>(slice_buf.substr(2, 20));
  ASSERT_TRUE(parsed_slice.has_value()) << parsed_slice.error().what();
  EXPECT_EQ(*parsed_slice, Contig64::long_enumerator_five);

  // Out-of-range values fall back to decimal representation.
  EXPECT_EQ(rfl::enum_to_string(static_cast<Contig64>(-33)), "-33");
  EXPECT_EQ(rfl::enum_to_string(static_cast<Contig64>(32)), "32");
  EXPECT_EQ(rfl::enum_to_string(
                static_cast<Contig64>(std::numeric_limits<int>::min())),
            std::to_string(std::numeric_limits<int>::min()));
  EXPECT_EQ(rfl::enum_to_string(
                static_cast<Contig64>(std::numeric_limits<int>::max())),
            std::to_string(std::numeric_limits<int>::max()));

  // Invalid string preserves exact error message format.
  const auto bad = rfl::string_to_enum<Contig64>("not_a_value");
  ASSERT_FALSE(bad.has_value());
  EXPECT_EQ(bad.error().what().find("Invalid enum value: 'not_a_value'. Must be one of [zeta_0, a_1,"),
            0u)
      << bad.error().what();
}

TEST(generic, test_enum_lookup_sparse_64_and_negative) {
  constexpr auto entries = rfl::get_enumerator_array<Sparse64>();
  static_assert(entries.size() == 64);

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  static_assert(!rfl::internal::enums::is_contiguous_ascending<int>(
      rfl::internal::enums::cpp20::EnchantumEntries<Sparse64>::get()));
  static_assert(rfl::internal::enums::is_sorted_by_value<int>(
      rfl::internal::enums::cpp20::EnchantumEntries<Sparse64>::get()));
#endif

  for (const auto& [name, val] : entries) {
    EXPECT_EQ(rfl::enum_to_string(val), name);
    const auto parsed = rfl::string_to_enum<Sparse64, true>(name);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }

  // Gap values fall back to decimal strings.
  for (const int gap : {-251, -249, -100, -1, 1, 2, 100, 250, 256}) {
    EXPECT_EQ(rfl::enum_to_string(static_cast<Sparse64>(gap)),
              std::to_string(gap));
  }

  EXPECT_FALSE((rfl::string_to_enum<Sparse64, true>("sp_1").has_value()));
  EXPECT_FALSE((rfl::string_to_enum<Sparse64, true>("").has_value()));
}

TEST(generic, test_enum_lookup_64bit_sparse_and_unscoped) {
  constexpr auto pos_entries = rfl::get_enumerator_array<Sparse64Bit>();
  static_assert(pos_entries.size() == 12);
  for (const auto& [name, val] : pos_entries) {
    EXPECT_EQ(rfl::enum_to_string(val), name);
    const auto parsed = rfl::string_to_enum<Sparse64Bit, true>(name);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }
  EXPECT_EQ(rfl::enum_to_string(static_cast<Sparse64Bit>(0)), "0");
  EXPECT_EQ(rfl::enum_to_string(static_cast<Sparse64Bit>(1000000000001LL)),
            "1000000000001");
  EXPECT_EQ(rfl::enum_to_string(
                static_cast<Sparse64Bit>(std::numeric_limits<int64_t>::max())),
            std::to_string(std::numeric_limits<int64_t>::max()));

  constexpr auto neg_entries = rfl::get_enumerator_array<NegSparse64Bit>();
  static_assert(neg_entries.size() == 11);
  for (const auto& [name, val] : neg_entries) {
    EXPECT_EQ(rfl::enum_to_string(val), name);
    const auto parsed = rfl::string_to_enum<NegSparse64Bit, true>(name);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }
  EXPECT_EQ(rfl::enum_to_string(
                static_cast<NegSparse64Bit>(std::numeric_limits<int64_t>::min())),
            std::to_string(std::numeric_limits<int64_t>::min()));

  constexpr auto unscoped_entries = rfl::get_enumerator_array<UnscopedSparse>();
  static_assert(unscoped_entries.size() == 12);
  for (const auto& [name, val] : unscoped_entries) {
    EXPECT_EQ(rfl::enum_to_string(val), name);
    const auto parsed = rfl::string_to_enum<UnscopedSparse, true>(name);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }
  EXPECT_EQ(rfl::enum_to_string(static_cast<UnscopedSparse>(1)), "1");
}

TEST(generic, test_enum_lookup_empty_enum) {
  EXPECT_FALSE(
      rfl::internal::enums::from_string<EmptyEnum>("anything").has_value());
  EXPECT_EQ(rfl::enum_to_string(static_cast<EmptyEnum>(42)), "42");
  EXPECT_EQ(rfl::enum_to_string(static_cast<EmptyEnum>(-7)), "-7");

  const auto bad = rfl::string_to_enum<EmptyEnum, true>("foo");
  ASSERT_FALSE(bad.has_value());
  EXPECT_EQ(bad.error().what(),
            "Invalid enum value: 'foo'. Must be one of [].");

  const auto numeric = rfl::string_to_enum<EmptyEnum>("42");
  ASSERT_TRUE(numeric.has_value()) << numeric.error().what();
  EXPECT_EQ(static_cast<int>(*numeric), 42);
}

TEST(generic, test_enum_lookup_flags_large_and_signed_msb) {
  EXPECT_EQ(rfl::enum_to_string(LargeFlags64::none), "none");
  const auto parsed_none = rfl::string_to_enum<LargeFlags64, true>("none");
  ASSERT_TRUE(parsed_none.has_value()) << parsed_none.error().what();
  EXPECT_EQ(*parsed_none, LargeFlags64::none);

  for (const auto& [name, val] : rfl::get_enumerator_array<LargeFlags64>()) {
    const auto raw = static_cast<uint64_t>(val);
    if (raw == 0 || std::has_single_bit(raw)) {
      EXPECT_EQ(rfl::enum_to_string(val), std::string(name));
    }
    const auto parsed = rfl::string_to_enum<LargeFlags64, true>(name);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }

  // Combined flags including high 64-bit bits and compound value.
  EXPECT_EQ(rfl::enum_to_string(LargeFlags64::combo), "f0|f15|f62");
  const auto parsed_combo =
      rfl::string_to_enum<LargeFlags64, true>("f0|f15|f62");
  ASSERT_TRUE(parsed_combo.has_value()) << parsed_combo.error().what();
  EXPECT_EQ(*parsed_combo, LargeFlags64::combo);

  const auto with_msb = LargeFlags64::f0 | LargeFlags64::f40 | LargeFlags64::f63;
  EXPECT_EQ(rfl::enum_to_string(with_msb), "f0|f40|f63");
  const auto parsed_msb =
      rfl::string_to_enum<LargeFlags64, true>("f0|f40|f63");
  ASSERT_TRUE(parsed_msb.has_value()) << parsed_msb.error().what();
  EXPECT_EQ(*parsed_msb, with_msb);

  // Unknown bit fallback.
  const auto unknown_bit =
      LargeFlags64::f1 | static_cast<LargeFlags64>(1ULL << 35);
  EXPECT_EQ(rfl::enum_to_string(unknown_bit), "f1|34359738368");
  const auto parsed_unknown =
      rfl::string_to_enum<LargeFlags64>("f1|34359738368");
  ASSERT_TRUE(parsed_unknown.has_value()) << parsed_unknown.error().what();
  EXPECT_EQ(*parsed_unknown, unknown_bit);

  EXPECT_FALSE(
      (rfl::string_to_enum<LargeFlags64, true>("f0|bogus").has_value()));

  // Signed 64-bit flag enum with MSB (INT64_MIN) exercises unsorted-value
  // heapsort + binary search path in C++20.
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  static_assert(!rfl::internal::enums::is_sorted_by_value<int64_t>(
      rfl::internal::enums::cpp20::EnchantumEntries<SignedFlags64>::get()));
#endif
  EXPECT_EQ(rfl::internal::enums::to_string(SignedFlags64::sf_none), "sf_none");
  EXPECT_EQ(rfl::internal::enums::to_string(SignedFlags64::sf_0), "sf_0");
  EXPECT_EQ(rfl::internal::enums::to_string(SignedFlags64::sf_9), "sf_9");
  EXPECT_EQ(rfl::internal::enums::to_string(SignedFlags64::sf_msb), "sf_msb");
  EXPECT_EQ(rfl::internal::enums::to_string(static_cast<SignedFlags64>(12345)),
            "12345");
  const auto parsed_sf_msb =
      rfl::internal::enums::from_string<SignedFlags64>("sf_msb");
  ASSERT_TRUE(parsed_sf_msb.has_value());
  EXPECT_EQ(*parsed_sf_msb, SignedFlags64::sf_msb);
}

using rfl::internal::enums::ValueEntry;

// Unsorted table (> 8 entries) with aliased values where alias sorts before
// primary alphabetically and appears later in declaration order.
struct UnsortedAliasedProvider {
  static constexpr std::array<ValueEntry<int>, 12> entries = {{
      {50, "zebra_primary"},
      {10, "primary_ten"},
      {30, "thirty"},
      {50, "aaa_alias_of_zebra"},
      {20, "twenty"},
      {10, "a_alias_ten"},
      {10, "z_alias_ten_2"},
      {40, "forty"},
      {-5, "neg_five"},
      {60, "sixty"},
      {70, "seventy"},
      {80, "eighty"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

// Sorted-by-value aliased table (> 8 entries) hits in-place lower_bound.
struct SortedAliasedProvider {
  static constexpr std::array<ValueEntry<int>, 10> entries = {{
      {0, "zero"},
      {1, "one_first"},
      {1, "one_alias"},
      {2, "two"},
      {3, "three"},
      {4, "four"},
      {5, "five"},
      {6, "six"},
      {7, "seven"},
      {8, "eight"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

// Unsorted contiguous table (> 8 entries) sorts into O(1) contiguous table.
struct UnsortedContigProvider {
  static constexpr std::array<ValueEntry<int>, 10> entries = {{
      {5, "v5"},
      {1, "v1"},
      {9, "v9"},
      {0, "v0"},
      {3, "v3"},
      {7, "v7"},
      {2, "v2"},
      {8, "v8"},
      {4, "v4"},
      {6, "v6"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

// Already name-sorted table (> 8 entries) exercises zero-copy binary search.
struct NameSortedProvider {
  static constexpr std::array<ValueEntry<int>, 10> entries = {{
      {10, "a"},
      {20, "b"},
      {30, "c"},
      {40, "d"},
      {50, "e"},
      {60, "aa"},
      {70, "bb"},
      {80, "cc"},
      {90, "aaa"},
      {100, "bbb"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

// Duplicate names tie-break by original declaration index.
struct DupNameProvider {
  static constexpr std::array<ValueEntry<int>, 10> entries = {{
      {9, "z"},
      {1, "dup"},
      {2, "dup"},
      {3, "a"},
      {4, "b"},
      {5, "c"},
      {6, "d"},
      {7, "e"},
      {8, "f"},
      {0, "g"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

// Full 256-entry int8_t contiguous range (-128..127) verifies zero overflow /
// zero truncation / zero -Wtype-limits.
enum class FullInt8 : int8_t {};

constexpr auto make_full_int8_entries() {
  std::array<ValueEntry<int8_t>, 256> arr{};
  for (int i = 0; i < 256; ++i) {
    arr[static_cast<std::size_t>(i)] =
        ValueEntry<int8_t>{static_cast<int8_t>(i - 128), "ok"};
  }
  arr[0].name = "min_i8";
  arr[128].name = "zero_i8";
  arr[255].name = "max_i8";
  return arr;
}

struct FullInt8Provider {
  static constexpr auto entries = make_full_int8_entries();
  static constexpr const auto& get() noexcept { return entries; }
};

// Bool underlying type (contiguous, single-entry, and aliased).
enum class BoolFlag : bool { no = false, yes = true };

struct BoolOnlyTrueProvider {
  static constexpr std::array<ValueEntry<bool>, 1> entries = {{{true, "yes"}}};
  static constexpr const auto& get() noexcept { return entries; }
};

struct BoolAliasedProvider {
  static constexpr std::array<ValueEntry<bool>, 3> entries = {{
      {false, "no"},
      {false, "off"},
      {true, "yes"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

// Extreme int64_t wraparound guard: {INT64_MAX, INT64_MIN} is NOT contiguous!
enum class Extreme64 : int64_t {};

struct ExtremeWrapProvider {
  static constexpr std::array<ValueEntry<int64_t>, 2> entries = {{
      {std::numeric_limits<int64_t>::max(), "max64"},
      {std::numeric_limits<int64_t>::min(), "min64"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

// Contiguous power-of-two bitflag enums (with and without zero flag).
enum class ContigFlagsNoZero : uint32_t {
  b0 = 1u << 0,
  b1 = 1u << 1,
  b2 = 1u << 2,
  b3 = 1u << 3,
  b4 = 1u << 4,
  b5 = 1u << 5,
  b6 = 1u << 6,
  b7 = 1u << 7,
  b8 = 1u << 8,
  b9 = 1u << 9
};

inline ContigFlagsNoZero operator|(const ContigFlagsNoZero _a,
                                   const ContigFlagsNoZero _b) noexcept {
  return static_cast<ContigFlagsNoZero>(static_cast<uint32_t>(_a) |
                                        static_cast<uint32_t>(_b));
}

enum class FullBitflag8 : uint8_t {};

struct FullBitflag8Provider {
  static constexpr std::array<ValueEntry<uint8_t>, 9> entries = {{
      {0u, "z"},
      {1u << 0, "b0"},
      {1u << 1, "b1"},
      {1u << 2, "b2"},
      {1u << 3, "b3"},
      {1u << 4, "b4"},
      {1u << 5, "b5"},
      {1u << 6, "b6"},
      {1u << 7, "b7"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

struct CompoundFlagProvider {
  static constexpr std::array<ValueEntry<uint32_t>, 5> entries = {{
      {0u, "none"},
      {1u, "a"},
      {2u, "b"},
      {3u, "ab"},
      {4u, "c"},
  }};
  static constexpr const auto& get() noexcept { return entries; }
};

TEST(generic, test_enum_lookup_aliased_canonical_and_general_tables) {
  // End-to-end C++20 canonical first-enumerator behavior.
  EXPECT_EQ(rfl::enum_to_string(AliasedEnum::primary_a), "primary_a");
  EXPECT_EQ(rfl::enum_to_string(AliasedEnum::alias_a), "primary_a");
  EXPECT_EQ(rfl::enum_to_string(AliasedEnum::primary_b), "primary_b");
  EXPECT_EQ(rfl::enum_to_string(AliasedEnum::alias_b), "primary_b");
  const auto parsed_a = rfl::string_to_enum<AliasedEnum, true>("primary_a");
  ASSERT_TRUE(parsed_a.has_value()) << parsed_a.error().what();
  EXPECT_EQ(*parsed_a, AliasedEnum::primary_a);

  // Direct tests of rfl::internal::enums::lookup_* covering multi-alias tables
  // (as emitted by C++26 std::meta::enumerators_of), unsorted declaration
  // order, tie-breaking, full 8-bit contiguous ranges, and bool enums.
  using rfl::internal::enums::lookup_from_string;
  using rfl::internal::enums::lookup_name;
  using rfl::internal::enums::lookup_to_string;

  // Both primary and all alias names parse to the shared enum value.
  static_assert(lookup_from_string<AliasedEnum, UnsortedAliasedProvider>(
                    "primary_ten") == AliasedEnum::primary_a);
  static_assert(lookup_from_string<AliasedEnum, UnsortedAliasedProvider>(
                    "a_alias_ten") == AliasedEnum::primary_a);
  static_assert(lookup_from_string<AliasedEnum, UnsortedAliasedProvider>(
                    "z_alias_ten_2") == AliasedEnum::primary_a);
  static_assert(lookup_from_string<AliasedEnum, UnsortedAliasedProvider>(
                    "zebra_primary") == AliasedEnum::v5);
  static_assert(lookup_from_string<AliasedEnum, UnsortedAliasedProvider>(
                    "aaa_alias_of_zebra") == AliasedEnum::v5);
  static_assert(
      !lookup_from_string<AliasedEnum, UnsortedAliasedProvider>("nope")
           .has_value());

  // Value -> name ALWAYS returns the first-declared canonical enumerator name.
  static_assert(lookup_name<AliasedEnum, UnsortedAliasedProvider>(
                    AliasedEnum::primary_a) == "primary_ten");
  static_assert(lookup_name<AliasedEnum, UnsortedAliasedProvider>(
                    AliasedEnum::v5) == "zebra_primary");
  static_assert(lookup_name<AliasedEnum, UnsortedAliasedProvider>(
                    static_cast<AliasedEnum>(-5)) == "neg_five");
  static_assert(lookup_name<AliasedEnum, UnsortedAliasedProvider>(
                    static_cast<AliasedEnum>(999))
                    .empty());
  EXPECT_EQ((lookup_to_string<AliasedEnum, UnsortedAliasedProvider>(
                AliasedEnum::primary_a)),
            "primary_ten");
  EXPECT_EQ((lookup_to_string<AliasedEnum, UnsortedAliasedProvider>(
                AliasedEnum::v5)),
            "zebra_primary");
  EXPECT_EQ((lookup_to_string<AliasedEnum, UnsortedAliasedProvider>(
                static_cast<AliasedEnum>(999))),
            "999");

  static_assert(!rfl::internal::enums::is_contiguous_ascending<int>(
      SortedAliasedProvider::get()));
  static_assert(rfl::internal::enums::is_sorted_by_value<int>(
      SortedAliasedProvider::get()));
  static_assert(lookup_name<AliasedEnum, SortedAliasedProvider>(
                    static_cast<AliasedEnum>(1)) == "one_first");
  static_assert(lookup_from_string<AliasedEnum, SortedAliasedProvider>(
                    "one_first") == static_cast<AliasedEnum>(1));
  static_assert(lookup_from_string<AliasedEnum, SortedAliasedProvider>(
                    "one_alias") == static_cast<AliasedEnum>(1));

  for (int i = 0; i < 10; ++i) {
    EXPECT_EQ((lookup_to_string<AliasedEnum, UnsortedContigProvider>(
                  static_cast<AliasedEnum>(i))),
              "v" + std::to_string(i));
  }
  EXPECT_EQ((lookup_to_string<AliasedEnum, UnsortedContigProvider>(
                static_cast<AliasedEnum>(-1))),
            "-1");
  EXPECT_EQ((lookup_to_string<AliasedEnum, UnsortedContigProvider>(
                static_cast<AliasedEnum>(10))),
            "10");

  static_assert(
      rfl::internal::enums::is_sorted_by_name(NameSortedProvider::get()));
  static_assert(lookup_from_string<AliasedEnum, NameSortedProvider>("a") ==
                static_cast<AliasedEnum>(10));
  static_assert(lookup_from_string<AliasedEnum, NameSortedProvider>("bb") ==
                static_cast<AliasedEnum>(70));
  static_assert(lookup_from_string<AliasedEnum, NameSortedProvider>("bbb") ==
                static_cast<AliasedEnum>(100));
  static_assert(
      !lookup_from_string<AliasedEnum, NameSortedProvider>("zzz").has_value());

  static_assert(lookup_from_string<AliasedEnum, DupNameProvider>("dup") ==
                static_cast<AliasedEnum>(1));

  static_assert(rfl::internal::enums::is_contiguous_ascending<int8_t>(
      FullInt8Provider::get()));
  static_assert(lookup_name<FullInt8, FullInt8Provider>(
                    static_cast<FullInt8>(-128)) == "min_i8");
  static_assert(lookup_name<FullInt8, FullInt8Provider>(
                    static_cast<FullInt8>(0)) == "zero_i8");
  static_assert(lookup_name<FullInt8, FullInt8Provider>(
                    static_cast<FullInt8>(127)) == "max_i8");

  static_assert(rfl::internal::enums::is_contiguous_ascending<bool>(
      BoolOnlyTrueProvider::get()));
  static_assert(lookup_name<BoolFlag, BoolOnlyTrueProvider>(BoolFlag::yes) ==
                "yes");
  static_assert(
      lookup_name<BoolFlag, BoolOnlyTrueProvider>(BoolFlag::no).empty());

  static_assert(!rfl::internal::enums::is_contiguous_ascending<bool>(
      BoolAliasedProvider::get()));
  static_assert(lookup_name<BoolFlag, BoolAliasedProvider>(BoolFlag::no) ==
                "no");
  static_assert(lookup_from_string<BoolFlag, BoolAliasedProvider>("no") ==
                BoolFlag::no);
  static_assert(lookup_from_string<BoolFlag, BoolAliasedProvider>("off") ==
                BoolFlag::no);
  static_assert(lookup_from_string<BoolFlag, BoolAliasedProvider>("yes") ==
                BoolFlag::yes);

  static_assert(!rfl::internal::enums::is_contiguous_ascending<int64_t>(
      ExtremeWrapProvider::get()));
  static_assert(lookup_name<Extreme64, ExtremeWrapProvider>(
                    static_cast<Extreme64>(std::numeric_limits<int64_t>::min())) ==
                "min64");
  static_assert(lookup_name<Extreme64, ExtremeWrapProvider>(
                    static_cast<Extreme64>(std::numeric_limits<int64_t>::max())) ==
                "max64");
  static_assert(
      lookup_name<Extreme64, ExtremeWrapProvider>(static_cast<Extreme64>(0))
          .empty());

  // Contiguous power-of-two bitflags (without zero flag, full 8-bit, and
  // compound-enumerator rejection).
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  static_assert(rfl::internal::enums::is_contiguous_bitflag_ascending<uint32_t>(
      rfl::internal::enums::cpp20::EnchantumEntries<ContigFlagsNoZero>::get()));
#endif
  EXPECT_EQ(rfl::enum_to_string(static_cast<ContigFlagsNoZero>(0)), "0");
  EXPECT_EQ(rfl::enum_to_string(ContigFlagsNoZero::b0), "b0");
  EXPECT_EQ(rfl::enum_to_string(ContigFlagsNoZero::b9), "b9");
  EXPECT_EQ(
      rfl::enum_to_string(ContigFlagsNoZero::b1 | ContigFlagsNoZero::b8),
      "b1|b8");
  EXPECT_EQ(rfl::enum_to_string(static_cast<ContigFlagsNoZero>(1u << 12)),
            "4096");

  static_assert(rfl::internal::enums::is_contiguous_bitflag_ascending<uint8_t>(
      FullBitflag8Provider::get()));
  static_assert(lookup_name<FullBitflag8, FullBitflag8Provider>(
                    static_cast<FullBitflag8>(0)) == "z");
  static_assert(lookup_name<FullBitflag8, FullBitflag8Provider>(
                    static_cast<FullBitflag8>(1u << 7)) == "b7");
  static_assert(lookup_name<FullBitflag8, FullBitflag8Provider>(
                    static_cast<FullBitflag8>(3u))
                    .empty());

  static_assert(!rfl::internal::enums::is_contiguous_bitflag_ascending<uint32_t>(
      CompoundFlagProvider::get()));
  static_assert(lookup_name<ContigFlagsNoZero, CompoundFlagProvider>(
                    static_cast<ContigFlagsNoZero>(3u)) == "ab");
}

}  // namespace test_enum_lookup
