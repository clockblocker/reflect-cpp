#ifndef RFL_MSGPACK_INTERNAL_DIRECTMSGPACKTRAITS_HPP_
#define RFL_MSGPACK_INTERNAL_DIRECTMSGPACKTRAITS_HPP_

#include <cstddef>
#include <type_traits>
#include <utility>

#include "../../Generic.hpp"
#include "../../NamedTuple.hpp"
#include "../../Processors.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/has_default_val_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_basic_type.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_field.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"
#include "../Raw.hpp"
#include "NativeMsgPack.hpp"

namespace rfl::msgpack::native::internal {

namespace direct = rfl::internal::direct;

// ---------------------------------------------------------------------------
// DirectCodec<T> Customization Point Detection
// ---------------------------------------------------------------------------

template <class T>
inline constexpr bool has_direct_codec_enabled_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (requires { DirectCodec<U>::enabled; }) {
    return static_cast<bool>(DirectCodec<U>::enabled);
  } else {
    return false;
  }
}();

template <class T>
inline constexpr bool has_direct_codec_read_v =
    has_direct_codec_enabled_v<T> && requires(rfl::msgpack::Raw&& _raw) {
      DirectCodec<std::remove_cvref_t<T>>::from_raw(std::move(_raw));
    };

template <class T>
inline constexpr bool has_direct_codec_write_v =
    has_direct_codec_enabled_v<T> &&
    requires(const std::remove_cvref_t<T>& _v, DirectWriter& _w) {
      DirectCodec<std::remove_cvref_t<T>>::write(_v, _w);
    };

template <class T>
inline constexpr bool has_direct_codec_is_empty_v =
    has_direct_codec_enabled_v<T> &&
    requires(const std::remove_cvref_t<T>& _v) {
      { DirectCodec<std::remove_cvref_t<T>>::is_empty(_v) } -> std::convertible_to<bool>;
    };

template <class T>
inline constexpr bool direct_codec_may_contain_enum_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!has_direct_codec_enabled_v<U>) {
    return true;
  } else if constexpr (requires { DirectCodec<U>::may_contain_enum; }) {
    return static_cast<bool>(DirectCodec<U>::may_contain_enum);
  } else {
    return false;
  }
}();

// ---------------------------------------------------------------------------
// NamedTuple Eligibility for Direct Zero-DOM Table Codec
// ---------------------------------------------------------------------------

template <class NT>
struct NamedTupleValueList {
  using type = rfl::internal::MemberTypeList<>;
};

template <class... FieldTypes>
struct NamedTupleValueList<rfl::NamedTuple<FieldTypes...>> {
  using type = rfl::internal::MemberTypeList<
      typename std::remove_cvref_t<FieldTypes>::Type...>;
};

template <class NT>
using named_tuple_value_list_t =
    typename NamedTupleValueList<std::remove_cvref_t<NT>>::type;

template <class T>
inline constexpr bool is_direct_mp_empty_named_tuple_v =
    std::is_same_v<std::remove_cvref_t<T>, rfl::NamedTuple<>>;

template <class T>
inline constexpr bool is_direct_mp_named_tuple_base_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!rfl::internal::is_named_tuple_spec<U>::value ||
                std::is_same_v<U, rfl::NamedTuple<>>) {
    return false;
  } else if constexpr (U::size() == 0U ||
                       U::size() > direct::kMaxStructFields) {
    return false;
  } else {
    using VList = named_tuple_value_list_t<U>;
    using Checks = direct::flat_list_member_checks<VList>;
    constexpr bool kAllMovable =
        []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
          return (true && ... &&
                  std::is_move_constructible_v<std::remove_cvref_t<Fs>>);
        }(VList{});
    return !Checks::has_c_array_or_ref && !Checks::has_const_field &&
           !Checks::has_volatile_field && kAllMovable;
  }
}();

// ---------------------------------------------------------------------------
// Conservative Cycle-Safe Enum Reachability & Processor Canonicalization
// ---------------------------------------------------------------------------

template <class T, int _depth = 0, class... Visited>
consteval bool mp_type_may_contain_enum() noexcept;

template <int _depth, class List, class... Visited>
struct MpListMayContainEnum {
  static constexpr bool value = true;
};

template <int _depth, class... Ts, class... Visited>
struct MpListMayContainEnum<_depth, rfl::internal::MemberTypeList<Ts...>,
                            Visited...> {
  static constexpr bool value =
      (false || ... || mp_type_may_contain_enum<Ts, _depth, Visited...>());
};

