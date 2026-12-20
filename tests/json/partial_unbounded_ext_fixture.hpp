#ifndef RFL_TEST_PARTIAL_UNBOUNDED_ARRAY_BOUND_HPP_
#define RFL_TEST_PARTIAL_UNBOUNDED_ARRAY_BOUND_HPP_

#include <rfl/Metadata.hpp>
#include <rfl/SchemaName.hpp>
#include <string>

namespace test_partial_unbounded_array_bound {

struct ExternalCharArrayDto {
  int value = 0;
};

}  // namespace test_partial_unbounded_array_bound

template <>
struct rfl::Metadata<test_partial_unbounded_array_bound::ExternalCharArrayDto> {
  static const char description[];
};

template <>
struct rfl::SchemaName<
    test_partial_unbounded_array_bound::ExternalCharArrayDto> {
  static const char value[];
};

#endif
