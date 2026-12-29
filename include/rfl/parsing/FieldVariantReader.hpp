#ifndef RFL_PARSING_FIELDVARIANTREADER_HPP_
#define RFL_PARSING_FIELDVARIANTREADER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/is_array.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/nth_element_t.hpp"
#include "../wire.hpp"
#include "Parser_base.hpp"
#include "cold_errors.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

template <class R, class W, class ProcessorsType, class... FieldTypes>
class FieldVariantReader {
 private:
  using InputVarType = typename R::InputVarType;
  using FieldVariantType = rfl::Variant<FieldTypes...>;
  using ResultType = Result<FieldVariantType>;
  using ReadFn = ResultType (*)(const R&, std::string_view,
                                const InputVarType&) noexcept;
  static constexpr std::size_t kCount = sizeof...(FieldTypes);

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
   * @brief Reads a field from the input using the shared NameIndex and O(1)
   * indexed dispatch (no second linear fold).
   *
   * @param _disc_value The name of the field.
   * @param _var The input variable to read from.
   */
  void read(const std::string_view& _disc_value,
            const InputVarType& _var) const {
    if (*field_variant_) {
      *field_variant_ = error(
          "Could not parse rfl::Variant: Expected the object to have "
          "exactly one field, but found more than one.");
      return;
    }
    if constexpr (kCount > 0) {
      using Index = wire::detail::WireNamesIndex<
          kCount, 5U, std::remove_cvref_t<FieldTypes>::name_...>;
      const std::uint32_t idx = Index::find(_disc_value);
      if (idx != Index::kNotFound) {
        static constexpr auto kReaders = []() consteval {
          return []<std::size_t... _is>(
                     std::index_sequence<_is...>) consteval {
            return std::array<ReadFn, kCount>{&read_one<_is>...};
          }(std::make_index_sequence<kCount>{});
        }();
        *field_variant_ = kReaders[idx](*r_, _disc_value, _var);
        return;
      }
    }
    *field_variant_ = error(make_field_variant_unknown_field_error(_disc_value));
  }

 private:
  template <std::size_t _i>
  static ResultType read_one(const R& _r, const std::string_view _disc_value,
                             const InputVarType& _var) noexcept {
    using FieldType =
        std::remove_cvref_t<internal::nth_element_t<_i, FieldTypes...>>;
    using ValueType = std::remove_cvref_t<typename FieldType::Type>;
    const auto to_variant = [](ValueType&& _val) {
      return FieldVariantType(FieldType(std::move(_val)));
    };
    const auto embellish_error = [&](Error _e) {
      return make_field_variant_field_error(_disc_value, std::move(_e));
    };
    return guarded_parser_read<Parser<R, W, ValueType, ProcessorsType>>(_r,
                                                                        _var)
        .transform(to_variant)
        .transform_error(embellish_error);
  }

 private:
  /// The underlying reader.
  const R* r_;

  /// The underlying field variant.
  std::optional<Result<FieldVariantType>>* field_variant_;
};

}  // namespace rfl::parsing

#endif
