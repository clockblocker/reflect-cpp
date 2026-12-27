#ifndef RFL_INTERNAL_DOC_HOOKS_FWD_HPP_
#define RFL_INTERNAL_DOC_HOOKS_FWD_HPP_

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Metadata.hpp"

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

namespace internal {

template <class P>
concept IsExplicitDocPolicyMarker = requires {
  requires P::is_marker_processor;
  requires P::is_doc_policy;
};

template <class P>
struct IsNestedDocProcessorsPack : std::false_type {};

template <class... Ps>
struct IsNestedDocProcessorsPack<Processors<Ps...>> : std::true_type {};

template <class Current, class Next>
struct MergeExplicitDocPolicy {
  static_assert(
      std::is_same_v<Current, Next>,
      "Multiple conflicting documentation policy processors were supplied. "
      "Pass at most one of rfl::NoDocs, rfl::MetadataDocs, "
      "rfl::CatalogDocs<Catalog>, or rfl::CatalogDocsOnly<Catalog>.");
  using type = Current;
};

template <class Next>
struct MergeExplicitDocPolicy<void, Next> {
  using type = Next;
};

template <class Current>
struct MergeExplicitDocPolicy<Current, void> {
  using type = Current;
};

template <>
struct MergeExplicitDocPolicy<void, void> {
  using type = void;
};

template <class Acc, class... Ps>
struct ExtractExplicitDocPolicyFold {
  using type = Acc;
};

template <class Acc, class Head, class... Tail>
struct ExtractExplicitDocPolicyFold<Acc, Head, Tail...> {
  using CleanHead = std::remove_cvref_t<Head>;
  using HeadPolicy =
      std::conditional_t<IsExplicitDocPolicyMarker<CleanHead>, CleanHead, void>;
  using NextAcc = typename MergeExplicitDocPolicy<Acc, HeadPolicy>::type;
  using type = typename ExtractExplicitDocPolicyFold<NextAcc, Tail...>::type;
};

template <class Acc, class... NestedPs, class... Tail>
struct ExtractExplicitDocPolicyFold<Acc, Processors<NestedPs...>, Tail...> {
  using NestedAcc =
      typename ExtractExplicitDocPolicyFold<Acc, NestedPs...>::type;
  using type = typename ExtractExplicitDocPolicyFold<NestedAcc, Tail...>::type;
};

template <class ProcessorsType>
struct ExtractExplicitDocPolicy {
  using type = void;
};

template <>
struct ExtractExplicitDocPolicy<Processors<>> {
  using type = void;
};

template <class... Ps>
struct ExtractExplicitDocPolicy<Processors<Ps...>> {
  static constexpr bool kAny =
      ((IsExplicitDocPolicyMarker<std::remove_cvref_t<Ps>> ||
        IsNestedDocProcessorsPack<std::remove_cvref_t<Ps>>::value) ||
       ...);
  using type = std::conditional_t<
      kAny, typename ExtractExplicitDocPolicyFold<void, Ps...>::type, void>;
};

template <class ProcessorsType>
using explicit_doc_policy_t =
    typename ExtractExplicitDocPolicy<ProcessorsType>::type;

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

inline constexpr std::optional<FieldDoc> merge_field_doc_fallback(
    const std::optional<FieldDoc>& _primary,
    const std::optional<FieldDoc>& _fallback) noexcept {
  if (!_primary.has_value()) {
    return _fallback;
  }
  if (!_fallback.has_value()) {
    return _primary;
  }
  FieldDoc out = *_primary;
  if (out.description.empty()) {
    out.description = _fallback->description;
  }
  if (out.deprecation_message.empty()) {
    out.deprecation_message = _fallback->deprecation_message;
  }
  return out;
}

/// Customization point bridging runtime parser headers and exporter-only
/// `<rfl/Documentation.hpp>` without pulling `<rfl/Documentation.hpp>` or
/// `<rfl/internal/flattened_field_docs.hpp>` into runtime TUs.
///
/// The primary template (`DocPolicy = void`) serves default schemas without an
/// explicit doc policy marker identically in both runtime and exporter TUs
/// (preserving ODR). `<rfl/Documentation.hpp>` partially specializes this
/// template for explicit doc policies (`NoDocs`, `MetadataDocs`,
/// `CatalogDocs<Catalog>`, `CatalogDocsOnly<Catalog>`).
template <class DocPolicy>
struct DocSchemaHooks {
  template <class T>
  static constexpr bool kHasDirectDocs =
      rfl::has_field_metadata_v<std::remove_cvref_t<T>>;

  template <class RoType>
  static constexpr bool kHasReadonlyDirectDocs =
      has_field_metadata_v<RoType> || has_struct_description_v<RoType>;

  template <class T>
  static constexpr bool kHasFlattenDocs = false;

  template <class T>
  static constexpr bool kHasStructDoc =
      rfl::has_struct_description_v<std::remove_cvref_t<T>>;

  template <class T>
  static constexpr void assert_valid_docs() noexcept {}

  template <class T>
  static constexpr FieldDocLookup make_lookup() {
    using Raw = std::remove_cvref_t<T>;
    FieldDocLookup out{};
    out.use_legacy_prose = true;
    if constexpr (rfl::has_field_metadata_v<Raw>) {
      if constexpr (rfl::has_wire_metadata_v<Raw>) {
        out.wire_meta = rfl::wire_metadata<Raw>();
      }
      if constexpr (has_constexpr_field_metadata_with_fallback_v<Raw>) {
        out.legacy_meta = get_constexpr_field_metadata_with_fallback<Raw>();
      } else {
        out.legacy_meta = rfl::field_metadata<Raw>();
      }
    }
    return out;
  }

  template <class T>
  static constexpr std::string_view field_raw_alias_for(
      const std::size_t, const std::size_t, const bool,
      const std::string_view, const std::string_view = {},
      const std::span<const FieldWireMeta> = {},
      const std::span<const FieldMeta> = {}) noexcept {
    return {};
  }

  static constexpr std::optional<FieldDoc> resolve_from_lookup(
      const FieldDocLookup& _lookup, const std::string_view _wire_name,
      const std::string_view _raw_name = {}) noexcept {
    if (!_lookup.use_legacy_prose || _lookup.legacy_meta.empty()) {
      return std::nullopt;
    }
    if (const auto leg = find_field_metadata_with_wire(
            _lookup.legacy_meta, _wire_name, _raw_name, _lookup.wire_meta);
        leg.has_value() &&
        (!leg->description.empty() || !leg->deprecation_message.empty())) {
      return FieldDoc{.name = _wire_name,
                      .description = leg->description,
                      .deprecation_message = leg->deprecation_message};
    }
    return std::nullopt;
  }

  template <class FlattenOwner, std::size_t _idx>
  static constexpr std::optional<FieldDoc> resolve_flattened_doc(
      const std::string_view, const std::string_view) noexcept {
    return std::nullopt;
  }

  static constexpr std::optional<FieldDoc> merge_fallback(
      const std::optional<FieldDoc>& _primary,
      const std::optional<FieldDoc>& _fallback) noexcept {
    return merge_field_doc_fallback(_primary, _fallback);
  }

  template <class T>
  static std::string struct_doc() {
    using Raw = std::remove_cvref_t<T>;
    if constexpr (rfl::has_struct_description_v<Raw>) {
      return rfl::struct_description<Raw>();
    } else {
      return {};
    }
  }
};

}  // namespace internal
}  // namespace rfl

#endif  // RFL_INTERNAL_DOC_HOOKS_FWD_HPP_
