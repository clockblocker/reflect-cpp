#ifndef RFL_TUPLEBOUNDS_HPP_
#define RFL_TUPLEBOUNDS_HPP_

#include <utility>

namespace rfl {

/// Opt-in JSON Schema processor: emits Draft 2020-12 `minItems` and `maxItems`
/// equal to `prefixItems.size()` on fixed-arity tuple schemas.
struct TupleBounds {
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

}  // namespace rfl

#endif
