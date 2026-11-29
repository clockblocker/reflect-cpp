#ifndef RFL_PARSING_VIEWREADERWITHDEFAULT_HPP_
#define RFL_PARSING_VIEWREADERWITHDEFAULT_HPP_

#include <array>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Tuple.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/default_if_null_v.hpp"
#include "../internal/is_array.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/no_extra_fields_v.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "find_field_index.hpp"
#include "is_nullable.hpp"
#include "wrap_error.hpp"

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
    } else {
      *_t = Target(std::move(*_s));
    }
  } else if constexpr (internal::is_array_v<Source>) {
    static_assert(std::is_array_v<Target>, "Expected target to be a c-array.");
    for (size_t i = 0; i < _s->arr_.size(); ++i) {
      move_assign_field(&((*_t)[i]), &(_s->arr_[i]));
    }
  } else {
    for (size_t i = 0; i < _s->size(); ++i) {
      move_assign_field(&((*_t)[i]), &((*_s)[i]));
    }
  }
}

template <class FieldErrorsType>
RFL_COLD void record_default_field_error(const std::string_view _name,
                                         Error _err, FieldErrorsType* _errors) {
  _errors->emplace_back(wrap_field_error(_name, std::move(_err)));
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
  if constexpr (internal::default_if_null_v<ProcessorsType> &&
                !is_nullable_v<T>) {
    if (_r.is_empty(_var)) {
      return;
    }
  }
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

template <class R, class W, class OriginalType, class ProcessorsType>
inline void assign_default_view_field(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot,
    FieldErrors<ProcessorsType>* _errors) {
  assign_default_view_field_inline<R, W, OriginalType, ProcessorsType>(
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
class ViewReaderWithDefault {
 public:
  using InputVarType = typename R::InputVarType;
  using ViewType = _ViewType;

  static constexpr bool no_duplicate_keys =
      internal::no_duplicate_keys_v<ProcessorsType>;
  static_assert(!no_duplicate_keys ||
                    internal::reader_supports_no_duplicate_keys_v<R>,
                "rfl::NoDuplicateKeys is not supported by this reader.");

  static constexpr size_t size_ = ViewType::size();
  static constexpr bool has_aliases_ =
      internal::has_any_aliases<typename ViewType::Fields>();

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
    } else if constexpr (!has_aliases_ && size_ <= 4) {
      assign_to_matching_field_small(*r_, _name, _var, view_, errors_, &found_,
                                     std::make_integer_sequence<int, size_>());
    } else {
      assign_to_matching_field(*r_, _name, _var, view_, errors_, &found_,
                               next_idx_,
                               std::make_integer_sequence<int, size_>());
    }
  }

  /**
   * @brief Records a field-level error reported directly by the reader (for
   * example, a duplicate key).
   */
  void add_error(Error&& _err) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
    errors_->emplace_back(std::move(_err));
  }

  /**
   * @brief Returns the size of the view.
   *
   * @return The size of the view.
   */
  static constexpr size_t size() { return size_; }

 private:
  template <int... is>
  static RFL_ALWAYS_INLINE void assign_to_matching_field_small(
      const R& _r, const std::string_view _current_name,
      const InputVarType& _var, ViewType* _view,
      FieldErrors<ProcessorsType>* _errors, std::array<bool, size_>* _found,
      std::integer_sequence<int, is...>) {
    using Fields = typename ViewType::Fields;
    const bool matched =
        (((is != ViewType::pos_extra_fields() &&
           _current_name == tuple_element_t<is, Fields>::name())
              ? (!std::get<is>(*_found)
                     ? (std::get<is>(*_found) = true,
                        assign_default_view_field_inline<
                            R, W, typename tuple_element_t<is, Fields>::Type,
                            ProcessorsType>(
                            _r, _var, tuple_element_t<is, Fields>::name(),
                            rfl::get<is>(*_view), _errors),
                        true)
                     : false)
              : false) ||
         ...);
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
  static void assign_to_matching_field(
      const R& _r, const std::string_view _current_name,
      const InputVarType& _var, ViewType* _view,
      FieldErrors<ProcessorsType>* _errors, std::array<bool, size_>* _found,
      size_t& _next_idx, std::integer_sequence<int, is...>) {
    using Fields = typename ViewType::Fields;
    bool matched = false;
    if constexpr (size_ > 0) {
      int idx = -1;
      if constexpr (has_aliases_) {
        idx = FieldNameLookupWithAliases<Fields>::find_with_hint(_current_name,
                                                                 _next_idx);
      } else {
        idx = FieldNameLookup<typename ViewType::Names>::find_with_hint(
            _current_name, _next_idx);
      }
      if (idx >= 0 && idx != ViewType::pos_extra_fields()) {
        if (!(*_found)[static_cast<size_t>(idx)]) {
          (*_found)[static_cast<size_t>(idx)] = true;
          static_cast<void>(
              ((idx == is
                    ? (assign_default_view_field<
                           R, W, typename tuple_element_t<is, Fields>::Type,
                           ProcessorsType>(_r, _var,
                                           tuple_element_t<is, Fields>::name(),
                                           rfl::get<is>(*_view), _errors),
                       true)
                    : false) ||
               ...));
          matched = true;
        } else if constexpr (has_aliases_) {
          if (FieldNameLookupWithAliases<Fields>::field_has_alias_
                  [static_cast<size_t>(idx)]) {
            const auto primary = FieldNameLookupWithAliases<Fields>::decl_names_
                [static_cast<size_t>(idx)];
            std::string msg = "Field named '";
            msg += primary;
            msg += "' was specified more than once (conflicting key '";
            msg += _current_name;
            msg += "').";
            _errors->emplace_back(
                make_nested_error(std::string(_current_name), std::move(msg)));
            matched = true;
          }
        }
      }
    }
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
    std::stringstream stream;
    stream << "Value named '" << std::string(_current_name)
           << "' not used. Remove the rfl::NoExtraFields processor or add "
              "rfl::ExtraFields to avoid this error message.";
    _errors->emplace_back(make_nested_error(
        std::string(_current_name), stream.str(), ErrorKind::unknown_field));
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

  /// Sequential-key cursor hint for O(1) lookup when keys arrive in
  /// declaration order.
  mutable size_t next_idx_ = 0;
};

}  // namespace rfl::parsing

#endif
