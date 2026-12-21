#ifndef RFL_METADATA_HPP_
#define RFL_METADATA_HPP_

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "WireMetadata.hpp"

namespace rfl {

/// Out-of-band per-field metadata (documentation, deprecation, and optional
/// compile-time wire/serialization traits) attached to a reflected struct
/// WITHOUT wrapping fields in `rfl::Description`, `rfl::Deprecated`,
/// `rfl::Rename`, `rfl::DefaultVal`, or `rfl::Skip*`.
///
/// For new code that wants to isolate prose edits from runtime codec rebuilds,
/// prefer placing wire traits in `<rfl/WireMetadata.hpp>` (`rfl::WireMetadata`)
/// and exporter-only prose in `<rfl/Documentation.hpp>` (`rfl::Documentation`).
/// `rfl::Metadata<T>` remains fully supported, including mixed wire+prose use.
struct FieldMeta {
  /// C++ member name (or explicit `rfl::Rename` / processed wire name for
  /// documentation-only entries). Exact wire-name matches take precedence over
  /// pre-processor names when attaching schema descriptions/deprecations.
  /// Entries that set wire traits (`rename`, `default_if_missing`,
  /// `skip_read`, `skip_write`) must match the pre-processor field name.
  std::string_view name;

  /// Optional human-readable description emitted in generated schemas.
  std::string_view description = {};

  /// Optional deprecation message. When non-empty, marks the field deprecated
  /// in generated schemas (with `description`, matching `rfl::Deprecated`).
  std::string_view deprecation_message = {};

  /// Optional out-of-band wire-name override (equivalent to `rfl::Rename`).
  /// Takes precedence over case-transform processors (for example,
  /// `rfl::CamelCaseToKebabCase`). Requires `constexpr` `Metadata<T>::fields`.
  std::string_view rename = {};

  /// When true, omits this field from required fields during deserialization
  /// and schema generation, keeping its C++ default initializer (when `T` is
  /// default-constructible) or value-initializing the field type otherwise
  /// (equivalent to `rfl::DefaultVal`). Requires `constexpr`
  /// `Metadata<T>::fields`.
  bool default_if_missing = false;

  /// When true, ignores this field during deserialization and leaves its
  /// default value untouched (equivalent to `rfl::SkipDeserialization`).
  /// Requires `constexpr` `Metadata<T>::fields`.
  bool skip_read = false;

