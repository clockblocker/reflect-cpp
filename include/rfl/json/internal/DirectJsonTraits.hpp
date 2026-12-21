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

template <class T, class ProcessorsType>
struct is_direct_named_tuple : std::false_type {};

template <class... FieldTypes, class ProcessorsType>
struct is_direct_named_tuple<NamedTuple<FieldTypes...>, ProcessorsType>
    : std::bool_constant<
          direct::is_direct_processor_pack_v<ProcessorsType> &&
          !direct::has_effective_write_reflector_v<
              NamedTuple<FieldTypes...>> &&
          ((!std::is_pointer_v<
                std::remove_cvref_t<
                    typename std::remove_cvref_t<FieldTypes>::Type>> &&
            !rfl::internal::is_extra_fields_v<
                std::remove_cvref_t<
                    typename std::remove_cvref_t<FieldTypes>::Type>> &&
            !rfl::internal::is_flatten_field<
                std::remove_cvref_t<
                    typename std::remove_cvref_t<FieldTypes>::Type>>::value) &&
           ...)> {};

template <class T, class ProcessorsType>
inline constexpr bool is_direct_named_tuple_v =
    is_direct_named_tuple<std::remove_cvref_t<T>, ProcessorsType>::value;

template <class T>
struct direct_named_tuple_size : std::integral_constant<std::size_t, 0> {};

template <class... FieldTypes>
struct direct_named_tuple_size<NamedTuple<FieldTypes...>>
    : std::integral_constant<std::size_t, sizeof...(FieldTypes)> {};

template <class T>
inline constexpr std::size_t direct_named_tuple_size_v =
    direct_named_tuple_size<std::remove_cvref_t<T>>::value;

template <class T, class ProcessorsType>
inline constexpr bool is_direct_nonempty_named_tuple_v =
    is_direct_named_tuple_v<T, ProcessorsType> &&
    (direct_named_tuple_size_v<T> > 0U);

template <class T, class ProcessorsType>
inline constexpr bool is_direct_empty_named_tuple_v =
    is_direct_named_tuple_v<T, ProcessorsType> &&
    (direct_named_tuple_size_v<T> == 0U);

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
  } else if constexpr ((_is_write
                            ? direct::is_direct_write_struct_base_v<
                                  U, ProcessorsType>
                            : direct::is_direct_struct_base_v<
                                  U, ProcessorsType>) ||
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
                        is_direct_named_tuple_v<U, ProcessorsType>) ||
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

// Conservative cycle-safe trait: returns false only when `T` and all types
// reachable from `T` through direct-codec containers/wrappers/structs cannot
// contain a C++ enum. Used to strip enum-only processors (`EnumNamesOnly`,
// `UnderlyingEnums`, `TransformEnumNames`) so enum-free DTOs collapse onto
// `Processors<>` instead of duplicating codec/diagnostic instantiations.
template <class T, int _depth = 0, class... Visited>
consteval bool json_type_may_contain_enum() noexcept;

template <int _depth, class List, class... Visited>
struct JsonListMayContainEnum {
  static constexpr bool value = true;
};

template <int _depth, class... Ts, class... Visited>
struct JsonListMayContainEnum<_depth, rfl::internal::MemberTypeList<Ts...>,
                              Visited...> {
  static constexpr bool value =
      (false || ... || json_type_may_contain_enum<Ts, _depth, Visited...>());
};

template <class T, int _depth, class... Visited>
consteval bool json_type_may_contain_enum() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (_depth >= 8) {
    return true;
  } else if constexpr ((std::is_same_v<U, Visited> || ...)) {
    return false;
  } else if constexpr (std::is_enum_v<U>) {
    return true;
  } else if constexpr (!requires { sizeof(U); }) {
    return true;
  } else if constexpr (direct::is_skip_v<U>) {
    if constexpr (U::skip_deserialization_) {
      return false;
    } else {
      return json_type_may_contain_enum<typename U::Type, _depth + 1,
                                        Visited..., U>();
    }
  } else if constexpr (is_json_raw_v<U> || rfl::internal::is_basic_type_v<U> ||
                       direct::is_bytestring_v<U> ||
                       direct::is_vectorstring_v<U> ||
                       direct::is_filepath_v<U> ||
                       rfl::internal::is_literal_v<U> ||
                       direct::is_direct_empty_struct_v<U>) {
    return false;
  } else if constexpr (std::is_same_v<U, Generic> ||
                       direct::has_effective_read_reflector_v<U>) {
    return true;
  } else if constexpr (direct::is_optional_v<U> || direct::is_omittable_v<U> ||
                       direct::is_present_v<U> || direct::is_unique_ptr_v<U> ||
                       direct::is_shared_ptr_v<U> || direct::is_box_v<U> ||
                       direct::is_ref_v<U> || direct::is_wrapper_v<U> ||
                       rfl::internal::is_field_v<U> ||
                       direct::is_commented_v<U> ||
                       rfl::internal::is_validator_v<U> ||
                       rfl::internal::is_extra_fields_v<U> ||
                       direct::direct_std_vector_any<U>::value ||
                       direct::is_direct_seq_container_v<U> ||
                       direct::is_direct_set_container_v<U> ||
                       direct::is_direct_str_map_v<U> || direct::is_array_v<U> ||
                       direct::is_rfl_array_v<U>) {
    return json_type_may_contain_enum<direct::single_child_t<U>, _depth + 1,
                                      Visited..., U>();
  } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
    return true;
  } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                       direct::is_rfl_tuple_v<U> || direct::is_variant_v<U> ||
                       direct::is_rfl_variant_v<U> ||
                       direct::is_tagged_union_v<U>) {
    return JsonListMayContainEnum<_depth + 1, direct::type_pack_t<U>,
                                  Visited..., U>::value;
  } else if constexpr (rfl::internal::is_named_tuple_spec<U>::value) {
    return JsonListMayContainEnum<_depth + 1,
                                  direct::type_pack_t<typename U::Values>,
                                  Visited..., U>::value;
  } else if constexpr (direct::is_direct_plain_struct_base_v<U, Processors<>>) {
    using FlatList = direct::flattened_field_type_list_t<U>;
    return JsonListMayContainEnum<_depth + 1, FlatList, Visited..., U>::value;
  } else {
    return true;
  }
}

}  // namespace rfl::json::internal

#endif
