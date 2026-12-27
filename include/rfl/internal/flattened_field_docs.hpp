#ifndef RFL_INTERNAL_FLATTENED_FIELD_DOCS_HPP_
#define RFL_INTERNAL_FLATTENED_FIELD_DOCS_HPP_

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Documentation.hpp"
#include "bind_to_tuple.hpp"
#include "get_field_names.hpp"
#include "is_field.hpp"
#include "is_flatten_field.hpp"
#include "is_rename.hpp"
#include "ptr_named_tuple_t.hpp"

namespace rfl {

template <class... FieldTypes>
class NamedTuple;

namespace internal {

template <class T>
struct IsDocNamedTuple : std::false_type {};

template <class... FieldTypes>
struct IsDocNamedTuple<NamedTuple<FieldTypes...>> : std::true_type {};

template <class T>
inline constexpr bool is_doc_named_tuple_v =
    IsDocNamedTuple<std::remove_cvref_t<T>>::value;

template <class T>
struct MemberListHasFlatten : std::false_type {};

template <class... Ms>
struct MemberListHasFlatten<MemberTypeList<Ms...>>
    : std::bool_constant<(is_flatten_field<std::remove_cvref_t<Ms>>::value ||
                          ...)> {};

template <class T>
struct StructHasFlattenMember : std::false_type {};

template <class T>
  requires(std::is_class_v<std::remove_cvref_t<T>> &&
           std::is_aggregate_v<std::remove_cvref_t<T>> &&
           !is_doc_named_tuple_v<std::remove_cvref_t<T>> &&
           !HasReadonlyNamedTuple<std::remove_cvref_t<T>> &&
           !requires { typename std::remove_cvref_t<T>::RflMetadataTarget; })
struct StructHasFlattenMember<T>
    : MemberListHasFlatten<member_type_list_t<std::remove_cvref_t<T>>> {};

template <class T>
inline constexpr bool struct_has_flatten_member_v =
    StructHasFlattenMember<std::remove_cvref_t<T>>::value;

template <class M>
consteval std::size_t flattened_doc_member_count() noexcept;

template <class T>
consteval std::size_t flattened_doc_struct_count() noexcept {
  using U = std::remove_cvref_t<std::remove_pointer_t<T>>;
  if constexpr (is_doc_named_tuple_v<U>) {
    return U::size();
  } else if constexpr (HasReadonlyNamedTuple<U>) {
    return readonly_named_tuple_t<U>::size();
  } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U>) {
    return []<class... Ms>(MemberTypeList<Ms...>) consteval {
      return (std::size_t{0} + ... + flattened_doc_member_count<Ms>());
    }(member_type_list_t<U>{});
  } else {
    return 1;
  }
}

template <class M>
consteval std::size_t flattened_doc_member_count() noexcept {
  using CleanM = std::remove_cvref_t<M>;
  if constexpr (is_flatten_field<CleanM>::value) {
    return flattened_doc_struct_count<typename CleanM::Type>();
  } else {
    return 1;
  }
}

template <class T, class DocPolicy,
          bool _has_flatten = struct_has_flatten_member_v<T>>
struct HasFlattenedSubstructDocs : std::false_type {};

template <class M, class DocPolicy>
consteval bool flattened_member_has_docs() noexcept {
  using CleanM = std::remove_cvref_t<M>;
  if constexpr (is_flatten_field<CleanM>::value) {
    using CleanSub =
        std::remove_cvref_t<std::remove_pointer_t<typename CleanM::Type>>;
    return has_any_doc_lookup_v<CleanSub, DocPolicy> ||
           HasFlattenedSubstructDocs<CleanSub, DocPolicy>::value;
  } else {
    return false;
  }
}

template <class T, class DocPolicy>
struct HasFlattenedSubstructDocs<T, DocPolicy, true> {
  using U = std::remove_cvref_t<T>;
  static constexpr bool value =
      []<class... Ms>(MemberTypeList<Ms...>) consteval {
        return (false || ... || flattened_member_has_docs<Ms, DocPolicy>());
      }(member_type_list_t<U>{});
};

template <class T, class DocPolicy>
inline constexpr bool has_flattened_substruct_docs_v =
    HasFlattenedSubstructDocs<std::remove_cvref_t<T>, DocPolicy>::value;

template <class U, class DocPolicy>
constexpr std::optional<FieldDoc> resolve_flattened_substruct_doc_at(
    const std::size_t _idx, const std::string_view _wire_name,
    const std::string_view _raw_name);

template <class T, class Policy>
constexpr void assert_valid_constexpr_catalog_docs() noexcept;

template <class T>
constexpr std::optional<FieldDoc> resolve_field_doc_with_alias(
    const FieldDocLookup& _lookup, const std::size_t _idx,
    const std::size_t _offset, const bool _preserves_bindings,
    const std::string_view _wire_name,
    const std::string_view _raw_name) noexcept;

template <class DocPolicy, std::size_t _off>
constexpr std::optional<FieldDoc> resolve_flattened_member_list_doc_at(
    MemberTypeList<>, const std::size_t, const std::string_view,
    const std::string_view) noexcept {
  return std::nullopt;
}

template <class DocPolicy, std::size_t _off, class Head, class... Tail>
constexpr std::optional<FieldDoc> resolve_flattened_member_list_doc_at(
    MemberTypeList<Head, Tail...>, const std::size_t _idx,
    const std::string_view _wire_name, const std::string_view _raw_name) {
  constexpr std::size_t kCount = flattened_doc_member_count<Head>();
  if (_idx < _off + kCount) {
    using CleanHead = std::remove_cvref_t<Head>;
    if constexpr (is_flatten_field<CleanHead>::value) {
      using CleanSub = std::remove_cvref_t<
          std::remove_pointer_t<typename CleanHead::Type>>;
      std::optional<FieldDoc> direct;
      if constexpr (has_any_doc_lookup_v<CleanSub, DocPolicy>) {
        assert_valid_constexpr_catalog_docs<CleanSub, DocPolicy>();
        const auto lookup = make_field_doc_lookup<CleanSub, DocPolicy>();
        direct = resolve_field_doc_with_alias<CleanSub>(
            lookup, _idx - _off, 0U, true, _wire_name, _raw_name);
      }
      if constexpr (has_flattened_substruct_docs_v<CleanSub, DocPolicy>) {
        if (!direct.has_value() || direct->description.empty() ||
            direct->deprecation_message.empty()) {
          const auto nested =
              resolve_flattened_substruct_doc_at<CleanSub, DocPolicy>(
                  _idx - _off, _wire_name, _raw_name);
          return merge_field_doc_fallback(direct, nested);
        }
      }
      return direct;
    } else {
      return std::nullopt;
    }
  }
  return resolve_flattened_member_list_doc_at<DocPolicy, _off + kCount>(
      MemberTypeList<Tail...>{}, _idx, _wire_name, _raw_name);
}

template <class U, class DocPolicy>
constexpr std::optional<FieldDoc> resolve_flattened_substruct_doc_at(
    const std::size_t _idx, const std::string_view _wire_name,
    const std::string_view _raw_name) {
  if constexpr (!has_flattened_substruct_docs_v<U, DocPolicy>) {
    (void)_idx;
    (void)_wire_name;
    (void)_raw_name;
    return std::nullopt;
  } else {
    return resolve_flattened_member_list_doc_at<DocPolicy, 0>(
        member_type_list_t<std::remove_cvref_t<U>>{}, _idx, _wire_name,
        _raw_name);
  }
}

template <class U, class DocPolicy, std::size_t _idx>
constexpr std::optional<FieldDoc> resolve_flattened_substruct_doc(
    const std::string_view _wire_name, const std::string_view _raw_name) {
  return resolve_flattened_substruct_doc_at<U, DocPolicy>(_idx, _wire_name,
                                                          _raw_name);
}

// ---------------------------------------------------------------------------
// Compile-time & runtime FieldDoc name validation (typos & duplicates)
// ---------------------------------------------------------------------------

template <class NT>
struct NamedTupleDocFieldNames;

template <class... Fs>
struct NamedTupleDocFieldNames<NamedTuple<Fs...>> {
  static constexpr std::array<std::string_view, sizeof...(Fs)> value = {
      Fs::name()...};
};

template <class T>
consteval bool struct_can_extract_doc_field_names() noexcept {
  using U = std::remove_cvref_t<T>;
  return std::is_class_v<U> && std::is_aggregate_v<U> && !std::is_union_v<U> &&
         !is_doc_named_tuple_v<U> && !HasReadonlyNamedTuple<U> &&
         !requires { typename U::RflMetadataTarget; };
}

template <class T, std::size_t kN>
consteval void fill_doc_rename_aliases(std::array<std::string_view, kN>& _out,
                                       std::size_t& _pos) noexcept;

template <class Owner, class Member, std::size_t _member_idx, std::size_t kN>
consteval void fill_doc_member_alias(std::array<std::string_view, kN>& _out,
                                     std::size_t& _pos) noexcept {
  using CleanM = std::remove_cvref_t<Member>;
  if constexpr (is_flatten_field<CleanM>::value) {
    using Sub = std::remove_cvref_t<
        std::remove_pointer_t<std::remove_cvref_t<unwrap_flatten_t<CleanM>>>>;
    if constexpr (is_doc_named_tuple_v<Sub>) {
      _pos += Sub::size();
    } else if constexpr (HasReadonlyNamedTuple<Sub>) {
      _pos += readonly_named_tuple_t<Sub>::size();
    } else if constexpr (struct_can_extract_doc_field_names<Sub>()) {
      fill_doc_rename_aliases<Sub, kN>(_out, _pos);
    } else {
      ++_pos;
    }
  } else {
    if constexpr (!is_field<CleanM>::value && is_rename<CleanM>::value) {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
      if (_pos < kN) {
        _out[_pos] = cpp20::get_raw_field_name_view<Owner, _member_idx>();
      }
#endif
    }
    ++_pos;
  }
}

template <class T, std::size_t kN>
consteval void fill_doc_rename_aliases(std::array<std::string_view, kN>& _out,
                                       std::size_t& _pos) noexcept {
  using U = std::remove_cvref_t<T>;
  using Members = member_type_list_t<U>;
  [&]<class... Ms>(MemberTypeList<Ms...>) consteval {
    [&]<std::size_t... _is>(std::index_sequence<_is...>) consteval {
      (fill_doc_member_alias<U, Ms, _is, kN>(_out, _pos), ...);
    }(std::make_index_sequence<sizeof...(Ms)>{});
  }(Members{});
}

template <class T>
struct DocCheckableFieldNames {
  using Raw = metadata_fallback_target_t<std::remove_cvref_t<T>>;
  static constexpr bool checkable =
      is_doc_named_tuple_v<Raw> || HasReadonlyNamedTuple<Raw> ||
      struct_can_extract_doc_field_names<Raw>();

