#ifndef RFL_CAPNPROTO_DIRECTPLAN_HPP_
#define RFL_CAPNPROTO_DIRECTPLAN_HPP_

#include <capnp/schema.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../Variant.hpp"
#include "../Vectorstring.hpp"
#include "../common.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/bind_to_tuple.hpp"
#include "../internal/enums/is_scoped_enum.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_default_val_v.hpp"
#include "../internal/is_deprecated.hpp"
#include "../internal/is_description.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_field.hpp"
#include "../internal/is_flatten_field.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/is_named_tuple.hpp"
#include "../internal/is_rename.hpp"
#include "../internal/is_skip.hpp"
#include "../internal/is_validator.hpp"

namespace rfl {
template <internal::StringLiteral _name, class T>
struct Rename;
template <internal::StringLiteral _description, class T>
struct Description;
template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;
template <internal::StringLiteral _name, class T>
struct Short;
}  // namespace rfl

namespace rfl::internal::capnproto {

/// Cap'n Proto wire slot kind extracted from capnp::StructSchema for upfront
/// structural validation against the C++ target type.
enum class WireKind : std::uint8_t {
  Void = 0,
  Bool = 1,
  Int8 = 2,
  Int16 = 3,
  Int32 = 4,
  Int64 = 5,
  UInt8 = 6,
  UInt16 = 7,
  UInt32 = 8,
  UInt64 = 9,
  Float32 = 10,
  Float64 = 11,
  Enum = 12,
  Text = 13,
  Data = 14,
  List = 15,
  Struct = 16,
  InlineUnion = 17,
};

inline constexpr std::string_view wire_kind_name(const WireKind _k) noexcept {
  switch (_k) {
    case WireKind::Void:
      return "Void";
    case WireKind::Bool:
      return "Bool";
    case WireKind::Int8:
      return "Int8";
    case WireKind::Int16:
      return "Int16";
    case WireKind::Int32:
      return "Int32";
    case WireKind::Int64:
      return "Int64";
    case WireKind::UInt8:
      return "UInt8";
    case WireKind::UInt16:
      return "UInt16";
    case WireKind::UInt32:
      return "UInt32";
    case WireKind::UInt64:
      return "UInt64";
    case WireKind::Float32:
      return "Float32";
    case WireKind::Float64:
      return "Float64";
    case WireKind::Enum:
      return "Enum";
    case WireKind::Text:
      return "Text";
    case WireKind::Data:
      return "Data";
    case WireKind::List:
      return "List";
    case WireKind::Struct:
      return "Struct";
    case WireKind::InlineUnion:
      return "InlineUnion";
  }
  return "Unknown";
}

/// Runtime slot metadata extracted once from capnp::StructSchema.
struct SlotPlan {
  std::uint32_t offset = 0;       // Data element offset or pointer index.
  std::uint32_t disc_offset = 0;  // 16-bit element offset for inline unions.
  std::uint32_t union_start = 0;  // Start index in CompiledPlan::union_slots.
  std::uint32_t child_node = 0;   // Target node index in CompiledPlan::nodes.
  std::uint16_t union_count = 0;  // Union member count or Enum enumerant count.
  WireKind wire_kind = WireKind::Void;
  WireKind list_leaf_kind = WireKind::Void;
  std::uint8_t list_depth = 0;
};

/// Runtime struct or standalone-union layout extracted from capnp::StructSchema.
struct NodePlan {
  std::uint16_t data_words = 0;
  std::uint16_t pointer_count = 0;
  std::uint32_t disc_offset = 0;  // 16-bit element offset (standalone unions).
  std::uint32_t slot_start = 0;   // Start index in CompiledPlan::slots.
  std::uint32_t slot_count = 0;   // Field count (struct) or alt count (union).
  bool is_standalone_union = false;
};

/// Flat, L1-friendly layout table compiled once per Schema from libcapnpc.
struct CompiledPlan {
  std::vector<NodePlan> nodes;
  std::vector<SlotPlan> slots;
  std::vector<SlotPlan> union_slots;
};

/// Walks a compiled Cap'n Proto StructSchema and extracts all struct sizes,
/// field offsets, union discriminants, wire kinds, and child-node indices.
RFL_API std::shared_ptr<const CompiledPlan> compile_direct_plan(
    const capnp::StructSchema& _root_schema);

/// Type classification for direct Cap'n Proto wire encoding/decoding.
enum class ValueCategory : std::uint8_t {
  Scalar = 0,
  Enum = 1,
  Literal = 2,
  String = 3,
  Bytes = 4,
  Vector = 5,
  Array = 6,
  Map = 7,
  OptionalLike = 8,
  VariantLike = 9,
  Struct = 10,
  Unsupported = 11,
};

// ---------------------------------------------------------------------------
// Recursive transparent metadata wrapper unwrapping
// ---------------------------------------------------------------------------

template <class Outer, class Inner>
inline constexpr bool can_direct_unwrap_v =
    !std::is_reference_v<Inner> && !std::is_const_v<Inner> &&
    !std::is_volatile_v<Inner> && !rfl::internal::has_read_reflector<Outer> &&
    !rfl::internal::has_write_reflector<Outer>;

template <class T>
struct direct_unwrap_step {
  static constexpr bool unwrapped = false;
  using type = T;
};

template <rfl::internal::StringLiteral _name, class Inner>
struct direct_unwrap_step<rfl::Rename<_name, Inner>> {
  using Outer = rfl::Rename<_name, Inner>;
  static constexpr bool unwrapped = can_direct_unwrap_v<Outer, Inner>;
  using type = std::conditional_t<unwrapped, Inner, Outer>;
};

template <rfl::internal::StringLiteral _desc, class Inner>
struct direct_unwrap_step<rfl::Description<_desc, Inner>> {
  using Outer = rfl::Description<_desc, Inner>;
  static constexpr bool unwrapped = can_direct_unwrap_v<Outer, Inner>;
  using type = std::conditional_t<unwrapped, Inner, Outer>;
};

template <rfl::internal::StringLiteral _msg, rfl::internal::StringLiteral _desc,
          class Inner>
struct direct_unwrap_step<rfl::Deprecated<_msg, _desc, Inner>> {
  using Outer = rfl::Deprecated<_msg, _desc, Inner>;
  static constexpr bool unwrapped = can_direct_unwrap_v<Outer, Inner>;
  using type = std::conditional_t<unwrapped, Inner, Outer>;
};

template <rfl::internal::StringLiteral _name, class Inner>
struct direct_unwrap_step<rfl::Short<_name, Inner>> {
  using Outer = rfl::Short<_name, Inner>;
  static constexpr bool unwrapped = can_direct_unwrap_v<Outer, Inner>;
  using type = std::conditional_t<unwrapped, Inner, Outer>;
};

template <class T, bool Active = direct_unwrap_step<T>::unwrapped>
struct direct_unwrap_all {
  using type = T;
};

template <class T>
struct direct_unwrap_all<T, true> {
  using type = typename direct_unwrap_all<
      std::remove_cvref_t<typename direct_unwrap_step<T>::type>>::type;
};

template <class T>
using direct_unwrapped_t =
    typename direct_unwrap_all<std::remove_cvref_t<T>>::type;

template <class T>
RFL_ALWAYS_INLINE const direct_unwrapped_t<T>& direct_unwrap_cref(
    const T& _val) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (direct_unwrap_step<U>::unwrapped) {
    return direct_unwrap_cref(_val.value());
  } else {
    return _val;
  }
}

