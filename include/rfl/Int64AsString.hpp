#ifndef RFL_INT64ASSTRING_HPP_
#define RFL_INT64ASSTRING_HPP_

#include <utility>

namespace rfl {

/// Use canonical decimal strings for signed and unsigned 64-bit integers in
/// JSON and its schema. Narrower integers and binary formats stay numeric.
struct Int64AsString {
  static constexpr bool is_marker_processor = true;

  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

}  // namespace rfl

#endif
