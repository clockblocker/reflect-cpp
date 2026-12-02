#ifndef RFL_PARSING_SCHEMAFUL_VARIANTREADER_HPP_
#define RFL_PARSING_SCHEMAFUL_VARIANTREADER_HPP_

#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>

#include "../../Result.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"
#include "../Parser_base.hpp"

namespace rfl::parsing::schemaful {

RFL_COLD inline Error make_union_index_out_of_bounds_error() {
  return Error("Could not parse union: Index out of bounds.");
}

/// Reads one schemaful union alternative. Parameterized only by
/// `(R, W, AltType, ProcessorsType)` — never the enclosing `VariantType` or
/// `AlternativeTypes...` pack — so symbols stay O(1) per alternative.
template <class R, class W, class AltType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<AltType>> read_union_alternative(
    const R& _r, const typename R::InputVarType& _var,
    std::optional<Error>* _err) noexcept {
  using CleanAltType = std::remove_cvref_t<AltType>;
  auto res = Parser<R, W, CleanAltType, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    _err->emplace(std::move(res).error());
    return std::nullopt;
  }
  return std::optional<CleanAltType>(std::in_place, std::move(*res));
}

template <class VariantType, class AltType>
RFL_ALWAYS_INLINE void assign_union_if_present(
    std::optional<VariantType>* _out, std::optional<AltType>&& _val) noexcept {
  if (_val) [[likely]] {
    _out->emplace(std::move(*_val));
  }
}

template <class R, class W, class VariantType, class ProcessorsType,
          class... AlternativeTypes>
class VariantReader {
 public:
  /**
   * @brief Reads a variant from the input.
   *
   * @param _r The reader to use.
   * @param _index The index of the alternative to read.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed variant or an error.
   */
  static Result<VariantType> read(
      const R& _r, const size_t _index,
      const typename R::InputVarType& _var) noexcept {
    if constexpr (sizeof...(AlternativeTypes) == 0) {
      static_cast<void>(_r);
      static_cast<void>(_index);
      static_cast<void>(_var);
      return error(make_union_index_out_of_bounds_error());
    } else {
      if (_index >= sizeof...(AlternativeTypes)) [[unlikely]] {
        return error(make_union_index_out_of_bounds_error());
      }
      return read_by_index(
          _r, _index, _var,
          std::make_index_sequence<sizeof...(AlternativeTypes)>());
    }
  }

 private:
  template <size_t... _is>
  static Result<VariantType> read_by_index(
      const R& _r, const size_t _index, const typename R::InputVarType& _var,
      std::index_sequence<_is...>) noexcept {
    std::optional<VariantType> val;
    std::optional<Error> err;
    static_cast<void>(
        ((_index == _is
              ? (assign_union_if_present(
                     &val,
                     read_union_alternative<R, W, AlternativeTypes,
                                            ProcessorsType>(_r, _var, &err)),
                 true)
              : false) ||
         ...));
    if (val) [[likely]] {
      return std::move(*val);
    }
    if (err) [[unlikely]] {
      return error(std::move(*err));
    }
    return error(make_union_index_out_of_bounds_error());
  }
};

}  // namespace rfl::parsing::schemaful

#endif
