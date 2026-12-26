#include <gtest/gtest.h>

#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/internal/float_checks.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/RecordSlots.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace test_phase3_core_simplification {

template <class T, class... Ps>
consteval bool is_live_eligible() {
  using P = rfl::Processors<Ps...>;
  using NT = rfl::internal::processed_t<T, P>;
  using NTP =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, NT, P>;
  using Slots = rfl::parsing::RecordSlots<T, P, NT, NTP::all_required_,
                                          NTP::ignore_empty_containers_,
                                          NTP::no_field_names_>;
  return Slots::supported &&
         Slots::template can_read_live<rfl::json::Reader, rfl::json::Writer>();
}

struct ColdFallbackLive {
  std::optional<int> oi;
  std::optional<double> od;
  std::optional<bool> ob;
  std::optional<std::string> os;
  std::int8_t i8 = 0;
  std::uint8_t u8 = 0;
  std::uint64_t u64 = 0;
};
static_assert(is_live_eligible<ColdFallbackLive>(),
              "ColdFallbackLive must use Storage::live");

struct ColdFallbackRaw {
  const int tag;
  std::optional<int> oi;
  std::optional<double> od;
  std::optional<bool> ob;
  std::optional<std::string> os;
  std::int8_t i8;
  std::uint64_t u64;
};
static_assert(!is_live_eligible<ColdFallbackRaw>(),
              "ColdFallbackRaw must use Storage::raw");

#if RFL_HAS_EXCEPTIONS
struct ThrowStdMove {
  using ReflectionType = int;
  int v = 0;
  int stage = 0;
  ThrowStdMove() = default;
  explicit ThrowStdMove(int x) : v(x), stage(0) {}
  ThrowStdMove(const ThrowStdMove&) = default;
  ThrowStdMove(ThrowStdMove&& o) : v(o.v), stage(o.stage + 1) {
    if (v < 0 && o.stage >= 2) {
      throw std::runtime_error("boom-std-exception");
    }
  }
  ThrowStdMove& operator=(const ThrowStdMove&) = default;
  ThrowStdMove& operator=(ThrowStdMove&& o) {
    v = o.v;
    stage = o.stage + 1;
    if (v < 0 && o.stage >= 2) {
      throw std::runtime_error("boom-std-exception");
    }
    return *this;
  }
  int reflection() const { return v; }
};

struct ThrowNonStdMove {
  using ReflectionType = int;
  int v = 0;
  int stage = 0;
  ThrowNonStdMove() = default;
  explicit ThrowNonStdMove(int x) : v(x), stage(0) {}
  ThrowNonStdMove(const ThrowNonStdMove&) = default;
  ThrowNonStdMove(ThrowNonStdMove&& o) : v(o.v), stage(o.stage + 1) {
    if (v < 0 && o.stage >= 2) {
      throw 42;
    }
  }
  ThrowNonStdMove& operator=(const ThrowNonStdMove&) = default;
  ThrowNonStdMove& operator=(ThrowNonStdMove&& o) {
    v = o.v;
    stage = o.stage + 1;
    if (v < 0 && o.stage >= 2) {
      throw 42;
    }
    return *this;
  }
  int reflection() const { return v; }
};

struct ThrowingStdMoveRawRec {
  ThrowStdMove x;
};
static_assert(!is_live_eligible<ThrowingStdMoveRawRec>(),
              "ThrowingStdMoveRawRec uses Storage::raw");

struct ThrowingNonStdRawRec {
  const int tag;
  ThrowNonStdMove y;
};
static_assert(!is_live_eligible<ThrowingNonStdRawRec>(),
              "ThrowingNonStdRawRec uses Storage::raw");
#endif

struct PresetExtrasRec {
  int id = 0;
  rfl::ExtraFields<int> extras = [] {
    rfl::ExtraFields<int> e;
    e[""] = 1000;
    for (int i = 0; i < 20; ++i) {
      e["preset_" + std::to_string(i)] = i;
    }
    return e;
  }();
};

