#ifndef RFL_DOCUMENTATION_HPP_
#define RFL_DOCUMENTATION_HPP_

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Metadata.hpp"
#include "WireMetadata.hpp"

namespace rfl {

template <class... Ps>
struct Processors;

/// Out-of-band per-field documentation (description and deprecation message)
/// attached to a reflected struct or DTO separately from wire traits.
struct FieldDoc {
  /// Pre-processor C++ member name (or explicit wire name). When wire metadata
  /// renames C++ member `foo` to `"bar"`, entries keyed by `"foo"` and entries
  /// keyed by `"bar"` both resolve cleanly, with swap-safe matching when field
  /// names are permuted.
  std::string_view name;

  /// Optional human-readable description emitted in generated schemas and
  /// exposed via `rfl::for_each_field`.
  std::string_view description = {};

  /// Optional deprecation message. When non-empty, marks the field deprecated
  /// in generated schemas and `rfl::for_each_field`.
  std::string_view deprecation_message = {};
};

/// Sentinel tag returned by an unspecialized `Catalog::doc<T>` declaration.
struct NoDocTag {
  static constexpr bool is_rfl_no_doc = true;
};

/// Default initializer for catalog-owned variable templates:
/// ```cpp
/// struct MyCatalog {
///   template <class T>
///   static constexpr auto doc = rfl::no_doc;
/// };
/// ```
inline constexpr NoDocTag no_doc{};

/// Compile-time struct + field documentation bundle produced by `rfl::doc(...)`
/// or `rfl::checked_doc<T>(...)`. Usable in `constexpr` / `consteval` contexts
/// with zero heap allocations.
template <std::size_t _n>
struct StaticDoc {
  static constexpr bool is_rfl_static_doc = true;
  static constexpr std::size_t field_count = _n;
  std::string_view description{};
  std::array<FieldDoc, _n> fields{};

  constexpr std::span<const FieldDoc> field_span() const noexcept {
    return fields;
  }
};

template <>
struct StaticDoc<0> {
  static constexpr bool is_rfl_static_doc = true;
  static constexpr std::size_t field_count = 0;
  std::string_view description{};

  constexpr std::span<const FieldDoc> field_span() const noexcept { return {}; }
};

/// Non-owning runtime documentation view returned by out-of-line `.cpp`
/// functions registered with `rfl::doc_provider(&fn)`.
struct DocView {
  std::string_view description{};
  std::span<const FieldDoc> fields{};
};

/// Out-of-line runtime documentation provider wrapper for `Catalog::doc<T>`.
/// Keeps prose edits out of headers while preserving ODR-safe catalog lookup.
struct DocProvider {
  static constexpr bool is_rfl_doc_provider = true;
  using Fn = DocView (*)();
  Fn fn = nullptr;
};

/// Constructs a compile-time struct-only documentation bundle.
constexpr StaticDoc<0> doc(const std::string_view _description) noexcept {
  return StaticDoc<0>{.description = _description};
}

/// Constructs a compile-time field-only documentation bundle, deducing the
/// field count automatically from a braced `rfl::FieldDoc` array.
template <std::size_t _n>
constexpr StaticDoc<_n> doc(const FieldDoc (&_fields)[_n]) noexcept {
  StaticDoc<_n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.fields[i] = _fields[i];
  }
  return out;
}

/// Constructs a compile-time struct + field documentation bundle, deducing the
/// field count automatically from a braced `rfl::FieldDoc` array.
template <std::size_t _n>
constexpr StaticDoc<_n> doc(const std::string_view _description,
                            const FieldDoc (&_fields)[_n]) noexcept {
  StaticDoc<_n> out{.description = _description};
  for (std::size_t i = 0; i < _n; ++i) {
    out.fields[i] = _fields[i];
  }
  return out;
}

/// Wraps an out-of-line `.cpp` prose function returning `rfl::DocView` for use
/// in `Catalog::doc<T>`.
constexpr DocProvider doc_provider(const DocProvider::Fn _fn) noexcept {
  return DocProvider{_fn};
}

/// Specialize `rfl::Documentation<T, Catalog>` in exporter-only headers or TUs
/// to attach human-readable prose and deprecation messages to `T` under an
/// explicit `Catalog` tag type.
///
/// ODR safety:
/// - Runtime codec TUs never mention `Catalog` and never inspect
///   `rfl::Documentation<T, Catalog>`, so including or omitting documentation
///   headers cannot change shared parser, reader, writer, or introspection
///   instantiations across linked translation units.
/// - Exporter TUs opt in explicitly by passing `rfl::CatalogDocs<Catalog>` or
///   `rfl::CatalogDocsOnly<Catalog>` to `rfl::json::to_schema`,
///   `rfl::rpc::to_manifest`, `rfl::for_each_field`, `rfl::struct_doc`,
///   `rfl::constexpr_struct_description`, `rfl::field_docs`, or
///   `rfl::constexpr_field_docs`.
///
/// Supported members on `rfl::Documentation<MyStruct, MyCatalog>`:
/// - Compile-time catalog tables (zero allocation, usable in `consteval`):
///   - `static constexpr std::string_view description = "...";`
///   - `static constexpr rfl::FieldDoc fields[] = { ... };` (or `std::array` /
///     `std::span` / `static constexpr` `fields()`).
/// - Out-of-line `.cpp` prose (zero header rebuilds on prose edits):
///   - `static std::string_view description();` (or returning `std::string` /
///     `const char*`; `nullptr` is treated as empty).
///   - `static std::span<const rfl::FieldDoc> fields();` (or returning a
///     borrowed `const` lvalue reference to a contiguous collection).
template <class T, class Catalog>
struct Documentation {};

/// Documentation policy marker: disable all out-of-band documentation
/// (`rfl::Metadata<T>` prose and `rfl::Documentation<T, Catalog>`), keeping
/// only inline `rfl::Description` / `rfl::Deprecated` wrappers. Wire traits
/// from `rfl::WireMetadata<T>` and `rfl::Metadata<T>` are unaffected.
struct NoDocs {
  static constexpr bool is_marker_processor = true;
  static constexpr bool is_doc_policy = true;
};

/// Default documentation policy marker (backwards-compatible): consults legacy
/// `rfl::Metadata<T>` prose and inline `rfl::Description` / `rfl::Deprecated`
/// wrappers, never consulting `rfl::Documentation<T, Catalog>`.
struct MetadataDocs {
  static constexpr bool is_marker_processor = true;
  static constexpr bool is_doc_policy = true;
};

