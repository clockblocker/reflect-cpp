#ifndef RFL_PARSING_FIELDVARIANTREADER_HPP_
#define RFL_PARSING_FIELDVARIANTREADER_HPP_

#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/is_array.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/nth_element_t.hpp"
#include "Parser_base.hpp"
#include "cold_errors.hpp"
#include "variant_probe_state.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

template <class R, class W, class ProcessorsType, class... FieldTypes>
class FieldVariantReader {
 private:
  using InputVarType = typename R::InputVarType;
  using FieldVariantType = rfl::Variant<FieldTypes...>;
  using ResultType = Result<FieldVariantType>;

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
    if (*field_variant_) {
      *field_variant_ = probe_error(
          "Could not parse rfl::Variant: Expected the object to have "
          "exactly one field, but found more than one.");
      return;
    }
    try_matching_fields(
        _disc_value, _var,
        std::make_integer_sequence<int, sizeof...(FieldTypes)>());
    if (!*field_variant_) {
      if (variant_probe_suppress_errors()) [[unlikely]] {
        *field_variant_ = error(Error());
      } else {
        *field_variant_ =
            error(make_field_variant_unknown_field_error(_disc_value));
      }
    }
  }

 private:
  template <int... _is>
  void try_matching_fields(const std::string_view& _disc_value,
                           const InputVarType& _var,
                           std::integer_sequence<int, _is...>) const noexcept {
    (try_one<_is>(_disc_value, _var), ...);
  }

  template <int _i>
  void try_one(const std::string_view& _disc_value,
               const InputVarType& _var) const noexcept {
    using FieldType =
        std::remove_cvref_t<internal::nth_element_t<_i, FieldTypes...>>;
    using ValueType = std::remove_cvref_t<typename FieldType::Type>;
    constexpr auto key = FieldType::name_.string_view();
    if (key == _disc_value) {
      const auto to_variant = [](ValueType&& _val) {
        return rfl::Variant<FieldTypes...>(FieldType(std::move(_val)));
      };
      const auto embellish_error = [&](Error _e) {
        if (variant_probe_suppress_errors()) [[unlikely]] {
          return Error();
        }
        return make_field_variant_field_error(_disc_value, std::move(_e));
      };
      *field_variant_ = Parser<R, W, ValueType, ProcessorsType>::read(*r_, _var)
                            .transform(to_variant)
                            .transform_error(embellish_error);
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
