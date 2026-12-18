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

namespace rfl {

/// Out-of-band per-field metadata (documentation, deprecation, and optional
/// compile-time wire/serialization traits) attached to a reflected struct
/// WITHOUT wrapping fields in `rfl::Description`, `rfl::Deprecated`,
/// `rfl::Rename`, `rfl::DefaultVal`, or `rfl::Skip*`.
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
struct readonly_unwrap {
  using type = std::remove_cvref_t<T>;
};

template <class T>
  requires requires {
    typename std::remove_cvref_t<T>::RflReadonlyTag;
    typename std::remove_cvref_t<T>::NamedTupleType;
  }
struct readonly_unwrap<T> {
  using type = typename std::remove_cvref_t<T>::NamedTupleType;
};

template <class T>
using readonly_unwrap_t =
    typename readonly_unwrap<std::remove_cvref_t<T>>::type;

template <class T>
using metadata_fallback_target_t = readonly_unwrap_t<metadata_target_t<T>>;

template <class T>
inline constexpr std::size_t metadata_field_offset_v =
    metadata_target<T>::field_offset;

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

template <class T>
concept HasFieldMetaVar = requires {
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
      if (entry.rename == _wire_name) {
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

template <std::size_t>
struct MetadataConstexprSink {};

template <class T>
concept HasStructDefaultIfMissing = requires {
  Metadata<T>::default_if_missing;
  requires std::is_same_v<
      std::remove_cvref_t<decltype(Metadata<T>::default_if_missing)>, bool>;
  requires !std::is_member_object_pointer_v<
      decltype(&Metadata<T>::default_if_missing)>;
};

template <class T>
inline constexpr bool metadata_struct_default_if_missing_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (HasStructDefaultIfMissing<U>) {
    return Metadata<U>::default_if_missing;
  } else {
    return false;
  }
}();

template <class T>
concept HasConstexprFieldMetaVar =
    HasFieldMetaVar<T> &&
    requires {
      typename MetadataConstexprSink<to_field_meta_span(Metadata<T>::fields)
                                         .size()>;
    };

template <class T>
concept HasConstexprFieldMetaFn =
    HasFieldMetaFn<T> &&
    requires {
      typename MetadataConstexprSink<to_field_meta_span(Metadata<T>::fields())
                                         .size()>;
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

constexpr bool field_meta_has_wire_traits(const FieldMeta& _m) noexcept {
  return !_m.rename.empty() || _m.default_if_missing || _m.skip_read ||
         _m.skip_write;
}

template <class T>
inline constexpr bool metadata_has_field_renames_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!has_constexpr_field_metadata_v<U>) {
    return false;
  } else {
    for (const auto& entry : get_constexpr_field_metadata<U>()) {
      if (!entry.rename.empty()) return true;
    }
    return false;
  }
}();

template <class T>
inline constexpr bool metadata_has_field_defaults_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!has_constexpr_field_metadata_v<U>) {
    return false;
  } else {
    for (const auto& entry : get_constexpr_field_metadata<U>()) {
      if (entry.default_if_missing) return true;
    }
    return false;
  }
}();

template <class T>
inline constexpr bool metadata_has_field_skip_read_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!has_constexpr_field_metadata_v<U>) {
    return false;
  } else {
    for (const auto& entry : get_constexpr_field_metadata<U>()) {
      if (entry.skip_read) return true;
    }
    return false;
  }
}();

template <class T>
inline constexpr bool metadata_has_field_skip_write_v = []() consteval {
  using U = std::remove_cvref_t<T>;
  if constexpr (!has_constexpr_field_metadata_v<U>) {
    return false;
  } else {
    for (const auto& entry : get_constexpr_field_metadata<U>()) {
      if (entry.skip_write) return true;
    }
    return false;
  }
}();

template <class T>
inline constexpr bool metadata_has_field_wire_traits_v =
    metadata_has_field_renames_v<T> || metadata_has_field_defaults_v<T> ||
    metadata_has_field_skip_read_v<T> || metadata_has_field_skip_write_v<T>;

template <class T>
inline constexpr bool metadata_has_wire_traits_v =
    metadata_struct_default_if_missing_v<T> ||
    metadata_has_field_wire_traits_v<T>;

template <class T>
constexpr std::optional<FieldMeta> metadata_find_constexpr_field(
    const std::string_view _raw_name) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (has_constexpr_field_metadata_v<U>) {
    for (const auto& entry : get_constexpr_field_metadata<U>()) {
      if (entry.name == _raw_name) {
        return entry;
      }
    }
  }
  return std::nullopt;
}

template <class T, std::size_t _n>
constexpr bool metadata_validate_wire_trait_names(
    const std::array<std::string_view, _n>& _raw_names,
    const std::size_t _offset = 0) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (!has_constexpr_field_metadata_v<U>) {
    return true;
  } else {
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
    return true;
  }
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
  if constexpr (has_constexpr_field_metadata_v<U>) {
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

/// True when `rfl::Metadata<T>::default_if_missing` (or its unwrapped
/// `rfl::Readonly<T>` / tagged-union target) is `true`.
template <class T>
inline constexpr bool struct_default_if_missing_v = []() consteval {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = internal::metadata_fallback_target_t<Raw>;
  if constexpr (internal::HasStructDefaultIfMissing<Raw>) {
    return Metadata<Raw>::default_if_missing;
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       internal::HasStructDefaultIfMissing<Fallback>) {
    return Metadata<Fallback>::default_if_missing;
  } else {
    return false;
  }
}();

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