/// Documentation policy marker: consults `rfl::Documentation<T, Catalog>`
/// first, falling back per struct / per field attribute to legacy
/// `rfl::Metadata<T>` prose, then inline `rfl::Description` /
/// `rfl::Deprecated` wrappers.
///
/// `Catalog` must be a complete type at the point of use so missing catalog
/// headers cannot silently omit documentation or create ODR mismatches.
template <class Catalog>
struct CatalogDocs {
  static constexpr bool is_marker_processor = true;
  static constexpr bool is_doc_policy = true;
  using CatalogType = Catalog;
};

/// Documentation policy marker: consults ONLY `rfl::Documentation<T, Catalog>`
/// and inline `rfl::Description` / `rfl::Deprecated` wrappers, ignoring legacy
/// `rfl::Metadata<T>` prose. Wire traits from `rfl::WireMetadata<T>` and
/// `rfl::Metadata<T>` remain active.
///
/// `Catalog` must be a complete type at the point of use.
template <class Catalog>
struct CatalogDocsOnly {
  static constexpr bool is_marker_processor = true;
  static constexpr bool is_doc_policy = true;
  using CatalogType = Catalog;
};

namespace internal {

template <class P>
struct IsDocPolicyTrait : std::false_type {};

template <>
struct IsDocPolicyTrait<NoDocs> : std::true_type {};

template <>
struct IsDocPolicyTrait<MetadataDocs> : std::true_type {};

template <class Catalog>
struct IsDocPolicyTrait<CatalogDocs<Catalog>> : std::true_type {};

template <class Catalog>
struct IsDocPolicyTrait<CatalogDocsOnly<Catalog>> : std::true_type {};

template <class P>
inline constexpr bool is_doc_policy_v =
    IsDocPolicyTrait<std::remove_cvref_t<P>>::value;

template <class P>
struct DocPolicyInfo {
  static constexpr bool valid = false;
  static constexpr bool uses_metadata = false;
  static constexpr bool uses_catalog = false;
  using CatalogType = void;
};

template <>
struct DocPolicyInfo<NoDocs> {
  static constexpr bool valid = true;
  static constexpr bool uses_metadata = false;
  static constexpr bool uses_catalog = false;
  using CatalogType = void;
};

template <>
struct DocPolicyInfo<MetadataDocs> {
  static constexpr bool valid = true;
  static constexpr bool uses_metadata = true;
  static constexpr bool uses_catalog = false;
  using CatalogType = void;
};

template <class Catalog>
struct DocPolicyInfo<CatalogDocs<Catalog>> {
  static_assert(
      requires { sizeof(Catalog); },
      "rfl::CatalogDocs<Catalog> requires Catalog to be a complete type at the "
      "point of use so documentation specializations cannot be silently "
      "missed.");
  static constexpr bool valid = true;
  static constexpr bool uses_metadata = true;
  static constexpr bool uses_catalog = true;
  using CatalogType = Catalog;
};

template <class Catalog>
struct DocPolicyInfo<CatalogDocsOnly<Catalog>> {
  static_assert(
      requires { sizeof(Catalog); },
      "rfl::CatalogDocsOnly<Catalog> requires Catalog to be a complete type at "
      "the point of use so documentation specializations cannot be silently "
      "missed.");
  static constexpr bool valid = true;
  static constexpr bool uses_metadata = false;
  static constexpr bool uses_catalog = true;
  using CatalogType = Catalog;
};

template <class P>
inline constexpr bool doc_policy_uses_metadata_v =
    DocPolicyInfo<std::remove_cvref_t<P>>::uses_metadata;

template <class P>
inline constexpr bool doc_policy_uses_catalog_v =
    DocPolicyInfo<std::remove_cvref_t<P>>::uses_catalog;

template <class P>
using doc_policy_catalog_t =
    typename DocPolicyInfo<std::remove_cvref_t<P>>::CatalogType;

template <class P>
struct IsNestedProcessorsPack : std::false_type {};

template <class... Ps>
struct IsNestedProcessorsPack<Processors<Ps...>> : std::true_type {};

template <class Current, class Next>
struct MergeDocPolicies {
  static_assert(
      std::is_same_v<Current, Next>,
      "Conflicting documentation policies in processor list; specify at most "
      "one of rfl::NoDocs, rfl::MetadataDocs, rfl::CatalogDocs<Catalog>, or "
      "rfl::CatalogDocsOnly<Catalog>.");
  using type = Current;
};

template <class Next>
struct MergeDocPolicies<void, Next> {
  using type = Next;
};

template <class Current>
struct MergeDocPolicies<Current, void> {
  using type = Current;
};

template <>
struct MergeDocPolicies<void, void> {
  using type = void;
};

template <class Acc, class... Rest>
struct ExtractDocPolicyFold {
  using type = Acc;
};

template <class Acc, class Head, class... Tail>
struct ExtractDocPolicyFold<Acc, Head, Tail...> {
  using CleanHead = std::remove_cvref_t<Head>;
  using HeadPolicy = std::conditional_t<is_doc_policy_v<CleanHead>, CleanHead,
                                        void>;
  using NextAcc = typename MergeDocPolicies<Acc, HeadPolicy>::type;
  using type = typename ExtractDocPolicyFold<NextAcc, Tail...>::type;
};

template <class Acc, class... NestedPs, class... Tail>
struct ExtractDocPolicyFold<Acc, Processors<NestedPs...>, Tail...> {
  using NestedAcc = typename ExtractDocPolicyFold<Acc, NestedPs...>::type;
  using type = typename ExtractDocPolicyFold<NestedAcc, Tail...>::type;
};

template <class ProcessorsType>
struct ExtractDocPolicy {
  using type = MetadataDocs;
};

template <>
struct ExtractDocPolicy<Processors<>> {
  using type = MetadataDocs;
};

template <class... Ps>
struct ExtractDocPolicy<Processors<Ps...>> {
  static constexpr bool kAnyPolicyOrNested =
      ((is_doc_policy_v<Ps> || IsNestedProcessorsPack<std::remove_cvref_t<Ps>>::value) ||
       ...);
  using RawPolicy = std::conditional_t<
      kAnyPolicyOrNested,
      typename ExtractDocPolicyFold<void, Ps...>::type, void>;
  using type = std::conditional_t<std::is_void_v<RawPolicy>, MetadataDocs,
                                  RawPolicy>;
  static_assert(DocPolicyInfo<type>::valid, "Invalid documentation policy.");
};

template <class ProcessorsType>
using doc_policy_t = typename ExtractDocPolicy<ProcessorsType>::type;

template <std::size_t>
struct DocConstexprSink {};

template <class T>
struct is_field_doc_span : std::false_type {};

template <std::size_t _extent>
struct is_field_doc_span<std::span<const FieldDoc, _extent>> : std::true_type {};

template <std::size_t _extent>
struct is_field_doc_span<std::span<FieldDoc, _extent>> : std::true_type {};

template <class T>
struct is_field_doc_c_array : std::false_type {};

template <std::size_t _n>
struct is_field_doc_c_array<FieldDoc[_n]> : std::true_type {};

template <std::size_t _n>
struct is_field_doc_c_array<const FieldDoc[_n]> : std::true_type {};

template <class R>
concept ContiguousFieldDocCollection =
    is_field_doc_c_array<std::remove_reference_t<R>>::value ||
    requires(const std::remove_reference_t<R>& _r) {
      { _r.data() };
      { _r.size() };
      requires std::is_pointer_v<decltype(_r.data())>;
      requires std::is_same_v<
          std::remove_cv_t<std::remove_pointer_t<decltype(_r.data())>>,
          FieldDoc>;
      requires std::is_convertible_v<decltype(_r.size()), std::size_t>;
    };

template <class R>
constexpr std::span<const FieldDoc> to_field_doc_span(const R& _r) noexcept {
  if constexpr (is_field_doc_c_array<std::remove_reference_t<R>>::value) {
    return std::span<const FieldDoc>(_r,
                                     std::extent_v<std::remove_reference_t<R>>);
  } else {
    return std::span<const FieldDoc>(_r.data(),
                                     static_cast<std::size_t>(_r.size()));
  }
}

template <class R>
constexpr std::size_t field_doc_constexpr_probe(const R& _r) noexcept {
  const auto s = to_field_doc_span(_r);
  std::size_t acc = s.size();
  for (const auto& entry : s) {
    acc += entry.name.size() + entry.description.size() +
           entry.deprecation_message.size();
  }
  return acc;
}

template <class T>
struct is_static_doc_type : std::false_type {};

template <std::size_t _n>
struct is_static_doc_type<StaticDoc<_n>> : std::true_type {};

template <class T>
inline constexpr bool is_static_doc_v =
    is_static_doc_type<std::remove_cvref_t<T>>::value;

template <class T>
inline constexpr bool is_no_doc_v =
    std::is_same_v<std::remove_cvref_t<T>, NoDocTag>;

template <class T>
inline constexpr bool is_doc_provider_v =
    std::is_same_v<std::remove_cvref_t<T>, DocProvider>;

template <class T>
inline constexpr bool is_doc_view_v =
    std::is_same_v<std::remove_cvref_t<T>, DocView>;

// Catalog-owned concise declarations (`Catalog::template doc<T>` variable
// template or `Catalog::template doc<T>()` static function template).
template <class T, class Catalog>
concept HasCatalogDocVar = requires {
  Catalog::template doc<T>;
  requires !std::is_member_object_pointer_v<decltype(&Catalog::template doc<T>)>;
  requires !is_no_doc_v<decltype(Catalog::template doc<T>)>;
  requires(is_static_doc_v<decltype(Catalog::template doc<T>)> ||
           is_doc_provider_v<decltype(Catalog::template doc<T>)>);
};

template <class T, class Catalog>
concept HasCatalogDocFn = requires {
  Catalog::template doc<T>();
  requires !is_no_doc_v<decltype(Catalog::template doc<T>())>;
  requires(is_static_doc_v<decltype(Catalog::template doc<T>())> ||
           is_doc_provider_v<decltype(Catalog::template doc<T>())> ||
           is_doc_view_v<decltype(Catalog::template doc<T>())>);
};

template <class T, class Catalog>
concept HasCatalogStaticDocVar =
    HasCatalogDocVar<T, Catalog> &&
    is_static_doc_v<decltype(Catalog::template doc<T>)>;

template <class T, class Catalog>
concept HasCatalogProviderDocVar =
    HasCatalogDocVar<T, Catalog> &&
    is_doc_provider_v<decltype(Catalog::template doc<T>)>;

template <class T, class Catalog>
concept HasCatalogStaticDocFn =
    HasCatalogDocFn<T, Catalog> &&
    is_static_doc_v<decltype(Catalog::template doc<T>())>;

template <class T, class Catalog>
concept HasCatalogProviderDocFn =
    HasCatalogDocFn<T, Catalog> &&
    is_doc_provider_v<decltype(Catalog::template doc<T>())>;

template <class T, class Catalog>
concept HasCatalogViewDocFn =
    HasCatalogDocFn<T, Catalog> &&
    is_doc_view_v<decltype(Catalog::template doc<T>())>;

// Materializes a `StaticDoc<N>` from `Catalog::doc<T>` (variable template) or
// `Catalog::doc<T>()` (function template) into class-template static constexpr
// storage so `std::span<const FieldDoc>` never dangles and never relies on
// out-of-class member variable template ODR linkage across compilers.
template <class T, class Catalog>
struct CatalogStaticDocVarStorage {
  static constexpr auto value = Catalog::template doc<T>;
};

template <class T, class Catalog>
struct CatalogStaticDocFnStorage {
  static constexpr auto value = Catalog::template doc<T>();
};

template <class T, class Catalog>
concept HasCatalogStaticFieldsVar =
    HasCatalogStaticDocVar<T, Catalog> &&
    (std::remove_cvref_t<decltype(Catalog::template doc<T>)>::field_count > 0);

template <class T, class Catalog>
concept HasCatalogStaticFieldsFn =
    HasCatalogStaticDocFn<T, Catalog> &&
    (std::remove_cvref_t<decltype(Catalog::template doc<T>())>::field_count >
     0);

template <class T, class Catalog>
concept HasCatalogStaticDescVar =
    HasCatalogStaticDocVar<T, Catalog> &&
    (!Catalog::template doc<T>.description.empty());

template <class T, class Catalog>
concept HasCatalogStaticDescFn =
    HasCatalogStaticDocFn<T, Catalog> &&
    (!CatalogStaticDocFnStorage<T, Catalog>::value.description.empty());

template <class T, class Catalog>
concept HasFieldDocVar = requires {
  // Force Clang to instantiate the initializer and deduce the array bound for
  // partial specializations declaring `static constexpr FieldDoc fields[]`.
  sizeof(Documentation<T, Catalog>::fields);
  { Documentation<T, Catalog>::fields } -> ContiguousFieldDocCollection;
  requires !std::is_member_object_pointer_v<
      decltype(&Documentation<T, Catalog>::fields)>;
};

template <class T, class Catalog>
concept HasAnyFieldDocFn = requires {
  { Documentation<T, Catalog>::fields() } -> ContiguousFieldDocCollection;
};

template <class T, class Catalog>
concept HasFieldDocFn =
    HasAnyFieldDocFn<T, Catalog> &&
    (std::is_lvalue_reference_v<decltype(Documentation<T, Catalog>::fields())> ||
     is_field_doc_span<std::remove_cvref_t<
         decltype(Documentation<T, Catalog>::fields())>>::value);

template <class T, class Catalog>
concept HasConstexprFieldDocVar =
    HasFieldDocVar<T, Catalog> &&
    requires {
      typename DocConstexprSink<
          field_doc_constexpr_probe(Documentation<T, Catalog>::fields)>;
    };

template <class T, class Catalog>
concept HasConstexprFieldDocFn =
    HasFieldDocFn<T, Catalog> &&
    requires {
      typename DocConstexprSink<
          field_doc_constexpr_probe(Documentation<T, Catalog>::fields())>;
    };

template <class T, class Catalog>
concept HasCatalogStructDescVar = requires {
  Documentation<T, Catalog>::description;
  requires std::is_convertible_v<decltype(Documentation<T, Catalog>::description),
                                 std::string_view>;
  requires !std::is_member_object_pointer_v<
      decltype(&Documentation<T, Catalog>::description)>;
};

template <class T, class Catalog>
concept HasCatalogStructDescFn = requires {
  Documentation<T, Catalog>::description();
  requires std::is_convertible_v<
      decltype(Documentation<T, Catalog>::description()), std::string_view>;
};

template <class T, class Catalog>
concept HasConstexprCatalogStructDescVar =
    HasCatalogStructDescVar<T, Catalog> &&
    requires {
      typename DocConstexprSink<
          struct_desc_constexpr_probe(Documentation<T, Catalog>::description)>;
    };

template <class T, class Catalog>
concept HasConstexprCatalogStructDescFn =
    HasCatalogStructDescFn<T, Catalog> &&
    requires {
      typename DocConstexprSink<struct_desc_constexpr_probe(
          Documentation<T, Catalog>::description())>;
    };

template <class T, class Catalog>
inline constexpr bool has_documentation_spec_direct_v =
    HasFieldDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasAnyFieldDocFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStructDescVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStructDescFn<std::remove_cvref_t<T>, Catalog>;

template <class T, class Catalog>
inline constexpr bool has_catalog_doc_member_direct_v =
    HasCatalogDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogDocFn<std::remove_cvref_t<T>, Catalog>;

template <class T, class Catalog>
constexpr void check_catalog_doc_conflict() noexcept {
  using U = std::remove_cvref_t<T>;
  static_assert(
      !(has_documentation_spec_direct_v<U, Catalog> &&
        has_catalog_doc_member_direct_v<U, Catalog>),
      "Conflicting catalog documentation for T: define either "
      "rfl::Documentation<T, Catalog> or Catalog::doc<T>, not both.");
}

template <class T, class Catalog>
inline constexpr bool has_catalog_field_docs_direct_v =
    HasFieldDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasAnyFieldDocFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticFieldsVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticFieldsFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogProviderDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogProviderDocFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogViewDocFn<std::remove_cvref_t<T>, Catalog>;

template <class T, class Catalog>
inline constexpr bool has_borrowed_catalog_field_docs_direct_v =
    HasFieldDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasFieldDocFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticFieldsVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticFieldsFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogProviderDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogProviderDocFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogViewDocFn<std::remove_cvref_t<T>, Catalog>;

template <class T, class Catalog>
inline constexpr bool has_constexpr_catalog_field_docs_direct_v =
    HasConstexprFieldDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasConstexprFieldDocFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticFieldsVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticFieldsFn<std::remove_cvref_t<T>, Catalog>;

template <class T, class Catalog>
inline constexpr bool has_catalog_field_docs_v =
    has_catalog_field_docs_direct_v<std::remove_cvref_t<T>, Catalog> ||
    has_catalog_field_docs_direct_v<metadata_fallback_target_t<T>, Catalog>;

template <class T, class Catalog>
inline constexpr bool has_constexpr_catalog_field_docs_with_fallback_v =
    has_constexpr_catalog_field_docs_direct_v<std::remove_cvref_t<T>,
                                              Catalog> ||
    (!has_catalog_field_docs_direct_v<std::remove_cvref_t<T>, Catalog> &&
     has_constexpr_catalog_field_docs_direct_v<metadata_fallback_target_t<T>,
                                               Catalog>);

inline DocView invoke_doc_provider(const DocProvider _provider) {
  return _provider.fn != nullptr ? _provider.fn() : DocView{};
}

template <class T, class Catalog>
constexpr std::span<const FieldDoc> get_catalog_field_docs_direct() {
  using Raw = std::remove_cvref_t<T>;
  check_catalog_doc_conflict<Raw, Catalog>();
  static_assert(
      !HasAnyFieldDocFn<Raw, Catalog> || HasFieldDocFn<Raw, Catalog>,
      "rfl::Documentation<T, Catalog>::fields() must return a borrowed "
      "contiguous range (for example, std::span<const rfl::FieldDoc> or const "
      "auto&) so the returned view does not dangle.");
  if constexpr (HasFieldDocFn<Raw, Catalog>) {
    auto&& r = Documentation<Raw, Catalog>::fields();
    return to_field_doc_span(r);
  } else if constexpr (HasFieldDocVar<Raw, Catalog>) {
    return to_field_doc_span(Documentation<Raw, Catalog>::fields);
  } else if constexpr (HasCatalogStaticFieldsVar<Raw, Catalog>) {
    return CatalogStaticDocVarStorage<Raw, Catalog>::value.field_span();
  } else if constexpr (HasCatalogStaticFieldsFn<Raw, Catalog>) {
    return CatalogStaticDocFnStorage<Raw, Catalog>::value.field_span();
  } else if constexpr (HasCatalogProviderDocVar<Raw, Catalog>) {
    return invoke_doc_provider(Catalog::template doc<Raw>).fields;
  } else if constexpr (HasCatalogProviderDocFn<Raw, Catalog>) {
    return invoke_doc_provider(Catalog::template doc<Raw>()).fields;
  } else if constexpr (HasCatalogViewDocFn<Raw, Catalog>) {
    return Catalog::template doc<Raw>().fields;
  } else {
    return {};
  }
}

template <class T, class Catalog>
constexpr std::span<const FieldDoc> get_catalog_field_docs() {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = metadata_fallback_target_t<Raw>;
  check_catalog_doc_conflict<Raw, Catalog>();
  if constexpr (!std::is_same_v<Raw, Fallback>) {
    check_catalog_doc_conflict<Fallback, Catalog>();
  }
  if constexpr (has_catalog_field_docs_direct_v<Raw, Catalog>) {
    return get_catalog_field_docs_direct<Raw, Catalog>();
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       has_catalog_field_docs_direct_v<Fallback, Catalog>) {
    return get_catalog_field_docs_direct<Fallback, Catalog>();
  } else {
    return {};
  }
}

template <class T, class Catalog>
constexpr std::span<const FieldDoc>
get_constexpr_catalog_field_docs_direct() noexcept {
  using Raw = std::remove_cvref_t<T>;
  check_catalog_doc_conflict<Raw, Catalog>();
  if constexpr (HasConstexprFieldDocFn<Raw, Catalog>) {
    return to_field_doc_span(Documentation<Raw, Catalog>::fields());
  } else if constexpr (HasConstexprFieldDocVar<Raw, Catalog>) {
    return to_field_doc_span(Documentation<Raw, Catalog>::fields);
  } else if constexpr (HasCatalogStaticFieldsVar<Raw, Catalog>) {
    return CatalogStaticDocVarStorage<Raw, Catalog>::value.field_span();
  } else if constexpr (HasCatalogStaticFieldsFn<Raw, Catalog>) {
    return CatalogStaticDocFnStorage<Raw, Catalog>::value.field_span();
  } else {
    return {};
  }
}

template <class T, class Catalog>
constexpr std::span<const FieldDoc> get_constexpr_catalog_field_docs() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = metadata_fallback_target_t<Raw>;
  check_catalog_doc_conflict<Raw, Catalog>();
  if constexpr (!std::is_same_v<Raw, Fallback>) {
    check_catalog_doc_conflict<Fallback, Catalog>();
  }
  if constexpr (has_constexpr_catalog_field_docs_direct_v<Raw, Catalog>) {
    return get_constexpr_catalog_field_docs_direct<Raw, Catalog>();
  } else if constexpr (!has_catalog_field_docs_direct_v<Raw, Catalog> &&
                       !std::is_same_v<Raw, Fallback> &&
                       has_constexpr_catalog_field_docs_direct_v<Fallback,
                                                                 Catalog>) {
    return get_constexpr_catalog_field_docs_direct<Fallback, Catalog>();
  } else {
    return {};
  }
}

