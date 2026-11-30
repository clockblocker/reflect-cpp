#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/num_fields.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_num_fields_c_arrays_and_inheritance {

struct Empty {};

struct NonDefault {
  int v;
  NonDefault() = delete;
  explicit NonDefault(int _v) : v(_v) {}
};

// Plain 64-field struct under REFLECT_CPP_C_ARRAYS_OR_INHERITANCE.
struct WidePlain64 {
  int f00, f01, f02, f03, f04, f05, f06, f07;
  int f08, f09, f10, f11, f12, f13, f14, f15;
  int f16, f17, f18, f19, f20, f21, f22, f23;
  int f24, f25, f26, f27, f28, f29, f30, f31;
  int f32, f33, f34, f35, f36, f37, f38, f39;
  int f40, f41, f42, f43, f44, f45, f46, f47;
  int f48, f49, f50, f51, f52, f53, f54, f55;
  int f56, f57, f58, f59, f60, f61, f62, f63;
};

// C arrays of sizes 1, 2, 3, 7, 16, 64 and 2D arrays.
struct Arr1 {
  int a[1];
};
struct Arr2 {
  int a[2];
};
struct Arr3 {
  int a[3];
};
struct Arr7 {
  int a[7];
};
struct Arr16 {
  int a[16];
};
struct Arr64 {
  int a[64];
};
struct ArrAllSizes {
  int a1[1];
  int a2[2];
  int a3[3];
  int a7[7];
  int a16[16];
  int a64[64];
};
struct Arr2D {
  int m[4][4];
};
struct Arr2DMixed {
  int head;
  int m[4][4];
  double mid;
  int n[2][3];
  int tail;
};

// Empty struct members alongside scalars, C arrays, and non-default fields.
struct EmptyOnly {
  Empty e;
};
struct EmptyWithScalars {
  Empty e1;
  int a;
  Empty e2;
  double b;
  Empty e3;
};
struct EmptyWithArrays {
  Empty e1;
  int a[7];
  Empty e2;
  int b[16];
  Empty e3;
};
struct EmptyWithNonDefaultAndArray {
  Empty e;
  NonDefault nd;
  int a[4];
};
struct ArrayEmptyThenNonDefault {
  int a[4];
  Empty e;
  NonDefault nd;
};

// Multi-level and multiple inheritance with empty & non-empty bases.
struct EmptyBase0 {};
struct EmptyBase1 {};
struct EmptyBase2 {};
struct EmptyBase3 {};
struct EmptyBase4 {};
struct EmptyBase5 {};
struct EmptyBase6 {};
struct EmptyBase7 {};

struct Base1Char {
  char c;
};
struct Base2 {
  int x;
  int y;
};
struct Base64Chars {
  char b00, b01, b02, b03, b04, b05, b06, b07;
  char b08, b09, b10, b11, b12, b13, b14, b15;
  char b16, b17, b18, b19, b20, b21, b22, b23;
  char b24, b25, b26, b27, b28, b29, b30, b31;
  char b32, b33, b34, b35, b36, b37, b38, b39;
  char b40, b41, b42, b43, b44, b45, b46, b47;
  char b48, b49, b50, b51, b52, b53, b54, b55;
  char b56, b57, b58, b59, b60, b61, b62, b63;
};
struct BaseNonDefault {
  NonDefault a;
  NonDefault b;
  int c;
  int d;
};

struct EmptyDerOfEmpty : EmptyBase0 {};
struct EmptyDerOfTwoEmpty : EmptyBase0, EmptyBase1 {};
struct EmptyDerEboChar : EmptyBase0, EmptyBase1, Base1Char {};
struct EmptyDerBase64 : Base64Chars {};
struct EmptyDerBaseNonDefault : EmptyBase0, BaseNonDefault, EmptyBase1 {};
struct EmptyDerManyEmptyBases : EmptyBase0,
                                EmptyBase1,
                                EmptyBase2,
                                EmptyBase3,
                                EmptyBase4,
                                EmptyBase5,
                                EmptyBase6,
                                EmptyBase7,
                                Base2 {};

struct DerFromEmptyBases : EmptyBase0,
                           EmptyBase1,
                           EmptyBase2,
                           EmptyBase3,
                           EmptyBase4,
                           EmptyBase5,
                           EmptyBase6,
                           EmptyBase7 {
  int x;
  int arr[7];
  int y;
};