TEST(json, phase3_cold_fallback_parity_live_and_raw) {
  const std::string null_payload =
      R"({"oi":null,"od":null,"ob":null,"os":null,"i8":-128,"u8":255,"u64":42})";
  for (bool comments : {false, true}) {
    auto r = comments ? rfl::json::read<ColdFallbackLive>(
                            null_payload, rfl::json::allow_comments)
                      : rfl::json::read<ColdFallbackLive>(null_payload);
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_FALSE(r->oi.has_value());
    EXPECT_FALSE(r->od.has_value());
    EXPECT_FALSE(r->ob.has_value());
    EXPECT_FALSE(r->os.has_value());
    EXPECT_EQ(r->i8, -128);
    EXPECT_EQ(r->u8, 255U);
    EXPECT_EQ(r->u64, 42ULL);
  }

  const std::string raw_payload =
      R"({"tag":7,"oi":null,"od":1.5,"ob":true,"os":null,"i8":127,"u64":99})";
  for (bool comments : {false, true}) {
    auto r = comments ? rfl::json::read<ColdFallbackRaw>(
                            raw_payload, rfl::json::allow_comments)
                      : rfl::json::read<ColdFallbackRaw>(raw_payload);
    ASSERT_TRUE(r.has_value()) << r.error().what();
    EXPECT_EQ(r->tag, 7);
    EXPECT_FALSE(r->oi.has_value());
    ASSERT_TRUE(r->od.has_value());
    EXPECT_DOUBLE_EQ(*r->od, 1.5);
    ASSERT_TRUE(r->ob.has_value());
    EXPECT_TRUE(*r->ob);
    EXPECT_FALSE(r->os.has_value());
    EXPECT_EQ(r->i8, 127);
    EXPECT_EQ(r->u64, 99ULL);
  }
}

#if RFL_HAS_EXCEPTIONS
TEST(json, phase3_read_slots_catch_error_std_and_non_std) {
  const std::string std_boom = R"({"x":-1})";
  for (bool comments : {false, true}) {
    auto r = comments ? rfl::json::read<ThrowingStdMoveRawRec>(
                            std_boom, rfl::json::allow_comments)
                      : rfl::json::read<ThrowingStdMoveRawRec>(std_boom);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().what(), "boom-std-exception");
  }

  const std::string non_std_boom = R"({"tag":1,"y":-1})";
  for (bool comments : {false, true}) {
    auto r = comments ? rfl::json::read<ThrowingNonStdRawRec>(
                            non_std_boom, rfl::json::allow_comments)
                      : rfl::json::read<ThrowingNonStdRawRec>(non_std_boom);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().what(),
              "Unknown exception while constructing record.");
  }
}
#endif