template <class T>
RFL_ALWAYS_INLINE direct_unwrapped_t<T>& direct_unwrap_mref(T& _val) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (direct_unwrap_step<U>::unwrapped) {
    return direct_unwrap_mref(_val.value());
  } else {
    return _val;
  }
}

// ---------------------------------------------------------------------------
// Type-trait helpers
// ---------------------------------------------------------------------------

template <class... Ts>
struct TypeList {};

template <class T, class List>
struct type_in_list : std::false_type {};

template <class T, class... Ts>
struct type_in_list<T, TypeList<Ts...>>
    : std::bool_constant<(std::is_same_v<T, Ts> || ...)> {};

template <class T, class List>
struct prepend_type;

template <class T, class... Ts>
struct prepend_type<T, TypeList<Ts...>> {
  using type = TypeList<T, Ts...>;
};

template <class T>
struct is_std_vector : std::false_type {};

template <class T, class Alloc>
struct is_std_vector<std::vector<T, Alloc>> : std::true_type {};

template <class T>
struct is_std_array : std::false_type {};

template <class T, std::size_t N>
struct is_std_array<std::array<T, N>> : std::true_type {};

template <class T>
struct is_std_tuple : std::false_type {};

template <class... Ts>
struct is_std_tuple<std::tuple<Ts...>> : std::true_type {};

template <class T>
struct is_rfl_tuple : std::false_type {};

template <class... Ts>
struct is_rfl_tuple<rfl::Tuple<Ts...>> : std::true_type {};

template <class T>
struct is_string_map : std::false_type {};

template <class V, class Comp, class Alloc>
struct is_string_map<std::map<std::string, V, Comp, Alloc>> : std::true_type {
  using mapped_type = V;
  static constexpr bool is_ordered = true;
};