  /// When true, omits this field from serialization and generated schemas
  /// (equivalent to `rfl::SkipSerialization`). Requires `constexpr`
  /// `Metadata<T>::fields`.
  bool skip_write = false;
};

/// Specialize `rfl::Metadata<T>` to attach zero-bloat out-of-band metadata and
/// wire traits to struct `T` without wrapping its fields in `rfl::` wrappers.
///
/// Supported members on a specialization `rfl::Metadata<MyStruct>`:
/// - `static constexpr std::array<rfl::FieldMeta, N> fields = ...;`
///   (or any contiguous collection / `std::span<const rfl::FieldMeta>`), OR
/// - `static std::span<const rfl::FieldMeta> fields();` (or returning a
///   `const` lvalue reference to a contiguous collection; may be defined
///   out-of-line in a `.cpp` file for complete compile-time isolation when
///   only documentation/deprecation metadata is used).
/// - Optional struct-level default-if-missing opt-in (scoped to `MyStruct`,
///   without applying globally like `rfl::DefaultIfMissing`):
///   `static constexpr bool default_if_missing = true;`
/// - Optional struct-level description:
///   `static constexpr std::string_view description = "...";` (or a `const
///   char*`; `nullptr` is treated as empty) or
///   `static std::string_view description();`
///
/// Notes:
/// - Wire traits (`FieldMeta::rename`, `FieldMeta::default_if_missing`,
///   `FieldMeta::skip_read`, `FieldMeta::skip_write`) require `fields` to be
///   usable in a constant expression (`static constexpr`).
/// - When both `rfl::WireMetadata<T>` and `rfl::Metadata<T>` are specialized
///   for the same `T`, wire traits merge per field (`WireMetadata<T>` takes
///   precedence and falls back to `Metadata<T>`), while conflicting struct
///   `default_if_missing` or conflicting non-empty field `rename` values fail
///   at compile time with `static_assert`.
/// - `rfl::Metadata<Inner>` attaches to `Inner`'s own schema definition
///   (`$defs/Inner`) and serialization; fields flattened via
///   `rfl::Flatten<Inner>` are looked up on the enclosing struct's
///   `rfl::Metadata<Outer>`.
/// - For `rfl::TaggedUnion` alternatives wrapped in an internal tagged-union
///   wrapper, `rfl::Metadata<Alternative>` is consulted automatically.
/// - For custom types with `ReflectionType` or `rfl::Reflector<T>`,
///   struct-level `Metadata<T>::description` is honored; `Metadata<T>::fields`
///   and `default_if_missing` apply to reflected aggregate structs.
template <class T>
struct Metadata {};

namespace internal {

template <class T>
struct is_field_meta_span : std::false_type {};

template <std::size_t _extent>
struct is_field_meta_span<std::span<const FieldMeta, _extent>>
    : std::true_type {};

template <std::size_t _extent>
struct is_field_meta_span<std::span<FieldMeta, _extent>> : std::true_type {};

template <class T>
struct is_field_meta_c_array : std::false_type {};

template <std::size_t _n>
struct is_field_meta_c_array<FieldMeta[_n]> : std::true_type {};

template <std::size_t _n>
struct is_field_meta_c_array<const FieldMeta[_n]> : std::true_type {};

template <class R>
concept ContiguousFieldMetaCollection =
    is_field_meta_c_array<std::remove_reference_t<R>>::value ||
    requires(const std::remove_reference_t<R>& _r) {
      { _r.data() };
      { _r.size() };
      requires std::is_pointer_v<decltype(_r.data())>;
      requires std::is_same_v<
          std::remove_cv_t<std::remove_pointer_t<decltype(_r.data())>>,
          FieldMeta>;
      requires std::is_convertible_v<decltype(_r.size()), std::size_t>;
    };

template <class R>
constexpr std::span<const FieldMeta> to_field_meta_span(const R& _r) noexcept {
  if constexpr (is_field_meta_c_array<std::remove_reference_t<R>>::value) {
    return std::span<const FieldMeta>(
        _r, std::extent_v<std::remove_reference_t<R>>);
  } else {
    return std::span<const FieldMeta>(_r.data(),
                                      static_cast<std::size_t>(_r.size()));
  }
}

template <class R>
constexpr std::size_t field_meta_constexpr_probe(const R& _r) noexcept {
  const auto s = to_field_meta_span(_r);
  std::size_t acc = s.size();
  for (const auto& entry : s) {
    acc += entry.name.size() + entry.description.size() +
           entry.deprecation_message.size() + entry.rename.size() +
           static_cast<std::size_t>(entry.default_if_missing) +
           static_cast<std::size_t>(entry.skip_read) +
           static_cast<std::size_t>(entry.skip_write);
  }
  return acc;
}

template <class T>
concept HasFieldMetaVar = requires {
  // Force Clang to instantiate the initializer and deduce the array bound for
  // partial specializations declaring `static constexpr FieldMeta fields[]`.
  sizeof(Metadata<T>::fields);
  { Metadata<T>::fields } -> ContiguousFieldMetaCollection;
  requires !std::is_member_object_pointer_v<decltype(&Metadata<T>::fields)>;
};

template <class T>
concept HasAnyFieldMetaFn = requires {
  { Metadata<T>::fields() } -> ContiguousFieldMetaCollection;
};

template <class T>
concept HasFieldMetaFn =
    HasAnyFieldMetaFn<T> &&
    (std::is_lvalue_reference_v<decltype(Metadata<T>::fields())> ||
     is_field_meta_span<
         std::remove_cvref_t<decltype(Metadata<T>::fields())>>::value);

template <class T>
constexpr bool has_field_metadata_v = HasFieldMetaVar<std::remove_cvref_t<T>> ||
                                      HasAnyFieldMetaFn<std::remove_cvref_t<T>>;

template <class T>
std::span<const FieldMeta> get_field_metadata() {
  using U = std::remove_cvref_t<T>;
  static_assert(
      !HasAnyFieldMetaFn<U> || HasFieldMetaFn<U>,
      "rfl::Metadata<T>::fields() must return a borrowed contiguous range "
      "(for example, std::span<const rfl::FieldMeta> or const auto&) so the "
      "returned view does not dangle.");
  if constexpr (HasFieldMetaFn<U>) {
    auto&& r = Metadata<U>::fields();
    return to_field_meta_span(r);
  } else if constexpr (HasFieldMetaVar<U>) {
    return to_field_meta_span(Metadata<U>::fields);
  } else {
    return {};
  }
}

template <class T>
concept HasStructDescriptionVar = requires {
  Metadata<T>::description;
  requires std::is_convertible_v<decltype(Metadata<T>::description),
                                 std::string_view>;
  requires !std::is_member_object_pointer_v<
      decltype(&Metadata<T>::description)>;
};

template <class T>
concept HasStructDescriptionFn = requires {
  Metadata<T>::description();
  requires std::is_convertible_v<decltype(Metadata<T>::description()),
                                 std::string_view>;
};

template <class T>
constexpr bool has_struct_description_v =
    HasStructDescriptionVar<std::remove_cvref_t<T>> ||
    HasStructDescriptionFn<std::remove_cvref_t<T>>;

template <class S>
constexpr std::size_t struct_desc_constexpr_probe(const S& _d) noexcept {
  if constexpr (std::is_pointer_v<std::remove_cvref_t<S>>) {
    return _d ? std::string_view(_d).size() : std::size_t{0};
  } else {
    return std::string_view(_d).size();
  }
}

template <class S>
constexpr std::string_view struct_desc_to_view(const S& _d) noexcept {
  if constexpr (std::is_pointer_v<std::remove_cvref_t<S>>) {
    return _d ? std::string_view(_d) : std::string_view{};
  } else {
    return std::string_view(_d);
  }
}

template <std::size_t>
struct MetadataConstexprSink {};

template <class T>
concept HasConstexprStructDescriptionVar =
    HasStructDescriptionVar<T> &&
    requires {
      typename MetadataConstexprSink<
          struct_desc_constexpr_probe(Metadata<T>::description)>;
    };

template <class T>
concept HasConstexprStructDescriptionFn =
    HasStructDescriptionFn<T> &&
    requires {
      typename MetadataConstexprSink<
          struct_desc_constexpr_probe(Metadata<T>::description())>;
    };

template <class T>
inline constexpr bool has_constexpr_struct_description_v =
    HasConstexprStructDescriptionVar<std::remove_cvref_t<T>> ||
    HasConstexprStructDescriptionFn<std::remove_cvref_t<T>>;

template <class T>
constexpr std::string_view get_constexpr_struct_description() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (HasConstexprStructDescriptionFn<U>) {
    return struct_desc_to_view(Metadata<U>::description());
  } else if constexpr (HasConstexprStructDescriptionVar<U>) {
    return struct_desc_to_view(Metadata<U>::description);
  } else {
    return {};
  }
}

template <class T>
std::string get_struct_description() {
  using U = std::remove_cvref_t<T>;
  auto to_owned = [](auto&& _d) -> std::string {
    using S = std::remove_cvref_t<decltype(_d)>;
    if constexpr (std::is_same_v<S, std::string>) {
      return std::forward<decltype(_d)>(_d);
    } else if constexpr (std::is_pointer_v<S>) {
      return _d ? std::string(_d) : std::string{};
    } else {
      return std::string(std::string_view(_d));
    }
  };
  if constexpr (HasStructDescriptionFn<U>) {
    return to_owned(Metadata<U>::description());
  } else if constexpr (HasStructDescriptionVar<U>) {
    return to_owned(Metadata<U>::description);
  } else {
    return {};
  }
}

inline constexpr std::optional<FieldMeta> find_field_metadata(
    const std::span<const FieldMeta> _meta, const std::string_view _wire_name,
    const std::string_view _raw_name = {}) noexcept {
  for (const auto& entry : _meta) {
    if (!entry.rename.empty()) {
      if (entry.rename == _wire_name &&
          (_raw_name.empty() || entry.name == _raw_name)) {
        return entry;
      }
    } else if (entry.name == _wire_name) {
      return entry;
    }
  }
  if (!_raw_name.empty()) {
    for (const auto& entry : _meta) {
      if (entry.name == _raw_name) {
        return entry;
      }
    }
  }
  return std::nullopt;
}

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
concept HasConstexprFieldMetaVar =
    HasFieldMetaVar<T> &&
    requires {
      typename MetadataConstexprSink<
          field_meta_constexpr_probe(Metadata<T>::fields)>;
    };

template <class T>
concept HasConstexprFieldMetaFn =
    HasFieldMetaFn<T> &&
    requires {
      typename MetadataConstexprSink<
          field_meta_constexpr_probe(Metadata<T>::fields())>;
    };

template <class T>
inline constexpr bool has_constexpr_field_metadata_v =
    HasConstexprFieldMetaVar<std::remove_cvref_t<T>> ||
    HasConstexprFieldMetaFn<std::remove_cvref_t<T>>;

template <class T>
constexpr std::span<const FieldMeta> get_constexpr_field_metadata() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (HasConstexprFieldMetaFn<U>) {
    return to_field_meta_span(Metadata<U>::fields());
  } else if constexpr (HasConstexprFieldMetaVar<U>) {
    return to_field_meta_span(Metadata<U>::fields);
  } else {
    return {};
  }
}

