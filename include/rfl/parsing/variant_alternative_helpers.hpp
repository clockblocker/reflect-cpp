#ifndef RFL_PARSING_VARIANT_ALTERNATIVE_HELPERS_HPP_
#define RFL_PARSING_VARIANT_ALTERNATIVE_HELPERS_HPP_

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../internal/cold.hpp"
#include "../internal/to_ptr_field.hpp"
#include "../make_named_tuple.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type.hpp"

namespace rfl::parsing {

RFL_COLD inline void record_variant_alternative_error(
    Error _err, std::vector<std::string>* _errors,
    const std::size_t _num_alternatives) {
  // Reserve lazily, so that reading an alternative that matches does not
  // allocate.
  _errors->reserve(_num_alternatives);
  _errors->emplace_back(std::move(_err).what());
}

/// Attempts to read a single variant alternative. Parameterized only by
/// `(R, W, AltType, ProcessorsType)` — never the enclosing variant's
/// `AlternativeTypes...` pack — so symbols and debug info stay O(1) per
/// alternative and are shared across `std::variant` and `rfl::Variant`.
template <class R, class W, class AltType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<AltType>> try_read_variant_alternative(
    const R& _r, const typename R::InputVarType& _var,
    std::vector<std::string>* _errors,
    const std::size_t _num_alternatives) noexcept {
  using CleanAltType = std::remove_cvref_t<AltType>;
  auto res = Parser<R, W, CleanAltType, ProcessorsType>::read(_r, _var);
  if (res) {
    return std::optional<CleanAltType>(std::in_place, std::move(*res));
  }
  record_variant_alternative_error(std::move(res).error(), _errors,
                                   _num_alternatives);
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

/// Namespace-scope schema builder for one variant alternative, parameterized
/// only by `(R, W, AltType, ProcessorsType)`.
template <class R, class W, class AltType, class ProcessorsType>
inline schema::Type variant_alternative_to_schema(
    std::map<std::string, schema::Type>* _definitions) noexcept {
  return Parser<R, W, std::remove_cvref_t<AltType>, ProcessorsType>::to_schema(
      _definitions);
}

}  // namespace rfl::parsing

#endif
