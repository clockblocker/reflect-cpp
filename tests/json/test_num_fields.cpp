#include <gtest/gtest.h>

#include <array>
#include <rfl/num_fields.hpp>
#include <string>

namespace test_num_fields {

struct Empty {};
struct EmptyTagA {};
struct EmptyTagB {};

struct OneEmptyField {
  Empty e;
};

struct TwoEmptyFields {
  Empty e1;
  Empty e2;
};

struct PackedNoUniqueAddress {
  [[no_unique_address]] EmptyTagA a;
  [[no_unique_address]] EmptyTagB b;
};

struct EmptyWithChar {
  Empty e;
  char c;
};

struct OneChar {
  char a;
};

struct TwoChars {
  char a;
  char b;
};

struct ThreeFields {
  int a;
  double b;
  std::string c;
};

struct FourChars {
  char c0, c1, c2, c3;
};

struct SevenChars {
  char c0, c1, c2, c3, c4, c5, c6;
};

struct EightChars {
  char c0, c1, c2, c3, c4, c5, c6, c7;
};

struct FifteenFields {
  int f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14;
};

struct SixteenChars {
  char c0, c1, c2, c3, c4, c5, c6, c7, c8, c9, c10, c11, c12, c13, c14, c15;
};

struct ThirtyTwoFields {
  int f0, f1, f2, f3, f4, f5, f6, f7;
  int f8, f9, f10, f11, f12, f13, f14, f15;
  int f16, f17, f18, f19, f20, f21, f22, f23;
  int f24, f25, f26, f27, f28, f29, f30, f31;
};

struct SixtyFourChars {
  char c00, c01, c02, c03, c04, c05, c06, c07;
  char c08, c09, c10, c11, c12, c13, c14, c15;
  char c16, c17, c18, c19, c20, c21, c22, c23;
  char c24, c25, c26, c27, c28, c29, c30, c31;
  char c32, c33, c34, c35, c36, c37, c38, c39;
  char c40, c41, c42, c43, c44, c45, c46, c47;
  char c48, c49, c50, c51, c52, c53, c54, c55;
  char c56, c57, c58, c59, c60, c61, c62, c63;
};

struct NonDefaultConstructible {
  int v;
  explicit NonDefaultConstructible(int _v) : v(_v) {}
};

struct LeadingNonDefault {
  NonDefaultConstructible a;
  NonDefaultConstructible b;
  int c;
  std::string d;
};

struct AllNonDefault {
  NonDefaultConstructible a;
  NonDefaultConstructible b;
  NonDefaultConstructible c;
};

struct NonDefaultMidAndTail {
  int a;
  NonDefaultConstructible b;
  int c;
  NonDefaultConstructible d;
};

struct Leading10NonDefaultOf32 {
  NonDefaultConstructible nd0, nd1, nd2, nd3, nd4, nd5, nd6, nd7, nd8, nd9;
  int i00, i01, i02, i03, i04, i05, i06, i07, i08, i09, i10;
  int i11, i12, i13, i14, i15, i16, i17, i18, i19, i20, i21;
};

struct AllNonDefault5 {
  NonDefaultConstructible a, b, c, d, e;
};

struct TrailingNonDefaultOf32 {
  int i00, i01, i02, i03, i04, i05, i06, i07;
  int i08, i09, i10, i11, i12, i13, i14, i15;
  int i16, i17, i18, i19, i20, i21, i22, i23;
  int i24, i25, i26, i27, i28, i29, i30;
  NonDefaultConstructible last;
};

struct WithNestedAndArray {
  ThreeFields nested;
  std::array<int, 4> arr;
  char tail;
};

TEST(json, test_num_fields_binary_search) {
  static_assert(rfl::num_fields<Empty> == 0);
  static_assert(rfl::num_fields<OneEmptyField> == 1);
  static_assert(rfl::num_fields<TwoEmptyFields> == 2);
  static_assert(rfl::num_fields<PackedNoUniqueAddress> == 2);
  static_assert(rfl::num_fields<EmptyWithChar> == 2);
  static_assert(rfl::num_fields<OneChar> == 1);
  static_assert(rfl::num_fields<TwoChars> == 2);
  static_assert(rfl::num_fields<ThreeFields> == 3);
  static_assert(rfl::num_fields<FourChars> == 4);
  static_assert(rfl::num_fields<SevenChars> == 7);
  static_assert(rfl::num_fields<EightChars> == 8);
  static_assert(rfl::num_fields<FifteenFields> == 15);
  static_assert(rfl::num_fields<SixteenChars> == 16);
  static_assert(rfl::num_fields<ThirtyTwoFields> == 32);
  static_assert(rfl::num_fields<SixtyFourChars> == 64);
  static_assert(rfl::num_fields<LeadingNonDefault> == 4);
  static_assert(rfl::num_fields<AllNonDefault> == 3);
  static_assert(rfl::num_fields<NonDefaultMidAndTail> == 4);
  static_assert(rfl::num_fields<Leading10NonDefaultOf32> == 32);
  static_assert(rfl::num_fields<AllNonDefault5> == 5);
  static_assert(rfl::num_fields<TrailingNonDefaultOf32> == 32);
  static_assert(rfl::num_fields<WithNestedAndArray> == 3);
  SUCCEED();
}

}  // namespace test_num_fields