  static consteval auto get() noexcept {
    if constexpr (is_doc_named_tuple_v<Raw>) {
      return NamedTupleDocFieldNames<Raw>::value;
    } else if constexpr (HasReadonlyNamedTuple<Raw>) {
      return NamedTupleDocFieldNames<readonly_named_tuple_t<Raw>>::value;
    } else if constexpr (struct_can_extract_doc_field_names<Raw>()) {
      return NamedTupleDocFieldNames<ptr_named_tuple_t<Raw>>::value;
    } else {
      return std::array<std::string_view, 0>{};
    }
  }

  static consteval auto aliases() noexcept {
    constexpr std::size_t kN = get().size();
    std::array<std::string_view, kN> out{};
    if constexpr (struct_can_extract_doc_field_names<Raw>() && kN > 0U) {
      std::size_t pos = 0U;
      fill_doc_rename_aliases<Raw, kN>(out, pos);
    }
    return out;
  }
};

template <std::size_t kN>
consteval bool has_any_nonempty_alias(
    const std::array<std::string_view, kN>& _aliases) noexcept {
  for (const auto a : _aliases) {
    if (!a.empty()) {
      return true;
    }
  }
  return false;
}

/// Name-based raw C++ member-name alias resolver for inline `rfl::Rename`
/// fields, honoring `WireMetadata` / `Metadata` renames (swap-safe).
template <class T>
constexpr std::string_view resolve_field_raw_alias_by_name(
    const std::string_view _wire_name,
    const std::string_view _raw_name = {},
    const std::span<const FieldWireMeta> _wire_meta = {},
    const std::span<const FieldMeta> _legacy_meta = {}) noexcept {
  constexpr auto kAliases = DocCheckableFieldNames<T>::aliases();
  constexpr bool kHasAnyAlias = has_any_nonempty_alias(kAliases);
  if constexpr (!kHasAnyAlias) {
    (void)_wire_name;
    (void)_raw_name;
    (void)_wire_meta;
    (void)_legacy_meta;
    return {};
  } else {
    constexpr auto kNames = DocCheckableFieldNames<T>::get();
    if (!_raw_name.empty()) {
      for (std::size_t j = 0U; j < kNames.size() && j < kAliases.size(); ++j) {
        if (kNames[j] == _raw_name) {
          return kAliases[j];
        }
      }
    }
    for (std::size_t j = 0U; j < kNames.size() && j < kAliases.size(); ++j) {
      const auto mapped =
          lookup_wire_rename(kNames[j], _wire_meta, _legacy_meta);
      const std::string_view eff = mapped.empty() ? kNames[j] : mapped;
      if (eff == _wire_name) {
        return kAliases[j];
      }
    }
    return {};
  }
}

/// Single shared raw C++ member-name alias resolver for inline `rfl::Rename`
/// fields, shared by `schema/make.hpp` (`DocSchemaHooks`), `introspect.hpp`,
/// `constexpr_field_doc`, and `DocCatalog`.
template <class T>
constexpr std::string_view resolve_field_raw_alias(
    const std::size_t _idx, const std::size_t _offset,
    const bool _preserves_bindings, const std::string_view _wire_name,
    const std::string_view _raw_name = {},
    const std::span<const FieldWireMeta> _wire_meta = {},
    const std::span<const FieldMeta> _legacy_meta = {}) noexcept {
  constexpr auto kAliases = DocCheckableFieldNames<T>::aliases();
  constexpr bool kHasAnyAlias = has_any_nonempty_alias(kAliases);
  if constexpr (!kHasAnyAlias) {
    (void)_idx;
    (void)_offset;
    (void)_preserves_bindings;
    (void)_wire_name;
    (void)_raw_name;
    (void)_wire_meta;
    (void)_legacy_meta;
    return {};
  } else {
    if (_preserves_bindings) {
      if (_idx >= _offset && (_idx - _offset) < kAliases.size()) {
        return kAliases[_idx - _offset];
      }
      return {};
    }
    return resolve_field_raw_alias_by_name<T>(_wire_name, _raw_name, _wire_meta,
                                              _legacy_meta);
  }
}

template <class T>
constexpr std::optional<FieldDoc> resolve_field_doc_with_alias(
    const FieldDocLookup& _lookup, const std::size_t _idx,
    const std::size_t _offset, const bool _preserves_bindings,
    const std::string_view _wire_name,
    const std::string_view _raw_name) noexcept {
  auto doc = resolve_field_doc_from_lookup(_lookup, _wire_name, _raw_name);
  if (!doc.has_value() || doc->description.empty() ||
      doc->deprecation_message.empty()) {
    const std::string_view alias = resolve_field_raw_alias<T>(
        _idx, _offset, _preserves_bindings, _wire_name, _raw_name,
        _lookup.wire_meta, _lookup.legacy_meta);
    if (!alias.empty() && alias != _raw_name) {
      const auto alias_doc =
          resolve_field_doc_from_lookup(_lookup, _wire_name, alias);
      doc = merge_field_doc_fallback(doc, alias_doc);
    }
  }
  return doc;
}

struct FieldDocSpanKeyAt {
  std::span<const FieldDoc> docs;
  constexpr std::string_view operator()(const std::size_t _i) const noexcept {
    return docs[_i].name;
  }
};

struct StringViewSpanKeyAt {
  std::span<const std::string_view> names;
  constexpr std::string_view operator()(const std::size_t _i) const noexcept {
    return names[_i];
  }
};

struct SingleNameKeyAt {
  std::string_view name;
  constexpr std::string_view operator()(const std::size_t) const noexcept {
    return name;
  }
};

// The name checks depend on the field count and key accessor, not the DTO type.
template <std::size_t kN, class KeyAtFn>
constexpr std::optional<std::string_view> find_invalid_field_key_for_names(
    const std::size_t _count, KeyAtFn&& _key_at,
    const std::array<std::string_view, kN>& kRawNames,
    const std::span<const FieldWireMeta> wire_meta,
    const std::span<const FieldMeta> legacy_meta,
    const std::array<std::string_view, kN>& kAliasNames = {}) noexcept {
  const bool has_renames = !wire_meta.empty() || !legacy_meta.empty();
  if (!has_renames) {
    std::array<bool, kN> matched{};
    for (std::size_t idx = 0; idx < _count; ++idx) {
      const std::string_view name = _key_at(idx);
      if (name.empty()) {
        return name;
      }
      std::size_t found = kN;
      for (std::size_t j = 0; j < kN; ++j) {
        if (kRawNames[j] == name ||
            (!kAliasNames[j].empty() && kAliasNames[j] == name)) {
          found = j;
          break;
        }
      }
      if (found == kN || matched[found]) {
        return name;
      }
      matched[found] = true;
    }
    return std::nullopt;
  }

  std::array<std::string_view, kN> wire_names{};
  for (std::size_t i = 0; i < kN; ++i) {
    const auto mapped =
        lookup_wire_rename(kRawNames[i], wire_meta, legacy_meta);
    wire_names[i] = mapped.empty() ? kRawNames[i] : mapped;
  }

  std::array<bool, kN> matched{};
  for (std::size_t idx = 0; idx < _count; ++idx) {
    const std::string_view name = _key_at(idx);
    if (name.empty()) {
      return name;
    }
    const auto mapped = lookup_wire_rename(name, wire_meta, legacy_meta);
    std::size_t found = kN;
    if (!mapped.empty()) {
      for (std::size_t j = 0; j < kN; ++j) {
        if (wire_names[j] == mapped && kRawNames[j] == name) {
          found = j;
          break;
        }
      }
      if (found == kN) {
        for (std::size_t j = 0; j < kN; ++j) {
          if (kRawNames[j] == name) {
            found = j;
            break;
          }
        }
      }
    } else {
      for (std::size_t j = 0; j < kN; ++j) {
        if (wire_names[j] == name) {
          found = j;
          break;
        }
      }
      if (found == kN) {
        for (std::size_t j = 0; j < kN; ++j) {
          if (kRawNames[j] == name ||
              (!kAliasNames[j].empty() && kAliasNames[j] == name)) {
            found = j;
            break;
          }
        }
      }
    }
    if (found == kN || matched[found]) {
      return name;
    }
    matched[found] = true;
  }
  return std::nullopt;
}

template <class T, class KeyAtFn>
constexpr std::optional<std::string_view> find_invalid_field_key_for_type(
    const std::size_t _count, KeyAtFn&& _key_at) noexcept {
  if (_count == 0) {
    return std::nullopt;
  }
  using Raw = std::remove_cvref_t<T>;
  using Fallback = metadata_fallback_target_t<Raw>;
  if constexpr (!DocCheckableFieldNames<Raw>::checkable) {
    return std::nullopt;
  } else {
    constexpr auto kRawNames = DocCheckableFieldNames<Raw>::get();
    constexpr std::size_t kN = kRawNames.size();
    if constexpr (kN == 0) {
      return _key_at(0);
    } else {
      std::span<const FieldWireMeta> wire_meta{};
      if constexpr (has_wire_metadata_v<Raw>) {
        wire_meta = rfl::wire_metadata<Raw>();
      }
      std::span<const FieldMeta> legacy_meta{};
      if constexpr (LegacyMetaFieldTraitSummary<Raw>::has_renames ||
                    LegacyMetaFieldTraitSummary<Fallback>::has_renames) {
        legacy_meta = get_constexpr_field_metadata_with_fallback<Raw>();
      }

      constexpr auto kAliasNames = DocCheckableFieldNames<Raw>::aliases();
      return find_invalid_field_key_for_names(
          _count, _key_at, kRawNames, wire_meta, legacy_meta, kAliasNames);
    }
  }
}

/// Validates `_docs` against the reflected fields of `T` (including flattened
/// substruct fields and wire renames from `WireMetadata<T>` / `Metadata<T>`).
/// Returns `std::nullopt` when all entries match distinct fields of `T`;
/// otherwise returns the first invalid (empty, unknown, or duplicate) entry
/// name. Rejects documenting the same wire-renamed field twice under both its
/// C++ member name and its wire name while preserving swap-safe permutations.
template <class T>
constexpr std::optional<std::string_view> find_invalid_field_doc_for_type(
    const std::span<const FieldDoc> _docs) noexcept {
  return find_invalid_field_key_for_type<T>(_docs.size(),
                                            FieldDocSpanKeyAt{_docs});
}

template <auto _rfl_mp>
  requires std::is_member_object_pointer_v<decltype(_rfl_mp)>
consteval std::string_view extract_member_ptr_name() noexcept {
#if defined(_MSC_VER) && !defined(__clang__)
  constexpr std::string_view fn = __FUNCSIG__;
  constexpr std::size_t close_pos = fn.rfind('>');
  constexpr std::size_t slice_end =
      (close_pos == std::string_view::npos) ? fn.size() : close_pos;
  constexpr std::string_view slice = fn.substr(0, slice_end);
#else
  constexpr std::string_view fn = __PRETTY_FUNCTION__;
  constexpr std::string_view kAnchor = "_rfl_mp = ";
  constexpr std::size_t anchor_pos = fn.find(kAnchor);
  constexpr std::size_t start_pos = (anchor_pos == std::string_view::npos)
                                        ? 0
                                        : anchor_pos + kAnchor.size();
  constexpr std::size_t semi_pos = fn.find(';', start_pos);
  constexpr std::size_t bracket_pos = fn.rfind(']');
  constexpr bool has_bracket =
      (bracket_pos != std::string_view::npos && bracket_pos >= start_pos);
  constexpr std::size_t end_pos =
      (semi_pos != std::string_view::npos &&
       (!has_bracket || semi_pos < bracket_pos))
          ? semi_pos
          : (has_bracket ? bracket_pos : fn.size());
  constexpr std::string_view slice = fn.substr(start_pos, end_pos - start_pos);
#endif
  auto is_ident = [](const char _c) constexpr noexcept {
    return (_c >= 'a' && _c <= 'z') || (_c >= 'A' && _c <= 'Z') ||
           (_c >= '0' && _c <= '9') || _c == '_';
  };
  std::size_t end = slice.size();
  while (end > 0 && !is_ident(slice[end - 1])) {
    --end;
  }
  std::size_t start = end;
  while (start > 0 && is_ident(slice[start - 1])) {
    --start;
  }
  return slice.substr(start, end - start);
}

template <class R>
inline constexpr bool is_borrowed_doc_key_result_v =
    std::is_convertible_v<R, std::string_view> &&
    (std::is_lvalue_reference_v<R> ||
     std::is_same_v<std::remove_cvref_t<R>, std::string_view> ||
     (std::is_pointer_v<std::remove_cvref_t<R>> &&
      std::is_same_v<
          std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<R>>>,
          char>));

template <class V>
constexpr std::string_view doc_key_to_view(V&& _v) noexcept {
  using U = std::remove_cvref_t<V>;
  if constexpr (std::is_pointer_v<U>) {
    return _v ? std::string_view(_v) : std::string_view{};
  } else {
    return std::string_view(_v);
  }
}

template <class Extra>
concept HasAdlDocExtraFieldName = requires(const Extra& _e) {
  requires std::is_convertible_v<decltype(rfl_doc_extra_field_name(_e)),
                                 std::string_view>;
};

template <class Extra>
consteval void assert_borrowed_doc_extra_field_name() noexcept {
  if constexpr (HasAdlDocExtraFieldName<Extra>) {
    using Ret =
        decltype(rfl_doc_extra_field_name(std::declval<const Extra&>()));
    static_assert(
        is_borrowed_doc_key_result_v<Ret>,
        "rfl_doc_extra_field_name(const Extra&) must return a non-owning view "
        "(std::string_view, const char*) or lvalue reference (e.g. const "
        "std::string&); returning an owning string by value would produce a "
        "dangling std::string_view.");
  }
}

template <class Extra>
concept HasAutoDocExtraFieldName =
    HasAdlDocExtraFieldName<Extra> ||
    requires(const Extra& _e) {
      requires std::is_convertible_v<decltype(_e.name), std::string_view>;
    } ||
    requires(const Extra& _e) {
      requires std::is_convertible_v<decltype(_e.wire_name), std::string_view>;
    } ||
    requires(const Extra& _e) {
      requires std::is_convertible_v<decltype(_e.wireName), std::string_view>;
    } ||
    requires(const Extra& _e) {
      requires std::is_convertible_v<decltype(_e.field_name), std::string_view>;
    };

template <class Extra>
constexpr std::string_view extract_doc_extra_field_name(
    const Extra& _e) noexcept {
  if constexpr (HasAdlDocExtraFieldName<Extra>) {
    using Ret = decltype(rfl_doc_extra_field_name(_e));
    static_assert(
        is_borrowed_doc_key_result_v<Ret>,
        "rfl_doc_extra_field_name(const Extra&) must return a non-owning view "
        "(std::string_view, const char*) or lvalue reference (e.g. const "
        "std::string&); returning an owning string by value would produce a "
        "dangling std::string_view.");
    if constexpr (is_borrowed_doc_key_result_v<Ret>) {
      return doc_key_to_view(rfl_doc_extra_field_name(_e));
    } else {
      return {};
    }
  } else if constexpr (requires {
                         requires std::is_convertible_v<decltype(_e.name),
                                                        std::string_view>;
                       }) {
    return doc_key_to_view(_e.name);
  } else if constexpr (requires {
                         requires std::is_convertible_v<decltype(_e.wire_name),
                                                        std::string_view>;
                       }) {
    return doc_key_to_view(_e.wire_name);
  } else if constexpr (requires {
                         requires std::is_convertible_v<decltype(_e.wireName),
                                                        std::string_view>;
                       }) {
    return doc_key_to_view(_e.wireName);
  } else if constexpr (requires {
                         requires std::is_convertible_v<decltype(_e.field_name),
                                                        std::string_view>;
                       }) {
    return doc_key_to_view(_e.field_name);
  } else {
    return {};
  }
}

template <class Extra>
struct AutoDocExtraSpanKeyAt {
  std::span<const Extra> items;
  constexpr std::string_view operator()(const std::size_t _i) const noexcept {
    return extract_doc_extra_field_name(items[_i]);
  }
};

template <class T, class Policy>
constexpr std::optional<std::string_view> find_invalid_catalog_doc_impl() {
  using Raw = std::remove_cvref_t<T>;
  using P = std::remove_cvref_t<Policy>;
  static_assert(DocPolicyInfo<P>::valid, "Invalid documentation policy.");
  if constexpr (!doc_policy_uses_catalog_v<P>) {
    return std::nullopt;
  } else {
    using Cat = doc_policy_catalog_t<P>;
    if constexpr (has_constexpr_catalog_field_docs_with_fallback_v<Raw, Cat>) {
      return find_invalid_field_doc_for_type<Raw>(
          get_constexpr_catalog_field_docs<Raw, Cat>());
    } else if constexpr (has_catalog_field_docs_v<Raw, Cat>) {
      return find_invalid_field_doc_for_type<Raw>(
          get_catalog_field_docs<Raw, Cat>());
    } else {
      return std::nullopt;
    }
  }
}

template <class T, class Policy>
consteval bool validate_constexpr_catalog_docs_v_fn() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using P = std::remove_cvref_t<Policy>;
  static_assert(DocPolicyInfo<P>::valid, "Invalid documentation policy.");
  if constexpr (!doc_policy_uses_catalog_v<P>) {
    return true;
  } else {
    using Cat = doc_policy_catalog_t<P>;
    if constexpr (has_constexpr_catalog_field_docs_with_fallback_v<Raw, Cat>) {
      return !find_invalid_field_doc_for_type<Raw>(
                  get_constexpr_catalog_field_docs<Raw, Cat>())
                  .has_value();
    } else {
      return true;
    }
  }
}