template <class V, class Hash, class Eq, class Alloc>
struct is_string_map<std::unordered_map<std::string, V, Hash, Eq, Alloc>>
    : std::true_type {
  using mapped_type = V;
  static constexpr bool is_ordered = false;
};

template <class T>
struct is_optional_like : std::false_type {};

template <class T>
struct is_optional_like<std::optional<T>> : std::true_type {
  using inner_type = T;
  static constexpr std::uint8_t kind = 0;  // std::optional
};

template <class T>
struct is_optional_like<std::unique_ptr<T>> : std::true_type {
  using inner_type = T;
  static constexpr std::uint8_t kind = 1;  // std::unique_ptr
};

template <class T>
struct is_optional_like<std::shared_ptr<T>> : std::true_type {
  using inner_type = T;
  static constexpr std::uint8_t kind = 2;  // std::shared_ptr
};

template <class T>
struct is_variant_like : std::false_type {};

template <class... Ts>
struct is_variant_like<std::variant<Ts...>> : std::true_type {
  using alternatives = TypeList<Ts...>;
  static constexpr std::size_t size = sizeof...(Ts);
  static constexpr bool is_rfl_variant = false;
};

template <class... Ts>
struct is_variant_like<rfl::Variant<Ts...>> : std::true_type {
  using alternatives = TypeList<Ts...>;
  static constexpr std::size_t size = sizeof...(Ts);
  static constexpr bool is_rfl_variant = true;
};

template <class T>
inline constexpr bool is_direct_scalar_v =
    std::is_same_v<T, bool> || std::is_same_v<T, std::int32_t> ||
    std::is_same_v<T, std::int64_t> || std::is_same_v<T, std::uint32_t> ||
    std::is_same_v<T, std::uint64_t> || std::is_same_v<T, float> ||
    std::is_same_v<T, double> ||
    (std::is_integral_v<T> && sizeof(T) <= sizeof(std::int32_t) &&
     !std::is_same_v<T, wchar_t> && !std::is_same_v<T, char16_t> &&
     !std::is_same_v<T, char32_t>);

template <class T>
constexpr bool is_direct_enum() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_enum_v<U> && !std::is_same_v<U, std::byte>) {
    return rfl::internal::enums::is_scoped_enum<U> &&
           !rfl::internal::has_read_reflector<U> &&
           !rfl::internal::has_write_reflector<U> &&
           (sizeof(std::underlying_type_t<U>) <= sizeof(std::int32_t));
  } else {
    return false;
  }
}

template <class T>
inline constexpr bool is_direct_enum_v = is_direct_enum<T>();

template <class T>
inline constexpr bool is_direct_bytes_v =
    std::is_same_v<T, rfl::Bytestring> || std::is_same_v<T, rfl::Vectorstring>;

template <class T>
concept DirectPlainAggregate =
    std::is_class_v<T> && std::is_aggregate_v<T> &&
    std::is_default_constructible_v<T> && !std::is_union_v<T> &&
    !std::is_polymorphic_v<T> && !rfl::internal::has_reflection_type_v<T> &&
    !rfl::internal::has_read_reflector<T> &&
    !rfl::internal::has_write_reflector<T> &&
    !rfl::internal::is_named_tuple_v<T> && !rfl::internal::is_literal_v<T> &&
    !rfl::internal::is_flatten_field_v<T> &&
    !rfl::internal::is_extra_fields_v<T> && !rfl::internal::is_field_v<T> &&
    !rfl::internal::is_rename_v<T> && !rfl::internal::is_description_v<T> &&
    !rfl::internal::is_deprecated_v<T> && !rfl::internal::is_default_val_v<T> &&
    !rfl::internal::is_validator_v<T> && !rfl::internal::is_skip_v<T> &&
    !is_std_array<T>::value && !is_std_tuple<T>::value &&
    !is_rfl_tuple<T>::value && !is_direct_bytes_v<T> &&
    !is_std_vector<T>::value && !is_string_map<T>::value &&
    !is_optional_like<T>::value && !is_variant_like<T>::value &&
    requires(T& _t) { rfl::internal::apply_to_fields(_t, [](auto&...) {}); };

