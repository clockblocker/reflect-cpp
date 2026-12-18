#ifndef RFL_INTERNAL_FLATTENED_FIELD_DOCS_HPP_
#define RFL_INTERNAL_FLATTENED_FIELD_DOCS_HPP_

#include <cstddef>
#include <optional>
#include <string_view>
#include <type_traits>

#include "../Documentation.hpp"
#include "bind_to_tuple.hpp"
#include "is_flatten_field.hpp"
#include "is_named_tuple.hpp"

namespace rfl::internal {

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
           !is_named_tuple_v<std::remove_cvref_t<T>> &&
           !requires { typename std::remove_cvref_t<T>::RflReadonlyTag; } &&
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
  if constexpr (is_named_tuple_v<U> || requires { typename U::RflReadonlyTag; }) {
    return U::size();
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

template <class U, class DocPolicy, std::size_t _idx>
constexpr std::optional<FieldDoc> resolve_flattened_substruct_doc(
    const std::string_view _wire_name, const std::string_view _raw_name);

template <class DocPolicy, std::size_t _idx, std::size_t _off>
constexpr std::optional<FieldDoc> resolve_flattened_member_list_doc(
    MemberTypeList<>, const std::string_view, const std::string_view) noexcept {
  return std::nullopt;
}

template <class DocPolicy, std::size_t _idx, std::size_t _off, class Head,
          class... Tail>
constexpr std::optional<FieldDoc> resolve_flattened_member_list_doc(
    MemberTypeList<Head, Tail...>, const std::string_view _wire_name,
    const std::string_view _raw_name) {
  constexpr std::size_t kCount = flattened_doc_member_count<Head>();
  if constexpr (_idx < _off + kCount) {
    using CleanHead = std::remove_cvref_t<Head>;
    if constexpr (is_flatten_field<CleanHead>::value) {
      using CleanSub = std::remove_cvref_t<
          std::remove_pointer_t<typename CleanHead::Type>>;
      std::optional<FieldDoc> direct;
      if constexpr (has_any_doc_lookup_v<CleanSub, DocPolicy>) {
        const auto lookup = make_field_doc_lookup<CleanSub, DocPolicy>();
        direct = resolve_field_doc_from_lookup(lookup, _wire_name, _raw_name);
      }
      if constexpr (has_flattened_substruct_docs_v<CleanSub, DocPolicy>) {
        if (!direct.has_value() || direct->description.empty() ||
            direct->deprecation_message.empty()) {
          const auto nested =
              resolve_flattened_substruct_doc<CleanSub, DocPolicy,
                                              _idx - _off>(_wire_name,
                                                           _raw_name);
          return merge_field_doc_fallback(direct, nested);
        }
      }
      return direct;
    } else {
      return std::nullopt;
    }
  } else {
    return resolve_flattened_member_list_doc<DocPolicy, _idx, _off + kCount>(
        MemberTypeList<Tail...>{}, _wire_name, _raw_name);
  }
}

template <class U, class DocPolicy, std::size_t _idx>
constexpr std::optional<FieldDoc> resolve_flattened_substruct_doc(
    const std::string_view _wire_name, const std::string_view _raw_name) {
  if constexpr (!has_flattened_substruct_docs_v<U, DocPolicy>) {
    (void)_wire_name;
    (void)_raw_name;
    return std::nullopt;
  } else {
    return resolve_flattened_member_list_doc<DocPolicy, _idx, 0>(
        member_type_list_t<std::remove_cvref_t<U>>{}, _wire_name, _raw_name);
  }
}

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_FLATTENED_FIELD_DOCS_HPP_
