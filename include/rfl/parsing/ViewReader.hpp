#ifndef RFL_PARSING_VIEWREADER_HPP_
#define RFL_PARSING_VIEWREADER_HPP_

#include <array>
#include <cstddef>
#include <new>
#include <optional>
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
#include "schemaful/IsSchemafulReader.hpp"
#include "wrap_error.hpp"

namespace rfl {
template <class... FieldTypes>
class NamedTuple;
}  // namespace rfl

namespace rfl::parsing {

/// Placement-moves a parsed field value into uninitialized struct storage.
/// Free function parameterized only by (Target, Source)—never ViewType—so
/// instantiations do not carry the enclosing NamedTuple in mangled symbol
/// names or DWARF debug info.
template <class Target, class Source>
void placement_move_field(Target* _t, Source* _s) {
  if constexpr (std::is_const_v<Target>) {
    placement_move_field(const_cast<std::remove_const_t<Target>*>(_t), _s);
  } else if constexpr (!internal::is_array_v<Source> &&
                       !std::is_array_v<Target>) {
    ::new (_t) Target(std::move(*_s));
  } else if constexpr (internal::is_array_v<Source>) {
    static_assert(std::is_array_v<Target>, "Expected target to be a c-array.");
    for (std::size_t i = 0; i < _s->arr_.size(); ++i) {
      placement_move_field(&((*_t)[i]), &(_s->arr_[i]));
    }
  } else {
    for (std::size_t i = 0; i < _s->size(); ++i) {
      placement_move_field(&((*_t)[i]), &((*_s)[i]));
    }
  }
}

template <class FieldErrorsType>
RFL_COLD void record_uninitialized_field_error(
    const std::string_view _name, Error _err, FieldErrorsType* _errors,
    const std::size_t _reserve_errors) {
  // Reserve lazily to avoid error-vector reallocations while keeping
  // successful reads allocation-free.
  _errors->reserve(_reserve_errors);
  _errors->emplace_back(wrap_field_error(_name, std::move(_err)));
}

/// Parses a single unwrapped core type and records any error into `_errors`.
/// Parameterized only by (R, W, CoreType, ProcessorsType) so distinct
/// Description/Deprecated/Rename/Short wrapper strings share one compiled read
/// instantiation.
template <class R, class W, class CoreType, class ProcessorsType>
auto read_uninitialized_view_field_core(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, FieldErrors<ProcessorsType>* _errors,
    const std::size_t _reserve_errors) {
  auto res = Parser<R, W, CoreType, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    record_uninitialized_field_error(_name, std::move(res).error(), _errors,
                                     _reserve_errors);
  }
  return res;
}

/// Reads one field into an uninitialized view slot. Free function parameterized
/// only by (R, W, OriginalType, ProcessorsType)—never the enclosing ViewType—so
/// instantiations do not repeat the full NamedTuple in mangled symbol names or
/// DWARF debug info.
template <class R, class W, class OriginalType, class ProcessorsType>
RFL_ALWAYS_INLINE void assign_uninitialized_view_field_inline(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot, bool& _is_set,
    FieldErrors<ProcessorsType>* _errors, const std::size_t _reserve_errors) {
  using T = std::remove_cvref_t<std::remove_pointer_t<OriginalType>>;
  if constexpr (is_peeled_read_v<T, R>) {
    using CoreType = peeled_read_type_t<T, R>;
    auto res =
        read_uninitialized_view_field_core<R, W, CoreType, ProcessorsType>(
            _r, _var, _name, _errors, _reserve_errors);
    if (!res) [[unlikely]] {
      return;
    }
    if constexpr (std::is_pointer_v<OriginalType>) {
      ::new (const_cast<T*>(_slot))
          T(wrap_peeled_read<T, R>(std::move(*res)));
    } else {
      _slot = wrap_peeled_read<T, R>(std::move(*res));
    }
    _is_set = true;
  } else {
    auto res = Parser<R, W, T, ProcessorsType>::read(_r, _var);
    if (!res) [[unlikely]] {
      record_uninitialized_field_error(_name, std::move(res).error(), _errors,
                                       _reserve_errors);
      return;
    }
    if constexpr (std::is_pointer_v<OriginalType>) {
      placement_move_field(_slot, &(*res));
    } else {
      _slot = std::move(*res);
    }
    _is_set = true;
  }
}