template <class T>
inline constexpr bool mp_fast_leaf_no_enum_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_arithmetic_v<U> || std::is_same_v<U, std::string> ||
                std::is_same_v<U, rfl::msgpack::Raw> ||
                std::is_same_v<U, Generic> || direct::is_bytestring_v<U> ||
                direct::is_vectorstring_v<U> || direct::is_filepath_v<U> ||
                rfl::internal::is_literal_v<U>) {
    return true;
  } else if constexpr (direct::is_optional_v<U> || direct::is_omittable_v<U> ||
                       direct::is_present_v<U> || direct::is_wrapper_v<U> ||
                       rfl::internal::is_validator_v<U>) {
    using C = std::remove_cvref_t<direct::single_child_t<U>>;
    return std::is_arithmetic_v<C> || std::is_same_v<C, std::string> ||
           std::is_same_v<C, rfl::msgpack::Raw> || std::is_same_v<C, Generic>;
  } else {
    return false;
  }
}();

template <class T, int _depth, class... Visited>
consteval bool mp_type_may_contain_enum() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (mp_fast_leaf_no_enum_v<U>) {
    return false;
  } else if constexpr (std::is_enum_v<U>) {
    return true;
  } else if constexpr (_depth >= 8) {
    return true;
  } else if constexpr ((std::is_same_v<U, Visited> || ...)) {
    return false;
  } else if constexpr (!requires { sizeof(U); }) {
    return true;
  } else if constexpr (direct::is_skip_v<U>) {
    if constexpr (U::skip_deserialization_ && U::skip_serialization_) {
      return false;
    } else {
      return mp_type_may_contain_enum<typename U::Type, _depth + 1,
                                      Visited...>();
    }
  } else if constexpr (direct::is_direct_empty_struct_v<U> ||
                       is_direct_mp_empty_named_tuple_v<U>) {
    return false;
  } else if constexpr (has_direct_codec_enabled_v<U>) {
    return direct_codec_may_contain_enum_v<U>;
  } else if constexpr (direct::has_effective_read_reflector_v<U> ||
                       direct::has_effective_write_reflector_v<U>) {
    if constexpr (requires { typename Reflector<U>::ReflType; }) {
      return mp_type_may_contain_enum<typename Reflector<U>::ReflType,
                                      _depth + 1, Visited..., U>();
    } else {
      return true;
    }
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
    return mp_type_may_contain_enum<direct::single_child_t<U>, _depth + 1,
                                    Visited...>();
  } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
    return true;
  } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                       direct::is_rfl_tuple_v<U> || direct::is_variant_v<U> ||
                       direct::is_rfl_variant_v<U> ||
                       direct::is_tagged_union_v<U>) {
    return MpListMayContainEnum<_depth + 1, direct::type_pack_t<U>, Visited...,
                                U>::value;
  } else if constexpr (rfl::internal::is_named_tuple_spec<U>::value) {
    return MpListMayContainEnum<_depth + 1, named_tuple_value_list_t<U>,
                                Visited..., U>::value;
  } else if constexpr (direct::is_direct_plain_struct_base_v<U, Processors<>>) {
    using FlatList = direct::flattened_field_type_list_t<U>;
    return MpListMayContainEnum<_depth + 1, FlatList, Visited..., U>::value;
  } else {
    return true;
  }
}

template <class T, int _depth = 0>
consteval bool mp_read_type_is_processor_independent() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (_depth >= 8) {
    return false;
  } else if constexpr (std::is_same_v<U, rfl::msgpack::Raw> ||
                       has_direct_codec_read_v<U>) {
    return true;
  } else if constexpr (Reader::template has_custom_constructor<U> ||
                       direct::has_effective_read_reflector_v<U>) {
    return false;
  } else if constexpr (std::is_same_v<U, Generic> ||
                       rfl::internal::is_basic_type_v<U> ||
                       direct::is_bytestring_v<U> ||
                       direct::is_vectorstring_v<U> ||
                       direct::is_filepath_v<U> ||
                       (rfl::internal::is_literal_v<U> &&
                        !rfl::internal::has_read_reflector<U>)) {
    return true;
  } else if constexpr (direct::is_optional_v<U> || direct::is_omittable_v<U> ||
                       direct::is_present_v<U> || direct::is_unique_ptr_v<U> ||
                       direct::is_shared_ptr_v<U> || direct::is_box_v<U> ||
                       direct::is_ref_v<U> || direct::is_wrapper_v<U> ||
                       rfl::internal::is_validator_v<U> ||
                       direct::direct_std_vector_any<U>::value ||
                       direct::is_direct_seq_container_v<U> ||
                       direct::is_direct_set_container_v<U> ||
                       direct::is_direct_str_map_v<U> ||
                       direct::is_array_v<U> || direct::is_rfl_array_v<U>) {
    return mp_read_type_is_processor_independent<direct::single_child_t<U>,
                                                 _depth + 1>();
  } else {
    return false;
  }
}

