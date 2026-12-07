#ifndef RFL_PARSING_FIELDVARIANTREADER_HPP_
#define RFL_PARSING_FIELDVARIANTREADER_HPP_

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "../Literal.hpp"
#include "../Result.hpp"
#include "variant_probe_state.hpp"
#include "../Variant.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/no_duplicate_field_names.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "cold_errors.hpp"
#include "find_field_index.hpp"
#include "variant_alternative_helpers.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

/// Reads one field-variant alternative. Parameterized only by
/// `(R, W, FieldType, ProcessorsType)` — never the enclosing `FieldTypes...`
/// pack — so mangled symbols and debug info stay O(1) per alternative.
template <class R, class W, class FieldType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<FieldType>>
read_field_variant_alternative(const R& _r,
                               const typename R::InputVarType& _var,
                               const std::string_view _disc_value,
                               std::optional<Error>* _err) noexcept {
  using CleanFieldType = std::remove_cvref_t<FieldType>;
  using ValueType = std::remove_cvref_t<typename CleanFieldType::Type>;
  auto res = Parser<R, W, ValueType, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    if (variant_probe_suppress_errors()) [[unlikely]] {
      _err->emplace();
    } else {
      _err->emplace(
          make_field_variant_field_error(_disc_value, std::move(res).error()));
    }
    return std::nullopt;
  }
  return std::optional<CleanFieldType>(std::in_place, std::move(*res));
}

/// Reads one `AddTagsToVariants` / `AddNamespacedTagsToVariants` alternative
/// directly into its unwrapped value type without an intermediate `rfl::Field`.
/// Parameterized only by `(R, W, AltType, ProcessorsType)`.
template <class R, class W, class AltType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<AltType>>
read_tagged_variant_alternative(const R& _r,
                                const typename R::InputVarType& _var,
                                const std::string_view _disc_value,
                                std::optional<Error>* _err) noexcept {
  using CleanAltType = std::remove_cvref_t<AltType>;
  auto res = Parser<R, W, CleanAltType, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    if (variant_probe_suppress_errors()) [[unlikely]] {
      _err->emplace();
    } else {
      _err->emplace(
          make_field_variant_field_error(_disc_value, std::move(res).error()));
    }
    return std::nullopt;
  }
  return std::optional<CleanAltType>(std::in_place, std::move(*res));
}

template <class StdVariantType, std::size_t _i, class AltType>
RFL_ALWAYS_INLINE void emplace_result_std_variant_if_present(
    std::optional<Result<StdVariantType>>* _out,
    std::optional<AltType>&& _alt) noexcept {
  if (_alt) [[likely]] {
    _out->emplace(StdVariantType(std::in_place_index<_i>, std::move(*_alt)));
  }
}

template <class R, class W, class ProcessorsType, class... FieldTypes>
class FieldVariantReader {
 private:
  using InputVarType = typename R::InputVarType;
  using FieldVariantType = rfl::Variant<FieldTypes...>;
  using ResultType = Result<FieldVariantType>;
  using NameLookup =
      FieldNameLookup<Literal<std::remove_cvref_t<FieldTypes>::name_...>>;

 public:
  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _field_variant The field variant to write to.
   */
  FieldVariantReader(const R* _r,
                     std::optional<Result<FieldVariantType>>* _field_variant)
      : r_(_r), field_variant_(_field_variant) {}

  ~FieldVariantReader() = default;

  /**
   * @brief Reads a field from the input.
   *
   * @param _disc_value The name of the field.
   * @param _var The input variable to read from.
   */
  void read(const std::string_view& _disc_value,
            const InputVarType& _var) const noexcept {
    if (*field_variant_) [[unlikely]] {
      *field_variant_ = error(
          "Could not parse rfl::Variant: Expected the object to have "
          "exactly one field, but found more than one.");
      return;
    }
    const int idx = NameLookup::find_direct(_disc_value);
    if (idx < 0) [[unlikely]] {
      if (variant_probe_suppress_errors()) [[unlikely]] {
        *field_variant_ = error(Error());
      } else {
        *field_variant_ =
            error(make_field_variant_unknown_field_error(_disc_value));
      }
      return;
    }
    read_by_index(idx, _disc_value, _var,
                  std::make_integer_sequence<
                      int, static_cast<int>(sizeof...(FieldTypes))>());
  }