template <class T, class Catalog>
inline constexpr bool has_catalog_struct_desc_direct_v =
    HasCatalogStructDescVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStructDescFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticDescVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticDescFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogProviderDocVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogProviderDocFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogViewDocFn<std::remove_cvref_t<T>, Catalog>;

template <class T, class Catalog>
inline constexpr bool has_constexpr_catalog_struct_desc_direct_v =
    HasConstexprCatalogStructDescVar<std::remove_cvref_t<T>, Catalog> ||
    HasConstexprCatalogStructDescFn<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticDescVar<std::remove_cvref_t<T>, Catalog> ||
    HasCatalogStaticDescFn<std::remove_cvref_t<T>, Catalog>;

template <class T, class Catalog>
inline constexpr bool has_catalog_struct_desc_v =
    has_catalog_struct_desc_direct_v<std::remove_cvref_t<T>, Catalog> ||
    has_catalog_struct_desc_direct_v<metadata_fallback_target_t<T>, Catalog>;

template <class T, class Catalog>
std::string get_catalog_struct_desc_direct() {
  using U = std::remove_cvref_t<T>;
  check_catalog_doc_conflict<U, Catalog>();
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
  if constexpr (HasCatalogStructDescFn<U, Catalog>) {
    return to_owned(Documentation<U, Catalog>::description());
  } else if constexpr (HasCatalogStructDescVar<U, Catalog>) {
    return to_owned(Documentation<U, Catalog>::description);
  } else if constexpr (HasCatalogStaticDescVar<U, Catalog>) {
    return std::string(Catalog::template doc<U>.description);
  } else if constexpr (HasCatalogStaticDescFn<U, Catalog>) {
    return std::string(CatalogStaticDocFnStorage<U, Catalog>::value.description);
  } else if constexpr (HasCatalogProviderDocVar<U, Catalog>) {
    return std::string(invoke_doc_provider(Catalog::template doc<U>).description);
  } else if constexpr (HasCatalogProviderDocFn<U, Catalog>) {
    return std::string(
        invoke_doc_provider(Catalog::template doc<U>()).description);
  } else if constexpr (HasCatalogViewDocFn<U, Catalog>) {
    return std::string(Catalog::template doc<U>().description);
  } else {
    return {};
  }
}

