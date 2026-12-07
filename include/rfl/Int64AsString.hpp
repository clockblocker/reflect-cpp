#ifndef RFL_INT64ASSTRING_HPP_
#define RFL_INT64ASSTRING_HPP_

#include <utility>

namespace rfl {

/// Opt-in processor instructing parsers to serialize and deserialize 64-bit
/// (and wider) integer types as base-10 strings instead of format numbers.
/// Useful when sharing one pure C++ struct (plain int64_t / uint64_t) across
/// binary/columnar formats (Arrow, CBOR, MsgPack, Parquet) and JS/Protobuf-JSON
/// APIs that lose integer precision above 2^53 - 1.
struct Int64AsString {
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

}  // namespace rfl

#endif