 private:
  template <int... _is>
  void read_by_index(const int _idx, const std::string_view _disc_value,
                     const InputVarType& _var,
                     std::integer_sequence<int, _is...>) const noexcept {
    internal::variant::UninitializedVariant<FieldVariantType> holder;
    unsigned char* const storage =
        internal::variant::Access::prepare(&holder.value);
    std::optional<Error> err;
    static_cast<void>(
        ((_idx == _is
              ? (holder.constructed = internal::variant::Access::commit(
                     &holder.value, _is,
                     construct_variant_from_optional(
                         storage,
                         read_field_variant_alternative<
                             R, W, std::remove_cvref_t<FieldTypes>,
                             ProcessorsType>(*r_, _var, _disc_value, &err))),
                 true)
              : false) ||
         ...));
    if (holder.constructed) [[likely]] {
      field_variant_->emplace(std::move(holder.value));
    } else if (err) [[unlikely]] {
      field_variant_->emplace(error(std::move(*err)));
    }
  }

 private:
  /// The underlying reader.
  const R* r_;

  /// The underlying field variant.
  std::optional<Result<FieldVariantType>>* field_variant_;
};

/// Direct externally tagged reader into `std::variant<FieldTypes...>` without
/// an intermediate `rfl::Variant<FieldTypes...>` round-trip.
template <class R, class W, class ProcessorsType, class... FieldTypes>
class StdFieldVariantReader {
 private:
  using InputVarType = typename R::InputVarType;
  using VariantType = std::variant<FieldTypes...>;
  using NameLookup =
      FieldNameLookup<Literal<std::remove_cvref_t<FieldTypes>::name_...>>;

 public:
  StdFieldVariantReader(const R* _r,
                        std::optional<Result<VariantType>>* _variant)
      : r_(_r), variant_(_variant) {}

  ~StdFieldVariantReader() = default;

  void read(const std::string_view& _disc_value,
            const InputVarType& _var) const noexcept {
    if (*variant_) [[unlikely]] {
      *variant_ = error(
          "Could not parse rfl::Variant: Expected the object to have "
          "exactly one field, but found more than one.");
      return;
    }
    const int idx = NameLookup::find_direct(_disc_value);
    if (idx < 0) [[unlikely]] {
      if (variant_probe_suppress_errors()) [[unlikely]] {
        *variant_ = error(Error());
      } else {
        *variant_ = error(make_field_variant_unknown_field_error(_disc_value));
      }
      return;
    }
    read_by_index(idx, _disc_value, _var,
                  std::make_integer_sequence<
                      int, static_cast<int>(sizeof...(FieldTypes))>());
  }

 private:
  template <int... _is>
  void read_by_index(const int _idx, const std::string_view _disc_value,
                     const InputVarType& _var,
                     std::integer_sequence<int, _is...>) const noexcept {
    std::optional<Error> err;
    static_cast<void>(
        ((_idx == _is
              ? (emplace_result_std_variant_if_present<
                     VariantType, static_cast<std::size_t>(_is)>(
                     variant_,
                     read_field_variant_alternative<
                         R, W, std::remove_cvref_t<FieldTypes>, ProcessorsType>(
                         *r_, _var, _disc_value, &err)),
                 true)
              : false) ||
         ...));
    if (err) [[unlikely]] {
      variant_->emplace(error(std::move(*err)));
    }
  }

 private:
  const R* r_;
  std::optional<Result<VariantType>>* variant_;
};

/// Direct single-pass reader for `AddTagsToVariants` /
/// `AddNamespacedTagsToVariants` into `TargetVariantType` (`rfl::Variant` or
/// `std::variant`) without instantiating an intermediate
/// `rfl::Variant<VariantAlternativeWrapper<...>...>`.
template <class R, class W, class TargetVariantType, class ProcessorsType,
          bool _remove_namespaces, class... AlternativeTypes>
class TaggedVariantReader {
 private:
  using InputVarType = typename R::InputVarType;
  using NameLookup = FieldNameLookup<
      Literal<vaw::GetName<vaw::tag_t<AlternativeTypes,
                                      _remove_namespaces>>::name_...>>;

 public:
  TaggedVariantReader(const R* _r,
                      std::optional<Result<TargetVariantType>>* _variant)
      : r_(_r), variant_(_variant) {}

  ~TaggedVariantReader() = default;

  void read(const std::string_view& _disc_value,
            const InputVarType& _var) const noexcept {
    if (*variant_) [[unlikely]] {
      *variant_ = error(
          "Could not parse rfl::Variant: Expected the object to have "
          "exactly one field, but found more than one.");
      return;
    }
    const int idx = NameLookup::find_direct(_disc_value);
    if (idx < 0) [[unlikely]] {
      if (variant_probe_suppress_errors()) [[unlikely]] {
        *variant_ = error(Error());
      } else {
        *variant_ = error(make_field_variant_unknown_field_error(_disc_value));
      }
      return;
    }
    read_by_index(idx, _disc_value, _var,
                  std::make_integer_sequence<
                      int, static_cast<int>(sizeof...(AlternativeTypes))>());
  }

