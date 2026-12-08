#ifndef RFL_JSON_INTERNAL_JSONVMSTRUCTPARSER_HPP_
#define RFL_JSON_INTERNAL_JSONVMSTRUCTPARSER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iosfwd>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Flatten.hpp"
#include "../../Generic.hpp"
#include "../../Processors.hpp"
#include "../../Result.hpp"
#include "../../always_false.hpp"
#include "../../enums.hpp"
#include "../../internal/StringLiteral.hpp"
#include "../../internal/DirectFieldNames.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/bind_to_tuple.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/default_if_missing_v.hpp"
#include "../../internal/fail_fast_v.hpp"
#include "../../internal/has_default_val_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_array.hpp"
#include "../../internal/is_basic_type.hpp"
#include "../../internal/is_default_val_v.hpp"
#include "../../internal/is_deprecated.hpp"
#include "../../internal/is_description.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_field.hpp"
#include "../../internal/is_flatten_field.hpp"
#include "../../internal/is_skip.hpp"
#include "../../internal/no_extra_fields_v.hpp"
#include "../../internal/no_field_names_v.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/noinline.hpp"
#include "../../internal/ptr_cast.hpp"
#include "../../parsing/NamedTupleParser.hpp"
#include "../../parsing/Parent.hpp"
#include "../../parsing/Parser_base.hpp"
#include "../../parsing/Parser_default.hpp"
#include "../../parsing/ViewReader.hpp"
#include "../../parsing/ViewReaderWithDefault.hpp"
#include "../../parsing/call_destructors_where_necessary.hpp"
#include "../../parsing/is_required.hpp"
#include "../../parsing/peel_transparent_wrappers.hpp"
#include "../../parsing/schema/Type.hpp"
#include "../../parsing/wrap_error.hpp"
#include "../../type_name_t.hpp"
#include "../Reader.hpp"
#include "../Writer.hpp"
#include "table_vm.hpp"

namespace rfl {
template <internal::StringLiteral... fields_>
class Literal;
struct DefaultIfMissing;
struct NoExtraFields;
struct NoFieldNames;
struct NoOptionals;
struct FailFast;
struct UnderlyingEnums;
struct EnumNamesOnly;
struct AddTagsToVariants;
struct AddNamespacedTagsToVariants;
struct DurationsAsCount;
struct AllowRawPtrs;
struct SnakeCaseToCamelCase;
struct SnakeCaseToPascalCase;
struct CamelCaseToSnakeCase;
struct SnakeCaseToKebabCase;
struct ToAllCaps;
struct VariantsAsOneOf;
struct IntegerBounds;
enum class EnumNameTransform : std::uint8_t;
template <EnumNameTransform _transform>
struct TransformEnumNames;
}  // namespace rfl

namespace rfl::json::internal {

enum class VmDescMode : std::uint8_t { ReadUninit = 0, ReadDefault = 1, Write = 2 };

template <class T, class... Ts>
inline constexpr bool is_one_of_v = (std::is_same_v<T, Ts> || ...);

template <class T>
struct is_vm_supported_processor
    : std::bool_constant<is_one_of_v<
          T, DefaultIfMissing, NoExtraFields, NoFieldNames, NoOptionals,
          FailFast, UnderlyingEnums, EnumNamesOnly, AddTagsToVariants,
          AddNamespacedTagsToVariants, DurationsAsCount, AllowRawPtrs,
          SnakeCaseToCamelCase, SnakeCaseToPascalCase, CamelCaseToSnakeCase,
          SnakeCaseToKebabCase, ToAllCaps, VariantsAsOneOf, IntegerBounds>> {};

template <EnumNameTransform _transform>
struct is_vm_supported_processor<TransformEnumNames<_transform>>
    : std::true_type {};

template <class T>
struct is_vm_supported_processor_pack : is_vm_supported_processor<T> {};

template <class... Ps>
struct is_vm_supported_processor_pack<Processors<Ps...>>
    : std::bool_constant<(is_vm_supported_processor_pack<Ps>::value && ...)> {};

template <class ProcessorsType>
consteval std::uint32_t make_vm_proc_flags() noexcept {
  std::uint32_t f = VmProcFlag::kNone;
  if constexpr (rfl::internal::no_extra_fields_v<ProcessorsType>) f |= VmProcFlag::kNoExtraFields;
  if constexpr (rfl::internal::fail_fast_v<ProcessorsType>) f |= VmProcFlag::kFailFast;
  if constexpr (rfl::internal::no_field_names_v<ProcessorsType>) f |= VmProcFlag::kNoFieldNames;
  if constexpr (rfl::internal::no_optionals_v<ProcessorsType>) f |= VmProcFlag::kAllRequired;
  if constexpr (rfl::internal::default_if_missing_v<ProcessorsType>) f |= VmProcFlag::kDefaultIfMissing;
  return f;
}

template <class T, class ProcessorsType>
inline constexpr bool has_primary_json_parser_v = requires {
  typename parsing::Parser<Reader, Writer, std::remove_cvref_t<T>,
                           ProcessorsType>::rfl_is_primary_parser_t_;
};

template <class T>
consteval bool vm_fields_are_supported();

template <class FieldT>
consteval bool vm_single_field_supported() {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (rfl::internal::is_field_v<U>) {
    return false;
  } else if constexpr (rfl::internal::is_flatten_field_v<U>) {
    using Sub = std::remove_cvref_t<typename U::Type>;
    if constexpr (std::is_pointer_v<Sub> || !std::is_class_v<Sub> ||
                  !std::is_aggregate_v<Sub> || std::is_union_v<Sub> ||
                  parsing::is_array_v<Sub> || parsing::is_rfl_array_v<Sub> ||
                  rfl::internal::is_named_tuple_spec<Sub>::value ||
                  rfl::internal::has_reflection_type_v<Sub> ||
                  rfl::internal::has_read_reflector<Sub> ||
                  rfl::internal::has_write_reflector<Sub>) {
      return false;
    } else {
      return vm_fields_are_supported<Sub>();
    }
  } else {
    return true;
  }
}

template <class MemberList>
struct vm_member_list_supported;

template <class... Fields>
struct vm_member_list_supported<rfl::internal::MemberTypeList<Fields...>>
    : std::bool_constant<(true && ... && vm_single_field_supported<Fields>())> {};

template <class T>
consteval bool vm_fields_are_supported() {
  return vm_member_list_supported<
      rfl::internal::member_type_list_t<std::remove_cvref_t<T>>>::value;
}

/// Authoritative check for whether `T` is a plain aggregate struct handled by
/// the compiled JSON VM (excluding special `rfl::` / `std::` / reflected /
/// custom-constructor / custom-processor / user-specialized `Parser` types).
template <class T, class ProcessorsType>
inline constexpr bool is_json_vm_struct_v = [] {
  using U = std::remove_cvref_t<T>;
  if constexpr (!std::is_class_v<U> || !std::is_aggregate_v<U> ||
                std::is_union_v<U> ||
                !is_vm_supported_processor_pack<ProcessorsType>::value) {
    return false;
  } else if constexpr (rfl::internal::is_basic_type_v<U> ||
                       parsing::is_bytestring_v<U> ||
                       parsing::is_vectorstring_v<U> ||
                       parsing::is_string_map_v<U> ||
                       parsing::is_vector_like_v<U> ||
                       parsing::is_shared_ptr_v<U> ||
                       parsing::is_unique_ptr_v<U> ||
                       parsing::is_optional_v<U> || parsing::is_box_v<U> ||
                       parsing::is_ref_v<U> || parsing::is_variant_v<U> ||
                       parsing::is_rfl_variant_v<U> ||
                       parsing::is_tagged_union_v<U> ||
                       parsing::is_rename_v<U> || parsing::is_result_v<U> ||
                       parsing::is_expected_v<U> ||
                       parsing::is_duration_v<U> ||
                       parsing::is_filepath_v<U> || parsing::is_skip_v<U> ||
                       parsing::is_span_v<U> || parsing::is_time_point_v<U> ||
                       parsing::is_default_val_v<U> ||
                       parsing::is_short_v<U> || parsing::is_positional_v<U> ||
                       parsing::is_reference_wrapper_v<U> ||
                       parsing::is_array_v<U> || parsing::is_rfl_array_v<U> ||
                       parsing::is_tuple_v<U> || parsing::is_rfl_tuple_v<U> ||
                       parsing::is_pair_v<U> || std::is_enum_v<U> ||
                       parsing::is_wstring_v<U> ||
                       parsing::is_string_view_v<U> ||
                       parsing::is_commented_v<U> || std::is_pointer_v<U> ||
                       parsing::is_c_array_v<U> || parsing::is_atomic_v<U> ||
                       parsing::is_atomic_flag_v<U> ||
                       rfl::internal::has_read_reflector<U> ||
                       rfl::internal::has_write_reflector<U> ||
                       Reader::template has_custom_constructor<U> ||
                       rfl::internal::has_reflection_type_v<U> ||
                       std::is_same_v<U, Generic> ||
                       rfl::internal::is_named_tuple_spec<U>::value ||
                       rfl::internal::is_description_v<U> ||
                       rfl::internal::is_deprecated_v<U>) {
    return false;
  } else if constexpr (!has_primary_json_parser_v<U, ProcessorsType> ||
                       !vm_fields_are_supported<U>()) {
    return false;
  } else {
    return rfl::internal::direct_flattened_field_count_v<U> > 0;
  }
}();

// ---------------------------------------------------------------------------
// Flattened field list & pointer helpers (reusing rfl::internal::MemberTypeList)
// ---------------------------------------------------------------------------

template <class... Lists>
struct concat_member_lists;

template <>
struct concat_member_lists<> {
  using type = rfl::internal::MemberTypeList<>;
};

template <class L>
struct concat_member_lists<L> {
  using type = L;
};

template <class... As, class... Bs, class... Rest>
struct concat_member_lists<rfl::internal::MemberTypeList<As...>,
                           rfl::internal::MemberTypeList<Bs...>, Rest...>
    : concat_member_lists<rfl::internal::MemberTypeList<As..., Bs...>, Rest...> {};

template <class T>
struct flattened_field_type_list;

template <class FieldT>
struct single_flat_member_list {
  using type = rfl::internal::MemberTypeList<FieldT>;
};

template <class Sub>
struct single_flat_member_list<Flatten<Sub>>
    : flattened_field_type_list<typename Flatten<Sub>::Type> {};

template <class Sub>
struct single_flat_member_list<const Flatten<Sub>>
    : flattened_field_type_list<const typename Flatten<Sub>::Type> {};

template <class MemberList, bool _has_flatten>
struct flatten_member_list {
  using type = MemberList;
};

template <class... Fields>
struct flatten_member_list<rfl::internal::MemberTypeList<Fields...>, true>
    : concat_member_lists<typename single_flat_member_list<Fields>::type...> {};

template <class T>
struct flattened_field_type_list {
  using Members = rfl::internal::member_type_list_t<T>;
  using type = typename flatten_member_list<
      Members, rfl::internal::member_list_has_flatten<Members>::value>::type;
};

template <class T>
using flattened_field_type_list_t = typename flattened_field_type_list<T>::type;

template <class FieldList>
struct extra_fields_info;

template <class... Fields>
struct extra_fields_info<rfl::internal::MemberTypeList<Fields...>> {
  static constexpr int count_ =
      (0 + ... +
       (rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fields>> ? 1 : 0));

