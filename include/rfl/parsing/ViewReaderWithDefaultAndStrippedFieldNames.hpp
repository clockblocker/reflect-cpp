#ifndef RFL_PARSING_VIEWREADERWITHDEFAULTANDSTRIPPEDFIELDNAMES_HPP_
#define RFL_PARSING_VIEWREADERWITHDEFAULTANDSTRIPPEDFIELDNAMES_HPP_

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "variant_probe_state.hpp"
#include "../Tuple.hpp"
#include "../internal/is_array.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "cold_errors.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

template <class R, class W, class _ViewType, class ProcessorsType>
class ViewReaderWithDefaultAndStrippedFieldNames {
 public:
  using InputVarType = typename R::InputVarType;
  using ViewType = _ViewType;

  static constexpr std::size_t size_ = ViewType::size();

  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _view The view to read into.
   * @param _errors The field error collector.
   */
  ViewReaderWithDefaultAndStrippedFieldNames(const R* _r, ViewType* _view,
                                             FieldErrors<ProcessorsType>* _errors)
      : i_(0), r_(_r), view_(_view), errors_(_errors) {}

  ~ViewReaderWithDefaultAndStrippedFieldNames() = default;

  /**
   * @brief Returns a boolean array indicating which fields were found.
   *
   * @return The boolean array.
   */
  std::array<bool, size_> found() const {
    std::array<bool, size_> f{};
    if constexpr (size_ > 0) {
      for (int j = 0; j < i_; ++j) {
        f[static_cast<std::size_t>(j)] = true;
      }
    }
    return f;
  }

  /**
   * @brief Reads a single variable from the input.
   *
   * @param _var The input variable to read from.
   * @return An optional error.
   */
  std::optional<Error> read(const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return std::nullopt;
    if (static_cast<std::size_t>(i_) == size_) {
      if (variant_probe_suppress_errors()) [[unlikely]] {
        return Error();
      }
      return make_default_stripped_view_too_many_fields_error(size_);
    }
    assign_to_field_i(_var, std::make_integer_sequence<int, size_>());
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
  template <int i>
  static void assign_if_field_is_field_i(const R& _r, const auto& _var,
                                         auto* _view, auto* _errors, int _i) {
    using FieldType = tuple_element_t<i, typename ViewType::Fields>;
    using OriginalType = typename FieldType::Type;
    using T =
        std::remove_cvref_t<std::remove_pointer_t<typename FieldType::Type>>;
    constexpr auto name = FieldType::name();
    if (_i == i) {
      auto res = Parser<R, W, T, ProcessorsType>::read(_r, _var);
      if (!res) {
        if (variant_probe_suppress_errors()) [[unlikely]] {
          _errors->mark_suppressed_failure();
        } else {
          _errors->emplace_back(wrap_field_error(name, std::move(res).error()));
        }
        return;
      }
      using Values = typename ViewType::Values;
      auto& slot = internal::tuple::element_at<OriginalType>(
          internal::tuple::StorageAccess<Values>::data(_view->values()),
          internal::tuple::StorageAccess<Values>::positions
              [static_cast<std::size_t>(i)]);
      if constexpr (std::is_pointer_v<OriginalType>) {
        move_to(slot, &(*res));
      } else {
        slot = std::move(*res);
      }
    }
  }

  template <int... is>
  void assign_to_field_i(const InputVarType& _var,
                         std::integer_sequence<int, is...>) const {
    using ReadField = void (*)(
        const ViewReaderWithDefaultAndStrippedFieldNames*, const InputVarType&);
    static constexpr std::array<ReadField, sizeof...(is)> readers{
        +[](const ViewReaderWithDefaultAndStrippedFieldNames* self,
            const InputVarType& var) {
          assign_if_field_is_field_i<is>(*self->r_, var, self->view_,
                                         self->errors_, is);
        }...};
    readers[i_](this, _var);
  }

  // TODO: Unnecessary code duplication.
  template <class Target, class Source>
  static void move_to(Target* _t, Source* _s) {
    if constexpr (!rfl::internal::is_array_v<Source> &&
                  !std::is_array_v<Target>) {
      if constexpr (std::is_const_v<Target>) {
        // The struct was default-constructed, so *_t is a live const object
        // and must not be assigned to. Re-create it in place instead. If the
        // constructor throws, we are inside a noexcept function, so it cannot
        // be destroyed twice.
        using NonConstTarget = std::remove_const_t<Target>;
        auto* const ptr = const_cast<NonConstTarget*>(_t);
        std::destroy_at(ptr);
        ::new (ptr) NonConstTarget(std::move(*_s));
      } else {
        *_t = Target(std::move(*_s));
      }
    } else if constexpr (rfl::internal::is_array_v<Source>) {
      static_assert(std::is_array_v<Target>,
                    "Expected target to be a c-array.");
      for (size_t i = 0; i < _s->arr_.size(); ++i) {
        move_to(&((*_t)[i]), &(_s->arr_[i]));
      }
    } else {
      for (size_t i = 0; i < _s->size(); ++i) {
        move_to(&((*_t)[i]), &((*_s)[i]));
      }
    }
  }

 private:
  /// Indicates the current field.
  mutable int i_;

  /// The underlying reader.
  const R* r_;

  /// The underlying view.
  ViewType* view_;

  /// Stores field errors according to the selected processor policy.
  FieldErrors<ProcessorsType>* errors_;
};

}  // namespace rfl::parsing

#endif