template <class T, class Policy>
constexpr void assert_valid_constexpr_catalog_docs() noexcept {
  static_assert(
      validate_constexpr_catalog_docs_v_fn<T, Policy>(),
      "Catalog field documentation for T contains an empty, unknown, or "
      "duplicate field name (including documenting the same field under both "
      "its C++ member name and its wire rename).");
}

// Non-constexpr trap invoked only on invalid `rfl::checked_doc<T>(...)`,
// `rfl::FieldKey<T>`, `rfl::checked_field_names<T>(...)`, or
// `rfl::checked_field_entries<T>(...)` declarations so compile-time errors work
// identically under `-fno-exceptions`.
inline void rfl_invalid_or_duplicate_field_doc_name() noexcept {}

}  // namespace internal

/// Extracts the compile-time C++ member name from a pointer-to-data-member
/// (e.g. `rfl::field_key<&MyStruct::inputKind>()` -> `"inputKind"`).
template <auto _member_ptr>
  requires std::is_member_object_pointer_v<decltype(_member_ptr)>
consteval std::string_view field_key() noexcept {
  return internal::extract_member_ptr_name<_member_ptr>();
}

/// Returns true if `_name` matches a reflected, flattened, or wire-renamed
/// field of `T`.
template <class T>
constexpr bool is_valid_field_doc_name(const std::string_view _name) noexcept {
  return !internal::find_invalid_field_key_for_type<T>(
              1, internal::SingleNameKeyAt{_name})
              .has_value();
}