  static constexpr int pos_ = []() consteval {
    int result = -1, idx = 0;
    ((rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fields>>
          ? (result = idx)
          : 0,
      ++idx),
     ...);
    return result;
  }();

  template <int _pos>
  using nth_t = std::tuple_element_t<static_cast<std::size_t>(_pos),
                                     std::tuple<Fields...>>;
};

template <class FieldT>
RFL_ALWAYS_INLINE const void* peel_const_void_ptr(const FieldT& _ref) noexcept {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (parsing::is_peeled_field_v<U>) {
    return peel_const_void_ptr(_ref.value_);
  } else {
    return static_cast<const void*>(std::addressof(_ref));
  }
}

template <class PtrFn, class T>
inline void collect_flattened_ptrs_impl(T& _t, const PtrFn& _ptr_fn,
                                        const void** _out,
                                        std::size_t& _pos) noexcept {
  rfl::internal::apply_to_fields(_t, [&_ptr_fn, _out, &_pos](auto&... _refs) noexcept {
    const auto push = [&_ptr_fn, _out, &_pos](auto& _ref) noexcept {
      using U = std::remove_cvref_t<decltype(_ref)>;
      if constexpr (rfl::internal::is_flatten_field_v<U>) {
        collect_flattened_ptrs_impl(_ref.value_, _ptr_fn, _out, _pos);
      } else {
        _out[_pos++] = _ptr_fn(_ref);
      }
    };
    (push(_refs), ...);
  });
}

template <class PtrFn, class T>
inline auto collect_flattened_ptrs(T& _t, const PtrFn& _ptr_fn) noexcept {
  using CleanT = std::remove_cvref_t<T>;
  if constexpr (!rfl::internal::has_direct_flatten_fields_v<CleanT>) {
    return rfl::internal::apply_to_fields(_t, [&_ptr_fn](auto&... _refs) noexcept {
      return std::array<const void*, sizeof...(_refs)>{_ptr_fn(_refs)...};
    });
  } else {
    std::array<const void*, rfl::internal::direct_flattened_field_count_v<CleanT>>
        ptrs{};
    std::size_t pos = 0;
    collect_flattened_ptrs_impl(_t, _ptr_fn, ptrs.data(), pos);
    return ptrs;
  }
}

// ---------------------------------------------------------------------------
// FieldKind classification
// ---------------------------------------------------------------------------

template <class T>
struct std_vector_elem {
  static constexpr bool is_std_vector = false;
  using elem_type = void;
};

template <class ElemT>
struct std_vector_elem<std::vector<ElemT, std::allocator<ElemT>>> {
  static constexpr bool is_std_vector = true;
  using elem_type = ElemT;
};

template <class T>
struct std_map_str_val {
  static constexpr bool is_std_map_str = false;
  using val_type = void;
};

template <class ValT>
struct std_map_str_val<
    std::map<std::string, ValT, std::less<std::string>,
             std::allocator<std::pair<const std::string, ValT>>>> {
  static constexpr bool is_std_map_str = true;
  using val_type = ValT;
};

consteval bool is_simple_json_key(const std::string_view _name) noexcept {
  for (const char ch : _name) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c < 0x20 || c >= 0x80 || c == '"' || c == '\\') return false;
  }
  return true;
}

template <class T>
struct single_literal_info {
  static constexpr bool is_single_literal = false;
};

template <rfl::internal::StringLiteral _name>
struct single_literal_info<rfl::Literal<_name>> {
  static constexpr bool is_single_literal =
      sizeof(rfl::Literal<_name>) == 1 &&
      std::is_trivially_copyable_v<rfl::Literal<_name>> &&
      std::is_trivially_destructible_v<rfl::Literal<_name>>;
  static constexpr auto kName = _name;
  static constexpr JsonSingleLiteralDesc kDesc{
      kName.arr_.data(), kName.string_view().size(),
      is_simple_json_key(kName.string_view())};
};

/// True when a transparent wrapper (`Rename`, `Description`, `Deprecated`,
/// `Short`) wrapping a fundamental scalar is trivially-copyable and
/// standard-layout with matching size/align, so `std::memcpy` into raw storage
/// implicitly begins its lifetime under C++20 [intro.object]/11.
template <class CleanF, class CoreT>
inline constexpr bool is_implicit_lifetime_peeled_scalar_v =
    (std::is_same_v<CoreT, bool> || std::is_integral_v<CoreT> ||
     std::is_same_v<CoreT, float> || std::is_same_v<CoreT, double>) &&
    std::is_trivially_copyable_v<CleanF> &&
    (std::is_trivially_copy_constructible_v<CleanF> ||
     std::is_trivially_move_constructible_v<CleanF>) &&
    std::is_standard_layout_v<CleanF> && sizeof(CleanF) == sizeof(CoreT) &&
    alignof(CleanF) == alignof(CoreT);

template <class U>
consteval FieldKind exact_opt_kind() noexcept {
  if constexpr (std::is_same_v<U, bool>) return FieldKind::OptBool;
  else if constexpr (std::is_same_v<U, std::int8_t>) return FieldKind::OptI8;
  else if constexpr (std::is_same_v<U, std::int16_t>) return FieldKind::OptI16;
  else if constexpr (std::is_same_v<U, std::int32_t>) return FieldKind::OptI32;
  else if constexpr (std::is_same_v<U, std::int64_t>) return FieldKind::OptI64;
  else if constexpr (std::is_same_v<U, std::uint8_t>) return FieldKind::OptU8;
  else if constexpr (std::is_same_v<U, std::uint16_t>) return FieldKind::OptU16;
  else if constexpr (std::is_same_v<U, std::uint32_t>) return FieldKind::OptU32;
  else if constexpr (std::is_same_v<U, std::uint64_t>) return FieldKind::OptU64;
  else if constexpr (std::is_same_v<U, float>) return FieldKind::OptF32;
  else if constexpr (std::is_same_v<U, double>) return FieldKind::OptF64;
  else if constexpr (std::is_same_v<U, std::string>) return FieldKind::OptString;
  else return FieldKind::Fallback;
}

template <class E>
consteval FieldKind exact_vec_kind() noexcept {
  if constexpr (std::is_same_v<E, bool>) return FieldKind::VecBool;
  else if constexpr (std::is_same_v<E, std::int32_t>) return FieldKind::VecI32;
  else if constexpr (std::is_same_v<E, std::int64_t>) return FieldKind::VecI64;
  else if constexpr (std::is_same_v<E, std::uint32_t>) return FieldKind::VecU32;
  else if constexpr (std::is_same_v<E, std::uint64_t>) return FieldKind::VecU64;
  else if constexpr (std::is_same_v<E, float>) return FieldKind::VecF32;
  else if constexpr (std::is_same_v<E, double>) return FieldKind::VecF64;
  else if constexpr (std::is_same_v<E, std::string>) return FieldKind::VecString;
  else return FieldKind::Fallback;
}

