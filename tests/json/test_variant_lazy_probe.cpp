#include <gtest/gtest.h>

#include <cstdint>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/variant_probe_state.hpp>
#include <string>
#include <variant>
#include <vector>

#include "test_json_dom.hpp"

namespace test_variant_lazy_probe {

template <int N>
struct Alt {
  int v;
};

struct S0 {
  int f0;
};
struct S1 {
  int f1;
};
struct S2 {
  int f2;
};
struct S3 {
  int f3;
};
struct S4 {
  int f4;
};
struct S5 {
  int f5;
};
struct S6 {
  int f6;
};
struct S7 {
  int f7;
};
struct S8 {
  int f8;
};
struct S9 {
  int f9;
};
struct S10 {
  int f10;
};
struct S11 {
  int f11;
};
struct S12 {
  int f12;
};
struct S13 {
  int f13;
};
struct S14 {
  int f14;
};
struct S15 {
  int f15;
};

using BigRflVar = rfl::Variant<S0, S1, S2, S3, S4, S5, S6, S7, S8, S9, S10, S11,
                               S12, S13, S14, S15>;
using BigStdVar = std::variant<S0, S1, S2, S3, S4, S5, S6, S7, S8, S9, S10, S11,
                               S12, S13, S14, S15>;

struct B0 {
  int b0;
};
struct B1 {
  int b1;
};
struct B2 {
  int b2;
};
struct B3 {
  int b3;
};
struct B4 {
  int b4;
};
struct B5 {
  int b5;
};
struct B6 {
  int b6;
};
struct B7 {
  int b7;
};
struct B8 {
  int b8;
};
struct B9 {
  int b9;
};
struct B10 {
  int b10;
};
struct B11 {
  int b11;
};
struct B12 {
  int b12;
};
struct B13 {
  int b13;
};
struct B14 {
  int b14;
};
struct B15 {
  int b15;
};
struct B16 {
  int b16;
};
struct B17 {
  int b17;
};
struct B18 {
  int b18;
};
struct B19 {
  int b19;
};
struct B20 {
  int b20;
};
struct B21 {
  int b21;
};
struct B22 {
  int b22;
};
struct B23 {
  int b23;
};
struct B24 {
  int b24;
};
struct B25 {
  int b25;
};
struct B26 {
  int b26;
};
struct B27 {
  int b27;
};
struct B28 {
  int b28;
};
struct B29 {
  int b29;
};
struct B30 {
  int b30;
};
struct B31 {
  int b31;
};
struct B32 {
  int b32;
};
struct B33 {
  int b33;
};
struct B34 {
  int b34;
};
struct B35 {
  int b35;
};

using Big36Rfl =
    rfl::Variant<B0, B1, B2, B3, B4, B5, B6, B7, B8, B9, B10, B11, B12, B13,
                 B14, B15, B16, B17, B18, B19, B20, B21, B22, B23, B24, B25,
                 B26, B27, B28, B29, B30, B31, B32, B33, B34, B35>;
using Big36Std =
    std::variant<B0, B1, B2, B3, B4, B5, B6, B7, B8, B9, B10, B11, B12, B13,
                 B14, B15, B16, B17, B18, B19, B20, B21, B22, B23, B24, B25,
                 B26, B27, B28, B29, B30, B31, B32, B33, B34, B35>;

struct ReflectorCapturesError {
  std::string captured_err;
};

struct RawCode {
  int code;
};

}  // namespace test_variant_lazy_probe

namespace rfl {
template <>
struct Reflector<test_variant_lazy_probe::ReflectorCapturesError> {
  using ReflType = test_variant_lazy_probe::RawCode;
  static test_variant_lazy_probe::ReflectorCapturesError to(
      const ReflType& r) noexcept {
    if (r.code < 0) {
      rfl::Result<int> inner = rfl::error("negative code not allowed");
      return {inner.error().what()};
    }
    return {"ok"};
  }
};
}  // namespace rfl