/// Compile-time-checked field key for `T`. Fails to compile immediately if
/// constructed with an empty or unknown field name (honoring `rfl::Flatten`,
/// `rfl::NamedTuple`/`rfl::Readonly`, and `rfl::WireMetadata`/`rfl::Metadata`
/// renames). Implicitly converts to `std::string_view`.
template <class T>
struct FieldKey {
  std::string_view value{};

  consteval FieldKey(const std::string_view _name) noexcept : value(_name) {
    if (!is_valid_field_doc_name<T>(_name)) {
      internal::rfl_invalid_or_duplicate_field_doc_name();
    }
  }

  consteval FieldKey(const char* _name) noexcept
      : FieldKey(_name ? std::string_view(_name) : std::string_view{}) {}

  constexpr operator std::string_view() const noexcept { return value; }
};

/// Returns the first invalid (empty, unknown, or duplicate) field name in
/// `_names` for `T`, or `std::nullopt` when all names match distinct fields of
/// `T`.
template <class T>
constexpr std::optional<std::string_view> find_invalid_field_name(
    const std::span<const std::string_view> _names) noexcept {
  return internal::find_invalid_field_key_for_type<T>(
      _names.size(), internal::StringViewSpanKeyAt{_names});
}

/// Declaration-site compile-time-checked list of field names for `T` (e.g.,
/// hidden field lists or field subsets). Rejects empty, unknown, or duplicate
/// field names at compile time.
template <class T, std::size_t _n>
consteval std::array<std::string_view, _n> checked_field_names(
    const std::string_view (&_names)[_n]) noexcept {
  std::array<std::string_view, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out[i] = _names[i];
  }
  if (find_invalid_field_name<T>(out).has_value()) {
    internal::rfl_invalid_or_duplicate_field_doc_name();
  }
  return out;
}