template <class Sub, class ProcessorsType, VmDescMode _mode>
inline constexpr bool is_vm_container_nested_struct_v =
    is_json_vm_struct_v<Sub, ProcessorsType> &&
    std::is_move_constructible_v<Sub> &&
    (_mode == VmDescMode::Write ||
     (_mode == VmDescMode::ReadUninit &&
      !rfl::internal::default_if_missing_v<ProcessorsType> &&
      !rfl::internal::has_default_val_v<Sub>));

template <class FieldT, class ProcessorsType, VmDescMode _mode>
consteval FieldKind classify_field_kind() noexcept {
  using RawT = std::remove_reference_t<FieldT>;
  using CleanF = std::remove_cvref_t<FieldT>;
  using U = std::conditional_t<_mode == VmDescMode::Write,
                               parsing::peeled_type_t<CleanF>,
                               parsing::peeled_read_type_t<CleanF, Reader>>;
  constexpr bool is_peeled_read =
      (_mode != VmDescMode::Write) && parsing::is_peeled_read_v<CleanF, Reader>;

  if constexpr (rfl::internal::is_extra_fields_v<CleanF> ||
                (_mode == VmDescMode::ReadDefault && std::is_const_v<RawT>) ||
                (_mode == VmDescMode::ReadUninit && is_peeled_read &&
                 !is_implicit_lifetime_peeled_scalar_v<CleanF, U>)) {
    return FieldKind::Fallback;
  } else if constexpr (single_literal_info<U>::is_single_literal &&
                       !rfl::internal::has_read_reflector<U> &&
                       !rfl::internal::has_write_reflector<U>) {
    return FieldKind::SingleLiteral;
  } else if constexpr (!has_primary_json_parser_v<U, ProcessorsType>) {
    return FieldKind::Fallback;
  } else if constexpr (std::is_same_v<U, bool>) {
    return FieldKind::Bool;
  } else if constexpr (std::is_integral_v<U>) {
    if constexpr (std::is_signed_v<U>) {
      if constexpr (sizeof(U) == 1) return FieldKind::I8;
      else if constexpr (sizeof(U) == 2) return FieldKind::I16;
      else if constexpr (sizeof(U) == 4) return FieldKind::I32;
      else if constexpr (sizeof(U) == 8) return FieldKind::I64;
      else return FieldKind::Fallback;
    } else {
      if constexpr (sizeof(U) == 1) return FieldKind::U8;
      else if constexpr (sizeof(U) == 2) return FieldKind::U16;
      else if constexpr (sizeof(U) == 4) return FieldKind::U32;
      else if constexpr (sizeof(U) == 8) return FieldKind::U64;
      else return FieldKind::Fallback;
    }
  } else if constexpr (std::is_same_v<U, float>) {
    return FieldKind::F32;
  } else if constexpr (std::is_same_v<U, double>) {
    return FieldKind::F64;
  } else if constexpr (std::is_same_v<U, std::string>) {
    return FieldKind::String;
  } else if constexpr (parsing::is_optional_v<U>) {
    using E = typename U::value_type;
    if constexpr (!has_primary_json_parser_v<E, ProcessorsType>) {
      return FieldKind::Fallback;
    } else {
      return exact_opt_kind<E>();
    }
  } else if constexpr (std_vector_elem<U>::is_std_vector) {
    using E = typename std_vector_elem<U>::elem_type;
    if constexpr (std::is_same_v<
                      U, std::vector<std::vector<std::tuple<double, double>>>> &&
                  has_primary_json_parser_v<double, ProcessorsType>) {
      return FieldKind::VecVecTupleF64F64;
    } else if constexpr (!has_primary_json_parser_v<E, ProcessorsType>) {
      return FieldKind::Fallback;
    } else if constexpr (exact_vec_kind<E>() != FieldKind::Fallback) {
      return exact_vec_kind<E>();
    } else if constexpr (is_vm_container_nested_struct_v<E, ProcessorsType,
                                                         _mode>) {
      return FieldKind::VecNestedStruct;
    } else {
      return FieldKind::Fallback;
    }
  } else if constexpr (std_map_str_val<U>::is_std_map_str) {
    using V = typename std_map_str_val<U>::val_type;
    if constexpr (!has_primary_json_parser_v<V, ProcessorsType>) {
      return FieldKind::Fallback;
    } else if constexpr (std::is_same_v<V, std::string>) {
      return FieldKind::MapStrStr;
    } else if constexpr (std::is_same_v<V, std::int32_t>) {
      return FieldKind::MapStrI32;
    } else if constexpr (std::is_same_v<V, std::int64_t>) {
      return FieldKind::MapStrI64;
    } else if constexpr (std::is_same_v<V, double>) {
      return FieldKind::MapStrF64;
    } else if constexpr (std::is_same_v<V, std::vector<std::int64_t>> &&
                         has_primary_json_parser_v<std::int64_t,
                                                   ProcessorsType>) {
      return FieldKind::MapStrVecI64;
    } else if constexpr (is_vm_container_nested_struct_v<V, ProcessorsType,
                                                         _mode>) {
      return FieldKind::MapStrNestedStruct;
    } else {
      return FieldKind::Fallback;
    }
  } else if constexpr (is_json_vm_struct_v<U, ProcessorsType> &&
                       _mode != VmDescMode::ReadDefault &&
                       !rfl::internal::has_default_val_v<U>) {
    // Nested structs under ReadDefault route to Fallback so sibling DefaultVal
    // or outer member initializers never leak into the nested struct's read.
    return FieldKind::NestedStruct;
  } else {
    return FieldKind::Fallback;
  }
}

// ---------------------------------------------------------------------------
// Mode-specific erased fallback, extra-fields, container, and dtor thunks
// ---------------------------------------------------------------------------

template <class CleanT>
void destroy_struct_erased(void* _dst) noexcept {
  std::launder(static_cast<CleanT*>(_dst))->~CleanT();
}

template <class CleanT, class ProcessorsType>
std::optional<Error> fallback_read_uninit_erased(const void* _yyval,
                                                 void* _field_dst,
                                                 bool* _is_set) {
  const Reader r;
  const Reader::InputVarType var(
      const_cast<yyjson_val*>(static_cast<const yyjson_val*>(_yyval)));
  if constexpr (parsing::is_peeled_read_v<CleanT, Reader>) {
    using CoreT = parsing::peeled_read_type_t<CleanT, Reader>;
    auto res =
        parsing::Parser<Reader, Writer, CoreT, ProcessorsType>::read(r, var);
    if (!res) [[unlikely]] return std::move(res).error();
    ::new (static_cast<CleanT*>(_field_dst))
        CleanT(parsing::wrap_peeled_read<CleanT, Reader>(std::move(*res)));
  } else {
    auto res =
        parsing::Parser<Reader, Writer, CleanT, ProcessorsType>::read(r, var);
    if (!res) [[unlikely]] return std::move(res).error();
    parsing::placement_move_field(static_cast<CleanT*>(_field_dst), &(*res));
  }
  *_is_set = true;
  return std::nullopt;
}

template <class CleanTarget, class SourceT>
void reconstruct_default_field(CleanTarget* _ptr, SourceT& _src) noexcept {
  std::destroy_at(_ptr);
  ::new (_ptr) CleanTarget(std::move(_src));
}

template <class TargetT, class SourceT>
void assign_or_reconstruct_default(TargetT* _dst, SourceT& _src) {
  using CleanTarget = std::remove_const_t<TargetT>;
  if constexpr (!std::is_array_v<CleanTarget> &&
                !rfl::internal::is_array_v<std::remove_cvref_t<SourceT>> &&
                (std::is_const_v<TargetT> ||
                 !std::is_assignable_v<CleanTarget&, CleanTarget&&>)) {
    reconstruct_default_field(const_cast<CleanTarget*>(_dst), _src);
  } else {
    parsing::move_assign_field(_dst, &_src);
  }
}

template <class RawT, class ProcessorsType>
std::optional<Error> fallback_read_default_erased(const void* _yyval,
                                                  void* _field_dst) {
  const Reader r;
  const Reader::InputVarType var(
      const_cast<yyjson_val*>(static_cast<const yyjson_val*>(_yyval)));
  using CleanT = std::remove_cv_t<RawT>;
  if constexpr (parsing::is_peeled_read_v<CleanT, Reader>) {
    using CoreT = parsing::peeled_read_type_t<CleanT, Reader>;
    auto res =
        parsing::Parser<Reader, Writer, CoreT, ProcessorsType>::read(r, var);
    if (!res) [[unlikely]] return std::move(res).error();
    if constexpr (std::is_const_v<RawT>) {
      auto wrapped = parsing::wrap_peeled_read<CleanT, Reader>(std::move(*res));
      assign_or_reconstruct_default(static_cast<const CleanT*>(_field_dst),
                                    wrapped);
    } else {
      auto* core_ptr = parsing::peel_read_mut_ptr<Reader>(
          *static_cast<CleanT*>(_field_dst));
      assign_or_reconstruct_default(core_ptr, *res);
    }
  } else {
    auto res =
        parsing::Parser<Reader, Writer, CleanT, ProcessorsType>::read(r, var);
    if (!res) [[unlikely]] return std::move(res).error();
    assign_or_reconstruct_default(static_cast<RawT*>(_field_dst), *res);
  }
  return std::nullopt;
}

