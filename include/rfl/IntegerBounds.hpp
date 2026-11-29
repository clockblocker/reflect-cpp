#ifndef RFL_INTEGERBOUNDS_HPP_
#define RFL_INTEGERBOUNDS_HPP_

#include <utility>

namespace rfl {

/// Opt-in JSON Schema processor: emits `minimum` and `maximum` bounds matching
/// C++ integer widths (`int8_t`..`int64_t`, `uint8_t`..`uint64_t`).
struct IntegerBounds {
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

}  // namespace rfl

#endif