template <class R, class W, class OriginalType, class ProcessorsType>
  requires(!is_peeled_read_v<
           std::remove_cvref_t<std::remove_pointer_t<OriginalType>>, R>)
inline void assign_uninitialized_view_field(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot, bool& _is_set,
    FieldErrors<ProcessorsType>* _errors, const std::size_t _reserve_errors) {
  assign_uninitialized_view_field_inline<R, W, OriginalType, ProcessorsType>(
      _r, _var, _name, _slot, _is_set, _errors, _reserve_errors);
}

template <class R, class W, class OriginalType, class ProcessorsType>
  requires(is_peeled_read_v<
           std::remove_cvref_t<std::remove_pointer_t<OriginalType>>, R>)
RFL_PEEL_ALWAYS_INLINE void assign_uninitialized_view_field(
    const R& _r, const typename R::InputVarType& _var,
    const std::string_view _name, OriginalType& _slot, bool& _is_set,
    FieldErrors<ProcessorsType>* _errors, const std::size_t _reserve_errors) {
  assign_uninitialized_view_field_inline<R, W, OriginalType, ProcessorsType>(
      _r, _var, _name, _slot, _is_set, _errors, _reserve_errors);
}

/// Reads one extra field into an uninitialized ExtraFields slot.
template <class R, class W, class ExtraFieldsType, class ProcessorsType>
void assign_extra_uninitialized_field(
    const R& _r, const std::string_view _current_name,
    const typename R::InputVarType& _var, ExtraFieldsType* _extra_fields,
    bool& _is_found, bool& _is_set, FieldErrors<ProcessorsType>* _errors) {
  using T = std::remove_cvref_t<
      std::remove_pointer_t<typename ExtraFieldsType::Type>>;
  if (!_is_set) {
    ::new (_extra_fields) ExtraFieldsType();
    _is_set = true;
    _is_found = true;
  }
  auto res = Parser<R, W, T, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    _errors->emplace_back(
        wrap_field_error(_current_name, std::move(res).error()));
    return;
  }
  _extra_fields->emplace(std::string(_current_name), std::move(*res));
}

/// Reads one positional field from a shared streaming InputVarType into
/// uninitialized view storage. Parameterized only by field types (never
/// ViewType or an index NTTP) so schemaful streaming readers avoid O(N)
/// ViewReader::read<I> template instantiations. Returns true when positional
/// reading should stop early due to FailFast.
template <bool _inline_field, class R, class W, class OriginalType,
          class ProcessorsType>
RFL_PEEL_ALWAYS_INLINE bool read_positional_same_var_field(
    const R& _r, const typename R::InputVarType& _var, const std::size_t _idx,
    const std::string_view _name, unsigned char* _data,
    const std::size_t _offset, bool& _is_found, bool& _is_set,
    FieldErrors<ProcessorsType>* _errors, const std::size_t _reserve_errors) {
  if (should_stop_on_field_error<ProcessorsType>(*_errors)) {
    return true;
  }
  if (!_is_found) {
    _is_found = true;
    if constexpr (_inline_field) {
      assign_uninitialized_view_field_inline<R, W, OriginalType,
                                             ProcessorsType>(
          _r, _var, _name,
          internal::tuple::element_at<OriginalType>(_data, _offset), _is_set,
          _errors, _reserve_errors);
    } else {
      assign_uninitialized_view_field<R, W, OriginalType, ProcessorsType>(
          _r, _var, _name,
          internal::tuple::element_at<OriginalType>(_data, _offset), _is_set,
          _errors, _reserve_errors);
    }
  } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
    _errors->emplace_back(make_unused_index_error(static_cast<int>(_idx)));
  } else {
    static_cast<void>(_idx);
  }
  return false;
}