inline Error make_default_ctor_field_error(const std::string_view _name,
                                           const char* _detail) {
  std::string msg;
  msg.reserve(72 + _name.size());
  msg += "Field named '";
  msg += _name;
  msg += "' not found, and its default value could not be constructed: ";
  msg += _detail;
  return parsing::make_nested_error(std::string(_name), std::move(msg));
}

template <class CleanT>
std::optional<Error> fallback_missing_uninit_erased(
    const std::string_view _name, void* _field_dst, bool* _is_set) noexcept {
  using NonConstT = std::remove_const_t<CleanT>;
  auto* ptr = static_cast<NonConstT*>(_field_dst);
  if constexpr (std::is_nothrow_default_constructible_v<NonConstT>) {
    ::new (ptr) NonConstT();
  } else {
    try {
      ::new (ptr) NonConstT();
    } catch (const std::exception& e) {
      return make_default_ctor_field_error(_name, e.what());
    } catch (...) {
      return make_default_ctor_field_error(_name, "unknown exception.");
    }
  }
  *_is_set = true;
  return std::nullopt;
}

template <class CleanT>
void fallback_destroy_erased(void* _field_dst) noexcept {
  parsing::destroy_field_if_set(true, static_cast<CleanT*>(_field_dst));
}

template <class E, class ProcessorsType>
inline constexpr bool is_fast_string_enum_write_v =
    std::is_enum_v<E> && !rfl::internal::has_write_reflector<E> &&
    !rfl::internal::underlying_enums_v<ProcessorsType> &&
    !rfl::internal::enums::is_flag_enum<E> &&
    has_primary_json_parser_v<E, ProcessorsType>;

template <bool _all_required, class ProcessorsType, class CoreT>
void fallback_write_obj_erased(const void* _writer,
                               const std::string_view _name,
                               const void* _field_src, void* _out_obj) {
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000A00
  if constexpr (is_fast_string_enum_write_v<CoreT, ProcessorsType>) {
    const auto& w = *static_cast<const Writer*>(_writer);
    if (auto* db = w.direct_buf()) [[likely]] {
      constexpr auto kTransform =
          rfl::internal::enum_name_transform_v<ProcessorsType>;
      const auto e = *static_cast<const CoreT*>(_field_src);
      if (const auto sv =
              rfl::internal::lookup_enum_single_wire_name<CoreT, kTransform>(e);
          sv.has_value()) [[likely]] {
        auto* out_obj = static_cast<Writer::OutputObjectType*>(_out_obj);
        db->write_key(_name, out_obj->has_elem_);
        out_obj->has_elem_ = true;
        db->write_string(sv->data(), sv->size());
        return;
      }
    }
  } else if constexpr (parsing::is_optional_v<CoreT>) {
    using E = typename CoreT::value_type;
    if constexpr (is_fast_string_enum_write_v<E, ProcessorsType>) {
      const auto& opt = *static_cast<const CoreT*>(_field_src);
      if (!opt.has_value()) {
        if constexpr (!_all_required) {
          return;
        }
      } else {
        const auto& w = *static_cast<const Writer*>(_writer);
        if (auto* db = w.direct_buf()) [[likely]] {
          constexpr auto kTransform =
              rfl::internal::enum_name_transform_v<ProcessorsType>;
          if (const auto sv =
                  rfl::internal::lookup_enum_single_wire_name<E, kTransform>(
                      *opt);
              sv.has_value()) [[likely]] {
            auto* out_obj = static_cast<Writer::OutputObjectType*>(_out_obj);
            db->write_key(_name, out_obj->has_elem_);
            out_obj->has_elem_ = true;
            db->write_string(sv->data(), sv->size());
            return;
          }
        }
      }
    }
  }
#endif
  parsing::write_named_tuple_field<Reader, Writer, false, _all_required, false,
                                   ProcessorsType>(
      *static_cast<const Writer*>(_writer), _name,
      static_cast<const CoreT*>(_field_src),
      static_cast<Writer::OutputObjectType*>(_out_obj));
}

template <bool _all_required, class ProcessorsType, class CoreT>
void fallback_write_arr_erased(const void* _writer, const void* _field_src,
                               void* _out_arr) {
  parsing::write_named_tuple_field<Reader, Writer, false, _all_required, true,
                                   ProcessorsType>(
      *static_cast<const Writer*>(_writer), std::string_view{},
      static_cast<const CoreT*>(_field_src),
      static_cast<Writer::OutputArrayType*>(_out_arr));
}

template <class ExtraT, class ProcessorsType>
std::optional<Error> extra_read_default_erased(const std::string_view _key,
                                               const void* _yyval,
                                               void* _extra_dst) {
  static_assert(!std::is_const_v<ExtraT>,
                "rfl::ExtraFields field cannot be const.");
  using CleanExtra = std::remove_cvref_t<ExtraT>;
  using ValT = std::remove_cvref_t<typename CleanExtra::Type>;
  const Reader r;
  const Reader::InputVarType var(
      const_cast<yyjson_val*>(static_cast<const yyjson_val*>(_yyval)));
  auto res = parsing::Parser<Reader, Writer, ValT, ProcessorsType>::read(r, var);
  if (!res) [[unlikely]] return std::move(res).error();
  static_cast<CleanExtra*>(_extra_dst)->emplace(std::string(_key),
                                                std::move(*res));
  return std::nullopt;
}

template <class ExtraT, class ProcessorsType>
std::optional<Error> extra_read_uninit_erased(const std::string_view _key,
                                              const void* _yyval,
                                              void* _extra_dst,
                                              std::uint8_t* _state_slot) {
  using CleanExtra = std::remove_cvref_t<ExtraT>;
  if (*_state_slot != 2) {
    ::new (static_cast<CleanExtra*>(_extra_dst)) CleanExtra();
    // Mark constructed before parsing/emplacing so errors or throws still
    // unwind and destroy `extra` cleanly.
    *_state_slot = 2;
  }
  return extra_read_default_erased<ExtraT, ProcessorsType>(_key, _yyval,
                                                           _extra_dst);
}

template <class ExtraT, class ProcessorsType>
void extra_write_obj_erased(const void* _writer, const void* _extra_src,
                            void* _out_obj) {
  using CleanExtra = std::remove_cvref_t<ExtraT>;
  using ValT = std::remove_cvref_t<typename CleanExtra::Type>;
  const auto& w = *static_cast<const Writer*>(_writer);
  auto* out_obj = static_cast<Writer::OutputObjectType*>(_out_obj);
  for (const auto& [k, v] : *static_cast<const CleanExtra*>(_extra_src)) {
    const typename parsing::Parent<Writer>::Object parent{k, out_obj};
    parsing::Parser<Reader, Writer, ValT, ProcessorsType>::write(w, v, parent);
  }
}

template <class T, class ProcessorsType, VmDescMode _mode>
const JsonStructDesc* get_json_struct_desc() noexcept;

template <class Sub, class ProcessorsType, VmDescMode _mode, bool _can_inplace>
struct VecStructOpsStorage {
  using Vec = std::vector<Sub>;
  static const JsonStructDesc* get_desc() noexcept {
    return get_json_struct_desc<Sub, ProcessorsType, _mode>();
  }
  static void construct_empty(void* _d) noexcept { ::new (_d) Vec(); }
  static void destroy(void* _d) noexcept {
    std::launder(reinterpret_cast<Vec*>(_d))->~vector();
  }
  static void clear_and_reserve(void* _d, const std::size_t _n) {
    auto* v = std::launder(reinterpret_cast<Vec*>(_d));
    v->clear();
    v->reserve(_n);
  }
  static void* resize_default(void* _d, const std::size_t _n) {
    auto* v = std::launder(reinterpret_cast<Vec*>(_d));
    v->clear();
    v->resize(_n);
    return static_cast<void*>(v->data());
  }
  static void* emplace_default(void* _d) {
    return static_cast<void*>(
        &std::launder(reinterpret_cast<Vec*>(_d))->emplace_back());
  }
  static void push_move(void* _d, void* _src) {
    std::launder(reinterpret_cast<Vec*>(_d))
        ->emplace_back(std::move(*std::launder(reinterpret_cast<Sub*>(_src))));
  }
  static const void* data_and_size(const void* _s, std::size_t* _n) noexcept {
    const auto* v = reinterpret_cast<const Vec*>(_s);
    *_n = v->size();
    return static_cast<const void*>(v->data());
  }