namespace test_variant_lazy_probe {

TEST(json, variant_lazy_probe_matches_and_resets_state) {
  for (const auto& [payload, expected_idx] :
       std::vector<std::pair<std::string, int>>{
           {R"({"f0":10})", 0}, {R"({"f7":70})", 7}, {R"({"f15":150})", 15}}) {
    const auto r_rfl = rfl::json::read<BigRflVar>(payload);
    ASSERT_TRUE(r_rfl.has_value()) << r_rfl.error().what();
    EXPECT_EQ(r_rfl->index(), expected_idx);

    const auto r_std = rfl::json::read<BigStdVar>(payload);
    ASSERT_TRUE(r_std.has_value()) << r_std.error().what();
    EXPECT_EQ(r_std->index(), static_cast<std::size_t>(expected_idx));

    // Also exercise the DOM ParserVariant/ParserRflVariant path directly
    // so variant_probe_state is genuinely tested (not bypassed by
    // DirectJsonReader).
    const auto y_rfl = test_json_dom::read_via_dom<BigRflVar>(payload);
    ASSERT_TRUE(y_rfl.has_value()) << y_rfl.error().what();
    EXPECT_EQ(y_rfl->index(), expected_idx);

    const auto y_std = test_json_dom::read_via_dom<BigStdVar>(payload);
    ASSERT_TRUE(y_std.has_value()) << y_std.error().what();
    EXPECT_EQ(y_std->index(), static_cast<std::size_t>(expected_idx));
  }

  EXPECT_FALSE(rfl::parsing::variant_probe_suppress_errors());
  EXPECT_FALSE(rfl::parsing::variant_probe_is_diagnosing());
}

TEST(json, variant_lazy_probe_nested_and_tagged_union_fallback) {
  using Inner = rfl::Variant<S0, S1, S2>;
  using Outer = rfl::Variant<Inner, S15>;

  const auto res = rfl::json::read<Outer>(R"({"f15":99})");
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->index(), 1);
  EXPECT_EQ(rfl::get<S15>(*res).f15, 99);

  const auto yres = test_json_dom::read_via_dom<Outer>(R"({"f15":99})");
  ASSERT_TRUE(yres.has_value()) << yres.error().what();
  EXPECT_EQ(yres->index(), 1);
  EXPECT_EQ(rfl::get<S15>(*yres).f15, 99);

  using TU = rfl::TaggedUnion<"kind", S0, S1>;
  using WithFallback = std::variant<TU, S15>;
  const auto res2 = rfl::json::read<WithFallback>(R"({"f15":777})");
  ASSERT_TRUE(res2.has_value()) << res2.error().what();
  EXPECT_EQ(res2->index(), 1u);
  EXPECT_EQ(std::get<S15>(*res2).f15, 777);

  const auto yres2 =
      test_json_dom::read_via_dom<WithFallback>(R"({"f15":777})");
  ASSERT_TRUE(yres2.has_value()) << yres2.error().what();
  EXPECT_EQ(yres2->index(), 1u);
  EXPECT_EQ(std::get<S15>(*yres2).f15, 777);

  EXPECT_FALSE(rfl::parsing::variant_probe_suppress_errors());
  EXPECT_FALSE(rfl::parsing::variant_probe_is_diagnosing());
}