/// Reads one positional field by invoking `_get_var(_idx)` and assigning into
/// uninitialized view storage. Parameterized only by field and getter types
/// (never ViewType or an index NTTP) so schemaful readers avoid O(N)
/// ViewReader::read<I> template instantiations. Returns true when positional
/// reading should stop early (either due to a fatal getter error or FailFast).
template <bool _inline_field, class R, class W, class OriginalType,
          class ProcessorsType, class GetVar>
RFL_PEEL_ALWAYS_INLINE bool read_positional_view_field(
    const R& _r, GetVar& _get_var, const std::size_t _idx,
    const std::string_view _name, unsigned char* _data,
    const std::size_t _offset, bool& _is_found, bool& _is_set,
    FieldErrors<ProcessorsType>* _errors, const std::size_t _reserve_errors,
    std::optional<Error>* _fatal_err) {
  if (should_stop_on_field_error<ProcessorsType>(*_errors)) {
    return true;
  }
  if (!_is_found) {
    auto var = _get_var(_idx);
    using VarRes = std::remove_cvref_t<decltype(var)>;
    if constexpr (std::is_same_v<VarRes, typename R::InputVarType>) {
      static_cast<void>(_fatal_err);
      _is_found = true;
      if constexpr (_inline_field) {
        assign_uninitialized_view_field_inline<R, W, OriginalType,
                                               ProcessorsType>(
            _r, var, _name,
            internal::tuple::element_at<OriginalType>(_data, _offset), _is_set,
            _errors, _reserve_errors);
      } else {
        assign_uninitialized_view_field<R, W, OriginalType, ProcessorsType>(
            _r, var, _name,
            internal::tuple::element_at<OriginalType>(_data, _offset), _is_set,
            _errors, _reserve_errors);
      }
    } else {
      if (!var) [[unlikely]] {
        *_fatal_err = std::move(var).error();
        return true;
      }
      _is_found = true;
      if constexpr (_inline_field) {
        assign_uninitialized_view_field_inline<R, W, OriginalType,
                                               ProcessorsType>(
            _r, *var, _name,
            internal::tuple::element_at<OriginalType>(_data, _offset), _is_set,
            _errors, _reserve_errors);
      } else {
        assign_uninitialized_view_field<R, W, OriginalType, ProcessorsType>(
            _r, *var, _name,
            internal::tuple::element_at<OriginalType>(_data, _offset), _is_set,
            _errors, _reserve_errors);
      }
    }
  } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
    _errors->emplace_back(make_unused_index_error(static_cast<int>(_idx)));
  }
  return false;
}

template <class R, class W, class _ViewType, class ProcessorsType>
class ViewReader;

