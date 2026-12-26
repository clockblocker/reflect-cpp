#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <rfl.hpp>
#include <rfl/cbor.hpp>
#include <rfl/internal/jsoncons_reader.hpp>
#include <string>
#include <vector>

namespace test_cbor_r1_160_jsoncons_guard {

// Mock byte_string_view without `.empty()` (matching older jsoncons 0.17.x)
// to guard SIMP-199 (`bsv.size() == 0U` and `->template as<T>()`).
struct LegacyByteView {
  const std::uint8_t* ptr = nullptr;
  std::size_t len = 0U;
  const std::uint8_t* data() const noexcept { return ptr; }
  std::size_t size() const noexcept { return len; }
};

struct MockVal {
  std::vector<std::uint8_t> bytes;
  bool is_str = false;
  bool is_b = false;
  bool is_dbl = false;
  bool is_i64 = false;
  bool is_u64 = false;
  bool is_bs = false;
  bool is_null_v = false;
  std::string str_v;
  bool bool_v = false;
  double dbl_v = 0.0;
  std::int64_t i64_v = 0;
  std::uint64_t u64_v = 0;

  bool is_null() const noexcept { return is_null_v; }
  bool is_string() const noexcept { return is_str; }
  bool is_byte_string() const noexcept { return is_bs; }
  bool is_bool() const noexcept { return is_b; }
  bool is_double() const noexcept { return is_dbl; }
  bool is_int64() const noexcept { return is_i64; }
  bool is_uint64() const noexcept { return is_u64; }
  LegacyByteView as_byte_string_view() const noexcept {
    return LegacyByteView{bytes.data(), bytes.size()};
  }
  template <class T>
  bool is() const noexcept {
    return false;
  }
  template <class T>
  T as() const {
    if constexpr (std::is_same_v<T, std::string>) return str_v;
    else if constexpr (std::is_same_v<T, bool>) return bool_v;
    else if constexpr (std::is_same_v<T, double>) return dbl_v;
    else if constexpr (std::is_same_v<T, std::int64_t>) return i64_v;
    else if constexpr (std::is_same_v<T, std::uint64_t>) return u64_v;
    else return T{};
  }
};

struct MockVar {
  const MockVal* val_;
};
struct MockArr {
  const MockVal* val_;
};
struct MockObj {
  const MockVal* val_;
};

TEST(cbor_r1_160, jsoncons_reader_base_two_phase_and_legacy_bsv_guard) {
  using MockReader =
      rfl::internal::JsonconsReaderBase<MockArr, MockObj, MockVar, false, false,
                                        true>;
  MockReader reader;

  MockVal s_val;
  s_val.is_str = true;
  s_val.str_v = "hello";
  EXPECT_EQ(reader.to_basic_type<std::string>(MockVar{&s_val}).value(), "hello");

  MockVal b_val;
  b_val.is_b = true;
  b_val.bool_v = true;
  EXPECT_TRUE(reader.to_basic_type<bool>(MockVar{&b_val}).value());

  MockVal d_val;
  d_val.is_dbl = true;
  d_val.dbl_v = 3.5;
  EXPECT_DOUBLE_EQ(reader.to_basic_type<double>(MockVar{&d_val}).value(), 3.5);

  MockVal i_val;
  i_val.is_i64 = true;
  i_val.i64_v = -42;
  EXPECT_EQ(reader.to_basic_type<int>(MockVar{&i_val}).value(), -42);

  MockVal u_val;
  u_val.is_u64 = true;
  u_val.u64_v = 99U;
  EXPECT_EQ(reader.to_basic_type<std::uint64_t>(MockVar{&u_val}).value(), 99U);

  MockVal empty_bs;
  empty_bs.is_bs = true;
  EXPECT_TRUE(
      reader.to_basic_type<rfl::Bytestring>(MockVar{&empty_bs}).value().empty());

  MockVal non_empty_bs;
  non_empty_bs.is_bs = true;
  non_empty_bs.bytes = {0x41U, 0x00U, 0x42U};
  const auto got =
      reader.to_basic_type<rfl::Bytestring>(MockVar{&non_empty_bs}).value();
  ASSERT_EQ(got.size(), 3U);
  EXPECT_EQ(got[0], std::byte{0x41});
  EXPECT_EQ(got[1], std::byte{0x00});
  EXPECT_EQ(got[2], std::byte{0x42});
}

TEST(cbor_r1_160, real_cbor_roundtrip_with_bytestring_and_scalars) {
  struct Payload {
    std::string name;
    bool flag;
    double ratio;
    std::int64_t neg;
    std::uint64_t pos;
    rfl::Bytestring blob;
  };
  const Payload in{
      .name = "cbor_ok",
      .flag = true,
      .ratio = 2.75,
      .neg = -123456789LL,
      .pos = 987654321ULL,
      .blob = {std::byte{0x01}, std::byte{0x00}, std::byte{0xfe}},
  };
  const auto bytes = rfl::cbor::write(in);
  const auto out = rfl::cbor::read<Payload>(bytes);
  ASSERT_TRUE(out.has_value()) << out.error().what();
  EXPECT_EQ(out->name, in.name);
  EXPECT_EQ(out->flag, in.flag);
  EXPECT_DOUBLE_EQ(out->ratio, in.ratio);
  EXPECT_EQ(out->neg, in.neg);
  EXPECT_EQ(out->pos, in.pos);
  EXPECT_EQ(out->blob, in.blob);
}

}  // namespace test_cbor_r1_160_jsoncons_guard