/// Declaration-site compile-time-checked list of extensible per-field entries
/// for `T` using a custom field-name projection `_proj` (either a callable or a
/// pointer-to-member such as `&MyExtra::wireName`).
template <class T, class Entry, std::size_t _n, class Proj>
consteval std::array<Entry, _n> checked_field_entries(
    const Entry (&_entries)[_n], Proj _proj) noexcept {
  std::array<Entry, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out[i] = _entries[i];
  }
  if constexpr (!std::is_member_object_pointer_v<Proj>) {
    using Ret = decltype(_proj(out[0]));
    static_assert(
        internal::is_borrowed_doc_key_result_v<Ret>,
        "rfl::checked_field_entries projection must return a non-owning view "
        "(std::string_view, const char*) or lvalue reference (e.g. const "
        "std::string&); returning an owning string by value would produce a "
        "dangling std::string_view.");
  }
  const auto invalid = internal::find_invalid_field_key_for_type<T>(
      _n, [&](const std::size_t _i) noexcept -> std::string_view {
        if constexpr (std::is_member_object_pointer_v<Proj>) {
          return internal::doc_key_to_view(out[_i].*_proj);
        } else {
          using Ret = decltype(_proj(out[_i]));
          if constexpr (internal::is_borrowed_doc_key_result_v<Ret>) {
            return internal::doc_key_to_view(_proj(out[_i]));
          } else {
            return {};
          }
        }
      });
  if (invalid.has_value()) {
    internal::rfl_invalid_or_duplicate_field_doc_name();
  }
  return out;
}