  static constexpr JsonVecStructOps kOps = []() consteval {
    if constexpr (_mode == VmDescMode::Write) {
      return JsonVecStructOps{&get_desc, nullptr, nullptr, nullptr,
                              nullptr,   nullptr, nullptr, &data_and_size};
    } else if constexpr (_can_inplace) {
      return JsonVecStructOps{&get_desc,        &construct_empty,
                              &destroy,         &clear_and_reserve,
                              &resize_default,  &emplace_default,
                              nullptr,          &data_and_size};
    } else {
      return JsonVecStructOps{&get_desc,        &construct_empty,
                              &destroy,         &clear_and_reserve,
                              nullptr,          nullptr,
                              &push_move,       &data_and_size};
    }
  }();
};

template <class Sub, class ProcessorsType, VmDescMode _mode, bool _can_inplace>
struct MapStructOpsStorage {
  using Map = std::map<std::string, Sub>;
  static const JsonStructDesc* get_desc() noexcept {
    return get_json_struct_desc<Sub, ProcessorsType, _mode>();
  }
  static void construct_empty(void* _d) noexcept { ::new (_d) Map(); }
  static void destroy(void* _d) noexcept {
    std::launder(reinterpret_cast<Map*>(_d))->~map();
  }
  static void clear(void* _d) noexcept {
    std::launder(reinterpret_cast<Map*>(_d))->clear();
  }
  static void* emplace_default_hint(void* _d, const char* _k,
                                    const std::size_t _kl, bool* _ins) {
    auto* mp = std::launder(reinterpret_cast<Map*>(_d));
    const std::size_t before = mp->size();
    auto it = mp->emplace_hint(mp->end(), std::piecewise_construct,
                               std::forward_as_tuple(_k, _kl),
                               std::forward_as_tuple());
    *_ins = (mp->size() != before);
    return static_cast<void*>(&it->second);
  }
  static void emplace_hint_move(void* _d, const char* _k, const std::size_t _kl,
                                void* _src) {
    std::launder(reinterpret_cast<Map*>(_d))
        ->emplace_hint(
            std::launder(reinterpret_cast<Map*>(_d))->end(),
            std::piecewise_construct, std::forward_as_tuple(_k, _kl),
            std::forward_as_tuple(
                std::move(*std::launder(reinterpret_cast<Sub*>(_src)))));
  }
  static void for_each(const void* _s, void* _ctx,
                       const JsonMapStructOps::EmitEntryFn _emit) {
    for (const auto& [k, v] : *reinterpret_cast<const Map*>(_s)) {
      _emit(_ctx, k.data(), k.size(), static_cast<const void*>(&v));
    }
  }

  static constexpr JsonMapStructOps kOps = []() consteval {
    if constexpr (_mode == VmDescMode::Write) {
      return JsonMapStructOps{&get_desc, nullptr, nullptr, nullptr,
                              nullptr,   nullptr, &for_each};
    } else if constexpr (_can_inplace) {
      return JsonMapStructOps{&get_desc,             &construct_empty,
                              &destroy,              &clear,
                              &emplace_default_hint, nullptr,
                              &for_each};
    } else {
      return JsonMapStructOps{&get_desc,  &construct_empty,
                              &destroy,   &clear,
                              nullptr,    &emplace_hint_move,
                              &for_each};
    }
  }();
};

template <class FieldT, class ProcessorsType, VmDescMode _mode>
struct FallbackOpsStorage {
  using RawT = std::remove_reference_t<FieldT>;
  using CleanT = std::remove_cvref_t<FieldT>;
  using CoreWriteT = parsing::peeled_type_t<CleanT>;
  static constexpr bool kAllRequired =
      rfl::internal::no_optionals_v<ProcessorsType>;
  static constexpr bool kIsExtra = rfl::internal::is_extra_fields_v<CleanT>;

  static consteval JsonFallbackOps make() noexcept {
    JsonFallbackOps ops{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    if constexpr (_mode == VmDescMode::ReadUninit) {
      if constexpr (!kIsExtra) {
        ops.read_uninit = &fallback_read_uninit_erased<CleanT, ProcessorsType>;
      }
      if constexpr (!rfl::internal::is_default_val_v<CleanT> &&
                    (kIsExtra ||
                     (!kAllRequired && !parsing::is_required<CleanT, false>()))) {
        ops.missing_uninit = &fallback_missing_uninit_erased<CleanT>;
      }
      if constexpr (!std::is_trivially_destructible_v<
                        std::remove_all_extents_t<CleanT>>) {
        ops.destroy = &fallback_destroy_erased<CleanT>;
      }
    } else if constexpr (_mode == VmDescMode::ReadDefault) {
      if constexpr (!kIsExtra) {
        ops.read_default = &fallback_read_default_erased<RawT, ProcessorsType>;
      }
    } else if constexpr (!kIsExtra) {
      if constexpr (rfl::internal::no_field_names_v<ProcessorsType>) {
        ops.write_arr =
            &fallback_write_arr_erased<kAllRequired, ProcessorsType, CoreWriteT>;
      } else {
        ops.write_obj =
            &fallback_write_obj_erased<kAllRequired, ProcessorsType, CoreWriteT>;
      }
    }
    return ops;
  }

  static constexpr JsonFallbackOps kOps = make();
};

template <class ExtraT, class ProcessorsType, VmDescMode _mode>
struct ExtraOpsStorage {
  static constexpr JsonExtraOps kOps = []() consteval {
    if constexpr (_mode == VmDescMode::ReadUninit) {
      return JsonExtraOps{&extra_read_uninit_erased<ExtraT, ProcessorsType>,
                          nullptr, nullptr};
    } else if constexpr (_mode == VmDescMode::ReadDefault) {
      return JsonExtraOps{nullptr,
                          &extra_read_default_erased<ExtraT, ProcessorsType>,
                          nullptr};
    } else {
      return JsonExtraOps{nullptr, nullptr,
                          &extra_write_obj_erased<ExtraT, ProcessorsType>};
    }
  }();
};

// ---------------------------------------------------------------------------
// Direct descriptor-table schema helpers (avoids NamedTuple instantiation)
// ---------------------------------------------------------------------------

template <class SchemaType>
struct VmSchemaFieldEntry {
  void (*fn)(std::map<std::string, parsing::schema::Type>*, SchemaType*,
             std::string_view, const void*, const parsing::SchemaWrapperMeta*,
             std::size_t);
  const parsing::SchemaWrapperMeta* metas;
  std::size_t meta_count;
};

template <bool _no_field_names, class ProcessorsType, class CoreU,
          class SchemaType>
void build_vm_schema_field_erased(
    std::map<std::string, parsing::schema::Type>* _definitions,
    SchemaType* _schema, const std::string_view _name,
    const void* _default_field_ptr, const parsing::SchemaWrapperMeta* _metas,
    const std::size_t _meta_count) {
  parsing::build_named_tuple_field_schema_core<
      Reader, Writer, _no_field_names, ProcessorsType, CoreU>(
      _definitions, _schema, _name,
      static_cast<const CoreU*>(_default_field_ptr), _metas, _meta_count);
}

template <class ExtraFieldsT, class ProcessorsType>
parsing::schema::Type build_vm_extra_schema_erased(
    std::map<std::string, parsing::schema::Type>* _definitions) {
  using U = std::remove_cvref_t<typename std::remove_cvref_t<ExtraFieldsT>::Type>;
  return parsing::Parser<Reader, Writer, U, ProcessorsType>::to_schema(
      _definitions);
}

template <bool _no_field_names, bool _no_extra_fields, class SchemaType>
parsing::schema::Type to_schema_vm_common(
    std::map<std::string, parsing::schema::Type>* _definitions,
    const std::string_view* _names,
    const VmSchemaFieldEntry<SchemaType>* _entries,
    const void* const* _default_ptrs, const std::size_t _size,
    const std::size_t _num_schema_fields,
    parsing::schema::Type (*_extra_schema_fn)(
        std::map<std::string, parsing::schema::Type>*)) {
  SchemaType schema;
  if (_num_schema_fields > 0) schema.types_.reserve(_num_schema_fields);
  for (std::size_t i = 0; i < _size; ++i) {
    if (_entries[i].fn) {
      _entries[i].fn(_definitions, &schema, _names[i],
                     _default_ptrs ? _default_ptrs[i] : nullptr,
                     _entries[i].metas, _entries[i].meta_count);
    }
  }
  if constexpr (!_no_field_names) {
    if (_extra_schema_fn) {
      schema.additional_properties_ =
          std::make_shared<parsing::schema::Type>(_extra_schema_fn(_definitions));
    } else if constexpr (_no_extra_fields) {
      schema.additional_properties_ = false;
    }
  }
  return parsing::schema::Type{std::move(schema)};
}

// ---------------------------------------------------------------------------
// Per-struct compiled descriptor builder
// ---------------------------------------------------------------------------

template <class T, class ProcessorsType, VmDescMode _mode>
struct JsonStructDescBuilder {
  using CleanT = std::remove_cvref_t<T>;
  using CasePipeline = rfl::internal::direct_case_pipeline_t<ProcessorsType>;
  using Names = rfl::internal::DirectFieldNames<CleanT, CasePipeline>;
  using FieldList = flattened_field_type_list_t<CleanT>;
  using ExtraInfo = extra_fields_info<FieldList>;