template <class T>
constexpr ValueCategory classify_value() noexcept {
  using U = direct_unwrapped_t<T>;
  if constexpr (is_direct_scalar_v<U>) {
    return ValueCategory::Scalar;
  } else if constexpr (is_direct_enum_v<U>) {
    return ValueCategory::Enum;
  } else if constexpr (rfl::internal::is_literal_v<U>) {
    return ValueCategory::Literal;
  } else if constexpr (std::is_same_v<U, std::string>) {
    return ValueCategory::String;
  } else if constexpr (is_direct_bytes_v<U>) {
    return ValueCategory::Bytes;
  } else if constexpr (is_std_vector<U>::value) {
    return ValueCategory::Vector;
  } else if constexpr (is_std_array<U>::value) {
    return ValueCategory::Array;
  } else if constexpr (is_string_map<U>::value) {
    return ValueCategory::Map;
  } else if constexpr (is_optional_like<U>::value) {
    return ValueCategory::OptionalLike;
  } else if constexpr (is_variant_like<U>::value) {
    return ValueCategory::VariantLike;
  } else if constexpr (DirectPlainAggregate<U>) {
    return ValueCategory::Struct;
  } else {
    return ValueCategory::Unsupported;
  }
}

template <class T>
inline constexpr ValueCategory value_category_v = classify_value<T>();

template <class T>
inline constexpr bool is_inline_union_type_v =
    value_category_v<T> == ValueCategory::OptionalLike ||
    value_category_v<T> == ValueCategory::VariantLike;

template <class T>
inline constexpr bool is_scalar_value_v =
    value_category_v<T> == ValueCategory::Scalar ||
    value_category_v<T> == ValueCategory::Enum ||
    value_category_v<T> == ValueCategory::Literal;

/// Maps a C++ scalar type to the exact wire type emitted by to_schema.
template <class T>
struct wire_scalar_type {
  using type = std::int32_t;
};

template <>
struct wire_scalar_type<bool> {
  using type = bool;
};
template <>
struct wire_scalar_type<std::int32_t> {
  using type = std::int32_t;
};
template <>
struct wire_scalar_type<std::int64_t> {
  using type = std::int64_t;
};
template <>
struct wire_scalar_type<std::uint32_t> {
  using type = std::uint32_t;
};
template <>
struct wire_scalar_type<std::uint64_t> {
  using type = std::uint64_t;
};
template <>
struct wire_scalar_type<float> {
  using type = float;
};
template <>
struct wire_scalar_type<double> {
  using type = double;
};

template <class T>
using wire_scalar_t = typename wire_scalar_type<direct_unwrapped_t<T>>::type;

template <class T>
constexpr WireKind expected_scalar_wire_kind() noexcept {
  using U = direct_unwrapped_t<T>;
  constexpr auto cat = value_category_v<U>;
  if constexpr (cat == ValueCategory::Enum) {
    return WireKind::Int32;
  } else if constexpr (cat == ValueCategory::Literal) {
    return WireKind::Enum;
  } else {
    using W = wire_scalar_t<U>;
    if constexpr (std::is_same_v<W, bool>) {
      return WireKind::Bool;
    } else if constexpr (std::is_same_v<W, std::int32_t>) {
      return WireKind::Int32;
    } else if constexpr (std::is_same_v<W, std::int64_t>) {
      return WireKind::Int64;
    } else if constexpr (std::is_same_v<W, std::uint32_t>) {
      return WireKind::UInt32;
    } else if constexpr (std::is_same_v<W, std::uint64_t>) {
      return WireKind::UInt64;
    } else if constexpr (std::is_same_v<W, float>) {
      return WireKind::Float32;
    } else {
      return WireKind::Float64;
    }
  }
}

// ---------------------------------------------------------------------------
// Aggregate field list extraction (no NamedTuple instantiation)
// ---------------------------------------------------------------------------

struct DirectFieldTypesVisitor {
  template <class... Fs>
  constexpr auto operator()(Fs&...) const noexcept
      -> TypeList<std::remove_reference_t<Fs>...> {
    return {};
  }
};

template <class T>
using direct_field_list_t = decltype(rfl::internal::apply_to_fields(
    std::declval<T&>(), DirectFieldTypesVisitor{}));

// ---------------------------------------------------------------------------
// Coinductive cycle-safe eligibility trait (handles self/mutual recursion)
// ---------------------------------------------------------------------------

template <class T, class Visited>
struct is_direct_eligible_impl;

template <class List, class Visited>
struct all_direct_eligible;

template <class... Ts, class Visited>
struct all_direct_eligible<TypeList<Ts...>, Visited>
    : std::bool_constant<
          ((!std::is_const_v<Ts> && !std::is_reference_v<Ts> &&
            is_direct_eligible_impl<std::remove_cvref_t<Ts>, Visited>::value) &&
           ...)> {};

