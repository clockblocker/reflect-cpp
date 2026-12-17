#ifndef RFL_JSON_INTERNAL_DIRECTJSONTRAITS_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONTRAITS_HPP_

#include <type_traits>

#include "../../Generic.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/is_basic_type.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"

namespace rfl::json {
class Raw;
}  // namespace rfl::json

namespace rfl::json::internal {

template <class T>
inline constexpr bool is_json_raw_v =
    std::is_same_v<std::remove_cvref_t<T>, rfl::json::Raw>;

namespace direct = rfl::internal::direct;

// ---------------------------------------------------------------------------
// Opt-in seam for optional legacy DOM Parser / user-dtor compat hooks
// ---------------------------------------------------------------------------

template <class Tag = void>
struct DirectJsonLegacyHooks {
  template <class T, class ProcessorsType>
  static constexpr bool has_write_hook_v = false;
  template <class T, class ProcessorsType>
  static constexpr bool has_read_hook_v = false;
  template <class T, class ProcessorsType>
  static constexpr bool may_observe_moves_v = false;
};

// ---------------------------------------------------------------------------
// JSON-specific root eligibility (Reader-free so writer TUs skip DOM/base64)
// ---------------------------------------------------------------------------

template <bool _is_write, class T, class ProcessorsType>
inline constexpr bool is_direct_json_root_base_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (direct::is_direct_processor_pack_v<ProcessorsType> &&
                is_json_raw_v<U>) {
    return true;
  } else if constexpr (!direct::is_direct_processor_pack_v<ProcessorsType> ||
                       std::is_same_v<U, Generic> || direct::is_c_array_v<U>) {
    return false;
  } else if constexpr (direct::is_direct_struct_base_v<U, ProcessorsType> ||
                       direct::is_direct_empty_struct_v<U> ||
                       direct::is_direct_any_container_v<U> ||
                       direct::is_tagged_union_v<U> ||
                       direct::is_variant_v<U> || direct::is_rfl_variant_v<U> ||
                       direct::is_optional_v<U> || direct::is_omittable_v<U> ||
                       direct::is_present_v<U> || direct::is_unique_ptr_v<U> ||
                       direct::is_shared_ptr_v<U> || direct::is_box_v<U> ||
                       direct::is_ref_v<U> || direct::is_filepath_v<U> ||
                       (!_is_write &&
                        direct::has_effective_read_reflector_v<U>) ||
                       (_is_write &&
                        direct::has_effective_write_reflector_v<U>) ||
                       rfl::internal::has_reflection_type_v<U> ||
                       direct::is_tuple_v<U> || direct::is_rfl_tuple_v<U> ||
                       direct::is_pair_v<U> || direct::is_array_v<U> ||
                       direct::is_rfl_array_v<U> ||
                       rfl::internal::is_basic_type_v<U> ||
                       rfl::internal::enums::is_non_byte_enum<U> ||
                       rfl::internal::is_literal_v<U> ||
                       rfl::internal::is_validator_v<U>) {
    return true;
  } else {
    return false;
  }
}();

template <class T, class ProcessorsType>
inline constexpr bool is_direct_json_write_root_v =
    is_direct_json_root_base_v<true, T, ProcessorsType>;

}  // namespace rfl::json::internal

#endif