TEST(json, variant_lazy_probe_preserves_result_and_reflector_errors) {
  {
    using V = rfl::Variant<rfl::Result<int>, std::string>;
    const auto res = rfl::json::read<V>(R"({"error":"disk full"})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_EQ(res->index(), 0);
    const auto& inner = rfl::get<rfl::Result<int>>(*res);
    ASSERT_FALSE(inner.has_value());
    EXPECT_EQ(inner.error().what(), "disk full");

    const auto yres =
        test_json_dom::read_via_dom<V>(R"({"error":"disk full"})");
    ASSERT_TRUE(yres.has_value()) << yres.error().what();
    ASSERT_EQ(yres->index(), 0);
    EXPECT_EQ(rfl::get<rfl::Result<int>>(*yres).error().what(), "disk full");
  }
  {
    struct StructWithResult {
      rfl::Result<int> r;
    };
    using V = std::variant<StructWithResult, std::string>;
    const auto res = rfl::json::read<V>(R"({"r":{"error":"boom 123"}})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_EQ(res->index(), 0u);
    const auto& inner = std::get<StructWithResult>(*res).r;
    ASSERT_FALSE(inner.has_value());
    EXPECT_EQ(inner.error().what(), "boom 123");

    const auto yres =
        test_json_dom::read_via_dom<V>(R"({"r":{"error":"boom 123"}})");
    ASSERT_TRUE(yres.has_value()) << yres.error().what();
    ASSERT_EQ(yres->index(), 0u);
    EXPECT_EQ(std::get<StructWithResult>(*yres).r.error().what(), "boom 123");
  }
  {
    const auto res = rfl::json::read<rfl::Result<rfl::Result<int>>>(
        R"({"error":"nested err"})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_TRUE(res->has_value());
    ASSERT_FALSE(res->value().has_value());
    EXPECT_EQ(res->value().error().what(), "nested err");
  }
  {
    using V = rfl::Variant<ReflectorCapturesError, std::string>;
    const auto res = rfl::json::read<V>(R"({"code":-5})");
    ASSERT_TRUE(res.has_value()) << res.error().what();
    ASSERT_EQ(res->index(), 0);
    EXPECT_EQ(rfl::get<ReflectorCapturesError>(*res).captured_err,
              "negative code not allowed");

    const auto yres = test_json_dom::read_via_dom<V>(R"({"code":-5})");
    ASSERT_TRUE(yres.has_value()) << yres.error().what();
    ASSERT_EQ(yres->index(), 0);
    EXPECT_EQ(rfl::get<ReflectorCapturesError>(*yres).captured_err,
              "negative code not allowed");
  }
}

TEST(json, variant_lazy_probe_nested_36_alt_diagnostics) {
  {
    struct Wrapper {
      Big36Rfl inner;
      int required_field;
    };
    struct OtherAlt {
      std::string other;
    };
    using Outer = rfl::Variant<Wrapper, OtherAlt>;
    const auto res = rfl::json::read<Outer>(R"({"inner":{"b35":99}})");
    ASSERT_FALSE(res.has_value());
    const auto& msg = res.error().what();
    EXPECT_NE(msg.find("Field named 'required_field' not found."),
              std::string::npos)
        << msg;
    EXPECT_EQ(msg.find("Failed to parse field 'inner'"), std::string::npos)
        << msg;
    EXPECT_EQ(msg.find("More than 32 errors"), std::string::npos) << msg;
  }
  {
    struct WrapperStd {
      Big36Std inner;
      int required_field;
    };
    struct OtherAlt {
      std::string other;
    };
    using Outer = std::variant<WrapperStd, OtherAlt>;
    const auto res = rfl::json::read<Outer>(R"({"inner":{"b35":99}})");
    ASSERT_FALSE(res.has_value());
    const auto& msg = res.error().what();
    EXPECT_NE(msg.find("Field named 'required_field' not found."),
              std::string::npos)
        << msg;
    EXPECT_EQ(msg.find("Failed to parse field 'inner'"), std::string::npos)
        << msg;
    EXPECT_EQ(msg.find("More than 32 errors"), std::string::npos) << msg;
  }
}

struct CountingReader {
  struct InputArrayType {};
  struct InputObjectType {};
  struct InputVarType {
    int dummy = 0;
  };
  template <class T>
  static constexpr bool has_custom_constructor = false;

  mutable int to_basic_calls = 0;

  bool is_empty(const InputVarType&) const noexcept { return false; }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType&) const noexcept {
    ++to_basic_calls;
    return rfl::error("bad basic");
  }

  rfl::Result<InputArrayType> to_array(const InputVarType&) const noexcept {
    return rfl::error("not array");
  }

  rfl::Result<InputObjectType> to_object(const InputVarType&) const noexcept {
    return rfl::error("not object");
  }

  template <class ArrayReader>
  std::optional<rfl::Error> read_array(const ArrayReader&,
                                       const InputArrayType&) const noexcept {
    return std::nullopt;
  }

  template <class ObjectReader>
  std::optional<rfl::Error> read_object(const ObjectReader&,
                                        const InputObjectType&) const noexcept {
    return std::nullopt;
  }

  rfl::Result<InputVarType> get_field_from_array(
      const std::size_t, const InputArrayType&) const noexcept {
    return rfl::error("oob");
  }

  rfl::Result<InputVarType> get_field_from_object(
      const std::string&, const InputObjectType&) const noexcept {
    return rfl::error("missing");
  }

  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const noexcept {
    return rfl::error("unsupported");
  }
};

TEST(json, variant_lazy_probe_single_alt_no_double_read) {
  {
    CountingReader reader;
    const auto res = rfl::parsing::Parser<
        CountingReader, rfl::json::Writer, rfl::Variant<int>,
        rfl::Processors<>>::read(reader, CountingReader::InputVarType{});
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().what(), "bad basic");
    EXPECT_EQ(reader.to_basic_calls, 1);
  }
  {
    CountingReader reader;
    const auto res = rfl::parsing::Parser<
        CountingReader, rfl::json::Writer, std::variant<int>,
        rfl::Processors<>>::read(reader, CountingReader::InputVarType{});
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().what(), "bad basic");
    EXPECT_EQ(reader.to_basic_calls, 1);
  }
}

