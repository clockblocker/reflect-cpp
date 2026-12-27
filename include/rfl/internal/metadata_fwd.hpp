#ifndef RFL_INTERNAL_METADATA_FWD_HPP_
#define RFL_INTERNAL_METADATA_FWD_HPP_

#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>

namespace rfl {

template <class... FieldTypes>
class NamedTuple;

/// Specialize `rfl::WireMetadata<T>` alongside DTO `T` to attach wire-affecting
/// traits (`rename`, `default_if_missing`, `skip_read`, `skip_write`). Include
/// `<rfl/WireMetadata.hpp>` when defining specializations.
template <class T>
struct WireMetadata {};

/// Specialize `rfl::Metadata<T>` to attach out-of-band metadata and optional
/// wire traits. Include `<rfl/Metadata.hpp>` when defining specializations.
template <class T>
struct Metadata {};

namespace internal {

template <class T>
struct metadata_target {
  using type = std::remove_cvref_t<T>;
  static constexpr std::size_t field_offset = 0;
};

template <class T>
  requires requires { typename std::remove_cvref_t<T>::RflMetadataTarget; }
struct metadata_target<T> {
  using type = typename std::remove_cvref_t<T>::RflMetadataTarget;
  static constexpr std::size_t field_offset =
      std::remove_cvref_t<T>::kRflMetadataFieldOffset;
};

template <class T>
using metadata_target_t = typename metadata_target<T>::type;

template <class T>
struct is_metadata_named_tuple : std::false_type {};

template <class... FieldTypes>
struct is_metadata_named_tuple<NamedTuple<FieldTypes...>> : std::true_type {};

template <class T>
inline constexpr bool is_metadata_named_tuple_v =
    is_metadata_named_tuple<std::remove_cvref_t<T>>::value;

template <class T>
const T& metadata_declval_cref() noexcept;

template <class T>
using metadata_readonly_return_t =
    decltype(metadata_declval_cref<std::remove_cvref_t<T>>().named_tuple());

template <class T>
concept HasMetadataReadonlyNamedTuple =
    std::is_class_v<std::remove_cvref_t<T>> &&
    requires(const std::remove_cvref_t<T>& _ro) {
      sizeof(std::remove_cvref_t<T>);
      typename std::remove_cvref_t<T>::RflReadonlyTag;
      _ro.named_tuple();
    } &&
    !std::is_volatile_v<
        std::remove_reference_t<metadata_readonly_return_t<T>>> &&
    is_metadata_named_tuple_v<metadata_readonly_return_t<T>>;

template <class T>
inline constexpr bool is_metadata_named_tuple_or_readonly_v =
    is_metadata_named_tuple_v<T> || HasMetadataReadonlyNamedTuple<T>;

template <class T>
struct readonly_unwrap {
  using type = std::remove_cvref_t<T>;
};

template <class T>
  requires HasMetadataReadonlyNamedTuple<T>
struct readonly_unwrap<T> {
  using type = std::remove_cvref_t<metadata_readonly_return_t<T>>;
};

template <class T>
using readonly_unwrap_t =
    typename readonly_unwrap<std::remove_cvref_t<T>>::type;

template <class T>
using metadata_fallback_target_t = readonly_unwrap_t<metadata_target_t<T>>;

template <class T>
inline constexpr std::size_t metadata_field_offset_v =
    metadata_target<T>::field_offset;

template <std::size_t>
struct WireMetaConstexprSink {};

/// Lightweight wire-only per-field entry used by core runtime/wire headers
/// without pulling `<optional>`, `<string>`, `FieldMeta`, or `FieldWireMeta`.
struct WireTraitEntry {
  std::string_view rename{};
  bool default_if_missing = false;
  bool skip_read = false;
  bool skip_write = false;
  bool found = false;
};

template <class T>
concept HasWireStructDefaultIfMissing = requires {
  WireMetadata<T>::default_if_missing;
  requires std::is_same_v<
      std::remove_cvref_t<decltype(WireMetadata<T>::default_if_missing)>, bool>;
  requires !std::is_member_object_pointer_v<
      decltype(&WireMetadata<T>::default_if_missing)>;
};

template <class T>
concept HasConstexprWireStructDefaultIfMissing =
    HasWireStructDefaultIfMissing<T> &&
    requires {
      typename WireMetaConstexprSink<WireMetadata<T>::default_if_missing
                                         ? std::size_t{1}
                                         : std::size_t{0}>;
    };

template <class T, bool _has_def = HasWireStructDefaultIfMissing<
                       std::remove_cvref_t<T>>>
struct WireStructDefaultHelper {
  static constexpr bool declared = false;
  static constexpr bool value = false;
};

template <class T>
struct WireStructDefaultHelper<T, true> {
  using U = std::remove_cvref_t<T>;
  static_assert(
      HasConstexprWireStructDefaultIfMissing<U>,
      "rfl::WireMetadata<T>::default_if_missing must be a constant expression "
      "(static constexpr bool).");
  static constexpr bool declared = true;
  static constexpr bool value = WireMetadata<U>::default_if_missing;
};

template <class T>
concept HasStructDefaultIfMissing = requires {
  Metadata<T>::default_if_missing;
  requires std::is_same_v<
      std::remove_cvref_t<decltype(Metadata<T>::default_if_missing)>, bool>;
  requires !std::is_member_object_pointer_v<
      decltype(&Metadata<T>::default_if_missing)>;
};

template <class T, bool _has_def = HasStructDefaultIfMissing<
                       std::remove_cvref_t<T>>>
struct LegacyStructDefaultHelper {
  static constexpr bool declared = false;
  static constexpr bool value = false;
};

template <class T>
struct LegacyStructDefaultHelper<T, true> {
  using U = std::remove_cvref_t<T>;
  static constexpr bool declared = true;
  static constexpr bool value = Metadata<U>::default_if_missing;
};

template <class T>
concept HasAnyWireFieldsDecl = requires {
  sizeof(WireMetadata<T>::fields);
} || requires { WireMetadata<T>::fields(); };

template <class T>
concept HasAnyLegacyFieldsDecl = requires {
  sizeof(Metadata<T>::fields);
} || requires { Metadata<T>::fields(); };

/// Hook specialized in `<rfl/WireMetadata.hpp>` when `WireMetadata<T>::fields`
/// is defined. Unspecialized types hit the zero-cost primary template.
template <class T, bool _active = HasAnyWireFieldsDecl<std::remove_cvref_t<T>>>
struct WireFieldsHook {
  static constexpr bool has_entries = false;
  static constexpr bool has_renames = false;
  static constexpr bool has_defaults = false;
  static constexpr bool has_skip_read = false;
  static constexpr bool has_skip_write = false;
  static constexpr bool has_any_wire_trait = false;