 private:
  template <int... _is>
  void read_by_index(const int _idx, const std::string_view _disc_value,
                     const InputVarType& _var,
                     std::integer_sequence<int, _is...>) const noexcept {
    std::optional<Error> err;
    if constexpr (internal::variant::is_rfl_variant_v<TargetVariantType>) {
      internal::variant::UninitializedVariant<TargetVariantType> holder;
      unsigned char* const storage =
          internal::variant::Access::prepare(&holder.value);
      static_cast<void>(
          ((_idx == _is
                ? (holder.constructed = internal::variant::Access::commit(
                       &holder.value, _is,
                       construct_variant_from_optional(
                           storage,
                           read_tagged_variant_alternative<
                               R, W, std::remove_cvref_t<AlternativeTypes>,
                               ProcessorsType>(*r_, _var, _disc_value, &err))),
                   true)
                : false) ||
           ...));
      if (holder.constructed) [[likely]] {
        variant_->emplace(std::move(holder.value));
      } else if (err) [[unlikely]] {
        variant_->emplace(error(std::move(*err)));
      }
    } else {
      static_cast<void>(
          ((_idx == _is
                ? (emplace_result_std_variant_if_present<
                       TargetVariantType, static_cast<std::size_t>(_is)>(
                       variant_,
                       read_tagged_variant_alternative<
                           R, W, std::remove_cvref_t<AlternativeTypes>,
                           ProcessorsType>(*r_, _var, _disc_value, &err)),
                   true)
                : false) ||
           ...));
      if (err) [[unlikely]] {
        variant_->emplace(error(std::move(*err)));
      }
    }
  }

 private:
  const R* r_;
  std::optional<Result<TargetVariantType>>* variant_;
};

template <class R, class W, class TargetVariantType, class ProcessorsType,
          bool _remove_namespaces, class... AlternativeTypes>
inline Result<TargetVariantType> read_tagged_variant(
    const R& _r, const typename R::InputVarType& _var) noexcept {
  static_assert(
      internal::has_no_duplicate_names<sizeof...(AlternativeTypes)>(
          std::array<std::string_view, sizeof...(AlternativeTypes)>{
              {vaw::GetName<vaw::tag_t<AlternativeTypes,
                                       _remove_namespaces>>::name_
                   .string_view()...}}),
      "Externally tagged variants cannot have duplicate field names.");
  auto obj = _r.to_object(_var);
  if (!obj) [[unlikely]] {
    return error(std::move(obj).error());
  }
  std::optional<Result<TargetVariantType>> variant;
  const auto reader =
      TaggedVariantReader<R, W, TargetVariantType, ProcessorsType,
                          _remove_namespaces, AlternativeTypes...>(&_r,
                                                                   &variant);
  auto err = _r.read_object(reader, *obj);
  if (err) [[unlikely]] {
    return error(std::move(*err));
  }
  if (!variant) [[unlikely]] {
    return error(
        "Could not parse: Expected the object to have "
        "exactly one field, but found none.");
  }
  return std::move(*variant);
}

template <class R, class W, class ProcessorsType, class... FieldTypes>
inline Result<std::variant<FieldTypes...>> read_std_field_variant(
    const R& _r, const typename R::InputVarType& _var) noexcept {
  static_assert(
      internal::has_no_duplicate_names<sizeof...(FieldTypes)>(
          std::array<std::string_view, sizeof...(FieldTypes)>{
              {std::remove_cvref_t<FieldTypes>::name_.string_view()...}}),
      "Externally tagged variants cannot have duplicate field names.");
  auto obj = _r.to_object(_var);
  if (!obj) [[unlikely]] {
    return error(std::move(obj).error());
  }
  std::optional<Result<std::variant<FieldTypes...>>> variant;
  const auto reader =
      StdFieldVariantReader<R, W, ProcessorsType, FieldTypes...>(&_r, &variant);
  auto err = _r.read_object(reader, *obj);
  if (err) [[unlikely]] {
    return error(std::move(*err));
  }
  if (!variant) [[unlikely]] {
    return error(
        "Could not parse: Expected the object to have "
        "exactly one field, but found none.");
  }
  return std::move(*variant);
}

}  // namespace rfl::parsing

#endif
