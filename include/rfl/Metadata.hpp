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
  bool has_duplicate_names = false;
};

constexpr LegacyMetaFieldSummaryData summarize_legacy_meta_fields(
    const std::span<const FieldMeta> _fields) noexcept {
  LegacyMetaFieldSummaryData out{};
  for (std::size_t i = 0; i < _fields.size(); ++i) {
    const auto& entry = _fields[i];
    if (!entry.rename.empty()) out.has_renames = true;
    if (entry.default_if_missing) out.has_defaults = true;
    if (entry.skip_read) out.has_skip_read = true;
    if (entry.skip_write) out.has_skip_write = true;
    for (std::size_t j = i + 1; j < _fields.size(); ++j) {
      if (_fields[j].name == entry.name) {
        out.has_duplicate_names = true;
      }
    }
  }
  return out;
}

template <class T, bool _has_fields = has_constexpr_field_metadata_v<T>>
struct LegacyMetaFieldTraitSummary {
  static constexpr bool has_renames = false;
  static constexpr bool has_defaults = false;
  static constexpr bool has_skip_read = false;
  static constexpr bool has_skip_write = false;
  static constexpr bool has_duplicate_names = false;
  static constexpr bool has_any_wire_trait = false;
};

template <class T>
struct LegacyMetaFieldTraitSummary<T, true> {
  using U = std::remove_cvref_t<T>;
  static constexpr LegacyMetaFieldSummaryData kData =
      summarize_legacy_meta_fields(get_constexpr_field_metadata<U>());
  static_assert(!kData.has_duplicate_names,
                "rfl::Metadata<T>::fields contains duplicate field names.");
  static constexpr bool has_renames = kData.has_renames;
  static constexpr bool has_defaults = kData.has_defaults;
  static constexpr bool has_skip_read = kData.has_skip_read;
  static constexpr bool has_skip_write = kData.has_skip_write;
  static constexpr bool has_duplicate_names = kData.has_duplicate_names;
  static constexpr bool has_any_wire_trait =
      has_renames || has_defaults || has_skip_read || has_skip_write;
};

template <class T>
struct LegacyFieldsHook<T, true> {
  using U = std::remove_cvref_t<T>;
  using Summary = LegacyMetaFieldTraitSummary<U>;

  static constexpr bool has_renames = Summary::has_renames;
  static constexpr bool has_defaults = Summary::has_defaults;
  static constexpr bool has_skip_read = Summary::has_skip_read;
  static constexpr bool has_skip_write = Summary::has_skip_write;
  static constexpr bool has_any_wire_trait = Summary::has_any_wire_trait;

  static constexpr WireTraitEntry find_wire_entry(
      const std::string_view _raw_name) noexcept {
    if constexpr (has_constexpr_field_metadata_v<U>) {
      for (const auto& entry : get_constexpr_field_metadata<U>()) {
        if (entry.name == _raw_name) {
          return WireTraitEntry{.rename = entry.rename,
                                .default_if_missing = entry.default_if_missing,
                                .skip_read = entry.skip_read,
                                .skip_write = entry.skip_write,
                                .found = true};
        }
      }
    }
    return {};
  }

  template <std::size_t _n>
  static constexpr bool validate_names(
      const std::array<std::string_view, _n>& _raw_names,
      const std::size_t _offset) noexcept {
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
};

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
    if constexpr (internal::has_constexpr_field_metadata_v<Raw>) {
      static_assert(
          !internal::LegacyMetaFieldTraitSummary<Raw>::has_duplicate_names,
          "rfl::Metadata<T>::fields contains duplicate field names.");
    }
    auto&& r = Metadata<Raw>::fields();
    return internal::to_field_meta_span(r);
  } else if constexpr (internal::HasFieldMetaVar<Raw>) {
    if constexpr (internal::has_constexpr_field_metadata_v<Raw>) {
      static_assert(
          !internal::LegacyMetaFieldTraitSummary<Raw>::has_duplicate_names,
          "rfl::Metadata<T>::fields contains duplicate field names.");
    }
    return internal::to_field_meta_span(Metadata<Raw>::fields);
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       internal::HasFieldMetaFn<Fallback>) {
    if constexpr (internal::has_constexpr_field_metadata_v<Fallback>) {
      static_assert(
          !internal::LegacyMetaFieldTraitSummary<Fallback>::has_duplicate_names,
          "rfl::Metadata<T>::fields contains duplicate field names.");
    }
    auto&& r = Metadata<Fallback>::fields();
    return internal::to_field_meta_span(r);
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       internal::HasFieldMetaVar<Fallback>) {
    if constexpr (internal::has_constexpr_field_metadata_v<Fallback>) {
      static_assert(
          !internal::LegacyMetaFieldTraitSummary<Fallback>::has_duplicate_names,
          "rfl::Metadata<T>::fields contains duplicate field names.");
    }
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
    internal::effective_struct_default_if_missing_v<T>;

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