  static constexpr WireTraitEntry find_wire_entry(std::string_view) noexcept {
    return {};
  }

  template <std::size_t _n>
  static constexpr bool validate_names(const std::array<std::string_view, _n>&,
                                       std::size_t) noexcept {
    return true;
  }

  template <class LegacyHook>
  static constexpr bool has_conflicting_renames_with() noexcept {
    return false;
  }
};

/// Hook specialized in `<rfl/Metadata.hpp>` when `Metadata<T>::fields` is
/// defined. Unspecialized types hit the zero-cost primary template.
template <class T,
          bool _active = HasAnyLegacyFieldsDecl<std::remove_cvref_t<T>>>
struct LegacyFieldsHook {
  static constexpr bool has_renames = false;
  static constexpr bool has_defaults = false;
  static constexpr bool has_skip_read = false;
  static constexpr bool has_skip_write = false;
  static constexpr bool has_any_wire_trait = false;

  static constexpr WireTraitEntry find_wire_entry(std::string_view) noexcept {
    return {};
  }

  template <std::size_t _n>
  static constexpr bool validate_names(const std::array<std::string_view, _n>&,
                                       std::size_t) noexcept {
    return true;
  }
};

template <class T>
inline constexpr bool has_any_wire_source_v =
    HasAnyWireFieldsDecl<std::remove_cvref_t<T>> ||
    HasWireStructDefaultIfMissing<std::remove_cvref_t<T>> ||
    HasAnyLegacyFieldsDecl<std::remove_cvref_t<T>> ||
    HasStructDefaultIfMissing<std::remove_cvref_t<T>>;

/// Unified wire-trait summary merging `rfl::WireMetadata<T>` and legacy
/// `rfl::Metadata<T>`. Unspecialized types hit the `false` primary template
/// with zero consteval loops and without parsing `<rfl/Metadata.hpp>`.
template <class T, bool _has_any = has_any_wire_source_v<T>>
struct UnifiedWireTraits {
  static constexpr bool struct_default_declared = false;
  static constexpr bool struct_default_if_missing = false;
  static constexpr bool has_renames = false;
  static constexpr bool has_defaults = false;
  static constexpr bool has_skip_read = false;
  static constexpr bool has_skip_write = false;
  static constexpr bool has_field_wire_traits = false;
  static constexpr bool has_wire_traits = false;
  static constexpr bool needs_field_validation = false;
};

template <class T>
struct UnifiedWireTraits<T, true> {
  using U = std::remove_cvref_t<T>;
  using WireFields = WireFieldsHook<U>;
  using WireDef = WireStructDefaultHelper<U>;
  using LegacyFields = LegacyFieldsHook<U>;
  using LegacyDef = LegacyStructDefaultHelper<U>;

