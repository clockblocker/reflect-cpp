#ifndef RFL_AVRO_DETAIL_IS_AVRO_UNION_TYPE_HPP_
#define RFL_AVRO_DETAIL_IS_AVRO_UNION_TYPE_HPP_

#include <cstddef>
#include <string>
#include <type_traits>
#include <version>

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
#include <expected>
#endif

#include "../../Result.hpp"
#include "../../common.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_bitset.hpp"
#include "../../internal/unwrap_field.hpp"
#include "../../internal/wire_traits.hpp"
#include "../../parsing/is_string_map.hpp"
#include "../../parsing/is_vector_like.hpp"

namespace rfl {

class RFL_API Generic;

template <class T>
class Omittable;

template <class T>
struct Present;

template <class... FieldTypes>
class NamedTuple;

namespace parsing {
namespace avro_detail {

template <class T>
struct is_omittable_type : std::false_type {};

template <class U>
struct is_omittable_type<Omittable<U>> : std::true_type {};

template <class T>
struct is_present_type : std::false_type {};

template <class U>
struct is_present_type<Present<U>> : std::true_type {
  using element_type = U;
};

template <class T>
struct is_named_tuple_type : std::false_type {};

template <class... Fields>
struct is_named_tuple_type<NamedTuple<Fields...>> : std::true_type {};

template <class T>
struct is_literal_type : std::false_type {};

template <internal::StringLiteral... Fs>
struct is_literal_type<Literal<Fs...>> : std::true_type {};

template <class T>
struct is_result_type : std::false_type {};

template <class T>
struct is_result_type<Result<T>> : std::true_type {};

template <class T>
struct is_expected_type : std::false_type {};

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
template <class T, class E>
struct is_expected_type<std::expected<T, E>> : std::true_type {};
#endif

/// Compile-time Avro union classifier aligned with `SchemaBuilder::build`
/// (`rfl/schema/make.hpp`) and cycle-safe via exact `Seen...` tracking.
/// Boundary: arbitrary user `rfl::SchemaOverride<T>` specializations can emit
/// custom schemas independent of static C++ type structure and are outside
/// this compile-time classifier.
template <class T, class... Seen>
consteval bool is_avro_union_type() noexcept {
  using U = std::remove_cvref_t<T>;
  namespace wt = rfl::internal::wire_traits;

  if constexpr ((std::is_same_v<U, Seen> || ...)) {
    return false;
  } else if constexpr (std::is_void_v<U> || std::is_function_v<U> ||
                       std::is_arithmetic_v<U> ||
                       std::is_same_v<U, std::string> ||
                       std::is_same_v<U, Generic> ||
                       is_named_tuple_type<U>::value ||
                       rfl::internal::is_bitset_v<U> ||
                       is_literal_type<U>::value || wt::is_bytestring_v<U> ||
                       wt::is_vectorstring_v<U> || is_string_map_v<U> ||
                       is_vector_like_v<U> || wt::is_duration_v<U> ||
                       wt::is_filepath_v<U> || wt::is_span_v<U> ||
                       wt::is_time_point_v<U> || wt::is_std_array_v<U> ||
                       wt::is_rfl_array_v<U> || wt::is_c_array_v<U> ||
                       wt::is_std_tuple_v<U> || wt::is_rfl_tuple_v<U> ||
                       wt::is_pair_v<U> || wt::is_wstring_v<U> ||
                       wt::is_string_view_v<U> || wt::is_atomic_flag_v<U>) {
    return false;
  } else if constexpr (wt::is_optional_v<U> || wt::is_shared_ptr_v<U> ||
                       wt::is_unique_ptr_v<U> || wt::is_std_variant_v<U> ||
                       wt::is_rfl_variant_v<U> || wt::is_tagged_union_v<U>) {
    return true;
  } else if constexpr (is_omittable_type<U>::value ||
                       (rfl::internal::is_direct_presence_wrapper<U>() &&
                        rfl::internal::UnwrapField<U>::presence ==
                            rfl::internal::PresenceMode::omittable &&
                        requires { typename U::Type; })) {
    return true;
  } else if constexpr (is_present_type<U>::value) {
    return is_avro_union_type<typename is_present_type<U>::element_type,
                              Seen..., U>();
  } else if constexpr (rfl::internal::is_direct_presence_wrapper<U>() &&
                       rfl::internal::UnwrapField<U>::presence ==
                           rfl::internal::PresenceMode::present &&
                       requires { typename U::Type; }) {
    return is_avro_union_type<typename U::Type, Seen..., U>();
  } else if constexpr (wt::is_box_v<U>) {
    return is_avro_union_type<typename wt::is_box_t<U>::element_type, Seen...,
                              U>();
  } else if constexpr (wt::is_ref_v<U>) {
    return is_avro_union_type<typename wt::is_ref_t<U>::element_type, Seen...,
                              U>();
  } else if constexpr (wt::is_reference_wrapper_v<U>) {
    return is_avro_union_type<typename U::type, Seen..., U>();
  } else if constexpr (std::is_pointer_v<U>) {
    return is_avro_union_type<std::remove_pointer_t<U>, Seen..., U>();
  } else if constexpr (wt::is_atomic_v<U>) {
    return is_avro_union_type<typename U::value_type, Seen..., U>();
  } else if constexpr (is_result_type<U>::value) {
    return is_avro_union_type<typename U::value_type, Seen..., U>();
  } else if constexpr (is_expected_type<U>::value) {
    return true;
  } else if constexpr (rfl::internal::is_passthrough_or_commented_wrapper<U>() &&
                       !rfl::internal::has_read_reflector<U> &&
                       !rfl::internal::has_write_reflector<U> &&
                       requires { typename U::Type; }) {
    return is_avro_union_type<typename U::Type, Seen..., U>();
  } else if constexpr (rfl::internal::is_validator_extension<U>::value) {
    // Matches `SchemaBuilder::build` (`schema/make.hpp:389`): `Validator`
    // builds `Type::Validated` over `U::ReflectionType` ahead of `Reflector`.
    return is_avro_union_type<typename U::ReflectionType, Seen..., U>();
  } else if constexpr (rfl::internal::has_read_reflector<U> ||
                       rfl::internal::has_write_reflector<U>) {
    if constexpr (requires { typename Reflector<U>::ReflType; }) {
      return is_avro_union_type<typename Reflector<U>::ReflType, Seen..., U>();
    } else {
      return false;
    }
  } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
    return is_avro_union_type<typename U::ReflectionType, Seen..., U>();
  } else {
    return false;
  }
}

}  // namespace avro_detail
}  // namespace parsing
}  // namespace rfl

#endif  // RFL_AVRO_DETAIL_IS_AVRO_UNION_TYPE_HPP_
