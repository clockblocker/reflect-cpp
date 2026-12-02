#ifndef RFL_PARSING_FIELDVARIANTREADER_HPP_
#define RFL_PARSING_FIELDVARIANTREADER_HPP_

#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Literal.hpp"
#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "Parser_base.hpp"
#include "find_field_index.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

RFL_COLD inline Error make_field_variant_unknown_field_error(
    const std::string_view _disc_value) {
  std::string msg;
  msg.reserve(64 + _disc_value.size());
  msg.append("Could not parse rfl::Variant, could not match field named '");
  msg.append(_disc_value);
  msg.append("'.");
  return Error(std::move(msg), ErrorKind::invalid_value);
}

RFL_COLD inline Error make_field_variant_field_error(
    const std::string_view _disc_value, Error _e) {
  std::string prefix;
  prefix.reserve(46 + _disc_value.size());
  prefix.append("Could not parse rfl::Variant with field '");
  prefix.append(_disc_value);
  prefix.append("': ");
  return wrap_error(prefix, std::string(_disc_value), std::move(_e));
}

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
    _err->emplace(
        make_field_variant_field_error(_disc_value, std::move(res).error()));
    return std::nullopt;
  }
  return std::optional<CleanFieldType>(std::in_place, std::move(*res));
}

template <class VariantType, class FieldType>
RFL_ALWAYS_INLINE void assign_field_variant_if_present(
    std::optional<Result<VariantType>>* _out,
    std::optional<FieldType>&& _field) noexcept {
  if (_field) [[likely]] {
    _out->emplace(VariantType(std::move(*_field)));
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
  static constexpr bool no_duplicate_keys =
      internal::no_duplicate_keys_v<ProcessorsType>;
  static_assert(!no_duplicate_keys ||
                    internal::reader_supports_no_duplicate_keys_v<R>,
                "rfl::NoDuplicateKeys is not supported by this reader.");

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
          "exactly one field, but found more than one.",
          ErrorKind::invalid_value);
      return;
    }
    const int idx = NameLookup::find_direct(_disc_value);
    if (idx < 0) [[unlikely]] {
      *field_variant_ =
          error(make_field_variant_unknown_field_error(_disc_value));
      return;
    }
    read_by_index(idx, _disc_value, _var,
                  std::make_integer_sequence<int, sizeof...(FieldTypes)>());
  }

 private:
  template <int... _is>
  void read_by_index(const int _idx, const std::string_view _disc_value,
                     const InputVarType& _var,
                     std::integer_sequence<int, _is...>) const noexcept {
    std::optional<Error> err;
    static_cast<void>(
        ((_idx == _is
              ? (assign_field_variant_if_present<FieldVariantType>(
                     field_variant_,
                     read_field_variant_alternative<
                         R, W, std::remove_cvref_t<FieldTypes>, ProcessorsType>(
                         *r_, _var, _disc_value, &err)),
                 true)
              : false) ||
         ...));
    if (err) [[unlikely]] {
      field_variant_->emplace(error(std::move(*err)));
    }
  }

 private:
  /// The underlying reader.
  const R* r_;

  /// The underlying field variant.
  std::optional<Result<FieldVariantType>>* field_variant_;
};

}  // namespace rfl::parsing

#endif