template <class T, class Visited>
struct is_direct_eligible_impl {
  static constexpr bool compute() noexcept {
    using U = direct_unwrapped_t<T>;
    constexpr auto cat = value_category_v<U>;

    if constexpr (cat == ValueCategory::Scalar || cat == ValueCategory::Enum ||
                  cat == ValueCategory::Literal ||
                  cat == ValueCategory::String || cat == ValueCategory::Bytes) {
      return true;
    } else if constexpr (cat == ValueCategory::Vector ||
                         cat == ValueCategory::Array) {
      return is_direct_eligible_impl<typename U::value_type, Visited>::value;
    } else if constexpr (cat == ValueCategory::Map) {
      return is_direct_eligible_impl<typename is_string_map<U>::mapped_type,
                                     Visited>::value;
    } else if constexpr (cat == ValueCategory::OptionalLike) {
      using Inner = typename is_optional_like<U>::inner_type;
      return is_direct_eligible_impl<Inner, Visited>::value;
    } else if constexpr (cat == ValueCategory::VariantLike) {
      if constexpr (is_variant_like<U>::size < 2) {
        return false;
      } else {
        using Alts = typename is_variant_like<U>::alternatives;
        return all_direct_eligible<Alts, Visited>::value;
      }
    } else if constexpr (cat == ValueCategory::Struct) {
      if constexpr (type_in_list<U, Visited>::value) {
        return true;
      } else {
        using NextVisited = typename prepend_type<U, Visited>::type;
        return all_direct_eligible<direct_field_list_t<U>, NextVisited>::value;
      }
    } else {
      return false;
    }
  }

  static constexpr bool value = compute();
};

template <class T>
inline constexpr bool is_direct_struct_root_v =
    (value_category_v<std::remove_cvref_t<T>> == ValueCategory::Struct) &&
    is_direct_eligible_impl<std::remove_cvref_t<T>, TypeList<>>::value;

template <class T, class... Ps>
inline constexpr bool can_use_direct_codec_v =
    (sizeof...(Ps) == 0) && is_direct_struct_root_v<std::remove_cvref_t<T>>;

// ---------------------------------------------------------------------------
// Upfront struct-vs-schema verification (clear errors during plan setup)
// ---------------------------------------------------------------------------

template <class T>
inline constexpr char direct_validate_tag_v = 0;

using DirectValidateVisited = std::vector<std::pair<const void*, std::uint32_t>>;

template <class T>
inline std::optional<rfl::Error> validate_direct_struct_node(
    const CompiledPlan& _plan, std::uint32_t _node_idx,
    DirectValidateVisited* _visited, const std::string& _path);

template <class T>
inline std::optional<rfl::Error> validate_direct_standalone_union_node(
    const CompiledPlan& _plan, std::uint32_t _node_idx,
    DirectValidateVisited* _visited, const std::string& _path);

template <class MapT>
inline std::optional<rfl::Error> validate_direct_map_node(
    const CompiledPlan& _plan, std::uint32_t _node_idx,
    DirectValidateVisited* _visited, const std::string& _path);

template <class T, bool InStruct>
inline std::optional<rfl::Error> validate_direct_slot(
    const CompiledPlan& _plan, const SlotPlan& _slot,
    DirectValidateVisited* _visited, const std::string& _path);

template <class T>
inline std::optional<rfl::Error> validate_direct_list_leaf(
    const CompiledPlan& _plan, const SlotPlan& _slot,
    const std::uint8_t _expected_depth, DirectValidateVisited* _visited,
    const std::string& _path) {
  using U = direct_unwrapped_t<T>;
  constexpr auto cat = value_category_v<U>;

  if constexpr (cat == ValueCategory::Vector || cat == ValueCategory::Array) {
    return validate_direct_list_leaf<typename U::value_type>(
        _plan, _slot, static_cast<std::uint8_t>(_expected_depth + 1), _visited,
        _path + "[]");
  } else {
    if (_slot.list_depth != _expected_depth) {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": list nesting depth " +
                        std::to_string(_slot.list_depth) +
                        " does not match C++ type (expected " +
                        std::to_string(_expected_depth) + ").");
    }
    if constexpr (is_scalar_value_v<U>) {
      constexpr WireKind expected = expected_scalar_wire_kind<U>();
      if (_slot.list_leaf_kind != expected) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": list element kind " +
                          std::string(wire_kind_name(_slot.list_leaf_kind)) +
                          " does not match expected " +
                          std::string(wire_kind_name(expected)) + ".");
      }
      if constexpr (cat == ValueCategory::Literal) {
        if (_slot.union_count != static_cast<std::uint16_t>(U::size())) {
          return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                            ": enum count " +
                            std::to_string(_slot.union_count) +
                            " does not match rfl::Literal size " +
                            std::to_string(U::size()) + ".");
        }
      }
      return std::nullopt;
    } else if constexpr (cat == ValueCategory::String) {
      if (_slot.list_leaf_kind != WireKind::Text) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": list element kind " +
                          std::string(wire_kind_name(_slot.list_leaf_kind)) +
                          " does not match expected Text.");
      }
      return std::nullopt;
    } else if constexpr (cat == ValueCategory::Bytes) {
      if (_slot.list_leaf_kind != WireKind::Data) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": list element kind " +
                          std::string(wire_kind_name(_slot.list_leaf_kind)) +
                          " does not match expected Data.");
      }
      return std::nullopt;
    } else if constexpr (cat == ValueCategory::Struct) {
      if (_slot.list_leaf_kind != WireKind::Struct) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": list element kind " +
                          std::string(wire_kind_name(_slot.list_leaf_kind)) +
                          " does not match expected Struct.");
      }
      return validate_direct_struct_node<U>(_plan, _slot.child_node, _visited,
                                            _path);
    } else if constexpr (cat == ValueCategory::Map) {
      if (_slot.list_leaf_kind != WireKind::Struct) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": map list element kind " +
                          std::string(wire_kind_name(_slot.list_leaf_kind)) +
                          " does not match expected Struct.");
      }
      return validate_direct_map_node<U>(_plan, _slot.child_node, _visited,
                                         _path);
    } else if constexpr (cat == ValueCategory::OptionalLike ||
                         cat == ValueCategory::VariantLike) {
      if (_slot.list_leaf_kind != WireKind::Struct) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": union list element kind " +
                          std::string(wire_kind_name(_slot.list_leaf_kind)) +
                          " does not match expected Struct.");
      }
      return validate_direct_standalone_union_node<U>(_plan, _slot.child_node,
                                                      _visited, _path);
    } else {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": unsupported list element type.");
    }
  }
}

