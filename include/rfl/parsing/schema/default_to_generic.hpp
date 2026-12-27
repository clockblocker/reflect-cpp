#ifndef RFL_PARSING_SCHEMA_DEFAULT_TO_GENERIC_HPP_
#define RFL_PARSING_SCHEMA_DEFAULT_TO_GENERIC_HPP_

#include <atomic>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../../Box.hpp"
#include "../../Bytestring.hpp"
#include "../../Field.hpp"
#include "../../Generic.hpp"
#include "../../Literal.hpp"
#include "../../NamedTuple.hpp"
#include "../../Ref.hpp"
#include "../../Rename.hpp"
#include "../../SchemaOverride.hpp"
#include "../../TaggedUnion.hpp"
#include "../../Tuple.hpp"
#include "../../Variant.hpp"
#include "../../Vectorstring.hpp"
#include "../../always_false.hpp"
#include "../../enums.hpp"
#include "../../internal/Array.hpp"
#include "../../internal/add_tags_to_variants_v.hpp"
#include "../../internal/all_fields.hpp"
#include "../../internal/base64.hpp"
#include "../../internal/bitset.hpp"
#include "../../internal/durations_as_count_v.hpp"
#include "../../internal/emit_record.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/has_fields.hpp"
#include "../../internal/has_reflection_method_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_basic_type.hpp"
#include "../../internal/is_bitset.hpp"
#include "../../internal/is_default_val_v.hpp"
#include "../../internal/is_field.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_named_tuple.hpp"
#include "../../internal/make_tag.hpp"
#include "../../internal/no_field_names_v.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/strings/utf8_conversions.hpp"
#include "../../internal/to_ptr_named_tuple.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../../internal/unwrap_field.hpp"
#include "../../internal/wire_traits.hpp"
#include "../../make_named_tuple.hpp"
#include "../../named_tuple_t.hpp"
#include "../../num_fields.hpp"
#include "../../wire.hpp"
#include "../StringMapKey.hpp"
#include "../TaggedUnionWrapper.hpp"
#include "../VariantAlternativeWrapper.hpp"
#include "../detail/duration_repr.hpp"
#include "../detail/map_key_format.hpp"
#include "../detail/time_point_format.hpp"
#include "../detail/treat_as_map.hpp"
#include "../is_map_like_not_multimap.hpp"
#include "../is_string_map.hpp"
#include "../is_vector_like.hpp"
#include "Policy.hpp"
#include "../ParserExpected.hpp"
#include "../ParserResult.hpp"

