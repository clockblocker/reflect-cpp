#ifndef RFL_PARSING_VIEWREADERWITHDEFAULT_HPP_
#define RFL_PARSING_VIEWREADERWITHDEFAULT_HPP_

#include <array>
#include <cstddef>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/is_array.hpp"
#include "../internal/no_extra_fields_v.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "cold_errors.hpp"
#include "find_field_index.hpp"
#include "peel_transparent_wrappers.hpp"
#include "wrap_error.hpp"

namespace rfl {
template <class... FieldTypes>
class NamedTuple;
}  // namespace rfl

namespace rfl::parsing {

/// Move-assigns a parsed field value into an already-constructed struct field.
/// Free function parameterized only by (Target, Source)—never ViewType—so
/// instantiations do not carry the enclosing NamedTuple in mangled symbol
/// names or DWARF debug info.
template <class Target, class Source>
void move_assign_field(Target* _t, Source* _s) {
  if constexpr (!internal::is_array_v<Source> && !std::is_array_v<Target>) {
    if constexpr (std::is_const_v<Target>) {
      // The struct was default-constructed, so *_t is a live const object
      // and must not be assigned to. Re-create it in place instead. If the
      // constructor throws, we are inside a noexcept function, so it cannot
      // be destroyed twice.
      using NonConstTarget = std::remove_const_t<Target>;
      auto* const ptr = const_cast<NonConstTarget*>(_t);
      std::destroy_at(ptr);
      ::new (ptr) NonConstTarget(std::move(*_s));
    } else if constexpr (std::is_same_v<Target, Source>) {
      *_t = std::move(*_s);
    } else {
      *_t = Target(std::move(*_s));
    }
  } else if constexpr (internal::is_array_v<Source>) {
    static_assert(std::is_array_v<Target>, "Expected target to be a c-array.");
    for (std::size_t i = 0; i < _s->arr_.size(); ++i) {
      move_assign_field(&((*_t)[i]), &(_s->arr_[i]));
    }
  } else {
    for (std::size_t i = 0; i < _s->size(); ++i) {
      move_assign_field(&((*_t)[i]), &((*_s)[i]));
    }
  }
}

template <class FieldErrorsType>
RFL_COLD void record_default_field_error(const std::string_view _name,
                                         Error _err, FieldErrorsType* _errors) {
  _errors->emplace_back(wrap_field_error(_name, std::move(_err)));
}

/// Parses a single unwrapped core type and records any error into `_errors`.
/// Parameterized only by (R, W, CoreType, ProcessorsType) so distinct
/// Description/Deprecated/Rename/Short wrapper strings share one compiled read
/// instantiation.
template <class R, class W, class CoreType, class ProcessorsType>
auto read_default_view_field_core(const R& _r,
                                  const typename R::InputVarType& _var,
                                  const std::string_view _name,
                                  FieldErrors<ProcessorsType>* _errors) {
  auto res = Parser<R, W, CoreType, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    record_default_field_error(_name, std::move(res).error(), _errors);
  }
  return res;
}

template <class R, class W, class OriginalType, class ProcessorsType>
RFL_ALWAYS_INLINE void assign_default_view_field_inline(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot,
    FieldErrors<ProcessorsType>* _errors);

template <class R, class W, class OriginalType, class ProcessorsType>
  requires(!is_peeled_read_v<
           std::remove_cvref_t<std::remove_pointer_t<OriginalType>>, R>)
inline void assign_default_view_field(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot,
    FieldErrors<ProcessorsType>* _errors);

template <bool _inline_core, class R, class W, class OriginalType,
          class ProcessorsType>
RFL_PEEL_ALWAYS_INLINE void assign_default_peeled_view_field(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot,
    FieldErrors<ProcessorsType>* _errors) {
  using Pointee = std::remove_pointer_t<OriginalType>;
  using T = std::remove_cvref_t<Pointee>;
  using CoreType = peeled_read_type_t<T, R>;
  if constexpr (std::is_pointer_v<OriginalType> && !std::is_const_v<Pointee>) {
    auto* core_ptr = peel_read_mut_ptr<R>(*_slot);
    if constexpr (_inline_core) {
      assign_default_view_field_inline<R, W, CoreType*, ProcessorsType>(
          _r, _var, _name, core_ptr, _errors);
    } else {
      assign_default_view_field<R, W, CoreType*, ProcessorsType>(
          _r, _var, _name, core_ptr, _errors);
    }
  } else {
    auto res = read_default_view_field_core<R, W, CoreType, ProcessorsType>(
        _r, _var, _name, _errors);
    if (!res) [[unlikely]] {
      return;
    }
    auto wrapped = wrap_peeled_read<T, R>(std::move(*res));
    if constexpr (std::is_pointer_v<OriginalType>) {
      move_assign_field(_slot, &wrapped);
    } else {
      _slot = std::move(wrapped);
    }
  }
}

