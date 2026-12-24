#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <streambuf>

// Simulate a caller that included Windows headers without NOMINMAX.
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))

#include <rfl/Hex.hpp>
#include <rfl/Literal.hpp>
#include <rfl/Oct.hpp>
#include <rfl/Variant.hpp>
#include <rfl/internal/VectorOutputStreamBuf.hpp>
#include <rfl/parsing/call_destructors_on_array_where_necessary.hpp>

TEST(generic, preserves_min_max_macros) {
  EXPECT_EQ(min(3, 5), 3);
  EXPECT_EQ(max(3, 5), 5);
}

#undef max
#undef min
