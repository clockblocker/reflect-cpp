#ifndef RFL_INTEGERBOUNDS_HPP_
#define RFL_INTEGERBOUNDS_HPP_

#include <utility>

namespace rfl {

/// Opt-in JSON Schema processor: emit `minimum` and `maximum` bounds matching
/// C++ integer widths (`int8_t`..`int64_t`, `uint8_t`..`uint64_t`, `short`,
/// `int`, `long`, `long long`, and their unsigned counterparts; excludes
/// `bool` and character types whose signedness is platform-dependent).
struct IntegerBounds {
  static constexpr bool is_marker_processor = true;

  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

}  // namespace rfl

#endif  // RFL_INTEGERBOUNDS_HPP_