template <class T, class Catalog>
constexpr std::string_view get_constexpr_catalog_struct_desc_direct() noexcept {
  using U = std::remove_cvref_t<T>;
  check_catalog_doc_conflict<U, Catalog>();
  if constexpr (HasConstexprCatalogStructDescFn<U, Catalog>) {
    return struct_desc_to_view(Documentation<U, Catalog>::description());
  } else if constexpr (HasConstexprCatalogStructDescVar<U, Catalog>) {
    return struct_desc_to_view(Documentation<U, Catalog>::description);
  } else if constexpr (HasCatalogStaticDescVar<U, Catalog>) {
    return Catalog::template doc<U>.description;
  } else if constexpr (HasCatalogStaticDescFn<U, Catalog>) {
    return CatalogStaticDocFnStorage<U, Catalog>::value.description;
  } else {
    return {};
  }
}

inline constexpr std::string_view lookup_wire_rename(
    const std::string_view _cpp_name,
    const std::span<const FieldWireMeta> _wire_meta,
    const std::span<const FieldMeta> _legacy_meta = {}) noexcept {
  for (const auto& w : _wire_meta) {
    if (w.name == _cpp_name && !w.rename.empty()) {
      return w.rename;
    }
  }
  for (const auto& m : _legacy_meta) {
    if (m.name == _cpp_name && !m.rename.empty()) {
      return m.rename;
    }
  }
  return {};
}