  static constexpr std::size_t size_ = Names::size_;
  static constexpr int pos_extra_fields_ = ExtraInfo::pos_;

  static_assert(ExtraInfo::count_ <= 1,
                "There can be at most one rfl::ExtraFields field per struct.");
  static_assert(pos_extra_fields_ == -1 ||
                    !rfl::internal::no_field_names_v<ProcessorsType>,
                "You cannot use the rfl::NoFieldNames processor if you are "
                "including rfl::ExtraFields.");

  template <class FieldT>
  static consteval FieldKind field_kind_of() noexcept {
    return classify_field_kind<FieldT, ProcessorsType, _mode>();
  }

  template <class... Fields>
  static consteval bool is_pure_local(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    return pos_extra_fields_ == -1 &&
           (true && ... &&
            (field_kind_of<Fields>() != FieldKind::Fallback &&
             field_kind_of<Fields>() != FieldKind::VecNestedStruct &&
             field_kind_of<Fields>() != FieldKind::MapStrNestedStruct &&
             !std::is_const_v<std::remove_reference_t<Fields>>));
  }

  template <class FieldT>
  static consteval FastBufMode field_fastbuf_mode() noexcept {
    constexpr FieldKind k = field_kind_of<FieldT>();
    if constexpr (k == FieldKind::Fallback) {
      return FastBufMode::Disabled;
    } else if constexpr (k == FieldKind::VecNestedStruct ||
                         k == FieldKind::MapStrNestedStruct) {
      return FastBufMode::CheckNested;
    } else if constexpr (k == FieldKind::NestedStruct) {
      using Sub = std::conditional_t<
          _mode == VmDescMode::Write,
          parsing::peeled_type_t<std::remove_cvref_t<FieldT>>,
          parsing::peeled_read_type_t<std::remove_cvref_t<FieldT>, Reader>>;
      return JsonStructDescBuilder<Sub, ProcessorsType, _mode>::kFastBufMode;
    } else {
      return FastBufMode::Direct;
    }
  }

  template <class... Fields>
  static consteval FastBufMode compute_fastbuf_mode(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    if constexpr (pos_extra_fields_ >= 0) {
      return FastBufMode::Disabled;
    } else {
      FastBufMode res = FastBufMode::Direct;
      const auto combine = [&res](const FastBufMode _m) {
        if (_m == FastBufMode::Disabled) res = FastBufMode::Disabled;
        else if (_m == FastBufMode::CheckNested && res == FastBufMode::Direct)
          res = FastBufMode::CheckNested;
      };
      (combine(field_fastbuf_mode<Fields>()), ...);
      return res;
    }
  }

  static constexpr FastBufMode kFastBufMode = compute_fastbuf_mode(FieldList{});

  template <class FieldT>
  static consteval bool field_can_inplace_read() noexcept {
    using CleanF = std::remove_cvref_t<FieldT>;
    if constexpr (std::is_const_v<std::remove_reference_t<FieldT>> ||
                  rfl::internal::is_default_val_v<CleanF>) {
      return false;
    } else if constexpr (field_kind_of<FieldT>() == FieldKind::Fallback) {
      return false;
    } else if constexpr (field_kind_of<FieldT>() == FieldKind::NestedStruct) {
      using Sub = parsing::peeled_read_type_t<CleanF, Reader>;
      return JsonStructDescBuilder<Sub, ProcessorsType, _mode>::kCanInplaceRead;
    } else {
      return true;
    }
  }

  template <class... Fields>
  static consteval bool compute_can_inplace_read(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    return pos_extra_fields_ < 0 &&
           std::is_default_constructible_v<CleanT> &&
           (true && ... && field_can_inplace_read<Fields>());
  }

  static constexpr bool kCanInplaceRead = compute_can_inplace_read(FieldList{});

  template <class... Fields>
  static consteval bool compute_has_non_trivial_dtor(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    return !std::is_trivially_destructible_v<CleanT> ||
           (false || ... ||
            !std::is_trivially_destructible_v<
                std::remove_all_extents_t<std::remove_cvref_t<Fields>>>);
  }

  static consteval DestroyStructFn make_destroy_struct_fn() noexcept {
    if constexpr (!std::is_trivially_destructible_v<CleanT> &&
                  std::is_destructible_v<CleanT>) {
      return &destroy_struct_erased<CleanT>;
    } else {
      return nullptr;
    }
  }

  template <class FieldT>
  static consteval bool is_opt_fallback_field() noexcept {
    if constexpr (_mode != VmDescMode::Write || size_ > 64) {
      return false;
    } else {
      using CleanF = std::remove_cvref_t<FieldT>;
      using CoreW = parsing::peeled_type_t<CleanF>;
      return field_kind_of<FieldT>() == FieldKind::Fallback &&
             !rfl::internal::is_extra_fields_v<CleanF> &&
             parsing::is_optional_v<CoreW> &&
             !parsing::is_required<CoreW, false>();
    }
  }

  template <class... Fields>
  static consteval std::size_t count_opt_fallback_fields(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    return (std::size_t{0} + ... +
            (is_opt_fallback_field<Fields>() ? std::size_t{1} : std::size_t{0}));
  }

  static constexpr std::size_t kOptFallbackCount =
      count_opt_fallback_fields(FieldList{});

  template <class FieldT>
  static RFL_ALWAYS_INLINE std::uint64_t opt_fb_bit(
      const void* _ptr, const std::size_t _idx) noexcept {
    if constexpr (is_opt_fallback_field<FieldT>()) {
      using CoreW = parsing::peeled_type_t<std::remove_cvref_t<FieldT>>;
      return static_cast<const CoreW*>(_ptr)->has_value()
                 ? (std::uint64_t{1} << _idx)
                 : std::uint64_t{0};
    } else {
      return 0;
    }
  }

  template <class... Fields, std::size_t... _is>
  static RFL_ALWAYS_INLINE std::uint64_t compute_opt_fb_mask(
      rfl::internal::MemberTypeList<Fields...>,
      const std::array<const void*, size_>& _ptrs,
      std::index_sequence<_is...>) noexcept {
    return (std::uint64_t{0} | ... | opt_fb_bit<Fields>(_ptrs[_is], _is));
  }

  static std::uint64_t opt_fallback_mask_erased(const void* _src) noexcept {
    const auto& obj = *static_cast<const CleanT*>(_src);
    const auto ptrs = collect_flattened_ptrs(
        obj, [](const auto& _ref) noexcept { return peel_const_void_ptr(_ref); });
    return compute_opt_fb_mask(FieldList{}, ptrs,
                               std::make_index_sequence<size_>{});
  }

  static consteval OptFallbackMaskFn make_opt_fallback_mask_fn() noexcept {
    if constexpr (kOptFallbackCount >= 2) {
      return &opt_fallback_mask_erased;
    } else {
      return nullptr;
    }
  }

  template <class FieldT>
  static consteval std::uint8_t make_field_flags(
      const std::string_view _name) noexcept {
    using CleanF = std::remove_cvref_t<FieldT>;
    std::uint8_t flags = VmFieldFlag::kNone;
    if constexpr (!parsing::is_required<CleanF, false>()) flags |= VmFieldFlag::kOptional;
    if constexpr (std::is_const_v<std::remove_reference_t<FieldT>>) flags |= VmFieldFlag::kConst;
    if constexpr (rfl::internal::is_default_val_v<CleanF>) flags |= VmFieldFlag::kDefaultVal;
    if constexpr (rfl::internal::is_extra_fields_v<CleanF>) flags |= VmFieldFlag::kExtraFields;
    if (is_simple_json_key(_name)) flags |= VmFieldFlag::kNameSimple;
    if constexpr (kOptFallbackCount >= 2 && is_opt_fallback_field<FieldT>()) {
      flags |= VmFieldFlag::kOptFallback;
    }
    return flags;
  }

  template <class FieldT>
  static const void* make_field_extra() noexcept {
    using CleanF = std::remove_cvref_t<FieldT>;
    using CoreT = std::conditional_t<
        _mode == VmDescMode::Write, parsing::peeled_type_t<CleanF>,
        parsing::peeled_read_type_t<CleanF, Reader>>;
    constexpr FieldKind k = field_kind_of<FieldT>();
    if constexpr (k == FieldKind::NestedStruct) {
      return static_cast<const void*>(
          get_json_struct_desc<CoreT, ProcessorsType, _mode>());
    } else if constexpr (k == FieldKind::VecNestedStruct) {
      using ElemT = typename std_vector_elem<CoreT>::elem_type;
      constexpr bool ci =
          (_mode != VmDescMode::Write) &&
          JsonStructDescBuilder<ElemT, ProcessorsType, _mode>::kCanInplaceRead;
      return &VecStructOpsStorage<ElemT, ProcessorsType, _mode, ci>::kOps;
    } else if constexpr (k == FieldKind::MapStrNestedStruct) {
      using ValT = typename std_map_str_val<CoreT>::val_type;
      constexpr bool ci =
          (_mode != VmDescMode::Write) &&
          JsonStructDescBuilder<ValT, ProcessorsType, _mode>::kCanInplaceRead;
      return &MapStructOpsStorage<ValT, ProcessorsType, _mode, ci>::kOps;
    } else if constexpr (k == FieldKind::SingleLiteral) {
      return &single_literal_info<CoreT>::kDesc;
    } else if constexpr (k == FieldKind::Fallback) {
      if constexpr (_mode == VmDescMode::Write &&
                    !rfl::internal::is_extra_fields_v<CleanF>) {
        // Deduplicate Write fallback ops across peeled wrapper strings.
        return &FallbackOpsStorage<CoreT, ProcessorsType, _mode>::kOps;
      } else {
        // Includes rfl::ExtraFields so missing_uninit & destroy run cleanly.
        return &FallbackOpsStorage<FieldT, ProcessorsType, _mode>::kOps;
      }
    } else {
      return nullptr;
    }
  }