namespace rfl::parsing::schema::detail {

using rfl::internal::wire_traits::is_atomic_flag_v;
using rfl::internal::wire_traits::is_atomic_v;
using rfl::internal::wire_traits::is_box_t;
using rfl::internal::wire_traits::is_box_v;
using rfl::internal::wire_traits::is_bytestring_v;
using rfl::internal::wire_traits::is_c_array_v;
using rfl::internal::wire_traits::is_duration_v;
using rfl::internal::wire_traits::is_filepath_v;
using rfl::internal::wire_traits::is_optional_v;
using rfl::internal::wire_traits::is_pair_v;
using rfl::internal::wire_traits::is_ref_t;
using rfl::internal::wire_traits::is_ref_v;
using rfl::internal::wire_traits::is_reference_wrapper_v;
using rfl::internal::wire_traits::is_rfl_array_v;
using rfl::internal::wire_traits::is_rfl_tuple_v;
using rfl::internal::wire_traits::is_rfl_variant_v;
using rfl::internal::wire_traits::is_shared_ptr_v;
using rfl::internal::wire_traits::is_skip_wrapper_v;
using rfl::internal::wire_traits::is_span_t;
using rfl::internal::wire_traits::is_span_v;
using rfl::internal::wire_traits::is_std_array_t;
using rfl::internal::wire_traits::is_std_array_v;
using rfl::internal::wire_traits::is_std_tuple_v;
using rfl::internal::wire_traits::is_std_variant_v;
using rfl::internal::wire_traits::is_string_view_v;
using rfl::internal::wire_traits::is_tagged_union_v;
using rfl::internal::wire_traits::is_time_point_v;
using rfl::internal::wire_traits::is_unique_ptr_v;
using rfl::internal::wire_traits::is_vectorstring_v;
using rfl::internal::wire_traits::is_wstring_v;
using rfl::parsing::detail::treat_as_map;

template <class T>
inline constexpr bool has_schema_override_default_v =
    SchemaOverride<std::remove_cvref_t<T>>::enabled &&
    requires(const std::remove_cvref_t<T>& _val) {
      {
        SchemaOverride<std::remove_cvref_t<T>>::to_default_generic(_val)
      } -> std::convertible_to<Generic>;
    };

template <class T>
concept IsReflectionTypeWrapper =
    internal::has_reflection_type_v<T> &&
    !internal::has_reflection_method_v<T> && std::is_aggregate_v<T> &&
    num_fields<T> == 1;

template <class T>
concept CanWriteGeneric =
    (!internal::has_read_reflector<std::remove_cvref_t<T>> ||
     internal::has_write_reflector<std::remove_cvref_t<T>>) &&
    (internal::has_write_reflector<std::remove_cvref_t<T>> ||
     !internal::has_reflection_type_v<std::remove_cvref_t<T>> ||
     internal::has_reflection_method_v<std::remove_cvref_t<T>> ||
     IsReflectionTypeWrapper<std::remove_cvref_t<T>>);

using rfl::internal::is_direct_presence_wrapper;

/// Unified cycle-safe recursive predicate deciding whether a `DefaultVal<T>`
/// default value can be faithfully materialized via `default_to_generic`
/// without leaking raw representations behind custom parsers, `SchemaOverride`,
/// or read-only reflectors at any nesting level (SIMP-82 / CP43-4).
template <class T, class ProcessorsType, class Hook, class... Seen>
consteval bool can_emit_default_node() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr ((std::is_same_v<U, Seen> || ...)) {
    return true;
  } else if constexpr (SchemaOverride<U>::enabled) {
    return has_schema_override_default_v<U>;
  } else if constexpr (Hook::template is_custom<U, ProcessorsType>()) {
    return false;
  } else if constexpr (std::is_pointer_v<U>) {
    // Check raw pointers before pointer-stripping wrapper traits (`is_field_v`,
    // `is_value_wrapper_v`, `is_literal_v`, etc.) so `DefaultVal<Field<...>*>`
    // / `Description<...>*` / `Deprecated<...>*` never access `U::Type` on a
    // raw pointer (SIMP-107).
    return can_emit_default_node<std::remove_pointer_t<U>, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_direct_presence_wrapper<U>() &&
                       (internal::UnwrapField<U>::presence ==
                            internal::PresenceMode::omittable ||
                        internal::UnwrapField<U>::presence ==
                            internal::PresenceMode::present) &&
                       requires { typename U::Type; }) {
    return can_emit_default_node<typename U::Type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (internal::is_field_v<U>) {
    return can_emit_default_node<typename U::Type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_skip_wrapper_v<U> &&
                       !internal::has_read_reflector<U> &&
                       !internal::has_write_reflector<U>) {
    if constexpr (U::skip_serialization_) {
      return true;
    } else {
      return can_emit_default_node<typename U::Type, ProcessorsType, Hook,
                                   Seen..., U>();
    }
  } else if constexpr ((internal::is_direct_default_val_v<U> ||
                        internal::is_commented_wrapper_v<U> ||
                        internal::is_value_wrapper_v<U>) &&
                       !internal::has_read_reflector<U> &&
                       !internal::has_write_reflector<U>) {
    return can_emit_default_node<typename U::Type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (!CanWriteGeneric<U>) {
    return false;
  } else if constexpr (internal::is_basic_type_v<U> || is_bytestring_v<U> ||
                       is_vectorstring_v<U> || internal::is_literal_v<U> ||
                       internal::is_bitset_v<U> ||
                       std::is_same_v<U, std::filesystem::path> ||
                       std::is_same_v<U, std::wstring> ||
                       std::is_same_v<U, std::string_view> ||
                       std::is_same_v<U, std::atomic_flag> ||
                       std::is_same_v<U, Generic> || is_duration_v<U> ||
                       is_time_point_v<U>) {
    return true;
  } else if constexpr (internal::enums::is_non_byte_enum<U>) {
    if constexpr (internal::has_write_reflector<U>) {
      return can_emit_default_node<typename Reflector<U>::ReflType,
                                   ProcessorsType, Hook, Seen..., U>();
    } else {
      return true;
    }
  } else if constexpr (is_optional_v<U>) {
    return can_emit_default_node<typename U::value_type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_shared_ptr_v<U> || is_unique_ptr_v<U>) {
    return can_emit_default_node<typename U::element_type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_box_v<U>) {
    return can_emit_default_node<typename is_box_t<U>::element_type,
                                 ProcessorsType, Hook, Seen..., U>();
  } else if constexpr (is_ref_v<U>) {
    return can_emit_default_node<typename is_ref_t<U>::element_type,
                                 ProcessorsType, Hook, Seen..., U>();
  } else if constexpr (is_reference_wrapper_v<U>) {
    return can_emit_default_node<typename U::type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_atomic_v<U>) {
    return can_emit_default_node<typename U::value_type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_span_v<U>) {
    return can_emit_default_node<typename U::element_type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_std_array_v<U>) {
    return can_emit_default_node<typename is_std_array_t<U>::element_type,
                                 ProcessorsType, Hook, Seen..., U>();
  } else if constexpr (is_rfl_array_v<U>) {
    return can_emit_default_node<typename U::StdArrayType, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (std::is_array_v<U> && std::extent_v<U> > 0) {
    return can_emit_default_node<std::remove_extent_t<U>, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_string_map_v<U> ||
                       is_map_like_not_multimap<U>::value) {
    return can_emit_default_node<typename U::value_type::first_type,
                                 ProcessorsType, Hook, Seen..., U>() &&
           can_emit_default_node<typename U::value_type::second_type,
                                 ProcessorsType, Hook, Seen..., U>();
  } else if constexpr (is_vector_like_v<U>) {
    return can_emit_default_node<typename U::value_type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_pair_v<U>) {
    return can_emit_default_node<typename U::first_type, ProcessorsType, Hook,
                                 Seen..., U>() &&
           can_emit_default_node<typename U::second_type, ProcessorsType, Hook,
                                 Seen..., U>();
  } else if constexpr (is_std_tuple_v<U>) {
    return []<class... Ts>(std::type_identity<std::tuple<Ts...>>) consteval {
      return (can_emit_default_node<Ts, ProcessorsType, Hook, Seen..., U>() &&
              ...);
    }(std::type_identity<U>{});
  } else if constexpr (is_rfl_tuple_v<U>) {
    return []<class... Ts>(std::type_identity<Tuple<Ts...>>) consteval {
      return (can_emit_default_node<Ts, ProcessorsType, Hook, Seen..., U>() &&
              ...);
    }(std::type_identity<U>{});
  } else if constexpr (is_std_variant_v<U>) {
    return []<class... Ts>(std::type_identity<std::variant<Ts...>>) consteval {
      return (can_emit_default_node<Ts, ProcessorsType, Hook, Seen..., U>() &&
              ...);
    }(std::type_identity<U>{});
  } else if constexpr (is_rfl_variant_v<U>) {
    return []<class... Ts>(std::type_identity<Variant<Ts...>>) consteval {
      return (can_emit_default_node<Ts, ProcessorsType, Hook, Seen..., U>() &&
              ...);
    }(std::type_identity<U>{});
  } else if constexpr (is_tagged_union_v<U>) {
    return []<internal::StringLiteral Disc, class... Ts>(
               std::type_identity<TaggedUnion<Disc, Ts...>>) consteval {
      return (can_emit_default_node<Ts, ProcessorsType, Hook, Seen..., U>() &&
              ...);
    }(std::type_identity<U>{});
  } else if constexpr (is_result_v<U>) {
    return can_emit_default_node<std::remove_cvref_t<typename U::value_type>,
                                 ProcessorsType, Hook, Seen..., U>();
#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
  } else if constexpr (is_expected_v<U>) {
    return can_emit_default_node<std::remove_cvref_t<typename U::value_type>,
                                 ProcessorsType, Hook, Seen..., U>() &&
           can_emit_default_node<std::remove_cvref_t<typename U::error_type>,
                                 ProcessorsType, Hook, Seen..., U>();
#endif
  } else if constexpr (internal::has_write_reflector<U>) {
    return can_emit_default_node<typename Reflector<U>::ReflType,
                                 ProcessorsType, Hook, Seen..., U>();
  } else if constexpr (internal::has_reflection_type_v<U>) {
    return can_emit_default_node<typename U::ReflectionType, ProcessorsType,
                                 Hook, Seen..., U>();
  } else if constexpr (internal::HasReadonlyNamedTuple<U>) {
    return can_emit_default_node<internal::readonly_named_tuple_t<U>,
                                 ProcessorsType, Hook, Seen..., U>();
  } else if constexpr (internal::is_named_tuple_v<U>) {
    return []<class... Fs>(std::type_identity<NamedTuple<Fs...>>) consteval {
      return (can_emit_default_node<typename Fs::Type, ProcessorsType, Hook,
                                    Seen..., U>() &&
              ...);
    }(std::type_identity<U>{});
  } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U>) {
    return can_emit_default_node<named_tuple_t<U>, ProcessorsType, Hook,
                                 Seen..., U>();
  } else {
    return true;
  }
}

template <class T, class ProcessorsType, class Hook>
consteval bool can_emit_default() noexcept {
  using U = std::remove_cvref_t<T>;
  // Check non-pointer-stripping `is_default_val<U>` so true raw-pointer fields
  // (`DefaultVal<int>*` under AllowRawPtrs) never enter `get_default_val`,
  // while `DefaultVal<Ptr*>` still has `is_default_val<U>::value == true`
  // (SIMP-115).
  if constexpr (!internal::is_default_val<U>::value) {
    return false;
  } else if constexpr (SchemaOverride<U>::enabled) {
    return has_schema_override_default_v<U>;
  } else if constexpr (Hook::template is_custom<U, ProcessorsType>() ||
                       internal::has_read_reflector<U> ||
                       internal::has_write_reflector<U>) {
    return false;
  } else if constexpr (internal::is_direct_default_val_v<U>) {
    return can_emit_default_node<typename U::Type, ProcessorsType, Hook>();
  } else if constexpr (is_direct_presence_wrapper<U>() &&
                       internal::UnwrapField<U>::presence ==
                           internal::PresenceMode::present &&
                       requires(const U& _u) { _u.value(); } &&
                       requires { typename U::Type; }) {
    return can_emit_default<typename U::Type, ProcessorsType, Hook>();
  } else if constexpr (is_skip_wrapper_v<U> ||
                       internal::is_commented_wrapper_v<U> ||
                       internal::is_value_wrapper_v<U>) {
    return can_emit_default<typename U::Type, ProcessorsType, Hook>();
  } else {
    return false;
  }
}

// ---------------------------------------------------------------------------
// GenericSink: binds ONE shared `internal::emit_record_fields` engine +
// shared leaf formatters (`duration_to_rtype`, `format_time_point_iso8601`,
// `with_numeric_key_view`) to `rfl::Generic`.
// ---------------------------------------------------------------------------

template <class ProcessorsType, Policy Pol = kDefaultPolicy>
struct GenericEmitter {
  static constexpr bool kNoFieldNames =
      !Pol.force_field_names && internal::no_field_names_v<ProcessorsType>;
  static constexpr bool kAllRequired =
      Pol.all_required || internal::no_optionals_v<ProcessorsType>;
  static constexpr bool kIgnoreEmpty = Pol.ignore_empty_containers;
  static constexpr bool kIsSchemaful = Pol.schemaful;

  struct ObjectSink {
    struct StaticParent {
      std::string_view name;
      Generic::Object* obj;
    };
    struct ArrayParent {
      Generic::Array* arr;
    };

    template <class U>
    static consteval bool is_custom_writer() noexcept {
      return has_schema_override_default_v<U>;
    }

    template <internal::StringLiteral Name>
    auto make_static_parent(Generic::Object* obj) const noexcept {
      return StaticParent{Name.string_view(), obj};
    }

    template <internal::StringLiteral Name>
    auto make_static_parent(Generic::Array* arr) const noexcept {
      return ArrayParent{arr};
    }

    template <class Parent>
    const Parent& as_attribute(const Parent& p) const noexcept {
      return p;
    }

    template <class LeafT>
    void write_leaf(const LeafT& leaf, const StaticParent& parent,
                    const std::string*) const {
      parent.obj->insert(std::string(parent.name), convert(leaf));
    }

    template <class LeafT>
    void write_leaf(const LeafT& leaf, const ArrayParent& parent,
                    const std::string*) const {
      parent.arr->emplace_back(convert(leaf));
    }

    void write_null(const StaticParent& parent, const std::string*) const {
      parent.obj->insert(std::string(parent.name), Generic());
    }

    void write_null(const ArrayParent& parent, const std::string*) const {
      parent.arr->emplace_back(Generic());
    }

    template <class V>
    void write_extra(const std::string& k, const V& v,
                     Generic::Object* obj) const {
      obj->insert(k, convert(v));
    }
  };

  template <class T>
  static Generic convert(const T& _val) {
    using U = std::remove_cvref_t<T>;

    if constexpr (has_schema_override_default_v<U>) {
      return SchemaOverride<U>::to_default_generic(_val);

    } else if constexpr (internal::is_basic_type_v<U>) {
      if constexpr (std::is_same_v<U, bool>) {
        return Generic(_val);
      } else if constexpr (std::is_same_v<U, std::string>) {
        return Generic(_val);
      } else if constexpr (std::is_floating_point_v<U>) {
        return Generic(static_cast<double>(_val));
      } else if constexpr (std::is_unsigned_v<U>) {
        const auto u = static_cast<std::uint64_t>(_val);
        if constexpr (sizeof(U) >= sizeof(std::int64_t)) {
          if (u > static_cast<std::uint64_t>(
                      (std::numeric_limits<std::int64_t>::max)())) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
            throw std::overflow_error(
                "Unsigned default value exceeds rfl::Generic int64_t range.");
#else
            std::abort();
#endif
          }
        }
        return Generic(static_cast<std::int64_t>(u));
      } else {
        return Generic(static_cast<std::int64_t>(_val));
      }

    } else if constexpr (is_bytestring_v<U>) {
      return Generic(internal::encode_base64(_val));

    } else if constexpr (is_vectorstring_v<U>) {
      return Generic(std::string(_val.data(), _val.size()));

    } else if constexpr (is_string_map_v<U>) {
      Generic::Object obj;
      for (const auto& [k, v] : _val) {
        obj.insert(k, convert(v));
      }
      return Generic(std::move(obj));

    } else if constexpr (is_vector_like_v<U>) {
      if constexpr (treat_as_map<U, ProcessorsType>()) {
        Generic::Object obj;
        for (const auto& [k, v] : _val) {
          obj.insert(key_to_string(k), convert(v));
        }
        return Generic(std::move(obj));
      } else {
        Generic::Array arr;
        if constexpr (requires { _val.size(); }) {
          arr.reserve(_val.size());
        }
        for (const auto& elem : _val) {
          arr.emplace_back(convert(elem));
        }
        return Generic(std::move(arr));
      }

    } else if constexpr (is_shared_ptr_v<U> || is_unique_ptr_v<U>) {
      return _val ? convert(*_val) : Generic();

    } else if constexpr (is_optional_v<U>) {
      return _val ? convert(*_val) : Generic();

    } else if constexpr (is_direct_presence_wrapper<U>() &&
                         internal::UnwrapField<U>::presence ==
                             internal::PresenceMode::omittable) {
      return _val.has_value() ? convert(*_val) : Generic();

    } else if constexpr (is_direct_presence_wrapper<U>() &&
                         internal::UnwrapField<U>::presence ==
                             internal::PresenceMode::present) {
      return convert(_val.value());

    } else if constexpr (is_box_v<U> || is_ref_v<U>) {
      return convert(*_val);

    } else if constexpr (is_result_v<U>) {
      if (_val.has_value()) {
        return convert(*_val);
      }
      using ErrorNT = NamedTuple<Field<"error", std::string>>;
      return convert(ErrorNT(make_field<"error">(_val.error().what())));
#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L && \
    __has_include(<expected>)
    } else if constexpr (is_expected_v<U>) {
      using ValueType = typename U::value_type;
      using ErrorNT = NamedTuple<Field<"error", typename U::error_type>>;
      using VariantType = rfl::Variant<ValueType, ErrorNT>;
      if (_val.has_value()) {
        return convert_variant_alt<VariantType>(*_val);
      }
      return convert_variant_alt<VariantType>(
          ErrorNT(make_field<"error">(_val.error())));
#endif

    } else if constexpr (is_std_variant_v<U>) {
      return std::visit(
          [&](const auto& alt) -> Generic { return convert_variant_alt<U>(alt); },
          _val);

    } else if constexpr (is_rfl_variant_v<U>) {
      return _val.visit(
          [&](const auto& alt) -> Generic { return convert_variant_alt<U>(alt); });

    } else if constexpr (is_tagged_union_v<U>) {
      return _val.variant().visit([&](const auto& alt) -> Generic {
        return convert_tagged_alt<U::discriminator_>(alt);
      });

    } else if constexpr (is_duration_v<U>) {
      if constexpr (internal::durations_as_count_v<ProcessorsType>) {
        return convert(_val.count());
      } else {
        return convert(parsing::detail::duration_to_rtype(_val));
      }

    } else if constexpr (is_filepath_v<U>) {
      const auto u8 = _val.u8string();
      return Generic(
          std::string(reinterpret_cast<const char*>(u8.data()), u8.size()));

    } else if constexpr (is_skip_wrapper_v<U> &&
                         !internal::has_write_reflector<U>) {
      if constexpr (U::skip_serialization_) {
        return Generic();
      } else {
        return convert(_val.value());
      }

    } else if constexpr (is_span_v<U>) {
      using Elem = std::remove_cvref_t<typename is_span_t<U>::element_type>;
      if constexpr (std::is_same_v<Elem, std::byte>) {
        return Generic(
            internal::encode_base64(Bytestring(_val.begin(), _val.end())));
      } else if constexpr (std::is_same_v<Elem, char>) {
        return Generic(std::string(_val.data(), _val.size()));
      } else {
        Generic::Array arr;
        arr.reserve(_val.size());
        for (const auto& elem : _val) {
          arr.emplace_back(convert(elem));
        }
        return Generic(std::move(arr));
      }

    } else if constexpr (is_time_point_v<U>) {
      return Generic(parsing::detail::format_time_point_iso8601(_val));

    } else if constexpr (internal::is_value_wrapper_v<U> &&
                         !internal::has_write_reflector<U>) {
      return convert(_val.value());

    } else if constexpr (is_reference_wrapper_v<U>) {
      return convert(_val.get());

    } else if constexpr (is_std_array_v<U> || is_c_array_v<U>) {
      Generic::Array arr;
      arr.reserve(std::size(_val));
      for (const auto& elem : _val) {
        arr.emplace_back(convert(elem));
      }
      return Generic(std::move(arr));

    } else if constexpr (is_rfl_array_v<U>) {
      return convert(_val.arr_);

    } else if constexpr (is_std_tuple_v<U>) {
      return std::apply(
          [](const auto&... elems) {
            Generic::Array arr;
            arr.reserve(sizeof...(elems));
            (arr.emplace_back(convert(elems)), ...);
            return Generic(std::move(arr));
          },
          _val);

    } else if constexpr (is_rfl_tuple_v<U>) {
      return [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        Generic::Array arr;
        arr.reserve(sizeof...(Is));
        (arr.emplace_back(convert(rfl::get<Is>(_val))), ...);
        return Generic(std::move(arr));
      }(std::make_index_sequence<rfl::tuple_size_v<U>>{});

    } else if constexpr (is_pair_v<U>) {
      Generic::Array arr;
      arr.reserve(2);
      arr.emplace_back(convert(_val.first));
      arr.emplace_back(convert(_val.second));
      return Generic(std::move(arr));

    } else if constexpr (internal::enums::is_non_byte_enum<U> &&
                         !internal::has_write_reflector<U>) {
      if constexpr (Pol.schemaful ||
                    internal::underlying_enums_v<ProcessorsType>) {
        return convert(static_cast<std::underlying_type_t<U>>(_val));
      } else {
        return Generic(rfl::enum_to_string<U, ProcessorsType>(_val));
      }

    } else if constexpr (is_wstring_v<U>) {
      const auto utf8 = internal::strings::wstring_to_utf8(_val);
      if (!utf8) {
        throw std::runtime_error("Invalid UTF-16/UTF-32 sequence in wstring.");
      }
      return Generic(*utf8);

    } else if constexpr (is_string_view_v<U>) {
      return Generic(std::string(_val));

    } else if constexpr (internal::is_commented_wrapper_v<U> &&
                         !internal::has_write_reflector<U>) {
      return convert(_val.value());

    } else if constexpr (std::is_pointer_v<U>) {
      return _val ? convert(*_val) : Generic();

    } else if constexpr (is_atomic_v<U>) {
      return convert(_val.load());

    } else if constexpr (is_atomic_flag_v<U>) {
      return Generic(_val.test());

    } else if constexpr (internal::has_write_reflector<U>) {
      using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
      decltype(auto) raw = Reflector<U>::from(_val);
      if constexpr (std::is_same_v<std::remove_cvref_t<decltype(raw)>, ReflT>) {
        return convert(raw);
      } else {
        const ReflT converted(std::forward<decltype(raw)>(raw));
        return convert(converted);
      }

    } else if constexpr (std::is_same_v<U, Generic>) {
      if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                    internal::add_namespaced_tags_to_variants_v<
                        ProcessorsType>) {
        constexpr bool remove_namespaces =
            internal::add_tags_to_variants_v<ProcessorsType>;
        return std::visit(
            [&](const auto& alt) -> Generic {
              using AltT = std::remove_cvref_t<decltype(alt)>;
              if constexpr (std::is_same_v<AltT, std::nullopt_t>) {
                return Generic();
              } else {
                using WrapperType =
                    VariantAlternativeWrapper<const AltT*, remove_namespaces>;
                return convert_named_tuple(
                    make_named_tuple(WrapperType{std::addressof(alt)}));
              }
            },
            _val.variant());
      } else {
        return _val;
      }

    } else if constexpr (internal::is_literal_v<U>) {
      return Generic(_val.str());

    } else if constexpr (internal::is_bitset_v<U>) {
      if constexpr (Pol.bitset_mode == BitsetMode::bytestring) {
        return Generic(
            internal::encode_base64(internal::bitset_to_bytes<Bytestring>(_val)));
      } else {
        return Generic(_val.to_string());
      }

    } else if constexpr (internal::has_reflection_type_v<U>) {
      using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
      if constexpr (internal::has_reflection_method_v<U>) {
        decltype(auto) raw = _val.reflection();
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(raw)>, ReflT>) {
          return convert(raw);
        } else {
          const ReflT converted(raw);
          return convert(converted);
        }
      } else {
        const auto& [r] = _val;
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(r)>, ReflT>) {
          return convert(r);
        } else {
          const ReflT converted(r);
          return convert(converted);
        }
      }

    } else if constexpr (internal::HasReadonlyNamedTuple<U>) {
      return convert_named_tuple<U>(_val.named_tuple());

    } else if constexpr (internal::is_named_tuple_v<U>) {
      return convert_named_tuple<U>(_val);

    } else {
      const auto ptr_nt =
          ProcessorsType::template process<U>(internal::to_ptr_named_tuple(_val));
      return convert_named_tuple<U>(ptr_nt);
    }
  }

  template <class T>
  static std::optional<Generic> convert_if_non_empty(const T& _val) {
    using U = std::remove_cvref_t<T>;
    if constexpr (has_schema_override_default_v<U>) {
      return SchemaOverride<U>::to_default_generic(_val);
    } else if constexpr (is_optional_v<U> || is_shared_ptr_v<U> ||
                  is_unique_ptr_v<U> || std::is_pointer_v<U>) {
      if (!_val) return std::nullopt;
      return convert(*_val);
    } else if constexpr (is_direct_presence_wrapper<U>() &&
                         internal::UnwrapField<U>::presence ==
                             internal::PresenceMode::omittable) {
      if (!_val.has_value()) return std::nullopt;
      return convert(*_val);
    } else if constexpr (is_direct_presence_wrapper<U>() &&
                         internal::UnwrapField<U>::presence ==
                             internal::PresenceMode::present) {
      return convert(_val.value());
    } else if constexpr (std::is_same_v<U, Generic>) {
      if (_val.is_null()) return std::nullopt;
      return convert(_val);
    } else if constexpr (is_box_v<U> || is_ref_v<U>) {
      return convert_if_non_empty(*_val);
    } else if constexpr (is_reference_wrapper_v<U>) {
      return convert_if_non_empty(_val.get());
    } else if constexpr ((internal::is_value_wrapper_v<U> ||
                          internal::is_commented_wrapper_v<U>) &&
                         !internal::has_write_reflector<U>) {
      return convert_if_non_empty(_val.value());
    } else if constexpr (internal::has_write_reflector<U>) {
      decltype(auto) reflected = Reflector<U>::from(_val);
      return convert_if_non_empty(reflected);
    } else if constexpr (internal::has_reflection_type_v<U> &&
                         internal::has_reflection_method_v<U>) {
      return convert_if_non_empty(_val.reflection());
    } else if constexpr (IsReflectionTypeWrapper<U>) {
      const auto& [inner] = _val;
      return convert_if_non_empty(inner);
    } else {
      return convert(_val);
    }
  }

 private:
  template <class KeyType>
  static std::string key_to_string(const KeyType& _k) {
    std::string out;
    parsing::detail::with_map_key_view<ProcessorsType>(
        _k, [&](const std::string_view sv) { out.assign(sv); });
    return out;
  }

  template <class VariantT>
  static consteval bool is_field_variant() noexcept {
    if constexpr (is_std_variant_v<VariantT>) {
      return []<class... Ts>(std::type_identity<std::variant<Ts...>>) consteval {
        return internal::all_fields_v<Ts...>;
      }(std::type_identity<std::remove_cvref_t<VariantT>>{});
    } else if constexpr (is_rfl_variant_v<VariantT>) {
      return []<class... Ts>(std::type_identity<Variant<Ts...>>) consteval {
        return internal::all_fields_v<Ts...>;
      }(std::type_identity<std::remove_cvref_t<VariantT>>{});
    } else {
      return false;
    }
  }

  template <class VariantT, class Alt>
  static Generic convert_variant_alt(const Alt& _alt) {
    using U = std::remove_cvref_t<Alt>;
    if constexpr (is_field_variant<VariantT>()) {
      return convert_named_tuple(
          make_named_tuple(Field<U::name_, const typename U::Type*>{
              std::addressof(_alt.value())}));
    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool rm_ns = internal::add_tags_to_variants_v<ProcessorsType>;
      using WrapperType = VariantAlternativeWrapper<const U*, rm_ns>;
      return convert_named_tuple(
          make_named_tuple(WrapperType{std::addressof(_alt)}));
    } else {
      return convert(_alt);
    }
  }

  template <internal::StringLiteral Disc, class Alt>
  static Generic convert_tagged_alt(const Alt& _alt) {
    using U = std::remove_cvref_t<Alt>;
    if constexpr (named_tuple_t<U>::Names::template contains<Disc>()) {
      return convert(_alt);
    } else {
      const auto tag = internal::make_tag<Disc, U>(_alt);
      using TagType = std::remove_cvref_t<decltype(tag)>;
      if constexpr (internal::has_fields<U>()) {
        using Wrapper = TaggedUnionWrapperWithFields<U, TagType, Disc>;
        using Target = TaggedUnionWrapperWithFields<U, TagType, Disc, false>;
        const auto wrapped = Wrapper{.tag = tag, .fields = &_alt};
        return convert_named_tuple<Target>(
            ProcessorsType::template process<Target>(
                internal::to_ptr_named_tuple(wrapped)));
      } else {
        using Wrapper = TaggedUnionWrapperNoFields<U, TagType, Disc>;
        using Target = TaggedUnionWrapperNoFields<U, TagType, Disc, false>;
        const auto wrapped = Wrapper{.tag = tag, .fields = &_alt};
        return convert_named_tuple<Target>(
            ProcessorsType::template process<Target>(
                internal::to_ptr_named_tuple(wrapped)));
      }
    }
  }

  template <class Owner = void, class... FieldTypes>
  static Generic convert_named_tuple(const NamedTuple<FieldTypes...>& _tup) {
    using NT = NamedTuple<FieldTypes...>;
    constexpr int kN = static_cast<int>(sizeof...(FieldTypes));
    ObjectSink sink;
    if constexpr (kNoFieldNames) {
      Generic::Array arr;
      arr.reserve(sizeof...(FieldTypes));
      internal::emit_record_fields<NT, ProcessorsType, kAllRequired,
                                   kIgnoreEmpty, true, kIsSchemaful, Owner>(
          sink, _tup, &arr, /*skip_extra_check=*/false,
          std::make_integer_sequence<int, kN>{});
      return Generic(std::move(arr));
    } else {
      Generic::Object obj;
      internal::emit_record_fields<NT, ProcessorsType, kAllRequired,
                                   kIgnoreEmpty, false, kIsSchemaful, Owner>(
          sink, _tup, &obj, /*skip_extra_check=*/false,
          std::make_integer_sequence<int, kN>{});
      return Generic(std::move(obj));
    }
  }
};

}  // namespace rfl::parsing::schema::detail

namespace rfl::parsing::schema {

/// Codec-free default-value materializer executing the SAME single
/// `internal::emit_record_fields` policy and shared leaf formatters as
/// ordinary writers (SIMP-67 / F-01..F-09).
template <class ProcessorsType, Policy Pol = kDefaultPolicy, class T>
inline Generic default_to_generic(const T& _val) {
  return detail::GenericEmitter<ProcessorsType, Pol>::convert(_val);
}

template <class ProcessorsType, Policy Pol = kDefaultPolicy, class T>
inline std::optional<Generic> default_to_generic_if_non_empty(const T& _val) {
  return detail::GenericEmitter<ProcessorsType, Pol>::convert_if_non_empty(
      _val);
}

}  // namespace rfl::parsing::schema

#endif
