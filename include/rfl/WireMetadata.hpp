#ifndef RFL_WIREMETADATA_HPP_
#define RFL_WIREMETADATA_HPP_

#include <cstddef>
#include <span>
#include <string_view>
#include <type_traits>

namespace rfl {

/// Compile-time out-of-band wire/serialization traits attached to a single
/// reflected field WITHOUT wrapping it in `rfl::Rename`, `rfl::DefaultVal`, or
/// `rfl::Skip*`, and WITHOUT pulling documentation, schema-name, or parser
/// headers into DTO definitions.
struct FieldWireMeta {
  /// Pre-processor C++ member name on the reflected struct. Every entry in
  /// `rfl::WireMetadata<T>::fields` must match an existing member name and be
  /// unique within `fields`.
  std::string_view name;

  /// Optional out-of-band wire-name override (equivalent to `rfl::Rename`).
  /// Takes precedence over case-transform processors (for example,
  /// `rfl::SnakeCaseToCamelCase`).
  std::string_view rename = {};

  /// When true, omits this field from required fields during deserialization
  /// and schema generation, keeping its C++ default initializer (when `T` is
  /// default-constructible) or value-initializing the field type otherwise
  /// (equivalent to `rfl::DefaultVal`).
  bool default_if_missing = false;

  /// When true, ignores this field during deserialization and leaves its
  /// default value untouched (equivalent to `rfl::SkipDeserialization`).
  bool skip_read = false;

  /// When true, omits this field from serialization and generated schemas
  /// (equivalent to `rfl::SkipSerialization`).
  bool skip_write = false;
};

/// Specialize `rfl::WireMetadata<T>` alongside DTO `T` to attach wire-affecting
/// traits (`rename`, `default_if_missing`, `skip_read`, `skip_write`) without
/// pulling prose descriptions or schema tooling into runtime codec headers.
///
/// Supported members on a specialization `rfl::WireMetadata<MyStruct>`:
/// - `static constexpr rfl::FieldWireMeta fields[] = { ... };` (or
///   `std::array<rfl::FieldWireMeta, N>`, `std::span<const rfl::FieldWireMeta>`,
///   or a `static constexpr` `fields()` function returning a borrowed
///   contiguous range).
/// - Optional struct-level default-if-missing opt-in (scoped to `MyStruct`):
///   `static constexpr bool default_if_missing = true;`
///
/// ODR note: Because wire traits change the serialized representation and
/// reflected field names of `T`, `rfl::WireMetadata<T>` must be visible
/// consistently wherever `T` is reflected or serialized (typically in the DTO's
/// own header). Keep exporter-only descriptions in `<rfl/Documentation.hpp>`.
template <class T>
struct WireMetadata {};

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

template <std::size_t>
struct WireMetaConstexprSink {};

template <class T>
struct is_wire_field_meta_span : std::false_type {};

template <std::size_t _extent>
struct is_wire_field_meta_span<std::span<const FieldWireMeta, _extent>>
    : std::true_type {};

template <std::size_t _extent>
struct is_wire_field_meta_span<std::span<FieldWireMeta, _extent>>
    : std::true_type {};

template <class T>
struct is_wire_field_meta_c_array : std::false_type {};

template <std::size_t _n>
struct is_wire_field_meta_c_array<FieldWireMeta[_n]> : std::true_type {};

template <std::size_t _n>
struct is_wire_field_meta_c_array<const FieldWireMeta[_n]> : std::true_type {};

template <class R>
concept ContiguousWireFieldMetaCollection =
    is_wire_field_meta_c_array<std::remove_reference_t<R>>::value ||
    requires(const std::remove_reference_t<R>& _r) {
      { _r.data() };
      { _r.size() };
      requires std::is_pointer_v<decltype(_r.data())>;
      requires std::is_same_v<
          std::remove_cv_t<std::remove_pointer_t<decltype(_r.data())>>,
          FieldWireMeta>;
      requires std::is_convertible_v<decltype(_r.size()), std::size_t>;
    };

template <class R>
constexpr std::span<const FieldWireMeta> to_wire_field_meta_span(
    const R& _r) noexcept {
  if constexpr (is_wire_field_meta_c_array<std::remove_reference_t<R>>::value) {
    return std::span<const FieldWireMeta>(
        _r, std::extent_v<std::remove_reference_t<R>>);
  } else {
    return std::span<const FieldWireMeta>(_r.data(),
                                          static_cast<std::size_t>(_r.size()));
  }
}

template <class R>
constexpr std::size_t wire_meta_constexpr_probe(const R& _r) noexcept {
  const auto s = to_wire_field_meta_span(_r);
  std::size_t acc = s.size();
  for (const auto& entry : s) {
    acc += entry.name.size() + entry.rename.size() +
           static_cast<std::size_t>(entry.default_if_missing) +
           static_cast<std::size_t>(entry.skip_read) +
           static_cast<std::size_t>(entry.skip_write);
  }
  return acc;
}

template <class T>
concept HasWireFieldMetaVar = requires {
  // Force Clang to instantiate the initializer and deduce the array bound for
  // partial specializations declaring `static constexpr FieldWireMeta fields[]`.
  sizeof(WireMetadata<T>::fields);
  { WireMetadata<T>::fields } -> ContiguousWireFieldMetaCollection;
  requires !std::is_member_object_pointer_v<decltype(&WireMetadata<T>::fields)>;
};

template <class T>
concept HasAnyWireFieldMetaFn = requires {
  { WireMetadata<T>::fields() } -> ContiguousWireFieldMetaCollection;
};

template <class T>
concept HasWireFieldMetaFn =
    HasAnyWireFieldMetaFn<T> &&
    (std::is_lvalue_reference_v<decltype(WireMetadata<T>::fields())> ||
     is_wire_field_meta_span<
         std::remove_cvref_t<decltype(WireMetadata<T>::fields())>>::value);

template <class T>
concept HasConstexprWireFieldMetaVar =
    HasWireFieldMetaVar<T> &&
    requires {
      typename WireMetaConstexprSink<
          wire_meta_constexpr_probe(WireMetadata<T>::fields)>;
    };

template <class T>
concept HasConstexprWireFieldMetaFn =
    HasWireFieldMetaFn<T> &&
    requires {
      typename WireMetaConstexprSink<
          wire_meta_constexpr_probe(WireMetadata<T>::fields())>;
    };

template <class T>
inline constexpr bool has_any_wire_fields_v =
    HasWireFieldMetaVar<std::remove_cvref_t<T>> ||
    HasAnyWireFieldMetaFn<std::remove_cvref_t<T>>;

template <class T>
inline constexpr bool has_constexpr_wire_fields_v =
    HasConstexprWireFieldMetaVar<std::remove_cvref_t<T>> ||
    HasConstexprWireFieldMetaFn<std::remove_cvref_t<T>>;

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
      typename WireMetaConstexprSink<
          WireMetadata<T>::default_if_missing ? std::size_t{1} : std::size_t{0}>;
    };

