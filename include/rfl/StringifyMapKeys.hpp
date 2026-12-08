#ifndef RFL_STRINGIFYMAPKEYS_HPP_
#define RFL_STRINGIFYMAPKEYS_HPP_

#include <utility>

namespace rfl {

/// Represents maps with string-reflected keys or enum names as string-keyed
/// maps. Without this processor these additional key types use arrays of pairs.
struct StringifyMapKeys {
  static constexpr bool is_marker_processor = true;

  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

}  // namespace rfl

#endif