/// Declaration-site compile-time-checked list of extensible per-field entries
/// for `T`, automatically extracting the field name from
/// `rfl_doc_extra_field_name(entry)`, `.name`, `.wire_name`, `.wireName`, or
/// `.field_name`.
template <class T, class Entry, std::size_t _n>
  requires internal::HasAutoDocExtraFieldName<Entry>
consteval std::array<Entry, _n> checked_field_entries(
    const Entry (&_entries)[_n]) noexcept {
  internal::assert_borrowed_doc_extra_field_name<Entry>();
  std::array<Entry, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out[i] = _entries[i];
  }
  if (internal::find_invalid_field_key_for_type<T>(
          _n, internal::AutoDocExtraSpanKeyAt<Entry>{out})
          .has_value()) {
    internal::rfl_invalid_or_duplicate_field_doc_name();
  }
  return out;
}

/// Declaration-site compile-time-checked field documentation bundle. Fails to
/// compile immediately if any `FieldDoc::name` is empty, does not match a
/// reflected/flattened/wire-renamed field of `T`, or documents the same field
/// more than once.
template <class T, std::size_t _n>
consteval StaticDoc<_n> checked_doc(const FieldDoc (&_fields)[_n]) noexcept {
  const auto out = doc(_fields);
  if (internal::find_invalid_field_doc_for_type<T>(out.field_span())
          .has_value()) {
    internal::rfl_invalid_or_duplicate_field_doc_name();
  }
  return out;
}

