#ifndef RFL_PARSING_VIEWREADERWITHSTRIPPEDFIELDNAMES_HPP_
#define RFL_PARSING_VIEWREADERWITHSTRIPPEDFIELDNAMES_HPP_

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../internal/cold.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "ViewReader.hpp"

namespace rfl::parsing {

RFL_COLD inline Error make_stripped_view_too_many_fields_error(
    const size_t _size) {
  return Error("Expected a maximum of " + std::to_string(_size) +
               " fields, but got at least one more.", ErrorKind::invalid_length);
}

template <class R, class W, class _ViewType, class ProcessorsType>
class ViewReaderWithStrippedFieldNames {
 public:
  using InputVarType = typename R::InputVarType;
  using ViewType = _ViewType;

  static constexpr size_t size_ = ViewType::size();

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
    if (static_cast<size_t>(i_) == size_) [[unlikely]] {
      return make_stripped_view_too_many_fields_error(size_);
    }
    if constexpr (size_ > 0) {
      (*found_)[static_cast<size_t>(i_)] = true;
      assign_by_index(
          *r_, i_, _var, view_, errors_, set_,
          std::make_integer_sequence<int, static_cast<int>(size_)>());
      ++i_;
    } else {
      static_cast<void>(_var);
    }
    return std::nullopt;
  }

  /**
   * @brief Returns the size of the view.
   *
   * @return The size of the view.
   */
  static constexpr size_t size() { return size_; }

 private:
  template <int... is>
  static void assign_by_index(const R& _r, const int _idx,
                              const InputVarType& _var, ViewType* _view,
                              FieldErrors<ProcessorsType>* _errors,
                              std::array<bool, size_>* _set,
                              std::integer_sequence<int, is...>) {
    using Fields = typename ViewType::Fields;
    if constexpr (size_ <= 4) {
      static_cast<void>(
          ((_idx == is
                ? (assign_uninitialized_view_field_inline<
                       R, W, typename tuple_element_t<is, Fields>::Type,
                       ProcessorsType>(_r, _var,
                                       tuple_element_t<is, Fields>::name(),
                                       rfl::get<is>(*_view), std::get<is>(*_set),
                                       _errors, size_),
                   true)
                : false) ||
           ...));
    } else {
      static_cast<void>(
          ((_idx == is
                ? (assign_uninitialized_view_field<
                       R, W, typename tuple_element_t<is, Fields>::Type,
                       ProcessorsType>(_r, _var,
                                       tuple_element_t<is, Fields>::name(),
                                       rfl::get<is>(*_view), std::get<is>(*_set),
                                       _errors, size_),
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