template <class T>
constexpr std::span<const FieldWireMeta> get_constexpr_wire_fields() noexcept {
  using U = std::remove_cvref_t<T>;
  static_assert(
      !has_any_wire_fields_v<U> || has_constexpr_wire_fields_v<U>,
      "rfl::WireMetadata<T>::fields must be usable in a constant expression "
      "(static constexpr) and return a borrowed contiguous range.");
  if constexpr (HasConstexprWireFieldMetaFn<U>) {
    return to_wire_field_meta_span(WireMetadata<U>::fields());
  } else if constexpr (HasConstexprWireFieldMetaVar<U>) {
    return to_wire_field_meta_span(WireMetadata<U>::fields);
  } else {
    return {};
  }
}

struct WireFieldSummaryData {
  bool has_entries = false;
  bool has_renames = false;
  bool has_defaults = false;
  bool has_skip_read = false;
  bool has_skip_write = false;
  bool has_duplicate_names = false;
};

constexpr WireFieldSummaryData summarize_wire_fields(
    const std::span<const FieldWireMeta> _fields) noexcept {
  WireFieldSummaryData out{};
  out.has_entries = !_fields.empty();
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

/// Zero-instantiation fast path for unspecialized types: never evaluates a
/// consteval lambda or loops over fields unless `WireMetadata<T>::fields` is
/// actually specialized.
template <class T, bool _has_fields = has_any_wire_fields_v<T>>
struct WireFieldTraitSummary {
  static constexpr bool has_entries = false;
  static constexpr bool has_renames = false;
  static constexpr bool has_defaults = false;
  static constexpr bool has_skip_read = false;
  static constexpr bool has_skip_write = false;
  static constexpr bool has_duplicate_names = false;
  static constexpr bool has_any_wire_trait = false;
};

template <class T>
struct WireFieldTraitSummary<T, true> {
  using U = std::remove_cvref_t<T>;
  static_assert(
      has_constexpr_wire_fields_v<U>,
      "rfl::WireMetadata<T>::fields must be usable in a constant expression "
      "(static constexpr) and return a borrowed contiguous range.");
  static constexpr WireFieldSummaryData kData =
      summarize_wire_fields(get_constexpr_wire_fields<U>());
  static_assert(!kData.has_duplicate_names,
                "rfl::WireMetadata<T>::fields contains duplicate field names.");
  static constexpr bool has_entries = kData.has_entries;
  static constexpr bool has_renames = kData.has_renames;
  static constexpr bool has_defaults = kData.has_defaults;
  static constexpr bool has_skip_read = kData.has_skip_read;
  static constexpr bool has_skip_write = kData.has_skip_write;
  static constexpr bool has_duplicate_names = kData.has_duplicate_names;
  static constexpr bool has_any_wire_trait =
      has_renames || has_defaults || has_skip_read || has_skip_write;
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
inline constexpr bool wire_struct_default_if_missing_direct_v =
    WireStructDefaultHelper<std::remove_cvref_t<T>>::value;

template <class T>
constexpr const FieldWireMeta* wire_find_constexpr_field(
    const std::string_view _raw_name) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (has_constexpr_wire_fields_v<U>) {
    for (const auto& entry : get_constexpr_wire_fields<U>()) {
      if (entry.name == _raw_name) {
        return &entry;
      }
    }
  }
  return nullptr;
}

inline constexpr const FieldWireMeta* find_field_wire_metadata(
    const std::span<const FieldWireMeta> _meta,
    const std::string_view _wire_name,
    const std::string_view _raw_name = {}) noexcept {
  for (const auto& entry : _meta) {
    if (!entry.rename.empty()) {
      if (entry.rename == _wire_name &&
          (_raw_name.empty() || entry.name == _raw_name)) {
        return &entry;
      }
    } else if (entry.name == _wire_name) {
      return &entry;
    }
  }
  if (!_raw_name.empty()) {
    for (const auto& entry : _meta) {
      if (entry.name == _raw_name) {
        return &entry;
      }
    }
  }
  return nullptr;
}

}  // namespace internal