/// Declaration-site compile-time-checked struct + field documentation bundle.
template <class T, std::size_t _n>
consteval StaticDoc<_n> checked_doc(const std::string_view _description,
                                    const FieldDoc (&_fields)[_n]) noexcept {
  const auto out = doc(_description, _fields);
  if (internal::find_invalid_field_doc_for_type<T>(out.field_span())
          .has_value()) {
    internal::rfl_invalid_or_duplicate_field_doc_name();
  }
  return out;
}

/// Compile-time check that all `constexpr` catalog `FieldDoc` entries for `T`
/// under `Policy` match distinct reflected/flattened/wire-renamed fields of
/// `T`. Returns `true` when valid (or when `Policy` has no `constexpr` catalog
/// field docs for `T`).
template <class T, class Policy>
consteval bool validate_field_docs() noexcept {
  return internal::validate_constexpr_catalog_docs_v_fn<T, Policy>();
}

/// Convenience variable template for `rfl::validate_field_docs<T, Policy>()`.
template <class T, class Policy>
inline constexpr bool field_docs_are_valid_v = validate_field_docs<T, Policy>();

/// Returns the first invalid (empty, unknown, or duplicate) `FieldDoc::name`
/// for `T` under `Policy`, or `std::nullopt` when all entries are valid. Works
/// for both `constexpr` tables and out-of-line runtime `DocProvider` /
/// `fields()` prose.
template <class T, class Policy>
constexpr std::optional<std::string_view> find_invalid_field_doc() {
  return internal::find_invalid_catalog_doc_impl<T, Policy>();
}