template <class T>
inline constexpr bool has_constexpr_field_metadata_with_fallback_v =
    has_constexpr_field_metadata_v<std::remove_cvref_t<T>> ||
    (!has_field_metadata_v<std::remove_cvref_t<T>> &&
     has_constexpr_field_metadata_v<metadata_fallback_target_t<T>>);

template <class T>
constexpr std::span<const FieldMeta>
get_constexpr_field_metadata_with_fallback() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = metadata_fallback_target_t<Raw>;
  if constexpr (has_constexpr_field_metadata_v<Raw>) {
    return get_constexpr_field_metadata<Raw>();
  } else if constexpr (!has_field_metadata_v<Raw> &&
                       !std::is_same_v<Raw, Fallback> &&
                       has_constexpr_field_metadata_v<Fallback>) {
    return get_constexpr_field_metadata<Fallback>();
  } else {
    return {};
  }
}

constexpr bool field_meta_has_wire_traits(const FieldMeta& _m) noexcept {
  return !_m.rename.empty() || _m.default_if_missing || _m.skip_read ||
         _m.skip_write;
}

struct LegacyMetaFieldSummaryData {
  bool has_renames = false;
  bool has_defaults = false;
  bool has_skip_read = false;
  bool has_skip_write = false;
};

constexpr LegacyMetaFieldSummaryData summarize_legacy_meta_fields(
    const std::span<const FieldMeta> _fields) noexcept {
  LegacyMetaFieldSummaryData out{};
  for (const auto& entry : _fields) {
    if (!entry.rename.empty()) out.has_renames = true;
    if (entry.default_if_missing) out.has_defaults = true;
    if (entry.skip_read) out.has_skip_read = true;
    if (entry.skip_write) out.has_skip_write = true;
  }
  return out;
}

