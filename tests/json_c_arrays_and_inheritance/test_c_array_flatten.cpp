#include "write_and_read.hpp"

namespace test_c_array_flatten {

struct InnerArr {
  int arr[3];
  int mat[2][2];
};

struct OuterWithFlatArr {
  rfl::Flatten<InnerArr> inner;
  int tail[2];
};

TEST(json, test_c_array_flatten) {
  OuterWithFlatArr obj = {
      .inner = InnerArr{.arr = {1, 2, 3}, .mat = {{4, 5}, {6, 7}}},
      .tail = {8, 9}};
  write_and_read(obj, R"({"arr":[1,2,3],"mat":[[4,5],[6,7]],"tail":[8,9]})");
}

}  // namespace test_c_array_flatten