  static constexpr bool kStructDefaultConflict =
      WireDef::declared && LegacyDef::declared &&
      (WireDef::value != LegacyDef::value);
  static_assert(
      !kStructDefaultConflict,
      "Conflicting default_if_missing values between rfl::WireMetadata<T> and "
      "rfl::Metadata<T>.");

  static constexpr bool kFieldRenameConflict =
      WireFields::has_renames && LegacyFields::has_renames &&
      WireFields::template has_conflicting_renames_with<LegacyFields>();
  static_assert(
      !kFieldRenameConflict,
      "Conflicting field rename values between rfl::WireMetadata<T> and "
      "rfl::Metadata<T>.");

  static constexpr bool struct_default_declared =
      WireDef::declared || LegacyDef::declared;
  static constexpr bool struct_default_if_missing =
      WireDef::declared ? WireDef::value : LegacyDef::value;
  static constexpr bool has_renames =
      WireFields::has_renames || LegacyFields::has_renames;
  static constexpr bool has_defaults =
      WireFields::has_defaults || LegacyFields::has_defaults;
  static constexpr bool has_skip_read =
      WireFields::has_skip_read || LegacyFields::has_skip_read;
  static constexpr bool has_skip_write =
      WireFields::has_skip_write || LegacyFields::has_skip_write;
  static constexpr bool has_field_wire_traits =
      has_renames || has_defaults || has_skip_read || has_skip_write;
  static constexpr bool has_wire_traits =
      struct_default_if_missing || has_field_wire_traits;
  static constexpr bool needs_field_validation =
      WireFields::has_entries || LegacyFields::has_any_wire_trait;
};

template <class T>
inline constexpr bool metadata_struct_default_if_missing_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::struct_default_if_missing;

template <class T>
inline constexpr bool metadata_has_field_renames_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_renames;

template <class T>
inline constexpr bool metadata_has_field_defaults_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_defaults;

template <class T>
inline constexpr bool metadata_has_field_skip_read_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_skip_read;

template <class T>
inline constexpr bool metadata_has_field_skip_write_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_skip_write;

template <class T>
inline constexpr bool metadata_has_field_wire_traits_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_field_wire_traits;

template <class T>
inline constexpr bool metadata_needs_wire_processing_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::needs_field_validation ||
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_field_wire_traits;

template <class T>
inline constexpr bool metadata_has_wire_traits_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_wire_traits;

template <class T>
inline constexpr bool metadata_has_declared_field_wire_traits_v =
    HasAnyWireFieldsDecl<std::remove_cvref_t<T>> ||
    UnifiedWireTraits<std::remove_cvref_t<T>>::has_field_wire_traits;

template <class T>
inline constexpr bool metadata_has_struct_default_declared_v =
    UnifiedWireTraits<std::remove_cvref_t<T>>::struct_default_declared;

template <class Owner>
struct EffectiveMetaTarget {
  using U = std::remove_cvref_t<Owner>;
  using Direct = metadata_target_t<U>;
  using Fallback = metadata_fallback_target_t<U>;
  using type =
      std::conditional_t<metadata_has_declared_field_wire_traits_v<Direct>,
                         Direct, Fallback>;
};

template <>
struct EffectiveMetaTarget<void> {
  using type = void;
};

template <class Owner>
using effective_meta_target_t =
    typename EffectiveMetaTarget<std::remove_cvref_t<Owner>>::type;

template <class Owner>
inline constexpr bool effective_struct_default_if_missing_v = []() consteval {
  using U = std::remove_cvref_t<Owner>;
  if constexpr (std::is_void_v<U>) {
    return false;
  } else {
    using Direct = metadata_target_t<U>;
    using Fallback = metadata_fallback_target_t<U>;
    if constexpr (metadata_has_struct_default_declared_v<Direct>) {
      return metadata_struct_default_if_missing_v<Direct>;
    } else {
      return metadata_struct_default_if_missing_v<Fallback>;
    }
  }
}();

template <class Owner>
inline constexpr bool metadata_owner_needs_meta_flags_v = []() consteval {
  using U = std::remove_cvref_t<Owner>;
  if constexpr (std::is_void_v<U>) {
    return false;
  } else {
    using FieldTarget = effective_meta_target_t<U>;
    return effective_struct_default_if_missing_v<U> ||
           metadata_needs_wire_processing_v<FieldTarget>;
  }
}();

template <class T>
constexpr WireTraitEntry metadata_find_wire_entry(
    const std::string_view _raw_name) noexcept {
  using U = std::remove_cvref_t<T>;
  using Unified = UnifiedWireTraits<U>;
  (void)Unified::has_wire_traits;

  const WireTraitEntry wire = WireFieldsHook<U>::find_wire_entry(_raw_name);
  const WireTraitEntry legacy = LegacyFieldsHook<U>::find_wire_entry(_raw_name);
  if (!wire.found && !legacy.found) {
    return {};
  }
  WireTraitEntry out{};
  out.found = true;
  if (legacy.found) {
    out.rename = legacy.rename;
    out.default_if_missing = legacy.default_if_missing;
    out.skip_read = legacy.skip_read;
    out.skip_write = legacy.skip_write;
  }
  if (wire.found) {
    if (!wire.rename.empty()) {
      out.rename = wire.rename;
    }
    out.default_if_missing = out.default_if_missing || wire.default_if_missing;
    out.skip_read = out.skip_read || wire.skip_read;
    out.skip_write = out.skip_write || wire.skip_write;
  }
  return out;
}

template <class T, std::size_t _n>
constexpr bool metadata_validate_wire_trait_names(
    const std::array<std::string_view, _n>& _raw_names,
    const std::size_t _offset = 0) noexcept {
  using U = std::remove_cvref_t<T>;
  using Unified = UnifiedWireTraits<U>;
  (void)Unified::has_wire_traits;
  return WireFieldsHook<U>::validate_names(_raw_names, _offset) &&
         LegacyFieldsHook<U>::validate_names(_raw_names, _offset);
}

template <std::size_t _n>
struct MetadataFieldFlagsTable {
  std::array<bool, _n> default_if_missing{};
  std::array<bool, _n> skip_read{};
  std::array<bool, _n> skip_write{};
  bool struct_default_if_missing = false;
  bool any_default_if_missing = false;
  bool any_skip_read = false;
  bool any_skip_write = false;
};

template <class Owner, std::size_t _n>
constexpr MetadataFieldFlagsTable<_n> metadata_extract_field_flags(
    const std::array<std::string_view, _n>& _raw_names,
    const std::size_t _offset = 0) noexcept {
  using FieldTarget = effective_meta_target_t<Owner>;
  MetadataFieldFlagsTable<_n> out{};
  out.struct_default_if_missing = effective_struct_default_if_missing_v<Owner>;
  if (out.struct_default_if_missing) {
    for (std::size_t i = _offset; i < _n; ++i) {
      if (!_raw_names[i].empty()) {
        out.default_if_missing[i] = true;
        out.any_default_if_missing = true;
      }
    }
  }
  if constexpr (!std::is_void_v<FieldTarget> &&
                metadata_has_field_wire_traits_v<FieldTarget>) {
    for (std::size_t i = _offset; i < _n; ++i) {
      if (_raw_names[i].empty()) continue;
      if (const auto entry =
              metadata_find_wire_entry<FieldTarget>(_raw_names[i]);
          entry.found) {
        if (entry.default_if_missing) {
          out.default_if_missing[i] = true;
          out.any_default_if_missing = true;
        }
        if (entry.skip_read) {
          out.skip_read[i] = true;
          out.any_skip_read = true;
        }
        if (entry.skip_write) {
          out.skip_write[i] = true;
          out.any_skip_write = true;
        }
      }
    }
  }
  return out;
}

}  // namespace internal
}  // namespace rfl

#endif  // RFL_INTERNAL_METADATA_FWD_HPP_
