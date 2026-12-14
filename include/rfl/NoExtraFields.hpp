#ifndef RFL_NOEXTRAFIELDS_HPP_
#define RFL_NOEXTRAFIELDS_HPP_

#include <utility>

namespace rfl {

/// A processor that instructs parsers to return an error when extra fields are
/// present. This is a marker type (doesn't modify data) that changes parser
/// behavior.
///
/// By default, parsers ignore unknown fields in serialized data, which means a
/// non-matching struct must still scan the entire JSON object before detecting
/// missing required fields. Passing `rfl::NoExtraFields` alone validates the
/// full JSON document (including syntax and trailing bytes) and collects every
/// unexpected-key and missing-field error; combining it with `rfl::FailFast`
/// (`rfl::json::read<MyStruct, rfl::NoExtraFields, rfl::FailFast>(json_str)`)
/// aborts immediately on the first unexpected key with zero DOM allocation
/// without scanning or validating syntax/trailing bytes after that key on the
/// default (`flag == 0`) direct JSON fast path for eligible root structs
/// (DOM/fallback paths, non-zero `yyjson` flags, and non-JSON formats still
/// validate the full document).
///
/// This is useful both for strict schema validation and for speculative
/// type-probing / message dispatch across disjoint wire schemas (for example,
/// probing packets keyed by `"Command"` vs. `"Instruction"` or
/// `"Communication"`). Prefer `rfl::TaggedUnion` when all message types share a
/// single discriminator key.
///
/// Usage: `rfl::json::read<MyStruct, rfl::NoExtraFields>(json_str)`
struct NoExtraFields {
 public:
  static constexpr bool is_marker_processor = true;

  /// Identity process function - returns the named tuple unchanged.
  /// The actual validation happens in the parser, not here.
  /// @tparam StructType The struct type being processed
  /// @param _named_tuple The named tuple representation of the struct
  /// @return The same named tuple (unchanged)
  template <class StructType>
  static auto process(auto&& _named_tuple) {
    return std::forward<decltype(_named_tuple)>(_named_tuple);
  }
};

}  // namespace rfl

#endif