/// Reads one field into an already-constructed view slot. Free function
/// parameterized only by (R, W, OriginalType, ProcessorsType)—never the
/// enclosing ViewType—so instantiations do not repeat the full NamedTuple in
/// mangled symbol names or DWARF debug info.
template <class R, class W, class OriginalType, class ProcessorsType>
RFL_ALWAYS_INLINE void assign_default_view_field_inline(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot,
    FieldErrors<ProcessorsType>* _errors) {
  using T = std::remove_cvref_t<std::remove_pointer_t<OriginalType>>;
  if constexpr (is_peeled_read_v<T, R>) {
    assign_default_peeled_view_field<true, R, W, OriginalType, ProcessorsType>(
        _r, _var, _name, _slot, _errors);
  } else {
    auto res = Parser<R, W, T, ProcessorsType>::read(_r, _var);
    if (!res) [[unlikely]] {
      record_default_field_error(_name, std::move(res).error(), _errors);
      return;
    }
    if constexpr (std::is_pointer_v<OriginalType>) {
      move_assign_field(_slot, &(*res));
    } else {
      _slot = std::move(*res);
    }
  }
}

template <class R, class W, class OriginalType, class ProcessorsType>
  requires(!is_peeled_read_v<
           std::remove_cvref_t<std::remove_pointer_t<OriginalType>>, R>)
inline void assign_default_view_field(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot,
    FieldErrors<ProcessorsType>* _errors) {
  assign_default_view_field_inline<R, W, OriginalType, ProcessorsType>(
      _r, _var, _name, _slot, _errors);
}

template <class R, class W, class OriginalType, class ProcessorsType>
  requires(is_peeled_read_v<
           std::remove_cvref_t<std::remove_pointer_t<OriginalType>>, R>)
RFL_PEEL_ALWAYS_INLINE void assign_default_view_field(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot,
    FieldErrors<ProcessorsType>* _errors) {
  assign_default_peeled_view_field<false, R, W, OriginalType, ProcessorsType>(
      _r, _var, _name, _slot, _errors);
}

/// Reads one extra field into an already-constructed ExtraFields slot.
template <class R, class W, class ExtraFieldsType, class ProcessorsType>
void assign_extra_default_field(
    const R& _r, const std::string_view _current_name,
    const typename R::InputVarType& _var, ExtraFieldsType* _extra_fields,
    FieldErrors<ProcessorsType>* _errors) {
  using T = std::remove_cvref_t<
      std::remove_pointer_t<typename ExtraFieldsType::Type>>;
  auto res = Parser<R, W, T, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    _errors->emplace_back(
        wrap_field_error(_current_name, std::move(res).error()));
    return;
  }
  _extra_fields->emplace(std::string(_current_name), std::move(*res));
}

template <class R, class W, class _ViewType, class ProcessorsType>
class ViewReaderWithDefault;