TEST(json, phase3_float_checks_signed_zero_fe_invalid_and_timepoint) {
  using rfl::internal::fabs_fp;
  using rfl::internal::floor_bounded_ld;
  using rfl::internal::is_finite_fp;

  EXPECT_TRUE(is_finite_fp(0.0f));
  EXPECT_TRUE(is_finite_fp(-0.0f));
  EXPECT_TRUE(is_finite_fp(std::numeric_limits<float>::max()));
  EXPECT_TRUE(is_finite_fp(std::numeric_limits<float>::lowest()));
  EXPECT_FALSE(is_finite_fp(std::numeric_limits<float>::infinity()));
  EXPECT_FALSE(is_finite_fp(-std::numeric_limits<float>::infinity()));
  EXPECT_FALSE(is_finite_fp(std::numeric_limits<float>::quiet_NaN()));
  EXPECT_FALSE(is_finite_fp(std::numeric_limits<float>::signaling_NaN()));

  EXPECT_TRUE(is_finite_fp(0.0));
  EXPECT_TRUE(is_finite_fp(-0.0));
  EXPECT_TRUE(is_finite_fp(std::numeric_limits<double>::max()));
  EXPECT_TRUE(is_finite_fp(std::numeric_limits<double>::lowest()));
  EXPECT_FALSE(is_finite_fp(std::numeric_limits<double>::infinity()));
  EXPECT_FALSE(is_finite_fp(-std::numeric_limits<double>::infinity()));
  EXPECT_FALSE(is_finite_fp(std::numeric_limits<double>::quiet_NaN()));

  {
    volatile long double ld_zero = 0.0L;
    volatile long double ld_max = std::numeric_limits<long double>::max();
    volatile long double ld_inf = std::numeric_limits<long double>::infinity();
    volatile long double ld_ninf =
        -std::numeric_limits<long double>::infinity();
    volatile long double ld_qnan =
        std::numeric_limits<long double>::quiet_NaN();
    volatile long double ld_snan =
        std::numeric_limits<long double>::signaling_NaN();
    std::feclearexcept(FE_ALL_EXCEPT);
    EXPECT_TRUE(is_finite_fp(static_cast<long double>(ld_zero)));
    EXPECT_TRUE(is_finite_fp(static_cast<long double>(ld_max)));
    EXPECT_FALSE(is_finite_fp(static_cast<long double>(ld_inf)));
    EXPECT_FALSE(is_finite_fp(static_cast<long double>(ld_ninf)));
    EXPECT_FALSE(is_finite_fp(static_cast<long double>(ld_qnan)));
    EXPECT_FALSE(is_finite_fp(static_cast<long double>(ld_snan)));
    EXPECT_EQ(std::fetestexcept(FE_INVALID), 0);
  }

  EXPECT_DOUBLE_EQ(fabs_fp(-3.25), 3.25);
  EXPECT_DOUBLE_EQ(fabs_fp(3.25), 3.25);
  EXPECT_FALSE(std::signbit(fabs_fp(-0.0f)));
  EXPECT_FALSE(std::signbit(fabs_fp(-0.0)));
  EXPECT_FALSE(std::signbit(fabs_fp(-0.0L)));

  EXPECT_EQ(floor_bounded_ld(5.0L), 5.0L);
  EXPECT_EQ(floor_bounded_ld(5.25L), 5.0L);
  EXPECT_EQ(floor_bounded_ld(0.0L), 0.0L);
  EXPECT_EQ(floor_bounded_ld(-5.0L), -5.0L);
  EXPECT_EQ(floor_bounded_ld(-0.5L), -1.0L);
  EXPECT_EQ(floor_bounded_ld(-5.25L), -6.0L);

  using FloatTP = std::chrono::time_point<std::chrono::system_clock,
                                          std::chrono::duration<double>>;
  const FloatTP pre_epoch{std::chrono::duration<double>{-0.5}};
  const std::string iso = rfl::json::write(pre_epoch);
  EXPECT_EQ(iso, R"("1969-12-31T23:59:59.5Z")");
  auto back = rfl::json::read<FloatTP>(iso);
  ASSERT_TRUE(back.has_value()) << back.error().what();
  EXPECT_NEAR(back->time_since_epoch().count(), -0.5, 1e-6);

#if RFL_HAS_EXCEPTIONS
  const FloatTP nan_tp{
      std::chrono::duration<double>{std::numeric_limits<double>::quiet_NaN()}};
  const FloatTP inf_tp{
      std::chrono::duration<double>{std::numeric_limits<double>::infinity()}};
  EXPECT_THROW((void)rfl::json::write(nan_tp), std::out_of_range);
  EXPECT_THROW((void)rfl::json::write(inf_tp), std::out_of_range);

  const std::chrono::duration<double> nan_dur{
      std::numeric_limits<double>::quiet_NaN()};
  EXPECT_THROW((void)rfl::json::write(nan_dur), std::out_of_range);
#endif
}

TEST(json, phase3_real_flat_hash_table_extra_presets) {
  std::string payload = R"({"id":7,"":9999)";
  for (int i = 0; i < 10; ++i) {
    payload += ",\"preset_" + std::to_string(i) + "\":" + std::to_string(100 + i);
  }
  for (int i = 0; i < 12; ++i) {
    payload +=
        ",\"incoming_" + std::to_string(i) + "\":" + std::to_string(200 + i);
  }
  payload += "}";

  auto r = rfl::json::read<PresetExtrasRec, rfl::DefaultIfMissing>(payload);
  ASSERT_TRUE(r.has_value()) << r.error().what();
  EXPECT_EQ(r->id, 7);
  EXPECT_EQ(r->extras.size(), 33U);
  EXPECT_EQ(r->extras.get("").value(), 9999);
  for (int i = 0; i < 10; ++i) {
    EXPECT_EQ(r->extras.get("preset_" + std::to_string(i)).value(), 100 + i);
  }
  for (int i = 10; i < 20; ++i) {
    EXPECT_EQ(r->extras.get("preset_" + std::to_string(i)).value(), i);
  }
  for (int i = 0; i < 12; ++i) {
    EXPECT_EQ(r->extras.get("incoming_" + std::to_string(i)).value(), 200 + i);
  }
}

}  // namespace test_phase3_core_simplification
