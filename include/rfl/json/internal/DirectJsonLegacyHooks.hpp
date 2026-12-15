#ifndef RFL_JSON_INTERNAL_DIRECTJSONLEGACYHOOKS_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONLEGACYHOOKS_HPP_

#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

#include "../../Generic.hpp"
#include "../../Processors.hpp"
#include "../../Result.hpp"
#include "../../internal/bind_to_tuple.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_basic_type.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_named_tuple.hpp"
#include "../../internal/is_validator.hpp"
#include "../../parsing/Parser_base.hpp"
#include "../../parsing/Parser_default.hpp"
#include "../Reader.hpp"
#include "../Writer.hpp"

namespace rfl::json::internal {

namespace direct = rfl::internal::direct;

template <class T>
struct legacy_result_elem {
  using type = void;
};
template <class T>
struct legacy_result_elem<Result<T>> {
  using type = T;
};
template <class T>
using legacy_result_elem_t =
    typename legacy_result_elem<std::remove_cvref_t<T>>::type;

template <class T, class ProcessorsType>
inline constexpr bool has_primary_json_parser_v = requires {
  typename parsing::Parser<Reader, Writer, std::remove_cvref_t<T>,
                           ProcessorsType>::rfl_is_primary_parser_t_;
};

// Detects user-declared destructors on aggregates / ReflectionType wrappers
// via special-member suppression rules (`~T()` suppresses implicit move ops
// and marks `U` non-trivially destructible even when all members are trivial).
template <class U, class MemberList, bool _is_aggregate = false>
consteval bool direct_type_has_user_dtor_impl() noexcept {
  return []<class... Fs>(rfl::internal::MemberTypeList<Fs...>) consteval {
    constexpr bool all_triv_dtor =
        (true && ... &&
         std::is_trivially_destructible_v<std::remove_cvref_t<Fs>>);
    constexpr bool all_nt_move_ctor =
        (true && ... &&
         std::is_nothrow_move_constructible_v<std::remove_reference_t<Fs>>);
    constexpr bool all_nt_move_assign =
        (true && ... &&
         std::is_nothrow_move_assignable_v<std::remove_reference_t<Fs>>);
    constexpr bool all_nt_copy_ctor =
        (true && ... &&
         std::is_nothrow_copy_constructible_v<std::remove_reference_t<Fs>>);
    constexpr bool all_copy_ctor =
        (true && ... &&
         std::is_copy_constructible_v<std::remove_reference_t<Fs>>);
    return (all_triv_dtor && !std::is_trivially_destructible_v<U>) ||
           (all_nt_move_ctor && !std::is_nothrow_move_constructible_v<U>) ||
           (all_nt_move_assign && !std::is_nothrow_move_assignable_v<U>) ||
           (!all_triv_dtor && !all_nt_move_ctor && !all_nt_move_assign) ||
           (!std::is_trivially_destructible_v<U> &&
            (_is_aggregate ? all_nt_copy_ctor
                           : std::is_nothrow_copy_constructible_v<U>)) ||
           (!_is_aggregate && !std::is_trivially_destructible_v<U> &&
            all_copy_ctor && !std::is_copy_constructible_v<U>);
  }(MemberList{});
}

// ---------------------------------------------------------------------------
// Cycle-safe legacy DOM Parser / side-effect hook detection
// ---------------------------------------------------------------------------

template <bool _check_read_hooks, class T, class ProcessorsType,
          class... Visited>
consteval bool direct_graph_has_hook_impl() noexcept;

template <bool _check_read_hooks, class Pack, class ProcessorsType,
          class... Visited>
consteval bool direct_pack_has_hook_v() noexcept {
  return []<class... Ts>(rfl::internal::MemberTypeList<Ts...>) consteval {
    return (false || ... ||
            direct_graph_has_hook_impl<_check_read_hooks, Ts, ProcessorsType,
                                       Visited...>());
  }(direct::type_pack_t<Pack>{});
}

template <bool _check_read_hooks, class T, class ProcessorsType,
          class... Visited>
consteval bool direct_graph_has_hook_impl() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr ((std::is_same_v<U, Visited> || ...)) {
    return false;
  } else if constexpr (!has_primary_json_parser_v<U, ProcessorsType>) {
    return true;
  } else if constexpr (_check_read_hooks &&
                       Reader::template has_custom_constructor<U>) {
    return true;
  } else if constexpr (_check_read_hooks &&
                       direct::has_effective_read_reflector_v<U>) {
    using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
    if constexpr (direct_type_has_user_dtor_impl<
                      U, rfl::internal::MemberTypeList<ReflT>, false>()) {
      return true;
    } else {
      return direct_graph_has_hook_impl<_check_read_hooks, ReflT,
                                        ProcessorsType, Visited..., U>();
    }
  } else if constexpr (!_check_read_hooks &&
                       direct::has_effective_write_reflector_v<U>) {
    if constexpr (requires { typename Reflector<U>::ReflType; }) {
      using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
      return direct_graph_has_hook_impl<_check_read_hooks, ReflT,
                                        ProcessorsType, Visited..., U>();
    } else {
      using ReflT = std::remove_cvref_t<decltype(Reflector<U>::from(
          std::declval<const U&>()))>;
      return direct_graph_has_hook_impl<_check_read_hooks, ReflT,
                                        ProcessorsType, Visited..., U>();
    }
  } else if constexpr (rfl::internal::is_basic_type_v<U> ||
                       direct::is_bytestring_v<U> ||
                       direct::is_vectorstring_v<U> ||
                       rfl::internal::enums::is_non_byte_enum<U>) {
    return false;
  } else if constexpr (std::is_same_v<U, Generic>) {
    return direct_pack_has_hook_v<
        _check_read_hooks,
        rfl::internal::MemberTypeList<bool, std::int64_t, double, std::string,
                                      Generic::Object, Generic::Array>,
        ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_duration_v<U>) {
    return direct_pack_has_hook_v<
        _check_read_hooks,
        rfl::internal::MemberTypeList<typename U::rep, std::int64_t,
                                      std::string>,
        ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_time_point_v<U> ||
                       direct::is_string_view_v<U> || direct::is_wstring_v<U> ||
                       direct::is_filepath_v<U>) {
    return direct_graph_has_hook_impl<_check_read_hooks, std::string,
                                      ProcessorsType, Visited..., U>() ||
           (!std::is_same_v<ProcessorsType, Processors<>> &&
            direct_graph_has_hook_impl<_check_read_hooks, std::string,
                                       Processors<>, Visited..., U>());
  } else if constexpr (rfl::internal::is_literal_v<U>) {
    return direct_graph_has_hook_impl<_check_read_hooks, std::string,
                                      ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_atomic_flag_v<U>) {
    return direct_graph_has_hook_impl<_check_read_hooks, bool, ProcessorsType,
                                      Visited..., U>() ||
           (!std::is_same_v<ProcessorsType, Processors<>> &&
            direct_graph_has_hook_impl<_check_read_hooks, bool, Processors<>,
                                       Visited..., U>());
  } else if constexpr (direct::is_result_v<U>) {
    return direct_graph_has_hook_impl<_check_read_hooks,
                                      legacy_result_elem_t<U>, ProcessorsType,
                                      Visited..., U>() ||
           direct_graph_has_hook_impl<_check_read_hooks, std::string,
                                      ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_expected_v<U>) {
    return direct_graph_has_hook_impl<_check_read_hooks, typename U::value_type,
                                      ProcessorsType, Visited..., U>() ||
           direct_graph_has_hook_impl<_check_read_hooks, typename U::error_type,
                                      ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_tagged_union_v<U>) {
    return direct_pack_has_hook_v<_check_read_hooks, U, ProcessorsType,
                                  Visited..., U>() ||
           direct_graph_has_hook_impl<_check_read_hooks, std::string,
                                      ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                       direct::is_rfl_tuple_v<U> || direct::is_variant_v<U> ||
                       direct::is_rfl_variant_v<U>) {
    return direct_pack_has_hook_v<_check_read_hooks, U, ProcessorsType,
                                  Visited..., U>();
  } else if constexpr (rfl::internal::is_named_tuple_v<U>) {
    return direct_pack_has_hook_v<_check_read_hooks, typename U::Fields,
                                  ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_skip_v<U>) {
    if constexpr ((_check_read_hooks && U::skip_deserialization_) ||
                  (!_check_read_hooks && U::skip_serialization_)) {
      return false;
    } else {
      return direct_graph_has_hook_impl<_check_read_hooks, typename U::Type,
                                        ProcessorsType, Visited..., U>();
    }
  } else if constexpr (!std::is_void_v<direct::single_child_t<U>>) {
    return direct_graph_has_hook_impl<_check_read_hooks,
                                      direct::single_child_t<U>, ProcessorsType,
                                      Visited..., U>();
  } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
    using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
    if constexpr (_check_read_hooks &&
                  direct_type_has_user_dtor_impl<
                      U, rfl::internal::MemberTypeList<ReflT>, false>()) {
      return true;
    } else {
      return direct_graph_has_hook_impl<_check_read_hooks, ReflT,
                                        ProcessorsType, Visited..., U>();
    }
  } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                       !std::is_union_v<U>) {
    if constexpr (direct::is_zero_field_aggregate_v<U>) {
      return _check_read_hooks && !std::is_trivially_destructible_v<U>;
    } else {
      using Members = rfl::internal::member_type_list_t<U>;
      if constexpr (_check_read_hooks &&
                    direct_type_has_user_dtor_impl<U, Members, true>()) {
        return true;
      } else {
        return direct_pack_has_hook_v<_check_read_hooks, Members,
                                      ProcessorsType, Visited..., U>();
      }
    }
  } else if constexpr (std::is_class_v<U> && !std::is_union_v<U>) {
    return true;
  } else {
    return false;
  }
}