/// Overload of `rfl::constexpr_field_doc` accepting a `constexpr`/runtime field
/// index so callers can avoid per-index template instantiations.
template <class T, class Policy>
constexpr std::optional<FieldDoc> constexpr_field_doc(
    const std::size_t _index, const std::string_view _wire_name,
    const std::string_view _raw_name = {}) noexcept {
  using Raw = std::remove_cvref_t<T>;
  using P = std::remove_cvref_t<Policy>;
  static_assert(internal::DocPolicyInfo<P>::valid,
                "Invalid documentation policy.");
  internal::assert_valid_constexpr_catalog_docs<Raw, P>();
  if constexpr (internal::doc_policy_uses_catalog_v<P>) {
    using Cat = internal::doc_policy_catalog_t<P>;
    static_assert(
        !internal::has_catalog_field_docs_v<Raw, Cat> ||
            internal::has_constexpr_catalog_field_docs_with_fallback_v<Raw, Cat>,
        "rfl::constexpr_field_doc requires catalog field docs to be usable in "
        "a constant expression.");
  }
  const auto lookup = internal::make_field_doc_lookup<Raw, P>();
  const auto direct = internal::resolve_field_doc_with_alias<Raw>(
      lookup, _index, 0U, true, _wire_name, _raw_name);
  if constexpr (internal::has_flattened_substruct_docs_v<Raw, P>) {
    if (!direct.has_value() || direct->description.empty() ||
        direct->deprecation_message.empty()) {
      const auto sub = internal::resolve_flattened_substruct_doc_at<Raw, P>(
          _index, _wire_name, _raw_name);
      return internal::merge_field_doc_fallback(direct, sub);
    }
  }
  return direct;
}

/// Lightweight `constexpr`/`consteval` field-doc resolver for field `_index` of
/// `T` under `Policy`. Checks `T`'s own catalog/wire-renamed docs first (with
/// legacy `Metadata<T>` fallback under `CatalogDocs`), then falls back
/// recursively through `rfl::Flatten<Sub>` substructs at `_index` without
/// instantiating full `rfl::for_each_field` descriptors.
template <class T, class Policy, std::size_t _index>
constexpr std::optional<FieldDoc> constexpr_field_doc(
    const std::string_view _wire_name,
    const std::string_view _raw_name = {}) noexcept {
  return constexpr_field_doc<T, Policy>(_index, _wire_name, _raw_name);
}

namespace internal {

template <class DocPolicy>
  requires IsExplicitDocPolicyMarker<DocPolicy>
struct DocSchemaHooks<DocPolicy> {
  template <class T>
  static constexpr bool kHasDirectDocs = has_any_doc_lookup_v<T, DocPolicy>;

  template <class RoType>
  static constexpr bool kHasReadonlyDirectDocs = []() consteval {
    bool has_cat = false;
    if constexpr (doc_policy_uses_catalog_v<DocPolicy>) {
      using Cat = doc_policy_catalog_t<DocPolicy>;
      has_cat = has_catalog_field_docs_direct_v<RoType, Cat> ||
                has_catalog_struct_desc_direct_v<RoType, Cat>;
    }
    bool has_leg = false;
    if constexpr (doc_policy_uses_metadata_v<DocPolicy>) {
      has_leg = has_field_metadata_v<RoType> || has_struct_description_v<RoType>;
    }
    return has_cat || has_leg;
  }();

  template <class T>
  static constexpr bool kHasFlattenDocs =
      has_flattened_substruct_docs_v<T, DocPolicy>;

  template <class T>
  static constexpr bool kHasStructDoc = rfl::has_struct_doc_v<T, DocPolicy>;

  template <class T>
  static constexpr void assert_valid_docs() noexcept {
    assert_valid_constexpr_catalog_docs<T, DocPolicy>();
  }

  template <class T>
  static constexpr FieldDocLookup make_lookup() {
    return make_field_doc_lookup<T, DocPolicy>();
  }

  static constexpr std::optional<FieldDoc> resolve_from_lookup(
      const FieldDocLookup& _lookup, const std::string_view _wire_name,
      const std::string_view _raw_name = {}) noexcept {
    return resolve_field_doc_from_lookup(_lookup, _wire_name, _raw_name);
  }

  template <class T>
  static constexpr std::string_view field_raw_alias_for(
      const std::size_t _idx, const std::size_t _offset,
      const bool _preserves_bindings, const std::string_view _wire_name,
      const std::string_view _raw_name = {},
      const std::span<const FieldWireMeta> _wire_meta = {},
      const std::span<const FieldMeta> _legacy_meta = {}) noexcept {
    return resolve_field_raw_alias<T>(_idx, _offset, _preserves_bindings,
                                      _wire_name, _raw_name, _wire_meta,
                                      _legacy_meta);
  }

  template <class FlattenOwner, std::size_t _idx>
  static constexpr std::optional<FieldDoc> resolve_flattened_doc(
      const std::string_view _wire_name, const std::string_view _raw_name) {
    return resolve_flattened_substruct_doc<FlattenOwner, DocPolicy, _idx>(
        _wire_name, _raw_name);
  }

  static constexpr std::optional<FieldDoc> merge_fallback(
      const std::optional<FieldDoc>& _primary,
      const std::optional<FieldDoc>& _fallback) noexcept {
    return merge_field_doc_fallback(_primary, _fallback);
  }

  template <class T>
  static std::string struct_doc() {
    return rfl::struct_doc<T, DocPolicy>();
  }
};

}  // namespace internal

}  // namespace rfl

#endif  // RFL_INTERNAL_FLATTENED_FIELD_DOCS_HPP_
