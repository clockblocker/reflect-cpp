#include <memory>
#include <stdexcept>
#include <string>

#include "write_and_read.hpp"

namespace test_c_array_const_with_default {

// The elements of a const c-array field are re-created in place, like any
// other const field of a struct that is default-constructed first.
struct Names {
  const std::string names[2][2] = {{"a", "b"}, {"c", "d"}};
  rfl::DefaultVal<int> n = 1;
};

TEST(json, test_c_array_const_with_default) {
  const auto test =
      rfl::json::read<Names>(R"({"names":[["e","f"],["g","h"]]})").value();
  EXPECT_EQ(test.names[0][0], "e");
  EXPECT_EQ(test.names[0][1], "f");
  EXPECT_EQ(test.names[1][0], "g");
  EXPECT_EQ(test.names[1][1], "h");
  EXPECT_EQ(test.n.value(), 1);

  const auto defaults =
      rfl::json::read<Names, rfl::DefaultIfMissing>(R"({"n":2})").value();
  EXPECT_EQ(defaults.names[1][1], "d");
  EXPECT_EQ(defaults.n.value(), 2);
}

// P0-1 / SIMP-41: Move-only C-arrays, zero-copy C-arrays, and partial unwind
struct MoveOnlyCArrayRow {
  std::unique_ptr<int> arr[2];
};

struct CopyCountElem {
  static inline int copies = 0;
  using ReflectionType = int;
  int v = 0;
  CopyCountElem() = default;
  explicit CopyCountElem(int x) : v(x) {}
  CopyCountElem(const CopyCountElem& o) : v(o.v) { ++copies; }
  CopyCountElem(CopyCountElem&& o) noexcept : v(o.v) {}
  CopyCountElem& operator=(const CopyCountElem& o) {
    v = o.v;
    ++copies;
    return *this;
  }
  CopyCountElem& operator=(CopyCountElem&& o) noexcept {
    v = o.v;
    return *this;
  }
  int reflection() const { return v; }
};

struct CopyCountCArrayRow {
  CopyCountElem arr[2];
};

struct ThrowCArrayElem {
  static inline int live = 0;
  static inline int throw_on_move = 0;
  using ReflectionType = int;
  int v = 0;
  explicit ThrowCArrayElem(int x) : v(x) { ++live; }
  ThrowCArrayElem(const ThrowCArrayElem& o) : v(o.v) { ++live; }
  ThrowCArrayElem(ThrowCArrayElem&& o) : v(o.v) {
    if (throw_on_move > 0 && --throw_on_move == 0) {
      throw std::runtime_error("c-array move boom");
    }
    ++live;
  }
  ~ThrowCArrayElem() { --live; }
  int reflection() const { return v; }
};

struct ThrowCArrayRow {
  ThrowCArrayElem arr[3];
};

struct ThrowCArray2DRow {
  ThrowCArrayElem mat[2][2];
};

TEST(json, test_c_array_move_only_zero_copy_and_unwind) {
  auto r = rfl::json::read<MoveOnlyCArrayRow>(R"({"arr":[10,20]})");
  ASSERT_TRUE(r) << r.error().what();
  ASSERT_TRUE(r->arr[0] && r->arr[1]);
  EXPECT_EQ(*r->arr[0], 10);
  EXPECT_EQ(*r->arr[1], 20);

  CopyCountElem::copies = 0;
  auto rc = rfl::json::read<CopyCountCArrayRow>(R"({"arr":[1,2]})");
  ASSERT_TRUE(rc) << rc.error().what();
  EXPECT_EQ(CopyCountElem::copies, 0);

  // Sweep k = 1..30 so ParserArray::read, ParserCArray::read (k=10), and
  // FieldStorage::store (k=19..21) are ALL exercised without std::terminate
  // or leaks.
  int saw_fail = 0;
  int saw_success = 0;
  for (int k = 1; k <= 30; ++k) {
    ThrowCArrayElem::live = 0;
    ThrowCArrayElem::throw_on_move = k;
    {
      auto res = rfl::json::read<ThrowCArrayRow>(R"({"arr":[1,2,3]})");
      if (res) {
        ++saw_success;
      } else {
        ++saw_fail;
      }
    }
    ThrowCArrayElem::throw_on_move = 0;
    EXPECT_EQ(ThrowCArrayElem::live, 0) << "C-array struct leak at k=" << k;
  }
  EXPECT_GT(saw_fail, 0);
  EXPECT_GT(saw_success, 0);

  // Root C-array exercises ParserRflArray::read (k=10) without std::terminate.
  int saw_root_fail = 0;
  int saw_root_success = 0;
  for (int k = 1; k <= 20; ++k) {
    ThrowCArrayElem::live = 0;
    ThrowCArrayElem::throw_on_move = k;
    {
      auto res = rfl::json::read<ThrowCArrayElem[3]>(R"([1,2,3])");
      if (res) {
        ++saw_root_success;
      } else {
        ++saw_root_fail;
      }
    }
    ThrowCArrayElem::throw_on_move = 0;
    EXPECT_EQ(ThrowCArrayElem::live, 0) << "root C-array leak at k=" << k;
  }
  EXPECT_GT(saw_root_fail, 0);
  EXPECT_GT(saw_root_success, 0);

  // Nested 2D C-array exercises ArrayReader::move_to & FieldStorage::store
  // nested partial-unwind cleanup through every move up to full success.
  int saw_2d_fail = 0;
  int saw_2d_success = 0;
  for (int k = 1; k <= 64; ++k) {
    ThrowCArrayElem::live = 0;
    ThrowCArrayElem::throw_on_move = k;
    {
      auto res =
          rfl::json::read<ThrowCArray2DRow>(R"({"mat":[[1,2],[3,4]]})");
      if (res) {
        ++saw_2d_success;
      } else {
        ++saw_2d_fail;
      }
    }
    ThrowCArrayElem::throw_on_move = 0;
    EXPECT_EQ(ThrowCArrayElem::live, 0) << "2D C-array leak at k=" << k;
  }
  EXPECT_GT(saw_2d_fail, 0);
  EXPECT_GT(saw_2d_success, 0);

  // SIMP-59: std::array<ThrowCArrayElem[2], 2> exercises ArrayReader::move_to
  // recursive C-array branch directly!
  int saw_std_c_fail = 0;
  int saw_std_c_ok = 0;
  for (int k = 1; k <= 40; ++k) {
    ThrowCArrayElem::live = 0;
    ThrowCArrayElem::throw_on_move = k;
    {
      auto res = rfl::json::read<std::array<ThrowCArrayElem[2], 2>>(
          R"([[1,2],[3,4]])");
      if (res) {
        ++saw_std_c_ok;
      } else {
        ++saw_std_c_fail;
      }
    }
    ThrowCArrayElem::throw_on_move = 0;
    EXPECT_EQ(ThrowCArrayElem::live, 0) << "std::array<T[2],2> leak at k=" << k;
  }
  EXPECT_GT(saw_std_c_fail, 0);
  EXPECT_GT(saw_std_c_ok, 0);

  // SIMP-66: 3D std::array<ThrowCArrayElem[2][2], 2> exercises nested
  // ArrayReader::move_to unwind across 2 C-array dimensions.
  int saw_3d_fail = 0;
  int saw_3d_ok = 0;
  for (int k = 1; k <= 80; ++k) {
    ThrowCArrayElem::live = 0;
    ThrowCArrayElem::throw_on_move = k;
    {
      auto res = rfl::json::read<std::array<ThrowCArrayElem[2][2], 2>>(
          R"([[[1,2],[3,4]],[[5,6],[7,8]]])");
      if (res) {
        ++saw_3d_ok;
      } else {
        ++saw_3d_fail;
      }
    }
    ThrowCArrayElem::throw_on_move = 0;
    EXPECT_EQ(ThrowCArrayElem::live, 0)
        << "std::array<T[2][2],2> leak at k=" << k;
  }
  EXPECT_GT(saw_3d_fail, 0);
  EXPECT_GT(saw_3d_ok, 0);
}

}  // namespace test_c_array_const_with_default