  static const JsonExtraOps* make_extra_ops() noexcept {
    if constexpr (pos_extra_fields_ >= 0) {
      using ExtraT = typename ExtraInfo::template nth_t<pos_extra_fields_>;
      return &ExtraOpsStorage<ExtraT, ProcessorsType, _mode>::kOps;
    } else {
      return nullptr;
    }
  }

  template <class... Fields, std::size_t... _is>
  static std::array<JsonFieldDesc, size_> build_fields_array(
      rfl::internal::MemberTypeList<Fields...>,
      std::index_sequence<_is...>) noexcept {
    alignas(CleanT) unsigned char storage[sizeof(CleanT)]{};
    CleanT* base_obj = rfl::internal::ptr_cast<CleanT*>(&storage);
    const char* base_addr = reinterpret_cast<const char*>(base_obj);
    const auto ptrs = collect_flattened_ptrs(
        *base_obj, []<class FieldT>(FieldT& _ref) noexcept -> const void* {
          if constexpr (_mode == VmDescMode::Write ||
                        field_kind_of<FieldT>() != FieldKind::Fallback) {
            return peel_const_void_ptr(_ref);
          } else {
            return static_cast<const void*>(std::addressof(_ref));
          }
        });
    return std::array<JsonFieldDesc, size_>{JsonFieldDesc{
        Names::names_[_is].data(),
        static_cast<std::uint32_t>(Names::names_[_is].size()),
        static_cast<std::uint32_t>(static_cast<const char*>(ptrs[_is]) -
                                   base_addr),
        field_kind_of<Fields>(),
        make_field_flags<Fields>(Names::names_[_is]),
        0,
        make_field_extra<Fields>(),
    }...};
  }

  static const JsonStructDesc* get() noexcept {
    static const auto kFields = build_fields_array(
        FieldList{}, std::make_index_sequence<size_>{});
    static const JsonStructDesc kDesc{
        static_cast<std::uint32_t>(sizeof(CleanT)),
        static_cast<std::uint32_t>(alignof(CleanT)),
        static_cast<std::uint32_t>(size_),
        static_cast<std::int32_t>(pos_extra_fields_),
        kFastBufMode,
        compute_has_non_trivial_dtor(FieldList{}),
        rfl::internal::has_default_val_v<CleanT>,
        0,
        kFields.data(),
        (size_ > 8) ? Names::sorted_indices_.data() : nullptr,
        make_extra_ops(),
        make_destroy_struct_fn(),
        make_opt_fallback_mask_fn(),
    };
    return &kDesc;
  }
};

/// Canonicalizes processors to just the case-transform pipeline for pure VM
/// structs so `read`, `read_with_default`, `write`, `FailFast`,
/// `NoExtraFields`, `NoOptionals`, `NoFieldNames`, `DefaultIfMissing` share
/// ONE `JsonStructDesc` per `(CleanT, CasePipeline)`.
template <class CasePipeline>
struct canonical_case_processors {
  static constexpr bool eligible = false;
  using type = Processors<>;
};

template <>
struct canonical_case_processors<rfl::internal::DirectCasePipeline<>> {
  static constexpr bool eligible = true;
  using type = Processors<>;
};

template <rfl::internal::DirectCaseOp Op>
struct canonical_case_processors<rfl::internal::DirectCasePipeline<Op>> {
  static constexpr bool eligible = true;
  using type = std::conditional_t<
      Op == rfl::internal::DirectCaseOp::snake_to_camel,
      Processors<SnakeCaseToCamelCase>,
      std::conditional_t<
          Op == rfl::internal::DirectCaseOp::snake_to_pascal,
          Processors<SnakeCaseToPascalCase>,
          std::conditional_t<
              Op == rfl::internal::DirectCaseOp::camel_to_snake,
              Processors<CamelCaseToSnakeCase>,
              std::conditional_t<
                  Op == rfl::internal::DirectCaseOp::snake_to_kebab,
                  Processors<SnakeCaseToKebabCase>, Processors<ToAllCaps>>>>>;
};

template <class T, class ProcessorsType, VmDescMode _mode>
inline const JsonStructDesc* get_json_struct_desc() noexcept {
  using CleanT = std::remove_cvref_t<T>;
  using Canon =
      canonical_case_processors<rfl::internal::direct_case_pipeline_t<ProcessorsType>>;
  using Probe = JsonStructDescBuilder<CleanT, ProcessorsType, _mode>;
  if constexpr (Canon::eligible && Probe::kFastBufMode == FastBufMode::Direct &&
                Probe::is_pure_local(typename Probe::FieldList{})) {
    return JsonStructDescBuilder<CleanT, typename Canon::type,
                                 VmDescMode::Write>::get();
  } else {
    return Probe::get();
  }
}

/// JSON-specialized struct parser backed by the compiled `FieldKind` VM in
/// `libreflectcpp`, plus direct descriptor-table `to_schema`.
template <class T, class ProcessorsType>
struct JsonVmStructParser {
  using CleanT = std::remove_cvref_t<T>;
  using InputVarType = typename Reader::InputVarType;
  using CasePipeline = rfl::internal::direct_case_pipeline_t<ProcessorsType>;
  using Names = rfl::internal::DirectFieldNames<CleanT, CasePipeline>;
  using FieldList = flattened_field_type_list_t<CleanT>;
  using ExtraInfo = extra_fields_info<FieldList>;

  static constexpr std::size_t size_ = Names::size_;
  static constexpr int pos_extra_fields_ = ExtraInfo::pos_;
  static constexpr bool no_field_names_ =
      rfl::internal::no_field_names_v<ProcessorsType>;
  static constexpr bool no_extra_fields_ =
      rfl::internal::no_extra_fields_v<ProcessorsType>;
  static constexpr std::uint32_t kProcFlags =
      make_vm_proc_flags<ProcessorsType>();

  using SchemaType = std::conditional_t<no_field_names_,
                                        parsing::schema::Type::Tuple,
                                        parsing::schema::Type::Object>;
  using SchemaFn = void (*)(std::map<std::string, parsing::schema::Type>*,
                            SchemaType*, std::string_view, const void*,
                            const parsing::SchemaWrapperMeta*, std::size_t);

  static RFL_NOINLINE Result<CleanT> read(const Reader&,
                                          const InputVarType& _var) {
    return finish_uninit_read([&_var](void* _buf, const JsonStructDesc* _desc) {
      return read_vm_json_val_uninit(static_cast<const void*>(_var.val_), _buf,
                                     _desc, kProcFlags);
    });
  }

  static RFL_NOINLINE std::optional<Error> read_with_default(
      const Reader&, const InputVarType& _var, CleanT* _target) {
    constexpr bool kCheckRequired =
        rfl::internal::has_default_val_v<CleanT> &&
        !rfl::internal::default_if_missing_v<ProcessorsType>;
    return read_vm_json_val_default(
        static_cast<const void*>(_var.val_), _target,
        get_json_struct_desc<CleanT, ProcessorsType, VmDescMode::ReadDefault>(),
        kProcFlags, kCheckRequired);
  }

  template <class P>
  static RFL_NOINLINE void write(const Writer& _w, const CleanT& _val,
                                 const P& _parent) {
    const JsonStructDesc* desc =
        get_json_struct_desc<CleanT, ProcessorsType, VmDescMode::Write>();
    using ParentType = parsing::Parent<Writer>;
    using CleanP = std::remove_cvref_t<P>;
    if constexpr (std::is_same_v<CleanP, typename ParentType::Root>) {
      write_vm_json_dom(&_w, &_val, desc, kProcFlags, VmDomParentKind::Root, {},
                        nullptr);
    } else if constexpr (std::is_same_v<CleanP, typename ParentType::Object>) {
      write_vm_json_dom(&_w, &_val, desc, kProcFlags, VmDomParentKind::Object,
                        _parent.name_, _parent.obj_);
    } else if constexpr (std::is_same_v<CleanP, typename ParentType::Array>) {
      write_vm_json_dom(&_w, &_val, desc, kProcFlags, VmDomParentKind::Array,
                        {}, _parent.arr_);
    } else {
      static_assert(rfl::always_false_v<CleanP>, "Unsupported parent type.");
    }
  }