template <class VariantT, bool InStruct, std::size_t... Is>
inline std::optional<rfl::Error> validate_direct_variant_members(
    const CompiledPlan& _plan, const SlotPlan* _members,
    const std::size_t _count, DirectValidateVisited* _visited,
    const std::string& _path, std::index_sequence<Is...>) {
  using U = direct_unwrapped_t<VariantT>;
  constexpr std::size_t K = sizeof...(Is);
  if (_count != K) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": union has " + std::to_string(_count) +
                      " alternatives, C++ variant has " + std::to_string(K) +
                      ".");
  }
  std::optional<rfl::Error> err;
  auto check_one = [&]<std::size_t I>() -> bool {
    if (err.has_value()) {
      return false;
    }
    if constexpr (is_variant_like<U>::is_rfl_variant) {
      using Alt = rfl::variant_alternative_t<I, U>;
      err = validate_direct_slot<Alt, InStruct>(
          _plan, _members[I], _visited, _path + ".alt" + std::to_string(I));
    } else {
      using Alt = std::variant_alternative_t<I, U>;
      err = validate_direct_slot<Alt, InStruct>(
          _plan, _members[I], _visited, _path + ".alt" + std::to_string(I));
    }
    return !err.has_value();
  };
  static_cast<void>((check_one.template operator()<Is>() && ...));
  return err;
}

template <class OptT, bool InStruct>
inline std::optional<rfl::Error> validate_direct_optional_members(
    const CompiledPlan& _plan, const SlotPlan* _members,
    const std::size_t _count, DirectValidateVisited* _visited,
    const std::string& _path) {
  using U = direct_unwrapped_t<OptT>;
  if (_count != 2) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": optional union has " + std::to_string(_count) +
                      " branches (expected 2).");
  }
  if (_members[1].wire_kind != WireKind::Void) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": optional None branch has kind " +
                      std::string(wire_kind_name(_members[1].wire_kind)) +
                      " (expected Void).");
  }
  using Inner = typename is_optional_like<U>::inner_type;
  return validate_direct_slot<Inner, InStruct>(_plan, _members[0], _visited,
                                               _path + ".some");
}