/// True when `T` (or its unwrapped `rfl::Readonly<T>` / tagged-union target)
/// specializes `rfl::WireMetadata` with `fields`.
template <class T>
inline constexpr bool has_wire_metadata_v =
    internal::has_any_wire_fields_v<std::remove_cvref_t<T>> ||
    internal::has_any_wire_fields_v<internal::metadata_fallback_target_t<T>>;

/// Returns a `constexpr` non-dangling view of out-of-band `rfl::FieldWireMeta`
/// entries for `T`. Unwraps `rfl::Readonly<T>` and tagged-union wrappers
/// automatically when no specialization is defined directly on `T`.
template <class T>
constexpr std::span<const FieldWireMeta> wire_metadata() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = internal::metadata_fallback_target_t<Raw>;
  if constexpr (internal::has_any_wire_fields_v<Raw>) {
    static_assert(
        !internal::WireFieldTraitSummary<Raw>::has_duplicate_names,
        "rfl::WireMetadata<T>::fields contains duplicate field names.");
    return internal::get_constexpr_wire_fields<Raw>();
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       internal::has_any_wire_fields_v<Fallback>) {
    static_assert(
        !internal::WireFieldTraitSummary<Fallback>::has_duplicate_names,
        "rfl::WireMetadata<T>::fields contains duplicate field names.");
    return internal::get_constexpr_wire_fields<Fallback>();
  } else {
    return {};
  }
}

/// True when `rfl::WireMetadata<T>::default_if_missing` (or its unwrapped
/// `rfl::Readonly<T>` / tagged-union target) is `true`.
template <class T>
inline constexpr bool wire_struct_default_if_missing_v =
    internal::WireStructDefaultHelper<std::remove_cvref_t<T>>::declared
        ? internal::WireStructDefaultHelper<std::remove_cvref_t<T>>::value
        : internal::WireStructDefaultHelper<
              internal::metadata_fallback_target_t<T>>::value;

/// Swap-safe lookup of a `FieldWireMeta` entry by effective wire name (honoring
/// `FieldWireMeta::rename`) with optional fallback to the pre-processor C++
/// member name `_raw_name`. Returns `nullptr` if no entry matches.
inline constexpr const FieldWireMeta* find_field_wire_metadata(
    const std::span<const FieldWireMeta> _meta,
    const std::string_view _wire_name,
    const std::string_view _raw_name = {}) noexcept {
  return internal::find_field_wire_metadata(_meta, _wire_name, _raw_name);
}

}  // namespace rfl

#endif  // RFL_WIREMETADATA_HPP_