struct MultiLevelBase1 {
  int a;
  int b;
};
struct MultiLevelBase2 : MultiLevelBase1 {
  int c;
};
struct MultiLevelDerived : MultiLevelBase2 {
  int d;
  int arr[3];
};
struct MultiLevelEmptyDerived : MultiLevelBase2 {};

// Non-default-constructible fields at start, middle, end, and with C arrays.
struct NonDefaultAtStart {
  NonDefault a;
  int b;
  int c;
};
struct NonDefaultInMiddle {
  int a;
  NonDefault b;
  int c;
};
struct NonDefaultAtEnd {
  int a;
  int b;
  NonDefault c;
};
struct AllNonDefault5 {
  NonDefault f0;
  NonDefault f1;
  NonDefault f2;
  NonDefault f3;
  NonDefault f4;
};
struct Leading10NonDefaultOf32 {
  NonDefault nd0, nd1, nd2, nd3, nd4, nd5, nd6, nd7, nd8, nd9;
  int i00, i01, i02, i03, i04, i05, i06, i07, i08, i09, i10;
  int i11, i12, i13, i14, i15, i16, i17, i18, i19, i20, i21;
};
struct TrailingNonDefaultOf32 {
  int i00, i01, i02, i03, i04, i05, i06, i07;
  int i08, i09, i10, i11, i12, i13, i14, i15;
  int i16, i17, i18, i19, i20, i21, i22, i23;
  int i24, i25, i26, i27, i28, i29, i30;
  NonDefault last;
};
struct ArrayThenNonDefault {
  int a[16];
  NonDefault nd;
};
struct ArrayThenNonDefaultThenTail {
  int a[16];
  NonDefault nd;
  int t0, t1, t2, t3, t4, t5, t6, t7;
};
struct TwoArraysThenNonDefault {
  int a[7];
  int b[11];
  NonDefault nd;
};
struct TwoArraysThenNonDefaultThenTail {
  int a[7];
  int b[11];
  NonDefault nd;
  int c[5];
  int d;
};
struct ArrayOfNonDefault {
  NonDefault a[5];
  int tail;
};
struct Array2DOfNonDefault {
  NonDefault a[2][3];
  int tail;
};
struct WithBoxesAndArray {
  rfl::Box<int> a;
  int arr[7];
  rfl::Box<std::string> b;
  int c;
};

// Non-monotone hole regressions: trailing C array of non-default elements with
// a default member initializer creates a validity hole in
// constructible_with_nested<index, 0, r>() for partial tail initializations.
struct NonMonotoneTailArray {
  int arr[7];
  NonDefault tail_arr[8] = {NonDefault(0), NonDefault(1), NonDefault(2),
                            NonDefault(3), NonDefault(4), NonDefault(5),
                            NonDefault(6), NonDefault(7)};
};
struct NonMonotoneTailArrayWithTrailingScalar {
  int a[7];
  NonDefault b[8] = {NonDefault(0), NonDefault(1), NonDefault(2),
                     NonDefault(3), NonDefault(4), NonDefault(5),
                     NonDefault(6), NonDefault(7)};
  int c;
};
struct NonMonotoneTwoArraysBeforeTail {
  int a[3];
  int b[4];
  NonDefault tail[8] = {NonDefault(0), NonDefault(1), NonDefault(2),
                        NonDefault(3), NonDefault(4), NonDefault(5),
                        NonDefault(6), NonDefault(7)};
};
struct NonMonotoneStridedHole {
  int a[3];
  NonDefault m0, m1, m2, m3, m4;
  int pad[3];
  NonDefault tail[4] = {NonDefault(0), NonDefault(1), NonDefault(2),
                        NonDefault(3)};
};

struct RoundTripMixed : EmptyBase0, EmptyBase1 {
  int head;
  int arr[3];
  int mat[2][2];
  std::string label;
};