template <class R, class W, class... FieldTypes, class ProcessorsType>
class ViewReader<R, W, NamedTuple<FieldTypes...>, ProcessorsType>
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
   * @param _found A boolean array indicating which fields have been found.
   * @param _set A boolean array indicating which fields have been successfully
   * set.
   * @param _errors The field error collector.
   */
  ViewReader(const R* _r, ViewType* _view, std::array<bool, size_>* _found,
             std::array<bool, size_>* _set,
             FieldErrors<ProcessorsType>* _errors)
      : r_(_r), view_(_view), found_(_found), set_(_set), errors_(_errors) {}

  ~ViewReader() = default;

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
      assign_to_matching_name_small(*r_, _name, _var, view_, errors_, found_,
                                    set_,
                                    std::make_integer_sequence<int, size_>());
    } else {
      if (const int idx = FieldNameLookup<
              typename ViewType::Names,
              ViewType::pos_extra_fields()>::find_with_hint(_name,
                                                            this->next_idx_);
          idx >= 0) [[likely]] {
        if (!(*found_)[static_cast<std::size_t>(idx)]) [[likely]] {
          (*found_)[static_cast<std::size_t>(idx)] = true;
          assign_by_index_wide(idx, _var,
                               std::make_integer_sequence<int, size_>());
          return;
        }
      }
      if constexpr (ViewType::pos_extra_fields() != -1) {
        handle_extra_field_name(*r_, _name, _var, view_, errors_, found_, set_);
      } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
        handle_no_extra_fields_error(_name, errors_);
      }
    }
  }

  /**
   * @brief Reads a single field into the view.
   *
   * @param _index The index of the field.
   * @param _var The input variable to read from.
   */
  void read(const int _index, const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
    assign_to_matching_index(*r_, _index, _var, view_, errors_, found_, set_,
                             std::make_integer_sequence<int, size_>());
  }

  // Positional readers already know the field at compile time.
  template <int i>
  void read(std::integral_constant<int, i>, const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
    bool already_assigned = false;
    using FieldType = tuple_element_t<i, typename ViewType::Fields>;
    using Values = typename ViewType::Values;
    constexpr auto idx = static_cast<std::size_t>(i);
    if (!(*found_)[idx]) {
      (*found_)[idx] = true;
      already_assigned = true;
      auto* const data =
          internal::tuple::StorageAccess<Values>::data(view_->values());
      constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
      assign_uninitialized_view_field_inline<R, W, typename FieldType::Type,
                                             ProcessorsType>(
          *r_, _var, FieldType::name(),
          internal::tuple::element_at<typename FieldType::Type>(data, pos[idx]),
          (*set_)[idx], errors_, size_);
    }

    if constexpr (ViewType::pos_extra_fields() != -1) {
      static_assert(!schemaful::IsSchemafulReader<R>,
                    "rfl::ExtraFields are not supported for schemaful formats, "
                    "because schemaful formats cannot have extra fields.");
      static_assert(ViewType::pos_extra_fields() == -1,
                    "rfl::ExtraFields are not supported for positional reads.");
    } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
      static_assert(
          !schemaful::IsSchemafulReader<R>,
          "Passing rfl::NoExtraFields to a schemaful format does not make "
          "sense, because schemaful formats cannot have extra fields.");
      if (!already_assigned) {
        errors_->emplace_back(make_unused_index_error(i));
      }
    }
  }

  /**
   * @brief Reads all fields in positional order 0..size_-1 from a shared
   *        streaming InputVarType (e.g. Boost.Serialization, Cereal, YAS)
   *        without instantiating per-field ViewReader::read<I> templates.
   */
  void read_positional(const InputVarType& _var) const {
    check_positional_constraints();
    if constexpr (size_ > 0) {
      read_positional_same_var(_var, std::make_integer_sequence<int, size_>());
    } else {
      static_cast<void>(_var);
    }
  }

  /**
   * @brief Reads all fields in positional order 0..size_-1 by invoking
   *        `_get_var(idx)` for each field index `std::size_t idx` (e.g. Avro,
   *        Cap'n Proto) without instantiating per-field ViewReader::read<I>.
   *
   * `_get_var(idx)` may return `InputVarType` or `Result<InputVarType>`.
   */
  template <class GetVar>
    requires(!std::is_same_v<std::remove_cvref_t<GetVar>, InputVarType> &&
             requires(GetVar& _g) { _g(std::size_t{0}); })
  std::optional<Error> read_positional(GetVar&& _get_var) const {
    check_positional_constraints();
    if constexpr (size_ == 0) {
      static_cast<void>(_get_var);
      return std::nullopt;
    } else {
      return read_positional_with_getter(
          _get_var, std::make_integer_sequence<int, size_>());
    }
  }

  /**
   * @brief Returns the size of the view.
   *
   * @return The size of the view.
   */
  static constexpr std::size_t size() { return size_; }

 private:
  static constexpr void check_positional_constraints() noexcept {
    if constexpr (ViewType::pos_extra_fields() != -1) {
      static_assert(!schemaful::IsSchemafulReader<R>,
                    "rfl::ExtraFields are not supported for schemaful formats, "
                    "because schemaful formats cannot have extra fields.");
      static_assert(ViewType::pos_extra_fields() == -1,
                    "rfl::ExtraFields are not supported for positional reads.");
    } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
      static_assert(
          !schemaful::IsSchemafulReader<R>,
          "Passing rfl::NoExtraFields to a schemaful format does not make "
          "sense, because schemaful formats cannot have extra fields.");
    }
  }

  template <int... is>
  void read_positional_same_var(const InputVarType& _var,
                                std::integer_sequence<int, is...>) const {
    using Values = typename ViewType::Values;
    auto* const data =
        internal::tuple::StorageAccess<Values>::data(view_->values());
    constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
    static_cast<void>(
        (read_positional_same_var_field<
             (size_ <= 4), R, W, typename std::remove_cvref_t<FieldTypes>::Type,
             ProcessorsType>(
             *r_, _var, static_cast<std::size_t>(is),
             std::remove_cvref_t<FieldTypes>::name(), data,
             pos[static_cast<std::size_t>(is)],
             (*found_)[static_cast<std::size_t>(is)],
             (*set_)[static_cast<std::size_t>(is)], errors_, size_) ||
         ...));
  }

  template <class GetVar, int... is>
  std::optional<Error> read_positional_with_getter(
      GetVar& _get_var, std::integer_sequence<int, is...>) const {
    using Values = typename ViewType::Values;
    auto* const data =
        internal::tuple::StorageAccess<Values>::data(view_->values());
    constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
    std::optional<Error> fatal_err;
    static_cast<void>(
        (read_positional_view_field<
             (size_ <= 4), R, W, typename std::remove_cvref_t<FieldTypes>::Type,
             ProcessorsType>(
             *r_, _get_var, static_cast<std::size_t>(is),
             std::remove_cvref_t<FieldTypes>::name(), data,
             pos[static_cast<std::size_t>(is)],
             (*found_)[static_cast<std::size_t>(is)],
             (*set_)[static_cast<std::size_t>(is)], errors_, size_,
             &fatal_err) ||
         ...));
    return fatal_err;
  }
  template <int... is>
  static RFL_ALWAYS_INLINE void assign_by_index_small(
      const R& _r, const int _idx, const InputVarType& _var, ViewType* _view,
      FieldErrors<ProcessorsType>* _errors, std::array<bool, size_>* _set,
      std::integer_sequence<int, is...>) {
    using Values = typename ViewType::Values;
    auto* const data =
        internal::tuple::StorageAccess<Values>::data(_view->values());
    constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
    static_cast<void>(
        ((_idx == is
              ? (assign_uninitialized_view_field_inline<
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

  template <int... is>
  static void assign_by_index(const R& _r, const int _idx,
                              const InputVarType& _var, ViewType* _view,
                              FieldErrors<ProcessorsType>* _errors,
                              std::array<bool, size_>* _set,
                              std::integer_sequence<int, is...>) {
    if constexpr (size_ <= 4) {
      assign_by_index_small(_r, _idx, _var, _view, _errors, _set,
                            std::integer_sequence<int, is...>());
    } else {
      using Values = typename ViewType::Values;
      auto* const data =
          internal::tuple::StorageAccess<Values>::data(_view->values());
      constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
      static_cast<void>(
          ((_idx == is
                ? (assign_uninitialized_view_field<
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

  template <int... is>
  static RFL_ALWAYS_INLINE void assign_to_matching_name_small(
      const R& _r, const std::string_view _current_name,
      const InputVarType& _var, ViewType* _view,
      FieldErrors<ProcessorsType>* _errors, std::array<bool, size_>* _found,
      std::array<bool, size_>* _set, std::integer_sequence<int, is...>) {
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
                         assign_uninitialized_view_field_inline<
                             R, W,
                             typename std::remove_cvref_t<FieldTypes>::Type,
                             ProcessorsType>(
                             _r, _var, std::remove_cvref_t<FieldTypes>::name(),
                             internal::tuple::element_at<
                                 typename std::remove_cvref_t<FieldTypes>::Type>(
                                 data, pos[static_cast<std::size_t>(is)]),
                             (*_set)[static_cast<std::size_t>(is)], _errors,
                             size_),
                         matched = true)
                      : false),
                 true)
              : false) ||
         ...));
    if constexpr (ViewType::pos_extra_fields() != -1) {
      if (!matched) {
        handle_extra_field_name(_r, _current_name, _var, _view, _errors, _found,
                                _set);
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
    bool& is_set = (*set_)[uidx];
    static_cast<void>(
        (((is != ViewType::pos_extra_fields() && _idx == is)
              ? (assign_uninitialized_view_field<
                     R, W, typename std::remove_cvref_t<FieldTypes>::Type,
                     ProcessorsType>(
                     *r_, _var, field_name,
                     internal::tuple::element_at<
                         typename std::remove_cvref_t<FieldTypes>::Type>(
                         data, field_offset),
                     is_set, errors_, size_),
                 true)
              : false) ||
         ...));
  }

  static void handle_extra_field_name(const R& _r,
                                      const std::string_view _current_name,
                                      const InputVarType& _var, ViewType* _view,
                                      FieldErrors<ProcessorsType>* _errors,
                                      std::array<bool, size_>* _found,
                                      std::array<bool, size_>* _set) {
    static_assert(!schemaful::IsSchemafulReader<R>,
                  "rfl::ExtraFields are not supported for schemaful formats, "
                  "because schemaful formats cannot have extra fields.");
    constexpr int pos = ViewType::pos_extra_fields();
    auto* extra_fields = _view->template get<pos>();
    using ExtraFieldsType =
        std::remove_cvref_t<std::remove_pointer_t<decltype(extra_fields)>>;
    assign_extra_uninitialized_field<R, W, ExtraFieldsType, ProcessorsType>(
        _r, _current_name, _var, extra_fields,
        (*_found)[static_cast<std::size_t>(pos)],
        (*_set)[static_cast<std::size_t>(pos)], _errors);
  }

  static RFL_COLD void handle_no_extra_fields_error(
      const std::string_view _current_name,
      FieldErrors<ProcessorsType>* _errors) {
    static_assert(
        !schemaful::IsSchemafulReader<R>,
        "Passing rfl::NoExtraFields to a schemaful format does not make "
        "sense, because schemaful formats cannot have extra fields.");
    _errors->emplace_back(make_unused_field_error(_current_name));
  }

  template <int... is>
  static void assign_to_matching_index(
      const R& _r, const int _index, const InputVarType& _var, ViewType* _view,
      FieldErrors<ProcessorsType>* _errors, std::array<bool, size_>* _found,
      std::array<bool, size_>* _set, std::integer_sequence<int, is...> _seq) {
    bool already_assigned = false;
    if constexpr (size_ > 0) {
      if (_index >= 0 && static_cast<std::size_t>(_index) < size_ &&
          !(*_found)[static_cast<std::size_t>(_index)]) {
        (*_found)[static_cast<std::size_t>(_index)] = true;
        already_assigned = true;
        assign_by_index(_r, _index, _var, _view, _errors, _set, _seq);
      }
    }

    if constexpr (ViewType::pos_extra_fields() != -1) {
      static_assert(!schemaful::IsSchemafulReader<R>,
                    "rfl::ExtraFields are not supported for schemaful formats, "
                    "because schemaful formats cannot have extra fields.");
      static_assert(ViewType::pos_extra_fields() == -1,
                    "rfl::ExtraFields are not supported for positional reads.");
    } else if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
      static_assert(
          !schemaful::IsSchemafulReader<R>,
          "Passing rfl::NoExtraFields to a schemaful format does not make "
          "sense, because schemaful formats cannot have extra fields.");
      if (!already_assigned) {
        _errors->emplace_back(make_unused_index_error(_index));
      }
    }
  }

 private:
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