template <class R, class W, class... FieldTypes, class ProcessorsType>
class ViewReaderWithDefault<R, W, NamedTuple<FieldTypes...>, ProcessorsType>
    : private FieldLookupCursor<(sizeof...(FieldTypes) > 4)> {
 public:
  using InputVarType = typename R::InputVarType;
  using ViewType = NamedTuple<FieldTypes...>;

  static constexpr std::size_t size_ = sizeof...(FieldTypes);

  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _view The view to read into.
   * @param _errors The field error collector.
   */
  ViewReaderWithDefault(const R* _r, ViewType* _view,
                        FieldErrors<ProcessorsType>* _errors)
      : r_(_r), view_(_view), errors_(_errors) {}

  ViewReaderWithDefault(const ViewReaderWithDefault&) = delete;
  ViewReaderWithDefault& operator=(const ViewReaderWithDefault&) = delete;

  ~ViewReaderWithDefault() = default;

  /**
   * @brief Returns a boolean array indicating which fields were found.
   *
   * @return The boolean array.
   */
  const std::array<bool, size_>& found() const { return found_; }

  /**
   * @brief Reads a single field into the view.
   *
   * @param _name The name of the field.
   * @param _var The input variable to read from.
   */
  RFL_ALWAYS_INLINE void read(const std::string_view& _name,
                              const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
    if constexpr (size_ == 0) {
      static_cast<void>(_var);
      if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
        handle_no_extra_fields_error(_name, errors_);
      } else {
        static_cast<void>(_name);
      }
    } else if constexpr (size_ <= 4) {
      assign_to_matching_field_small(*r_, _name, _var, view_, errors_, &found_,
                                     std::make_integer_sequence<int, size_>());
    } else {
      if (const int idx = FieldNameLookup<
              typename ViewType::Names,
              ViewType::pos_extra_fields()>::find_with_hint(_name,
                                                            this->next_idx_);
          idx >= 0) [[likely]] {
        if (!found_[static_cast<std::size_t>(idx)]) [[likely]] {
          found_[static_cast<std::size_t>(idx)] = true;
          assign_by_index_wide(idx, _var,
                               std::make_integer_sequence<int, size_>());
          return;
        }
      }
      if constexpr (ViewType::pos_extra_fields() != -1) {
        handle_extra_field(*r_, _name, _var, view_, errors_);
      } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
        handle_no_extra_fields_error(_name, errors_);
      }
    }
  }

  /**
   * @brief Returns the size of the view.
   *
   * @return The size of the view.
   */
  static constexpr std::size_t size() { return size_; }

 private:
  template <int... is>
  static RFL_ALWAYS_INLINE void assign_to_matching_field_small(
      const R& _r, const std::string_view _current_name,
      const InputVarType& _var, ViewType* _view,
      FieldErrors<ProcessorsType>* _errors, std::array<bool, size_>* _found,
      std::integer_sequence<int, is...>) {
    using Values = typename ViewType::Values;
    auto* const data =
        internal::tuple::StorageAccess<Values>::data(_view->values());
    constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
    // Short-circuit as soon as a field name matches even when it was already
    // seen: the first occurrence wins for the struct field while leaving
    // `matched == false` so duplicate keys follow the same policy as `size_ > 4`
    // (routed to ExtraFields, rejected under NoExtraFields, or ignored).
    bool matched = false;
    static_cast<void>(
        (((is != ViewType::pos_extra_fields() &&
           _current_name == std::remove_cvref_t<FieldTypes>::name())
              ? ((!(*_found)[static_cast<std::size_t>(is)]
                      ? ((*_found)[static_cast<std::size_t>(is)] = true,
                         assign_default_view_field_inline<
                             R, W,
                             typename std::remove_cvref_t<FieldTypes>::Type,
                             ProcessorsType>(
                             _r, _var, std::remove_cvref_t<FieldTypes>::name(),
                             internal::tuple::element_at<
                                 typename std::remove_cvref_t<FieldTypes>::Type>(
                                 data, pos[static_cast<std::size_t>(is)]),
                             _errors),
                         matched = true)
                      : false),
                 true)
              : false) ||
         ...));
    if constexpr (ViewType::pos_extra_fields() != -1) {
      if (!matched) {
        handle_extra_field(_r, _current_name, _var, _view, _errors);
      }
    } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
      if (!matched) {
        handle_no_extra_fields_error(_current_name, _errors);
      }
    } else {
      static_cast<void>(matched);
    }
  }

  template <int... is>
  inline void assign_by_index_wide(const int _idx, const InputVarType& _var,
                                   std::integer_sequence<int, is...>) const {
    using Values = typename ViewType::Values;
    const auto uidx = static_cast<std::size_t>(_idx);
    const auto field_name =
        FieldNameLookup<typename ViewType::Names,
                        ViewType::pos_extra_fields()>::names_data()[uidx];
    auto* const data =
        internal::tuple::StorageAccess<Values>::data(view_->values());
    constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
    const auto field_offset = pos[uidx];
    static_cast<void>(
        (((is != ViewType::pos_extra_fields() && _idx == is)
              ? (assign_default_view_field<
                     R, W, typename std::remove_cvref_t<FieldTypes>::Type,
                     ProcessorsType>(
                     *r_, _var, field_name,
                     internal::tuple::element_at<
                         typename std::remove_cvref_t<FieldTypes>::Type>(
                         data, field_offset),
                     errors_),
                 true)
              : false) ||
         ...));
  }

  static void handle_extra_field(const R& _r,
                                 const std::string_view _current_name,
                                 const InputVarType& _var, ViewType* _view,
                                 FieldErrors<ProcessorsType>* _errors) {
    constexpr int pos = ViewType::pos_extra_fields();
    auto* extra_fields = _view->template get<pos>();
    using ExtraFieldsType =
        std::remove_cvref_t<std::remove_pointer_t<decltype(extra_fields)>>;
    assign_extra_default_field<R, W, ExtraFieldsType, ProcessorsType>(
        _r, _current_name, _var, extra_fields, _errors);
  }

  static RFL_COLD void handle_no_extra_fields_error(
      const std::string_view _current_name,
      FieldErrors<ProcessorsType>* _errors) {
    _errors->emplace_back(
        make_unused_field_with_default_error(_current_name));
  }

 private:
  /// The underlying reader.
  const R* r_;

  /// The underlying view.
  ViewType* view_;

  /// Indicates that a certain field has been found.
  mutable std::array<bool, size_> found_{};

  /// Stores field errors according to the selected processor policy.
  FieldErrors<ProcessorsType>* errors_;
};

}  // namespace rfl::parsing

#endif