template <class T, bool _has_fields = has_constexpr_field_metadata_v<T>>
struct LegacyMetaFieldTraitSummary {
  static constexpr bool has_renames = false;
  static constexpr bool has_defaults = false;
  static constexpr bool has_skip_read = false;
  static constexpr bool has_skip_write = false;
  static constexpr bool has_any_wire_trait = false;
};

template <class T>
struct LegacyMetaFieldTraitSummary<T, true> {
  using U = std::remove_cvref_t<T>;
  static constexpr LegacyMetaFieldSummaryData kData =
      summarize_legacy_meta_fields(get_constexpr_field_metadata<U>());
  static constexpr bool has_renames = kData.has_renames;
  static constexpr bool has_defaults = kData.has_defaults;
  static constexpr bool has_skip_read = kData.has_skip_read;
  static constexpr bool has_skip_write = kData.has_skip_write;
  static constexpr bool has_any_wire_trait =
      has_renames || has_defaults || has_skip_read || has_skip_write;
};

constexpr bool wire_and_legacy_have_conflicting_renames(
    const std::span<const FieldWireMeta> _wire,
    const std::span<const FieldMeta> _legacy) noexcept {
  for (const auto& w : _wire) {
    if (w.rename.empty()) continue;
    for (const auto& m : _legacy) {
      if (m.name == w.name && !m.rename.empty() && m.rename != w.rename) {
        return true;
      }
    }
  }
  return false;
}