  static parsing::schema::Type to_schema(
      std::map<std::string, parsing::schema::Type>* _definitions,
      const CleanT* _defaults = nullptr) {
    static constexpr std::size_t kNumSchemaFields =
        count_schema_fields(FieldList{});
    static constexpr std::size_t kTotalMetas =
        count_total_schema_metas(FieldList{});
    const VmSchemaFieldEntry<SchemaType>* entries_ptr = nullptr;
    if constexpr (kTotalMetas > 0) {
      static constexpr auto kAllMetas =
          make_schema_metas_array<kTotalMetas>(FieldList{});
      static constexpr auto kEntries =
          make_schema_table(FieldList{}, kAllMetas.data());
      entries_ptr = kEntries.data();
    } else {
      static constexpr auto kEntries = make_schema_table(FieldList{}, nullptr);
      entries_ptr = kEntries.data();
    }
    if (_defaults != nullptr) {
      const auto default_ptrs = collect_flattened_ptrs(
          *_defaults, [](const auto& _ref) noexcept {
            return peel_const_void_ptr(_ref);
          });
      return to_schema_vm_common<no_field_names_, no_extra_fields_, SchemaType>(
          _definitions, Names::names_.data(), entries_ptr, default_ptrs.data(),
          size_, kNumSchemaFields, make_extra_schema_fn());
    }
    return to_schema_vm_common<no_field_names_, no_extra_fields_, SchemaType>(
        _definitions, Names::names_.data(), entries_ptr, nullptr, size_,
        kNumSchemaFields, make_extra_schema_fn());
  }

  static RFL_NOINLINE Result<CleanT> read_str(
      const std::string_view _json_str, const std::uint32_t _yyjson_flags) {
    if constexpr (rfl::internal::default_if_missing_v<ProcessorsType> ||
                  rfl::internal::has_default_val_v<CleanT>) {
      static_assert(!rfl::internal::has_default_val_v<CleanT> ||
                        requires { CleanT{}; },
                    "A struct with rfl::DefaultVal fields must be "
                    "default-constructible, because the default values come "
                    "from a default-constructed instance.");
      try {
        auto t = CleanT{};
        try {
          constexpr bool kCheckRequired =
              rfl::internal::has_default_val_v<CleanT> &&
              !rfl::internal::default_if_missing_v<ProcessorsType>;
          auto err = read_vm_json_str_default(
              _json_str, _yyjson_flags, &t,
              get_json_struct_desc<CleanT, ProcessorsType,
                                   VmDescMode::ReadDefault>(),
              kProcFlags, kCheckRequired);
          if (err) [[unlikely]] return error(std::move(*err));
          return Result<CleanT>(std::move(t));
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while reading struct with defaults.");
        }
      } catch (const std::exception& e) {
        return error(default_construction_error(e.what()));
      } catch (...) {
        return error(default_construction_error("unknown exception"));
      }
    } else {
      return finish_uninit_read([&](void* _buf, const JsonStructDesc* _desc) {
        return read_vm_json_str_uninit(_json_str, _yyjson_flags, _buf, _desc,
                                       kProcFlags);
      });
    }
  }

  static std::string write_str(const CleanT& _obj,
                               const std::uint32_t _yyjson_flags) {
    return write_vm_json_str(
        &_obj, get_json_struct_desc<CleanT, ProcessorsType, VmDescMode::Write>(),
        kProcFlags, _yyjson_flags);
  }

  static void write_stream(const CleanT& _obj,
                           const std::uint32_t _yyjson_flags,
                           std::ostream& _stream) {
    write_vm_json_stream(
        &_obj, get_json_struct_desc<CleanT, ProcessorsType, VmDescMode::Write>(),
        kProcFlags, _yyjson_flags, _stream);
  }

 private:
  struct ConstructedGuard {
    CleanT* ptr;
    ~ConstructedGuard() noexcept { ptr->~CleanT(); }
  };

  template <class ReadFn>
  static Result<CleanT> finish_uninit_read(ReadFn&& _read_fn) {
    const JsonStructDesc* desc =
        get_json_struct_desc<CleanT, ProcessorsType, VmDescMode::ReadUninit>();
    alignas(CleanT) unsigned char buf[sizeof(CleanT)];
    if (auto err = _read_fn(buf, desc)) [[unlikely]] {
      return error(std::move(*err));
    }
    auto* ptr = std::launder(reinterpret_cast<CleanT*>(buf));
    if constexpr (std::is_trivially_destructible_v<CleanT>) {
      return Result<CleanT>(std::move(*ptr));
    } else {
      const ConstructedGuard guard{ptr};
      return Result<CleanT>(std::move(*ptr));
    }
  }

  template <class FieldT>
  static consteval bool is_schema_field() noexcept {
    using CoreU = parsing::peeled_type_t<std::remove_cvref_t<FieldT>>;
    return !rfl::internal::is_skip_v<CoreU> &&
           !rfl::internal::is_extra_fields_v<CoreU>;
  }

  template <class FieldT>
  static consteval SchemaFn make_schema_fn() noexcept {
    using CoreU = parsing::peeled_type_t<std::remove_cvref_t<FieldT>>;
    if constexpr (!is_schema_field<FieldT>()) {
      return nullptr;
    } else {
      return &build_vm_schema_field_erased<no_field_names_, ProcessorsType,
                                           CoreU, SchemaType>;
    }
  }

  template <class... Fields>
  static consteval std::size_t count_schema_fields(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    return (std::size_t{0} + ... +
            (is_schema_field<Fields>() ? std::size_t{1} : std::size_t{0}));
  }

  template <class... Fields>
  static consteval std::size_t count_total_schema_metas(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    return (std::size_t{0} + ... +
            parsing::peel_transparent_traits<
                std::remove_cvref_t<Fields>>::schema_meta_count);
  }

  template <std::size_t _total, class... Fields>
  static consteval auto make_schema_metas_array(
      rfl::internal::MemberTypeList<Fields...>) noexcept {
    std::array<parsing::SchemaWrapperMeta, _total> out{};
    std::size_t pos = 0;
    const auto append = [&out, &pos]<class F>() {
      using CleanF = std::remove_cvref_t<F>;
      if constexpr (parsing::peel_transparent_traits<CleanF>::schema_meta_count >
                    0) {
        parsing::append_field_schema_metas<CleanF>(out.data(), pos);
      }
    };
    (append.template operator()<Fields>(), ...);
    return out;
  }

  template <class... Fields>
  static consteval auto make_schema_table(
      rfl::internal::MemberTypeList<Fields...>,
      const parsing::SchemaWrapperMeta* _all_metas) noexcept {
    constexpr std::array<SchemaFn, sizeof...(Fields)> fns = {
        make_schema_fn<Fields>()...};
    constexpr std::array<std::size_t, sizeof...(Fields)> counts = {
        parsing::peel_transparent_traits<
            std::remove_cvref_t<Fields>>::schema_meta_count...};
    std::array<VmSchemaFieldEntry<SchemaType>, sizeof...(Fields)> table{};
    std::size_t meta_pos = 0;
    for (std::size_t i = 0; i < sizeof...(Fields); ++i) {
      table[i] = {fns[i], counts[i] > 0 ? (_all_metas + meta_pos) : nullptr,
                  counts[i]};
      meta_pos += counts[i];
    }
    return table;
  }

  static consteval parsing::schema::Type (*make_extra_schema_fn() noexcept)(
      std::map<std::string, parsing::schema::Type>*) {
    if constexpr (pos_extra_fields_ >= 0) {
      using ExtraT = typename ExtraInfo::template nth_t<pos_extra_fields_>;
      return &build_vm_extra_schema_erased<ExtraT, ProcessorsType>;
    } else {
      return nullptr;
    }
  }

  RFL_COLD static Error default_construction_error(const char* _what) {
    return Error("Could not default-construct " + type_name_t<CleanT>().str() +
                 ", which is required because " +
                 (rfl::internal::has_default_val_v<CleanT>
                      ? "it contains rfl::DefaultVal"
                      : "it is read with rfl::DefaultIfMissing") +
                 ". Give every field a valid default value. Original error: " +
                 _what);
  }
};

}  // namespace rfl::json::internal

namespace rfl::parsing {

template <class T, class ProcessorsType>
struct FormatStructParser<json::Reader, json::Writer, T, ProcessorsType> {
  static constexpr bool enabled =
      json::internal::is_json_vm_struct_v<T, ProcessorsType>;
  using Impl = json::internal::JsonVmStructParser<T, ProcessorsType>;

  static auto read(const json::Reader& _r,
                   const typename json::Reader::InputVarType& _var) {
    return Impl::read(_r, _var);
  }

  static auto read_with_default(
      const json::Reader& _r, const typename json::Reader::InputVarType& _var,
      std::remove_cvref_t<T>* _target) {
    return Impl::read_with_default(_r, _var, _target);
  }

  template <class P>
  static void write(const json::Writer& _w, const std::remove_cvref_t<T>& _val,
                    const P& _parent) {
    Impl::write(_w, _val, _parent);
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions,
      const std::remove_cvref_t<T>* _defaults = nullptr) {
    return Impl::to_schema(_definitions, _defaults);
  }
};

}  // namespace rfl::parsing

#endif
