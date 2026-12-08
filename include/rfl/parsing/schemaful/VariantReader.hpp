#ifndef RFL_PARSING_SCHEMAFUL_VARIANTREADER_HPP_
#define RFL_PARSING_SCHEMAFUL_VARIANTREADER_HPP_

#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

#include "../../NamedTuple.hpp"
#include "../../Result.hpp"
#include "../../Variant.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"
#include "../Parser_base.hpp"
#include "../cold_errors.hpp"
#include "../variant_alternative_helpers.hpp"

namespace rfl::parsing::schemaful {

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

/// Reads one schemaful union alternative wrapped in a single-field NamedTuple
/// and unwraps the inner `rfl::Field`. Parameterized only by
/// `(R, W, FieldType, ProcessorsType)`.
template <class R, class W, class FieldType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<FieldType>>
read_union_field_alternative(const R& _r, const typename R::InputVarType& _var,
                             std::optional<Error>* _err) noexcept {
  using CleanFieldType = std::remove_cvref_t<FieldType>;
  auto res =
      Parser<R, W, NamedTuple<CleanFieldType>, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    _err->emplace(std::move(res).error());
    return std::nullopt;
  }
  return std::optional<CleanFieldType>(
      std::in_place, std::move(std::move(*res).fields().template get<0>()));
}

template <class StdVariantType, std::size_t _i, class AltType>
RFL_ALWAYS_INLINE void emplace_union_std_variant_if_present(
    std::optional<StdVariantType>* _out,
    std::optional<AltType>&& _val) noexcept {
  if (_val) [[likely]] {
    _out->emplace(std::in_place_index<_i>, std::move(*_val));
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
      const R& _r, const std::size_t _index,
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
  template <std::size_t... _is>
  static Result<VariantType> read_by_index(
      const R& _r, const std::size_t _index,
      const typename R::InputVarType& _var,
      std::index_sequence<_is...>) noexcept {
    std::optional<Error> err;
    if constexpr (internal::variant::is_rfl_variant_v<VariantType>) {
      internal::variant::UninitializedVariant<VariantType> holder;
      unsigned char* const storage =
          internal::variant::Access::prepare(&holder.value);
      static_cast<void>(
          ((_index == _is
                ? (holder.constructed = internal::variant::Access::commit(
                       &holder.value, static_cast<int>(_is),
                       construct_variant_from_optional(
                           storage,
                           read_union_alternative<R, W, AlternativeTypes,
                                                  ProcessorsType>(_r, _var,
                                                                  &err))),
                   true)
                : false) ||
           ...));
      if (holder.constructed) [[likely]] {
        return std::move(holder.value);
      }
    } else {
      std::optional<VariantType> val;
      static_cast<void>(
          ((_index == _is
                ? (emplace_union_std_variant_if_present<VariantType, _is>(
                       &val,
                       read_union_alternative<R, W, AlternativeTypes,
                                              ProcessorsType>(_r, _var, &err)),
                   true)
                : false) ||
           ...));
      if (val) [[likely]] {
        return std::move(*val);
      }
    }
    if (err) [[unlikely]] {
      return error(std::move(*err));
    }
    return error(make_union_index_out_of_bounds_error());
  }
};

/// Single-pass schemaful union reader for `all_fields_v` variants
/// (`rfl::Variant<Field<...>...>` / `std::variant<Field<...>...>`) that
/// unwraps each `NamedTuple<FieldType>` alternative directly into
/// `VariantType` without an intermediate `rfl::Variant<NamedTuple<...>...>`.
template <class R, class W, class VariantType, class ProcessorsType,
          class... FieldTypes>
class FieldVariantReader {
 public:
  static Result<VariantType> read(
      const R& _r, const std::size_t _index,
      const typename R::InputVarType& _var) noexcept {
    if constexpr (sizeof...(FieldTypes) == 0) {
      static_cast<void>(_r);
      static_cast<void>(_index);
      static_cast<void>(_var);
      return error(make_union_index_out_of_bounds_error());
    } else {
      if (_index >= sizeof...(FieldTypes)) [[unlikely]] {
        return error(make_union_index_out_of_bounds_error());
      }
      return read_by_index(_r, _index, _var,
                           std::make_index_sequence<sizeof...(FieldTypes)>());
    }
  }

 private:
  template <std::size_t... _is>
  static Result<VariantType> read_by_index(
      const R& _r, const std::size_t _index,
      const typename R::InputVarType& _var,
      std::index_sequence<_is...>) noexcept {
    std::optional<Error> err;
    if constexpr (internal::variant::is_rfl_variant_v<VariantType>) {
      internal::variant::UninitializedVariant<VariantType> holder;
      unsigned char* const storage =
          internal::variant::Access::prepare(&holder.value);
      static_cast<void>(
          ((_index == _is
                ? (holder.constructed = internal::variant::Access::commit(
                       &holder.value, static_cast<int>(_is),
                       construct_variant_from_optional(
                           storage,
                           read_union_field_alternative<R, W, FieldTypes,
                                                        ProcessorsType>(
                               _r, _var, &err))),
                   true)
                : false) ||
           ...));
      if (holder.constructed) [[likely]] {
        return std::move(holder.value);
      }
    } else {
      std::optional<VariantType> val;
      static_cast<void>(
          ((_index == _is
                ? (emplace_union_std_variant_if_present<VariantType, _is>(
                       &val,
                       read_union_field_alternative<R, W, FieldTypes,
                                                    ProcessorsType>(_r, _var,
                                                                    &err)),
                   true)
                : false) ||
           ...));
      if (val) [[likely]] {
        return std::move(*val);
      }
    }
    if (err) [[unlikely]] {
      return error(std::move(*err));
    }
    return error(make_union_index_out_of_bounds_error());
  }
};

}  // namespace rfl::parsing::schemaful

#endif