TEST(json, variant_lazy_probe_exact_error_format_and_details) {
  using Var2 = std::variant<int, std::string>;
  const auto res2 = rfl::json::read<Var2>("1.5");
  ASSERT_FALSE(res2.has_value());
  EXPECT_EQ(res2.error().what(),
            "Could not parse the variant. Each of the possible alternatives "
            "failed for the following reasons: \n"
            "1) Could not cast to int.\n"
            "2) Could not cast to string.");

  using Var36 =
      rfl::Variant<Alt<0>, Alt<1>, Alt<2>, Alt<3>, Alt<4>, Alt<5>, Alt<6>,
                   Alt<7>, Alt<8>, Alt<9>, Alt<10>, Alt<11>, Alt<12>, Alt<13>,
                   Alt<14>, Alt<15>, Alt<16>, Alt<17>, Alt<18>, Alt<19>,
                   Alt<20>, Alt<21>, Alt<22>, Alt<23>, Alt<24>, Alt<25>,
                   Alt<26>, Alt<27>, Alt<28>, Alt<29>, Alt<30>, Alt<31>,
                   Alt<32>, Alt<33>, Alt<34>, Alt<35>>;
  const auto res36 = rfl::json::read<Var36>("42");
  ASSERT_FALSE(res36.has_value());
  EXPECT_NE(res36.error().what().find("32) Could not cast to object!"),
            std::string::npos);
  EXPECT_NE(res36.error().what().find(
                "More than 32 errors occurred, but I am only showing the first "
                "32."),
            std::string::npos);

  struct Wrapper {
    rfl::Variant<S0, S1> item;
  };
  const auto det = rfl::json::read<Wrapper>(R"({"item":{"other":1}})");
  ASSERT_FALSE(det.has_value());
  ASSERT_EQ(det.error().details().size(), 1u);
  ASSERT_EQ(det.error().details()[0].path.size(), 1u);
  EXPECT_EQ(std::get<std::string>(det.error().details()[0].path[0]), "item");
  EXPECT_NE(
      det.error().details()[0].message.find("1) Field named 'f0' not found."),
      std::string::npos);
  EXPECT_NE(
      det.error().details()[0].message.find("2) Field named 'f1' not found."),
      std::string::npos);
}

struct ReentrantFromJsonObj {
  std::string captured_error;

  static rfl::Result<ReentrantFromJsonObj> from_json_obj(
      const rfl::json::Reader::InputVarType& _var) {
    // Reentrant failed read inside a successful variant alternative must
    // preserve full diagnostics instead of leaking empty probe-suppressed
    // errors.
    const auto inner = rfl::json::read<S0>(_var);
    if (inner.has_value()) {
      return rfl::error("unexpected success");
    }
    return ReentrantFromJsonObj{inner.error().what()};
  }
};

struct ReentrantReflector {
  std::string captured_error;
};

}  // namespace test_variant_lazy_probe

namespace rfl {
template <>
struct Reflector<test_variant_lazy_probe::ReentrantReflector> {
  struct ReflType {
    int marker = 0;
  };
  static test_variant_lazy_probe::ReentrantReflector to(const ReflType&) {
    const auto bad = rfl::json::read<test_variant_lazy_probe::S0>(R"({})");
    return test_variant_lazy_probe::ReentrantReflector{
        bad ? std::string{} : bad.error().what()};
  }
};
}  // namespace rfl

namespace test_variant_lazy_probe {

TEST(json, variant_probe_suspends_across_callbacks_and_reentrant_reads) {
  using V1 = std::variant<ReentrantFromJsonObj, int>;
  const auto r1 = rfl::json::read<V1>(R"({"other":1})");
  ASSERT_TRUE(r1.has_value()) << r1.error().what();
  ASSERT_EQ(r1->index(), 0u);
  EXPECT_NE(std::get<0>(*r1).captured_error.find("Field named 'f0' not found."),
            std::string::npos);

  using V2 = rfl::Variant<ReentrantReflector, int>;
  const auto r2 = rfl::json::read<V2>(R"({"marker":1})");
  ASSERT_TRUE(r2.has_value()) << r2.error().what();
  ASSERT_EQ(r2->index(), 0u);
  EXPECT_NE(rfl::get<0>(*r2).captured_error.find("Field named 'f0' not found."),
            std::string::npos);
}

}  // namespace test_variant_lazy_probe
