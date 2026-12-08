#ifndef RFL_PARSING_VARIANT_ALTERNATIVE_HELPERS_HPP_
#define RFL_PARSING_VARIANT_ALTERNATIVE_HELPERS_HPP_

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/to_ptr_field.hpp"
#include "../make_named_tuple.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "cold_errors.hpp"
#include "schema/Type.hpp"

namespace rfl::parsing {

/// Placement-moves an optional alternative directly into an uninitialized
/// rfl::Variant storage buffer. Keyed solely on AltType (never the enclosing
/// variant pack) so symbols and debug info stay O(1) per alternative.
template <class AltType>
RFL_ALWAYS_INLINE bool construct_variant_from_optional(
    unsigned char* _storage, std::optional<AltType>&& _alt) noexcept(
    std::is_nothrow_move_constructible_v<std::remove_cvref_t<AltType>>) {
  if (_alt) [[likely]] {
    internal::variant::construct_at<std::remove_cvref_t<AltType>>(
        _storage, std::move(*_alt));
    return true;
  }
  return false;
}

/// Maximum number of per-alternative error messages formatted when an untagged
/// variant fails to match any alternative.
inline constexpr std::size_t variant_error_limit = 32;

/// Attempts to read a single variant alternative without collecting errors.
/// Used on Pass 1 of untagged variant probing under VariantProbeGuard.
template <class R, class W, class AltType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<AltType>>
try_read_variant_alternative_fast(
    const R& _r, const typename R::InputVarType& _var) noexcept {
  using CleanAltType = std::remove_cvref_t<AltType>;
  auto res = Parser<R, W, CleanAltType, ProcessorsType>::read(_r, _var);
  if (res) {
    return std::optional<CleanAltType>(std::in_place, std::move(*res));
  }
  return std::nullopt;
}

/// Attempts to read a single variant alternative. Parameterized only by
/// `(R, W, AltType, ProcessorsType)` — never the enclosing variant's
/// `AlternativeTypes...` pack — so symbols and debug info stay O(1) per
/// alternative and are shared across `std::variant` and `rfl::Variant`.
/// When `_max_stored_errors` is non-zero, the alternative is still attempted
/// (so nested >32-alt variants match properly during diagnostic passes), while
/// stored error strings are capped at `_max_stored_errors`.
template <class R, class W, class AltType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<AltType>> try_read_variant_alternative(
    const R& _r, const typename R::InputVarType& _var,
    std::vector<std::string>* _errors, const std::size_t _num_alternatives,
    const std::size_t _max_stored_errors = 0) noexcept {
  using CleanAltType = std::remove_cvref_t<AltType>;
  auto res = Parser<R, W, CleanAltType, ProcessorsType>::read(_r, _var);
  if (res) {
    return std::optional<CleanAltType>(std::in_place, std::move(*res));
  }
  if (_max_stored_errors == 0 || _errors->size() < _max_stored_errors) {
    record_variant_alternative_error(std::move(res).error(), _errors,
                                     _num_alternatives);
  }
  return std::nullopt;
}

/// Namespace-scope visitor for writing one variant alternative without
/// repeating `AlternativeTypes...` in the visitor's mangled symbol name.
template <class R, class W, class ProcessorsType, class P>
struct VariantAlternativeWriter {
  const W& w_;
  const P& parent_;

  template <class T>
  void operator()(const T& _v) const {
    using Type = std::remove_cvref_t<T>;
    Parser<R, W, Type, ProcessorsType>::write(w_, _v, parent_);
  }
};

/// Namespace-scope visitor for writing one externally tagged `rfl::Field`
/// variant alternative directly (avoiding an intermediate pointer-variant
/// round-trip and without repeating `AlternativeTypes...` in symbols).
template <class R, class W, class ProcessorsType, class P>
struct VariantFieldWriter {
  const W& w_;
  const P& parent_;

