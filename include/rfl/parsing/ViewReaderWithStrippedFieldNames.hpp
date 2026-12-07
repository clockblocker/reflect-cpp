#ifndef RFL_PARSING_VIEWREADERWITHSTRIPPEDFIELDNAMES_HPP_
#define RFL_PARSING_VIEWREADERWITHSTRIPPEDFIELDNAMES_HPP_

#include <array>
#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "FieldErrors.hpp"
#include "ViewReader.hpp"
#include "cold_errors.hpp"

namespace rfl {
template <class... FieldTypes>
class NamedTuple;
}  // namespace rfl

namespace rfl::parsing {

template <class R, class W, class _ViewType, class ProcessorsType>
class ViewReaderWithStrippedFieldNames;

template <class R, class W, class... FieldTypes, class ProcessorsType>
class ViewReaderWithStrippedFieldNames<R, W, NamedTuple<FieldTypes...>,
                                       ProcessorsType> {
 public:
  using InputVarType = typename R::InputVarType;
  using ViewType = NamedTuple<FieldTypes...>;

  static constexpr std::size_t size_ = sizeof...(FieldTypes);

  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _view The view to read into.
   * @param _found A boolean array indicating which fields have been found.
   * @param _set A boolean array indicating which fields have been successfully
   * set.
   * @param _errors The field error collector.
   */
  ViewReaderWithStrippedFieldNames(const R* _r, ViewType* _view,
                                   std::array<bool, size_>* _found,
                                   std::array<bool, size_>* _set,
                                   FieldErrors<ProcessorsType>* _errors)
      : i_(0),
        r_(_r),
        view_(_view),
        found_(_found),
        set_(_set),
        errors_(_errors) {}

  ~ViewReaderWithStrippedFieldNames() = default;

  /**
   * @brief Reads a single variable from the input.
   *
   * @param _var The input variable to read from.
   * @return An optional error.
   */
  std::optional<Error> read(const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) {
      return std::nullopt;
    }
    if (static_cast<std::size_t>(i_) == size_) {
      return make_stripped_view_too_many_fields_error(size_);
    }
    if constexpr (size_ > 0) {
      assign_to_field_i(*r_, i_, _var, view_, errors_, found_, set_,
                        std::make_integer_sequence<int, size_>());
    }
    ++i_;
    return std::nullopt;
  }

  /**
   * @brief Returns the size of the view.
   *
   * @return The size of the view.
   */
  static constexpr std::size_t size() { return size_; }

 private:
  template <int... is>
  static void assign_to_field_i(const R& _r, const int _idx,
                                const InputVarType& _var, ViewType* _view,
                                FieldErrors<ProcessorsType>* _errors,
                                std::array<bool, size_>* _found,
                                std::array<bool, size_>* _set,
                                std::integer_sequence<int, is...>) {
    using Values = typename ViewType::Values;
    auto* const data =
        internal::tuple::StorageAccess<Values>::data(_view->values());
    constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
    if constexpr (size_ <= 4) {
      static_cast<void>(
          ((_idx == is
                ? ((*_found)[static_cast<std::size_t>(is)] = true,
                   assign_uninitialized_view_field_inline<
                       R, W, typename std::remove_cvref_t<FieldTypes>::Type,
                       ProcessorsType>(
                       _r, _var, std::remove_cvref_t<FieldTypes>::name(),
                       internal::tuple::element_at<
                           typename std::remove_cvref_t<FieldTypes>::Type>(
                           data, pos[static_cast<std::size_t>(is)]),
                       (*_set)[static_cast<std::size_t>(is)], _errors, size_),
                   true)
                : false) ||
           ...));
    } else {
      static_cast<void>(
          ((_idx == is
                ? ((*_found)[static_cast<std::size_t>(is)] = true,
                   assign_uninitialized_view_field<
                       R, W, typename std::remove_cvref_t<FieldTypes>::Type,
                       ProcessorsType>(
                       _r, _var, std::remove_cvref_t<FieldTypes>::name(),
                       internal::tuple::element_at<
                           typename std::remove_cvref_t<FieldTypes>::Type>(
                           data, pos[static_cast<std::size_t>(is)]),
                       (*_set)[static_cast<std::size_t>(is)], _errors, size_),
                   true)
                : false) ||
           ...));
    }
  }

 private:
  /// Indicates the current field.
  mutable int i_;

  /// The underlying reader.
  const R* r_;

  /// The underlying view.
  ViewType* view_;

  /// Indicates that a certain field has been found.
  std::array<bool, size_>* found_;

  /// Indicates that a certain field has been successfully set - necessary,
  /// because we have to trigger the destructors manually.
  std::array<bool, size_>* set_;

  /// Stores field errors according to the selected processor policy.
  FieldErrors<ProcessorsType>* errors_;
};

}  // namespace rfl::parsing

#endif