inline constexpr std::optional<FieldDoc> find_field_doc_impl(
    const std::span<const FieldDoc> _docs, const std::string_view _wire_name,
    const std::string_view _raw_name = {},
    const std::span<const FieldWireMeta> _wire_meta = {},
    const std::span<const FieldMeta> _legacy_meta = {}) noexcept {
  for (const auto& entry : _docs) {
    const auto mapped =
        lookup_wire_rename(entry.name, _wire_meta, _legacy_meta);
    if (!mapped.empty()) {
      if (mapped == _wire_name &&
          (_raw_name.empty() || entry.name == _raw_name)) {
        return entry;
      }
    } else if (entry.name == _wire_name) {
      return entry;
    }
  }
  if (!_raw_name.empty()) {
    for (const auto& entry : _docs) {
      if (entry.name == _raw_name) {
        return entry;
      }
    }
  }
  return std::nullopt;
}

inline constexpr std::optional<FieldMeta> find_field_metadata_with_wire(
    const std::span<const FieldMeta> _meta, const std::string_view _wire_name,
    const std::string_view _raw_name = {},
    const std::span<const FieldWireMeta> _wire_meta = {}) noexcept {
  for (const auto& entry : _meta) {
    const auto mapped = !entry.rename.empty()
                            ? entry.rename
                            : lookup_wire_rename(entry.name, _wire_meta);
    if (!mapped.empty()) {
      if (mapped == _wire_name &&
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

/// Non-templated lookup bundle shared by schema generation and field
/// introspection so doc precedence and swap-safe key matching stay identical.
struct FieldDocLookup {
  std::span<const FieldDoc> catalog_docs{};
  std::span<const FieldMeta> legacy_meta{};
  std::span<const FieldWireMeta> wire_meta{};
  bool use_legacy_prose = true;

  constexpr bool has_any_docs() const noexcept {
    return !catalog_docs.empty() || (use_legacy_prose && !legacy_meta.empty());
  }
};

inline constexpr std::optional<FieldDoc> resolve_field_doc_from_lookup(
    const FieldDocLookup& _lookup, const std::string_view _wire_name,
    const std::string_view _raw_name = {}) noexcept {
  if (!_lookup.has_any_docs()) {
    return std::nullopt;
  }

  const auto cat = !_lookup.catalog_docs.empty()
                       ? find_field_doc_impl(_lookup.catalog_docs, _wire_name,
                                             _raw_name, _lookup.wire_meta,
                                             _lookup.legacy_meta)
                       : std::optional<FieldDoc>{};

  const auto leg = (_lookup.use_legacy_prose && !_lookup.legacy_meta.empty())
                       ? find_field_metadata_with_wire(_lookup.legacy_meta,
                                                       _wire_name, _raw_name,
                                                       _lookup.wire_meta)
                       : std::optional<FieldMeta>{};

  if (!cat.has_value() && !leg.has_value()) {
    return std::nullopt;
  }

  FieldDoc out{.name = _wire_name};
  if (leg.has_value()) {
    out.description = leg->description;
    out.deprecation_message = leg->deprecation_message;
  }
  if (cat.has_value()) {
    if (!cat->description.empty()) {
      out.description = cat->description;
    }
    if (!cat->deprecation_message.empty()) {
      out.deprecation_message = cat->deprecation_message;
    }
  }
  return out;
}

template <class T, class Policy>
struct HasAnyDocLookupHelper {
  static_assert(DocPolicyInfo<std::remove_cvref_t<Policy>>::valid,
                "Invalid documentation policy.");
  static constexpr bool value = false;
};

template <class T>
struct HasAnyDocLookupHelper<T, MetadataDocs> {
  static constexpr bool value = rfl::has_field_metadata_v<std::remove_cvref_t<T>>;
};

template <class T, class Catalog>
struct HasAnyDocLookupHelper<T, CatalogDocs<Catalog>> {
  static_assert(DocPolicyInfo<CatalogDocs<Catalog>>::valid,
                "Invalid documentation policy.");
  static constexpr bool value =
      has_catalog_field_docs_v<std::remove_cvref_t<T>, Catalog> ||
      rfl::has_field_metadata_v<std::remove_cvref_t<T>>;
};

template <class T, class Catalog>
struct HasAnyDocLookupHelper<T, CatalogDocsOnly<Catalog>> {
  static_assert(DocPolicyInfo<CatalogDocsOnly<Catalog>>::valid,
                "Invalid documentation policy.");
  static constexpr bool value =
      has_catalog_field_docs_v<std::remove_cvref_t<T>, Catalog>;
};

template <class T, class Policy>
inline constexpr bool has_any_doc_lookup_v =
    HasAnyDocLookupHelper<std::remove_cvref_t<T>,
                          std::remove_cvref_t<Policy>>::value;

template <class T, class Policy>
constexpr FieldDocLookup make_field_doc_lookup() {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = metadata_fallback_target_t<Raw>;
  using P = std::remove_cvref_t<Policy>;
  static_assert(DocPolicyInfo<P>::valid, "Invalid documentation policy.");

  FieldDocLookup out{};
  out.use_legacy_prose = doc_policy_uses_metadata_v<P>;

  if constexpr (!has_any_doc_lookup_v<Raw, P>) {
    return out;
  } else {
    if constexpr (has_wire_metadata_v<Raw>) {
      out.wire_meta = rfl::wire_metadata<Raw>();
    }
    if constexpr (doc_policy_uses_catalog_v<P>) {
      using Cat = doc_policy_catalog_t<P>;
      if constexpr (has_constexpr_catalog_field_docs_with_fallback_v<Raw, Cat>) {
        out.catalog_docs = get_constexpr_catalog_field_docs<Raw, Cat>();
      } else if constexpr (has_catalog_field_docs_v<Raw, Cat>) {
        out.catalog_docs = get_catalog_field_docs<Raw, Cat>();
      }
    }
    if constexpr (doc_policy_uses_metadata_v<P>) {
      if constexpr (has_constexpr_field_metadata_with_fallback_v<Raw>) {
        out.legacy_meta = get_constexpr_field_metadata_with_fallback<Raw>();
      } else if constexpr (rfl::has_field_metadata_v<Raw>) {
        out.legacy_meta = rfl::field_metadata<Raw>();
      }
    } else if constexpr (doc_policy_uses_catalog_v<P>) {
      // Under CatalogDocsOnly, keep rename-aware swap-safe key matching if
      // legacy Metadata<T> defines constexpr wire renames, without ever
      // emitting legacy prose (use_legacy_prose is false).
      if constexpr (LegacyMetaFieldTraitSummary<Raw>::has_renames ||
                    LegacyMetaFieldTraitSummary<Fallback>::has_renames) {
        out.legacy_meta = get_constexpr_field_metadata_with_fallback<Raw>();
      }
    }
    return out;
  }
}

}  // namespace internal

namespace internal {

template <class T, class Policy>
struct HasFieldDocsHelper {
  static_assert(DocPolicyInfo<std::remove_cvref_t<Policy>>::valid,
                "Invalid documentation policy.");
  static constexpr bool value = false;
  static constexpr bool borrowed = false;
};

template <class T, class Catalog>
struct HasFieldDocsHelper<T, CatalogDocs<Catalog>> {
  static_assert(DocPolicyInfo<CatalogDocs<Catalog>>::valid,
                "Invalid documentation policy.");
  using Raw = std::remove_cvref_t<T>;
  using Fallback = metadata_fallback_target_t<Raw>;
  static constexpr bool value = has_catalog_field_docs_v<Raw, Catalog>;
  static constexpr bool borrowed =
      has_borrowed_catalog_field_docs_direct_v<Raw, Catalog> ||
      has_borrowed_catalog_field_docs_direct_v<Fallback, Catalog>;
};

template <class T, class Catalog>
struct HasFieldDocsHelper<T, CatalogDocsOnly<Catalog>> {
  static_assert(DocPolicyInfo<CatalogDocsOnly<Catalog>>::valid,
                "Invalid documentation policy.");
  using Raw = std::remove_cvref_t<T>;
  using Fallback = metadata_fallback_target_t<Raw>;
  static constexpr bool value = has_catalog_field_docs_v<Raw, Catalog>;
  static constexpr bool borrowed =
      has_borrowed_catalog_field_docs_direct_v<Raw, Catalog> ||
      has_borrowed_catalog_field_docs_direct_v<Fallback, Catalog>;
};

template <class T, class Policy>
struct HasStructDocHelper {
  static_assert(DocPolicyInfo<std::remove_cvref_t<Policy>>::valid,
                "Invalid documentation policy.");
  static constexpr bool value = false;
};

template <class T>
struct HasStructDocHelper<T, MetadataDocs> {
  static constexpr bool value = has_struct_description_v<T>;
};

template <class T, class Catalog>
struct HasStructDocHelper<T, CatalogDocs<Catalog>> {
  static_assert(DocPolicyInfo<CatalogDocs<Catalog>>::valid,
                "Invalid documentation policy.");
  static constexpr bool value =
      has_catalog_struct_desc_v<T, Catalog> || has_struct_description_v<T>;
};

template <class T, class Catalog>
struct HasStructDocHelper<T, CatalogDocsOnly<Catalog>> {
  static_assert(DocPolicyInfo<CatalogDocsOnly<Catalog>>::valid,
                "Invalid documentation policy.");
  static constexpr bool value = has_catalog_struct_desc_v<T, Catalog>;
};

}  // namespace internal

/// True when `T` (or its unwrapped `rfl::Readonly<T>` / tagged-union target)
/// provides `rfl::Documentation<..., Catalog>::fields` under `Policy`.
template <class T, class Policy = MetadataDocs>
inline constexpr bool has_field_docs_v =
    internal::HasFieldDocsHelper<std::remove_cvref_t<T>,
                                 std::remove_cvref_t<Policy>>::value;

/// True when `T` (or its fallback target) provides `Documentation<...,
/// Catalog>::fields` with a guaranteed borrowed lifetime under `Policy`.
template <class T, class Policy = MetadataDocs>
inline constexpr bool has_borrowed_field_docs_v =
    internal::HasFieldDocsHelper<std::remove_cvref_t<T>,
                                 std::remove_cvref_t<Policy>>::borrowed;

/// Returns a non-dangling view of `rfl::FieldDoc` entries from
/// `rfl::Documentation<T, Catalog>::fields` under `Policy`. Works for both
/// `static constexpr` tables and out-of-line `.cpp` `fields()` providers, and
/// rejects owning by-value returns at compile time.
template <class T, class Policy = MetadataDocs>
constexpr std::span<const FieldDoc> field_docs() {
  using P = std::remove_cvref_t<Policy>;
  static_assert(internal::DocPolicyInfo<P>::valid,
                "Invalid documentation policy.");
  if constexpr (internal::doc_policy_uses_catalog_v<P>) {
    using Cat = internal::doc_policy_catalog_t<P>;
    return internal::get_catalog_field_docs<T, Cat>();
  } else {
    return {};
  }
}

/// Returns a strictly `constexpr`/`consteval` view of `rfl::FieldDoc` entries
/// from `rfl::Documentation<T, Catalog>::fields` under `Policy` (zero
/// allocations). Fails at compile time if the selected provider is runtime-only
/// (non-`constexpr`).
template <class T, class Policy = MetadataDocs>
constexpr std::span<const FieldDoc> constexpr_field_docs() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using P = std::remove_cvref_t<Policy>;
  static_assert(internal::DocPolicyInfo<P>::valid,
                "Invalid documentation policy.");
  if constexpr (internal::doc_policy_uses_catalog_v<P>) {
    using Cat = internal::doc_policy_catalog_t<P>;
    static_assert(
        !internal::has_catalog_field_docs_v<Raw, Cat> ||
            internal::has_constexpr_catalog_field_docs_with_fallback_v<Raw, Cat>,
        "rfl::constexpr_field_docs requires rfl::Documentation<T, "
        "Catalog>::fields to be usable in a constant expression; use "
        "rfl::field_docs for out-of-line runtime prose.");
    return internal::get_constexpr_catalog_field_docs<Raw, Cat>();
  } else {
    return {};
  }
}

/// True when `T` (or its unwrapped `rfl::Readonly<T>` / tagged-union target)
/// has a struct-level description under `Policy`.
template <class T, class Policy = MetadataDocs>
inline constexpr bool has_struct_doc_v =
    internal::HasStructDocHelper<std::remove_cvref_t<T>,
                                 std::remove_cvref_t<Policy>>::value;

/// Returns an owned copy of the struct-level description for `T` under
/// `Policy` (empty if none or null). Safe for static literals, nullable
/// C-strings, and out-of-line `.cpp` `std::string_view` / `std::string`
/// providers. Under `rfl::CatalogDocs<Catalog>`, falls back to
/// `rfl::Metadata<T>::description` when the catalog description is absent or
/// empty.
template <class T, class Policy = MetadataDocs>
inline std::string struct_doc() {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = internal::metadata_fallback_target_t<Raw>;
  using P = std::remove_cvref_t<Policy>;
  static_assert(internal::DocPolicyInfo<P>::valid,
                "Invalid documentation policy.");
  if constexpr (internal::doc_policy_uses_catalog_v<P>) {
    using Cat = internal::doc_policy_catalog_t<P>;
    if constexpr (internal::has_catalog_struct_desc_direct_v<Raw, Cat>) {
      auto d = internal::get_catalog_struct_desc_direct<Raw, Cat>();
      if (!d.empty()) {
        return d;
      }
    }
    if constexpr (!std::is_same_v<Raw, Fallback> &&
                  internal::has_catalog_struct_desc_direct_v<Fallback, Cat>) {
      auto d = internal::get_catalog_struct_desc_direct<Fallback, Cat>();
      if (!d.empty()) {
        return d;
      }
    }
  }
  if constexpr (internal::doc_policy_uses_metadata_v<P>) {
    if constexpr (has_struct_description_v<Raw>) {
      return struct_description<Raw>();
    }
  }
  return {};
}

namespace internal {

template <class Raw, class Fallback, class P>
constexpr std::string_view resolve_constexpr_legacy_struct_desc() noexcept {
  if constexpr (!doc_policy_uses_metadata_v<P>) {
    return {};
  } else if constexpr (has_struct_description_v<Raw>) {
    static_assert(
        has_constexpr_struct_description_v<Raw>,
        "rfl::constexpr_struct_description requires "
        "rfl::Metadata<T>::description to be usable in a constant "
        "expression; use rfl::struct_doc for out-of-line runtime prose.");
    constexpr std::string_view d = get_constexpr_struct_description<Raw>();
    if constexpr (!d.empty()) {
      return d;
    } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                         has_struct_description_v<Fallback>) {
      static_assert(
          has_constexpr_struct_description_v<Fallback>,
          "rfl::constexpr_struct_description requires "
          "rfl::Metadata<T>::description to be usable in a constant "
          "expression; use rfl::struct_doc for out-of-line runtime prose.");
      return get_constexpr_struct_description<Fallback>();
    } else {
      return {};
    }
  } else if constexpr (!std::is_same_v<Raw, Fallback> &&
                       has_struct_description_v<Fallback>) {
    static_assert(
        has_constexpr_struct_description_v<Fallback>,
        "rfl::constexpr_struct_description requires "
        "rfl::Metadata<T>::description to be usable in a constant "
        "expression; use rfl::struct_doc for out-of-line runtime prose.");
    return get_constexpr_struct_description<Fallback>();
  } else {
    return {};
  }
}

template <class Raw, class Fallback, class P>
constexpr std::string_view resolve_constexpr_catalog_fallback_desc() noexcept {
  using Cat = doc_policy_catalog_t<P>;
  if constexpr (!std::is_same_v<Raw, Fallback> &&
                has_catalog_struct_desc_direct_v<Fallback, Cat>) {
    static_assert(
        has_constexpr_catalog_struct_desc_direct_v<Fallback, Cat>,
        "rfl::constexpr_struct_description requires rfl::Documentation<T, "
        "Catalog>::description to be usable in a constant expression; use "
        "rfl::struct_doc for out-of-line runtime prose.");
    constexpr std::string_view d =
        get_constexpr_catalog_struct_desc_direct<Fallback, Cat>();
    if constexpr (!d.empty()) {
      return d;
    } else {
      return resolve_constexpr_legacy_struct_desc<Raw, Fallback, P>();
    }
  } else {
    return resolve_constexpr_legacy_struct_desc<Raw, Fallback, P>();
  }
}

template <class Raw, class Fallback, class P>
constexpr std::string_view resolve_constexpr_struct_desc() noexcept {
  if constexpr (doc_policy_uses_catalog_v<P>) {
    using Cat = doc_policy_catalog_t<P>;
    if constexpr (has_catalog_struct_desc_direct_v<Raw, Cat>) {
      static_assert(
          has_constexpr_catalog_struct_desc_direct_v<Raw, Cat>,
          "rfl::constexpr_struct_description requires rfl::Documentation<T, "
          "Catalog>::description to be usable in a constant expression; use "
          "rfl::struct_doc for out-of-line runtime prose.");
      constexpr std::string_view d =
          get_constexpr_catalog_struct_desc_direct<Raw, Cat>();
      if constexpr (!d.empty()) {
        return d;
      } else {
        return resolve_constexpr_catalog_fallback_desc<Raw, Fallback, P>();
      }
    } else {
      return resolve_constexpr_catalog_fallback_desc<Raw, Fallback, P>();
    }
  } else {
    return resolve_constexpr_legacy_struct_desc<Raw, Fallback, P>();
  }
}

}  // namespace internal

/// Returns a strictly `constexpr`/`consteval` `std::string_view` of the
/// struct-level description for `T` under `Policy` (zero allocations).
/// Safely treats `nullptr` as empty and falls back from
/// `rfl::Documentation<T, Catalog>` to `rfl::Metadata<T>` under
/// `rfl::CatalogDocs<Catalog>`. Fails at compile time if the selected
/// description provider is runtime-only (non-`constexpr`).
template <class T, class Policy = MetadataDocs>
constexpr std::string_view constexpr_struct_description() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using Fallback = internal::metadata_fallback_target_t<Raw>;
  using P = std::remove_cvref_t<Policy>;
  static_assert(internal::DocPolicyInfo<P>::valid,
                "Invalid documentation policy.");
  return internal::resolve_constexpr_struct_desc<Raw, Fallback, P>();
}

/// Swap-safe lookup of a `FieldDoc` entry by effective wire name and optional
/// pre-processor C++ member name `_raw_name`, honoring wire renames in
/// `_wire_meta` so renamed or swapped fields match their intended member docs.
inline constexpr std::optional<FieldDoc> find_field_doc(
    const std::span<const FieldDoc> _docs, const std::string_view _wire_name,
    const std::string_view _raw_name = {},
    const std::span<const FieldWireMeta> _wire_meta = {}) noexcept {
  return internal::find_field_doc_impl(_docs, _wire_name, _raw_name,
                                       _wire_meta);
}

}  // namespace rfl

#include "internal/flattened_field_docs.hpp"

#endif  // RFL_DOCUMENTATION_HPP_
