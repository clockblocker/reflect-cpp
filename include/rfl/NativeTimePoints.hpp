#ifndef RFL_NATIVETIMEPOINTS_HPP_
#define RFL_NATIVETIMEPOINTS_HPP_

namespace rfl {

/// This is a 'fake' processor - it doesn't do much by itself, but its
/// inclusion instructs formats with native offset date-time values (such as
/// TOML) to serialize and deserialize std::chrono::system_clock::time_point as
/// native date-time values instead of ISO 8601 strings.
struct NativeTimePoints {
 public:
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return _named_tuple;
  }
};

}  // namespace rfl

#endif