template <class T, class ProcessorsType>
inline constexpr bool has_custom_json_parser_v =
    direct_graph_has_hook_impl<false, T, ProcessorsType>();

template <class T, class ProcessorsType>
inline constexpr bool direct_read_has_side_effect_hooks_v =
    direct_graph_has_hook_impl<true, T, ProcessorsType>();

// ---------------------------------------------------------------------------
// Recursive move-observation detector for exact vector pre-reserve parity
// ---------------------------------------------------------------------------

template <class T, class ProcessorsType>
consteval bool direct_may_observe_moves_v() noexcept;

template <class Pack, class ProcessorsType>
consteval bool direct_pack_may_observe_moves_v() noexcept {
  return []<class... Ts>(rfl::internal::MemberTypeList<Ts...>) consteval {
    return (false || ... || direct_may_observe_moves_v<Ts, ProcessorsType>());
  }(direct::type_pack_t<Pack>{});
}

template <class T, class ProcessorsType>
consteval bool direct_may_observe_moves_v() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_trivially_move_constructible_v<U> ||
                rfl::internal::is_basic_type_v<U> ||
                std::is_same_v<U, Generic> ||
                rfl::internal::enums::is_non_byte_enum<U> ||
                rfl::internal::is_literal_v<U> || direct::is_filepath_v<U> ||
                direct::is_direct_any_container_v<U> ||
                rfl::internal::is_extra_fields_v<U> ||
                direct::is_unique_ptr_v<U> || direct::is_shared_ptr_v<U> ||
                direct::is_box_v<U> || direct::is_ref_v<U>) {
    return false;
  } else if constexpr (direct::is_skip_v<U>) {
    if constexpr (U::skip_deserialization_) {
      return false;
    } else {
      return direct_may_observe_moves_v<typename U::Type, ProcessorsType>();
    }
  } else if constexpr (direct::is_optional_v<U> || direct::is_wrapper_v<U> ||
                       rfl::internal::is_validator_v<U> ||
                       direct::is_array_v<U> || direct::is_rfl_array_v<U>) {
    return direct_may_observe_moves_v<direct::single_child_t<U>,
                                      ProcessorsType>();
  } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                       direct::is_rfl_tuple_v<U> || direct::is_variant_v<U> ||
                       direct::is_rfl_variant_v<U> ||
                       direct::is_tagged_union_v<U>) {
    return direct_pack_may_observe_moves_v<U, ProcessorsType>();
  } else if constexpr (direct::is_direct_struct_base_v<U, ProcessorsType> &&
                       !Reader::template has_custom_constructor<U>) {
    return direct_pack_may_observe_moves_v<
        direct::flattened_field_type_list_t<U>, ProcessorsType>();
  } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                       !std::is_union_v<U>) {
    if constexpr (direct::is_zero_field_aggregate_v<U>) {
      return false;
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
      return (sizeof(U) == sizeof(ReflT) && requires {
        U{std::declval<ReflT>()};
      }) ? direct_may_observe_moves_v<ReflT, ProcessorsType>() : true;
    } else if constexpr (direct::has_effective_read_reflector_v<U>) {
      using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
      return (sizeof(U) == sizeof(ReflT) && requires {
        U{std::declval<ReflT>()};
      }) ? direct_may_observe_moves_v<ReflT, ProcessorsType>() : true;
    } else {
      return true;
    }
  } else {
    return true;
  }
}

template <class Tag>
struct DirectJsonLegacyHooks;

template <>
struct DirectJsonLegacyHooks<void> {
  template <class T, class ProcessorsType>
  static constexpr bool has_write_hook_v =
      has_custom_json_parser_v<T, ProcessorsType>;
  template <class T, class ProcessorsType>
  static constexpr bool has_read_hook_v =
      direct_read_has_side_effect_hooks_v<T, ProcessorsType>;
  template <class T, class ProcessorsType>
  static constexpr bool may_observe_moves_v =
      direct_may_observe_moves_v<T, ProcessorsType>();
};

}  // namespace rfl::json::internal

#endif