template <class T, bool InStruct>
inline std::optional<rfl::Error> validate_direct_slot(
    const CompiledPlan& _plan, const SlotPlan& _slot,
    DirectValidateVisited* _visited, const std::string& _path) {
  using U = direct_unwrapped_t<T>;
  constexpr auto cat = value_category_v<U>;

  if constexpr (is_scalar_value_v<U>) {
    constexpr WireKind expected = expected_scalar_wire_kind<U>();
    if (_slot.wire_kind != expected) {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": schema has " +
                        std::string(wire_kind_name(_slot.wire_kind)) +
                        ", C++ type expects " +
                        std::string(wire_kind_name(expected)) + ".");
    }
    if constexpr (cat == ValueCategory::Literal) {
      if (_slot.union_count != static_cast<std::uint16_t>(U::size())) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": enum count " + std::to_string(_slot.union_count) +
                          " does not match rfl::Literal size " +
                          std::to_string(U::size()) + ".");
      }
    }
    return std::nullopt;
  } else if constexpr (cat == ValueCategory::String) {
    if (_slot.wire_kind != WireKind::Text) {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": schema has " +
                        std::string(wire_kind_name(_slot.wire_kind)) +
                        ", C++ type expects Text.");
    }
    return std::nullopt;
  } else if constexpr (cat == ValueCategory::Bytes) {
    if (_slot.wire_kind != WireKind::Data) {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": schema has " +
                        std::string(wire_kind_name(_slot.wire_kind)) +
                        ", C++ type expects Data.");
    }
    return std::nullopt;
  } else if constexpr (cat == ValueCategory::Vector ||
                       cat == ValueCategory::Array) {
    if (_slot.wire_kind != WireKind::List) {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": schema has " +
                        std::string(wire_kind_name(_slot.wire_kind)) +
                        ", C++ type expects List.");
    }
    return validate_direct_list_leaf<typename U::value_type>(
        _plan, _slot, 1, _visited, _path + "[]");
  } else if constexpr (cat == ValueCategory::Map) {
    if (_slot.wire_kind != WireKind::Struct) {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": schema has " +
                        std::string(wire_kind_name(_slot.wire_kind)) +
                        ", C++ map expects Struct.");
    }
    return validate_direct_map_node<U>(_plan, _slot.child_node, _visited,
                                       _path);
  } else if constexpr (cat == ValueCategory::Struct) {
    if (_slot.wire_kind != WireKind::Struct) {
      return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                        ": schema has " +
                        std::string(wire_kind_name(_slot.wire_kind)) +
                        ", C++ struct expects Struct.");
    }
    return validate_direct_struct_node<U>(_plan, _slot.child_node, _visited,
                                          _path);
  } else if constexpr (cat == ValueCategory::OptionalLike ||
                       cat == ValueCategory::VariantLike) {
    if constexpr (InStruct) {
      if (_slot.wire_kind != WireKind::InlineUnion) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": schema has " +
                          std::string(wire_kind_name(_slot.wire_kind)) +
                          ", C++ type expects InlineUnion.");
      }
      if (static_cast<std::size_t>(_slot.union_start) + _slot.union_count >
          _plan.union_slots.size()) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": inline union slot range out of bounds.");
      }
      const auto* members = _plan.union_slots.data() + _slot.union_start;
      if constexpr (cat == ValueCategory::OptionalLike) {
        return validate_direct_optional_members<U, true>(
            _plan, members, _slot.union_count, _visited, _path);
      } else {
        return validate_direct_variant_members<U, true>(
            _plan, members, _slot.union_count, _visited, _path,
            std::make_index_sequence<is_variant_like<U>::size>{});
      }
    } else {
      if (_slot.wire_kind != WireKind::Struct) {
        return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                          ": schema has " +
                          std::string(wire_kind_name(_slot.wire_kind)) +
                          ", C++ standalone union expects Struct.");
      }
      return validate_direct_standalone_union_node<U>(_plan, _slot.child_node,
                                                      _visited, _path);
    }
  } else {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": unsupported C++ type.");
  }
}

template <class T>
inline std::optional<rfl::Error> validate_direct_standalone_union_node(
    const CompiledPlan& _plan, const std::uint32_t _node_idx,
    DirectValidateVisited* _visited, const std::string& _path) {
  using U = direct_unwrapped_t<T>;
  if (_node_idx >= _plan.nodes.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": union node index out of range.");
  }
  const auto& node = _plan.nodes[_node_idx];
  if (!node.is_standalone_union) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": expected standalone union struct.");
  }
  if (static_cast<std::size_t>(node.slot_start) + node.slot_count >
      _plan.slots.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": union slot range out of bounds.");
  }
  const auto* members = _plan.slots.data() + node.slot_start;
  if constexpr (is_optional_like<U>::value) {
    return validate_direct_optional_members<U, false>(
        _plan, members, node.slot_count, _visited, _path);
  } else {
    return validate_direct_variant_members<U, false>(
        _plan, members, node.slot_count, _visited, _path,
        std::make_index_sequence<is_variant_like<U>::size>{});
  }
}