  template <class FieldType>
  void operator()(const FieldType& _field) const {
    const auto named_tuple = make_named_tuple(internal::to_ptr_field(_field));
    using NamedTupleType = std::remove_cvref_t<decltype(named_tuple)>;
    Parser<R, W, NamedTupleType, ProcessorsType>::write(w_, named_tuple,
                                                        parent_);
  }
};

/// Namespace-scope single-pass visitor for writing one variant alternative
/// under `AddTagsToVariants` / `AddNamespacedTagsToVariants` without building
/// a duplicate pointer-field `rfl::Variant<VariantAlternativeWrapper<...>...>`.
template <class R, class W, class ProcessorsType, class P,
          bool _remove_namespaces>
struct TaggedVariantAlternativeWriter {
  using ParentType = Parent<W>;
  const W& w_;
  const P& parent_;

  template <class T>
  void operator()(const T& _val) const {
    using CleanT = std::remove_cvref_t<T>;
    constexpr auto tag =
        vaw::GetName<vaw::tag_t<CleanT, _remove_namespaces>>::name_;
    if constexpr (internal::no_field_names_v<ProcessorsType>) {
      auto arr = ParentType::add_array(w_, 1, parent_);
      const auto new_parent = typename ParentType::Array{&arr};
      Parser<R, W, CleanT, ProcessorsType>::write(w_, _val, new_parent);
      w_.end_array(&arr);
    } else {
      auto obj = ParentType::add_object(w_, 1, parent_);
      const auto new_parent =
          typename ParentType::Object{tag.string_view(), &obj};
      Parser<R, W, CleanT, ProcessorsType>::write(w_, _val, new_parent);
      w_.end_object(&obj);
    }
  }
};

/// Namespace-scope visitor for writing one schemaful union alternative without
/// repeating `AlternativeTypes...` in the visitor's mangled symbol name.
template <class R, class W, class ProcessorsType, class P>
struct SchemafulVariantAlternativeWriter {
  using ParentType = Parent<W>;
  const W& w_;
  const P& parent_;
  std::size_t index_;

  template <class T>
  void operator()(const T& _v) const {
    using Type = std::remove_cvref_t<T>;
    auto u = ParentType::add_union(w_, parent_);
    using UnionType = typename ParentType::template Union<decltype(u)>;
    auto p = UnionType{.index_ = index_, .union_ = &u};
    Parser<R, W, Type, ProcessorsType>::write(w_, _v, p);
  }
};

/// Namespace-scope single-pass visitor for writing one schemaful union
/// alternative whose type is an `rfl::Field<Name, T>` without constructing
/// an intermediate pointer-NamedTuple `rfl::Variant`.
template <class R, class W, class ProcessorsType, class P>
struct SchemafulFieldVariantWriter {
  using ParentType = Parent<W>;
  const W& w_;
  const P& parent_;
  std::size_t index_;

  template <class FieldType>
  void operator()(const FieldType& _field) const {
    const auto named_tuple = make_named_tuple(internal::to_ptr_field(_field));
    using NamedTupleType = std::remove_cvref_t<decltype(named_tuple)>;
    auto u = ParentType::add_union(w_, parent_);
    using UnionType = typename ParentType::template Union<decltype(u)>;
    auto p = UnionType{.index_ = index_, .union_ = &u};
    Parser<R, W, NamedTupleType, ProcessorsType>::write(w_, named_tuple, p);
  }
};

/// Namespace-scope schema builder for one variant alternative, parameterized
/// only by `(R, W, AltType, ProcessorsType)`.
template <class R, class W, class AltType, class ProcessorsType>
inline schema::Type variant_alternative_to_schema(
    std::map<std::string, schema::Type>* _definitions) noexcept {
  return Parser<R, W, std::remove_cvref_t<AltType>, ProcessorsType>::to_schema(
      _definitions);
}

/// Namespace-scope schema builder for one `AddTagsToVariants` /
/// `AddNamespacedTagsToVariants` alternative without instantiating an
/// intermediate `rfl::Variant<VariantAlternativeWrapper<...>...>`.
template <class R, class W, class AltType, class ProcessorsType,
          bool _remove_namespaces>
inline schema::Type tagged_variant_alternative_to_schema(
    std::map<std::string, schema::Type>* _definitions) noexcept {
  using NamedTupleType =
      NamedTuple<VariantAlternativeWrapper<std::remove_cvref_t<AltType>,
                                           _remove_namespaces>>;
  return Parser<R, W, NamedTupleType, ProcessorsType>::to_schema(_definitions);
}

}  // namespace rfl::parsing

#endif