template <class T>
inline constexpr bool has_any_wire_source_v =
    has_any_wire_fields_v<std::remove_cvref_t<T>> ||
    HasWireStructDefaultIfMissing<std::remove_cvref_t<T>> ||
    has_constexpr_field_metadata_v<std::remove_cvref_t<T>> ||
    HasStructDefaultIfMissing<std::remove_cvref_t<T>>;

/// Unified wire-trait summary merging `rfl::WireMetadata<T>` and legacy
/// `rfl::Metadata<T>`.
///
/// Unspecialized types hit the `false` primary template with zero consteval
/// lambdas and zero extra instantiations. When either trait is specialized,
/// this validates `constexpr`-ness, duplicate field names, and conflicts
/// between `WireMetadata<T>` and `Metadata<T>` at compile time.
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
  using WireFields = WireFieldTraitSummary<U>;
  using WireDef = WireStructDefaultHelper<U>;
  using LegacyFields = LegacyMetaFieldTraitSummary<U>;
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
      wire_and_legacy_have_conflicting_renames(
          get_constexpr_wire_fields<U>(), get_constexpr_field_metadata<U>());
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
constexpr std::optional<FieldMeta> metadata_find_constexpr_field(
    const std::string_view _raw_name) noexcept {
  using U = std::remove_cvref_t<T>;
  using Unified = UnifiedWireTraits<U>;
  (void)Unified::has_wire_traits;

  const FieldWireMeta* wire = nullptr;
  if constexpr (has_constexpr_wire_fields_v<U>) {
    wire = wire_find_constexpr_field<U>(_raw_name);
  }

  const FieldMeta* legacy = nullptr;
  if constexpr (has_constexpr_field_metadata_v<U>) {
    for (const auto& entry : get_constexpr_field_metadata<U>()) {
      if (entry.name == _raw_name) {
        legacy = &entry;
        break;
      }
    }
  }

  if (!wire && !legacy) {
    return std::nullopt;
  }

  FieldMeta out{.name = _raw_name};
  if (legacy) {
    out.description = legacy->description;
    out.deprecation_message = legacy->deprecation_message;
    out.rename = legacy->rename;
    out.default_if_missing = legacy->default_if_missing;
    out.skip_read = legacy->skip_read;
    out.skip_write = legacy->skip_write;
  }
  if (wire) {
    if (!wire->rename.empty()) {
      out.rename = wire->rename;
    }
    out.default_if_missing = out.default_if_missing || wire->default_if_missing;
    out.skip_read = out.skip_read || wire->skip_read;
    out.skip_write = out.skip_write || wire->skip_write;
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

  if constexpr (has_constexpr_wire_fields_v<U>) {
    for (const auto& entry : get_constexpr_wire_fields<U>()) {
      bool found = false;
      for (std::size_t i = _offset; i < _n; ++i) {
        if (_raw_names[i] == entry.name) {
          found = true;
          break;
        }
      }
      if (!found) return false;
    }
  }

  if constexpr (has_constexpr_field_metadata_v<U>) {
    for (const auto& entry : get_constexpr_field_metadata<U>()) {
      if (!field_meta_has_wire_traits(entry)) continue;
      bool found = false;
      for (std::size_t i = _offset; i < _n; ++i) {
        if (_raw_names[i] == entry.name) {
          found = true;
          break;
        }
      }
      if (!found) return false;
    }
  }

  return true;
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

template <class T, std::size_t _n>
constexpr MetadataFieldFlagsTable<_n> metadata_extract_field_flags(
    const std::array<std::string_view, _n>& _raw_names,
    const std::size_t _offset = 0) noexcept {
  using U = std::remove_cvref_t<T>;
  MetadataFieldFlagsTable<_n> out{};
  out.struct_default_if_missing = metadata_struct_default_if_missing_v<U>;
  if (out.struct_default_if_missing) {
    for (std::size_t i = _offset; i < _n; ++i) {
      out.default_if_missing[i] = true;
      out.any_default_if_missing = true;
    }
  }
  if constexpr (metadata_has_field_wire_traits_v<U>) {
    for (std::size_t i = _offset; i < _n; ++i) {
      if (const auto meta = metadata_find_constexpr_field<U>(_raw_names[i]);
          meta.has_value()) {
        if (meta->default_if_missing) {
          out.default_if_missing[i] = true;
          out.any_default_if_missing = true;
        }
        if (meta->skip_read) {
          out.skip_read[i] = true;
          out.any_skip_read = true;
        }
        if (meta->skip_write) {
          out.skip_write[i] = true;
          out.any_skip_write = true;
        }
      }
    }
  }
  return out;
}

template <class MetaTraits, std::size_t _i>
inline constexpr bool meta_field_default_if_missing_v = false;

template <class MetaTraits, std::size_t _i>
  requires(!std::is_void_v<MetaTraits>)
inline constexpr bool meta_field_default_if_missing_v<MetaTraits, _i> =
    MetaTraits::kFlags.default_if_missing[_i];

template <class MetaTraits, std::size_t _i>
inline constexpr bool meta_field_skip_read_v = false;

template <class MetaTraits, std::size_t _i>
  requires(!std::is_void_v<MetaTraits>)
inline constexpr bool meta_field_skip_read_v<MetaTraits, _i> =
    MetaTraits::kFlags.skip_read[_i];

template <class MetaTraits, std::size_t _i>
inline constexpr bool meta_field_skip_write_v = false;

template <class MetaTraits, std::size_t _i>
  requires(!std::is_void_v<MetaTraits>)
inline constexpr bool meta_field_skip_write_v<MetaTraits, _i> =
    MetaTraits::kFlags.skip_write[_i];

template <class MetaTraits>
inline constexpr bool meta_struct_default_if_missing_v = false;

template <class MetaTraits>
  requires(!std::is_void_v<MetaTraits>)
inline constexpr bool meta_struct_default_if_missing_v<MetaTraits> =
    MetaTraits::kFlags.struct_default_if_missing;

template <class MetaTraits>
inline constexpr bool meta_any_field_default_or_skip_read_v = false;

template <class MetaTraits>
  requires(!std::is_void_v<MetaTraits>)
inline constexpr bool meta_any_field_default_or_skip_read_v<MetaTraits> =
    MetaTraits::kFlags.any_default_if_missing ||
    MetaTraits::kFlags.any_skip_read;

}  // namespace internal

/// True when `T` (or its unwrapped `rfl::Readonly<T>` / tagged-union target)
/// specializes `rfl::Metadata` with `fields`.
template <class T>
inline constexpr bool has_field_metadata_v =
    internal::has_field_metadata_v<std::remove_cvref_t<T>> ||
    internal::has_field_metadata_v<internal::metadata_fallback_target_t<T>>;

/// True when `T` (or its unwrapped `rfl::Readonly<T>` / tagged-union target)
/// provides `rfl::Metadata<...>::fields` with a guaranteed borrowed lifetime
/// (static member or function returning a borrowed span/lvalue reference).
template <class T>
inline constexpr bool has_borrowed_field_metadata_v =
    internal::HasFieldMetaVar<std::remove_cvref_t<T>> ||
    internal::HasFieldMetaFn<std::remove_cvref_t<T>> ||
    internal::HasFieldMetaVar<internal::metadata_fallback_target_t<T>> ||
    internal::HasFieldMetaFn<internal::metadata_fallback_target_t<T>>;

/// Returns a non-dangling view of out-of-band `rfl::FieldMeta` entries for `T`.
///
/// Rejects `rfl::Metadata<T>::fields()` functions that return owning
/// containers by value at compile time so the returned span can never dangle.
/// Unwraps `rfl::Readonly<T>` and tagged-union wrappers automatically when no
/// specialization is defined directly on `T`.
template <class T>
inline std::span<const FieldMeta> field_metadata() {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = internal::metadata_fallback_target_t<Raw>;
  static_assert(
      !internal::HasAnyFieldMetaFn<Raw> || internal::HasFieldMetaFn<Raw>,
      "rfl::Metadata<T>::fields() must return a borrowed contiguous range "
      "(for example, std::span<const rfl::FieldMeta> or const auto&) so the "
      "returned view does not dangle.");
  static_assert(
      std::is_same_v<Raw, Fallback> ||
          !internal::HasAnyFieldMetaFn<Fallback> ||
          internal::HasFieldMetaFn<Fallback>,
      "rfl::Metadata<T>::fields() must return a borrowed contiguous range "
      "(for example, std::span<const rfl::FieldMeta> or const auto&) so the "
      "returned view does not dangle.");
  if constexpr (internal::HasFieldMetaFn<Raw>) {
    auto&& r = Metadata<Raw>::fields();
    return internal::to_field_meta_span(r);
  } else if constexpr (internal::HasFieldMetaVar<Raw>) {
    return internal::to_field_meta_span(Metadata<Raw>::fields);
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       internal::HasFieldMetaFn<Fallback>) {
    auto&& r = Metadata<Fallback>::fields();
    return internal::to_field_meta_span(r);
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       internal::HasFieldMetaVar<Fallback>) {
    return internal::to_field_meta_span(Metadata<Fallback>::fields);
  } else {
    return {};
  }
}

/// True when `T` (or its unwrapped `rfl::Readonly<T>` / tagged-union target)
/// specializes `rfl::Metadata` with `description`.
template <class T>
inline constexpr bool has_struct_description_v =
    internal::has_struct_description_v<std::remove_cvref_t<T>> ||
    internal::has_struct_description_v<internal::metadata_fallback_target_t<T>>;

/// Returns an owned copy of the out-of-band struct description for `T` (empty
/// if none or null). Safe for static literals, nullable C-strings, and
/// by-value `std::string description()` providers.
template <class T>
inline std::string struct_description() {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = internal::metadata_fallback_target_t<Raw>;
  if constexpr (internal::has_struct_description_v<Raw>) {
    return internal::get_struct_description<Raw>();
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       internal::has_struct_description_v<Fallback>) {
    return internal::get_struct_description<Fallback>();
  } else {
    return {};
  }
}

/// True when `rfl::WireMetadata<T>::default_if_missing` or
/// `rfl::Metadata<T>::default_if_missing` (or their unwrapped
/// `rfl::Readonly<T>` / tagged-union target) is `true`.
template <class T>
inline constexpr bool struct_default_if_missing_v =
    internal::UnifiedWireTraits<std::remove_cvref_t<T>>::struct_default_declared
        ? internal::UnifiedWireTraits<
              std::remove_cvref_t<T>>::struct_default_if_missing
        : internal::UnifiedWireTraits<
              internal::metadata_fallback_target_t<T>>::
              struct_default_if_missing;

/// Looks up a field metadata entry by processed wire name (honoring
/// `FieldMeta::rename`) with optional fallback to the pre-processor member
/// name `_raw_name`.
inline constexpr std::optional<FieldMeta> find_field_metadata(
    const std::span<const FieldMeta> _meta, const std::string_view _wire_name,
    const std::string_view _raw_name = {}) noexcept {
  return internal::find_field_metadata(_meta, _wire_name, _raw_name);
}

}  // namespace rfl

#endif