template <class T, int _depth = 0>
consteval bool mp_write_type_is_processor_independent() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (_depth >= 8) {
    return false;
  } else if constexpr (std::is_same_v<U, rfl::msgpack::Raw> ||
                       has_direct_codec_write_v<U>) {
    return true;
  } else if constexpr (direct::has_effective_write_reflector_v<U>) {
    return false;
  } else if constexpr (std::is_same_v<U, Generic> ||
                       rfl::internal::is_basic_type_v<U> ||
                       direct::is_bytestring_v<U> ||
                       direct::is_vectorstring_v<U> ||
                       direct::is_filepath_v<U> ||
                       (rfl::internal::is_literal_v<U> &&
                        !rfl::internal::has_write_reflector<U>)) {
    return true;
  } else if constexpr (direct::is_optional_v<U> || direct::is_omittable_v<U> ||
                       direct::is_present_v<U> || direct::is_unique_ptr_v<U> ||
                       direct::is_shared_ptr_v<U> || direct::is_box_v<U> ||
                       direct::is_ref_v<U> || direct::is_wrapper_v<U> ||
                       rfl::internal::is_validator_v<U> ||
                       direct::direct_std_vector_any<U>::value ||
                       direct::is_direct_seq_container_v<U> ||
                       direct::is_direct_set_container_v<U> ||
                       direct::is_direct_str_map_v<U> ||
                       direct::is_array_v<U> || direct::is_rfl_array_v<U>) {
    return mp_write_type_is_processor_independent<direct::single_child_t<U>,
                                                  _depth + 1>();
  } else {
    return false;
  }
}

template <class T>
inline constexpr bool mp_type_may_contain_enum_v =
    mp_type_may_contain_enum<std::remove_cvref_t<T>, 0>();

template <class T, class CanonPs, class NoEnumPs,
          bool _has_enum_proc = !std::is_same_v<CanonPs, NoEnumPs>>
struct direct_mp_enum_canon_processors {
  using type = CanonPs;
};

template <class T, class CanonPs, class NoEnumPs>
struct direct_mp_enum_canon_processors<T, CanonPs, NoEnumPs, true> {
  using type =
      std::conditional_t<mp_type_may_contain_enum_v<T>, CanonPs, NoEnumPs>;
};

template <class T, class ProcessorsType>
struct direct_mp_reader_field_processors_impl {
  static consteval auto compute() noexcept {
    if constexpr (mp_read_type_is_processor_independent<T>()) {
      return std::type_identity<Processors<>>{};
    } else {
      using CanonPs =
          direct::canonical_direct_reader_processors_t<ProcessorsType>;
      using NoEnumPs =
          direct::canonical_direct_reader_processors_no_enum_t<ProcessorsType>;
      return std::type_identity<
          typename direct_mp_enum_canon_processors<T, CanonPs,
                                                   NoEnumPs>::type>{};
    }
  }
  using type = typename decltype(compute())::type;
};

template <class T>
struct direct_mp_reader_field_processors_impl<T, Processors<>> {
  using type = Processors<>;
};

template <class T, class ProcessorsType>
using direct_mp_reader_field_processors_t =
    typename direct_mp_reader_field_processors_impl<T, ProcessorsType>::type;

template <class T, class... Ps>
using direct_mp_reader_processors_t =
    direct_mp_reader_field_processors_t<T, Processors<Ps...>>;

template <class T, class ProcessorsType>
struct direct_mp_writer_field_processors_impl {
  static consteval auto compute() noexcept {
    if constexpr (mp_write_type_is_processor_independent<T>()) {
      return std::type_identity<Processors<>>{};
    } else {
      using CanonPs =
          direct::canonical_direct_writer_processors_t<ProcessorsType>;
      using NoEnumPs =
          direct::canonical_direct_writer_processors_no_enum_t<ProcessorsType>;
      return std::type_identity<
          typename direct_mp_enum_canon_processors<T, CanonPs,
                                                   NoEnumPs>::type>{};
    }
  }
  using type = typename decltype(compute())::type;
};

template <class T>
struct direct_mp_writer_field_processors_impl<T, Processors<>> {
  using type = Processors<>;
};

template <class T, class ProcessorsType>
using direct_mp_writer_field_processors_t =
    typename direct_mp_writer_field_processors_impl<T, ProcessorsType>::type;

template <class T, class... Ps>
using direct_mp_writer_processors_t =
    direct_mp_writer_field_processors_t<T, Processors<Ps...>>;

}  // namespace rfl::msgpack::native::internal

#endif