TEST(json, test_num_fields_c_arrays_and_inheritance) {
  // Plain wide struct.
  static_assert(rfl::num_fields<WidePlain64> == 64);

  // C arrays of sizes 1, 2, 3, 7, 16, 64 and 2D arrays.
  static_assert(rfl::num_fields<Arr1> == 1);
  static_assert(rfl::num_fields<Arr2> == 1);
  static_assert(rfl::num_fields<Arr3> == 1);
  static_assert(rfl::num_fields<Arr7> == 1);
  static_assert(rfl::num_fields<Arr16> == 1);
  static_assert(rfl::num_fields<Arr64> == 1);
  static_assert(rfl::num_fields<ArrAllSizes> == 6);
  static_assert(rfl::num_fields<Arr2D> == 1);
  static_assert(rfl::num_fields<Arr2DMixed> == 5);

  // Empty struct members.
  static_assert(rfl::num_fields<EmptyOnly> == 1);
  static_assert(rfl::num_fields<EmptyWithScalars> == 5);
  static_assert(rfl::num_fields<EmptyWithArrays> == 5);
  static_assert(rfl::num_fields<EmptyWithNonDefaultAndArray> == 3);
  static_assert(rfl::num_fields<ArrayEmptyThenNonDefault> == 3);

  // Inheritance with empty & non-empty bases.
  static_assert(rfl::num_fields<EmptyDerOfEmpty> == 0);
  static_assert(rfl::num_fields<EmptyDerOfTwoEmpty> == 0);
  static_assert(rfl::num_fields<EmptyDerEboChar> == 1);
  static_assert(rfl::num_fields<EmptyDerBase64> == 64);
  static_assert(rfl::num_fields<EmptyDerBaseNonDefault> == 4);
  static_assert(rfl::num_fields<EmptyDerManyEmptyBases> == 2);
  static_assert(rfl::num_fields<DerFromEmptyBases> == 3);
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  static_assert(rfl::num_fields<MultiLevelDerived> == 2);
  static_assert(rfl::num_fields<MultiLevelEmptyDerived> == 2);
#endif

  // Non-default-constructible fields at start, middle, end, and with C arrays.
  static_assert(rfl::num_fields<NonDefaultAtStart> == 3);
  static_assert(rfl::num_fields<NonDefaultInMiddle> == 3);
  static_assert(rfl::num_fields<NonDefaultAtEnd> == 3);
  static_assert(rfl::num_fields<AllNonDefault5> == 5);
  static_assert(rfl::num_fields<Leading10NonDefaultOf32> == 32);
  static_assert(rfl::num_fields<TrailingNonDefaultOf32> == 32);
  static_assert(rfl::num_fields<ArrayThenNonDefault> == 2);
  static_assert(rfl::num_fields<ArrayThenNonDefaultThenTail> == 10);
  static_assert(rfl::num_fields<TwoArraysThenNonDefault> == 3);
  static_assert(rfl::num_fields<TwoArraysThenNonDefaultThenTail> == 5);
  static_assert(rfl::num_fields<ArrayOfNonDefault> == 2);
  static_assert(rfl::num_fields<Array2DOfNonDefault> == 2);
  static_assert(rfl::num_fields<WithBoxesAndArray> == 4);

  // Non-monotone hole regressions (default-member-initialized non-default
  // tail C arrays hitting expand_and_search_min and strided paths).
  static_assert(rfl::num_fields<NonMonotoneTailArray> == 2);
  static_assert(rfl::num_fields<NonMonotoneTailArrayWithTrailingScalar> == 3);
  static_assert(rfl::num_fields<NonMonotoneTwoArraysBeforeTail> == 3);
  static_assert(rfl::num_fields<NonMonotoneStridedHole> == 8);

  // End-to-end JSON round-trip on a mixed C-array + empty-bases struct.
  static_assert(rfl::num_fields<RoundTripMixed> == 4);
  RoundTripMixed mixed;
  mixed.head = 42;
  mixed.arr[0] = 1;
  mixed.arr[1] = 2;
  mixed.arr[2] = 3;
  mixed.mat[0][0] = 4;
  mixed.mat[0][1] = 5;
  mixed.mat[1][0] = 6;
  mixed.mat[1][1] = 7;
  mixed.label = "ok";
  write_and_read(
      mixed, R"({"head":42,"arr":[1,2,3],"mat":[[4,5],[6,7]],"label":"ok"})");
}

}  // namespace test_num_fields_c_arrays_and_inheritance