template <class MapT>
inline std::optional<rfl::Error> validate_direct_map_node(
    const CompiledPlan& _plan, const std::uint32_t _node_idx,
    DirectValidateVisited* _visited, const std::string& _path) {
  using U = direct_unwrapped_t<MapT>;
  using V = typename is_string_map<U>::mapped_type;
  if (_node_idx >= _plan.nodes.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": map node index out of range.");
  }
  const auto& map_node = _plan.nodes[_node_idx];
  if (map_node.is_standalone_union || map_node.slot_count != 1 ||
      static_cast<std::size_t>(map_node.slot_start) + 1 > _plan.slots.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": map struct must contain a single 'entries' list.");
  }
  const auto& entries_slot = _plan.slots[map_node.slot_start];
  if (entries_slot.wire_kind != WireKind::List ||
      entries_slot.list_depth != 1 ||
      entries_slot.list_leaf_kind != WireKind::Struct ||
      entries_slot.child_node >= _plan.nodes.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": map 'entries' field must be List(Entry).");
  }
  const auto& entry_node = _plan.nodes[entries_slot.child_node];
  if (entry_node.is_standalone_union || entry_node.slot_count != 2 ||
      static_cast<std::size_t>(entry_node.slot_start) + 2 >
          _plan.slots.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": map Entry struct must have 2 fields (key, value).");
  }
  const auto& key_slot = _plan.slots[entry_node.slot_start];
  const auto& val_slot = _plan.slots[entry_node.slot_start + 1];
  if (key_slot.wire_kind != WireKind::Text) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ".entries[].key: expected Text, got " +
                      std::string(wire_kind_name(key_slot.wire_kind)) + ".");
  }
  return validate_direct_slot<V, false>(_plan, val_slot, _visited,
                                        _path + ".entries[].value");
}

template <class T>
inline std::optional<rfl::Error> validate_direct_struct_node(
    const CompiledPlan& _plan, const std::uint32_t _node_idx,
    DirectValidateVisited* _visited, const std::string& _path) {
  using U = direct_unwrapped_t<T>;
  const void* tag = &direct_validate_tag_v<U>;
  for (const auto& [seen_tag, seen_node] : *_visited) {
    if (seen_tag == tag && seen_node == _node_idx) {
      return std::nullopt;
    }
  }
  if (_node_idx >= _plan.nodes.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": struct node index out of range.");
  }
  const auto& node = _plan.nodes[_node_idx];
  if (node.is_standalone_union) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": expected regular struct, got standalone union.");
  }
  using Fields = direct_field_list_t<U>;
  constexpr std::size_t kFieldCount = []<class... Fs>(TypeList<Fs...>) {
    return sizeof...(Fs);
  }(Fields{});
  if (node.slot_count != kFieldCount) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": struct has " + std::to_string(node.slot_count) +
                      " schema fields, C++ type has " +
                      std::to_string(kFieldCount) + ".");
  }
  if (static_cast<std::size_t>(node.slot_start) + kFieldCount >
      _plan.slots.size()) {
    return rfl::Error("Cap'n Proto schema mismatch at " + _path +
                      ": struct slot range out of bounds.");
  }
  _visited->emplace_back(tag, _node_idx);

  std::optional<rfl::Error> err;
  const auto* slots = _plan.slots.data() + node.slot_start;
  [&]<class... Fs>(TypeList<Fs...>) {
    if constexpr (sizeof...(Fs) > 0) {
      std::size_t idx = 0;
      auto check_field = [&]<class F>() -> bool {
        if (err.has_value()) {
          return false;
        }
        const std::size_t cur = idx++;
        err = validate_direct_slot<std::remove_cvref_t<F>, true>(
            _plan, slots[cur], _visited, _path + ".#" + std::to_string(cur));
        return !err.has_value();
      };
      static_cast<void>((check_field.template operator()<Fs>() && ...));
    }
  }(Fields{});
  return err;
}

/// Validates that a compiled Cap'n Proto layout plan matches C++ struct T
/// before any read or write executes, returning std::nullopt on match or a
/// clear rfl::Error on mismatch.
template <class T>
inline std::optional<rfl::Error> validate_direct_plan(
    const CompiledPlan& _plan) {
  using U = direct_unwrapped_t<T>;
  if (_plan.nodes.empty()) {
    return rfl::Error("Cap'n Proto schema mismatch: empty compiled plan.");
  }
  DirectValidateVisited visited;
  return validate_direct_struct_node<U>(_plan, 0, &visited, "root");
}

/// Compiles and validates a Cap'n Proto StructSchema against C++ struct T
/// upfront during setup.
template <class T>
inline rfl::Result<std::shared_ptr<const CompiledPlan>>
compile_and_validate_direct_plan(const capnp::StructSchema& _root_schema) {
  auto plan = compile_direct_plan(_root_schema);
  if (!plan) {
    return rfl::error(
        "Cap'n Proto schema is not compatible with direct wire layout "
        "extraction.");
  }
  if (auto err = validate_direct_plan<T>(*plan)) {
    return rfl::error(std::move(*err));
  }
  return plan;
}

}  // namespace rfl::internal::capnproto

#endif
