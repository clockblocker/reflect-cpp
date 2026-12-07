#ifndef RFL_PARSING_TUPLEREADER_HPP_
#define RFL_PARSING_TUPLEREADER_HPP_

#include <cstddef>
#include <exception>
#include <new>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/is_array.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parser_base.hpp"
#include "is_required.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

/// Placement-moves a parsed tuple element into uninitialized tuple storage.
/// Free function parameterized only by (Target, Source)—never TupleType—so
/// instantiations do not carry the enclosing tuple in mangled symbol names or
/// DWARF debug info.
template <class Target, class Source>
void placement_move_tuple_element(Target* _t, Source* _s) {
  if constexpr (std::is_const_v<Target>) {
    placement_move_tuple_element(const_cast<std::remove_const_t<Target>*>(_t),
                                 _s);
  } else if constexpr (!internal::is_array_v<Source> &&
                       !std::is_array_v<Target>) {
    ::new (_t) Target(std::move(*_s));
  } else if constexpr (internal::is_array_v<Source>) {
    for (size_t i = 0; i < _s->arr_.size(); ++i) {
      placement_move_tuple_element(&((*_t)[i]), &(_s->arr_[i]));
    }
  } else {
    for (size_t i = 0; i < _s->size(); ++i) {
      placement_move_tuple_element(&((*_t)[i]), &((*_s)[i]));
    }
  }
}

RFL_COLD inline Error make_tuple_element_parse_error(const size_t _index,
                                                     Error&& _err) {
  return wrap_error("Failed to parse field " + std::to_string(_index) + ": ",
                    _index, std::move(_err));
}

RFL_COLD inline Error make_tuple_too_many_fields_error(const size_t _size) {
  return Error("Expected " + std::to_string(_size) +
               " fields, but got at least one more.");
}

/// Reads one element into an uninitialized tuple slot. Free function
/// parameterized only by (R, W, Target, ProcessorsType)—never the enclosing
/// TupleType—so instantiations do not repeat the full tuple in mangled symbol
/// names or DWARF debug info.
template <class R, class W, class Target, class ProcessorsType>
RFL_ALWAYS_INLINE void read_tuple_element_inline(
    const R& _r, const typename R::InputVarType& _var, const size_t _index,
    Target* _slot, std::optional<Error>* _err) {
  using CurrentType = std::remove_cvref_t<Target>;
  auto res = Parser<R, W, CurrentType, ProcessorsType>::read(_r, _var);
  if (res) [[likely]] {
    placement_move_tuple_element(_slot, &(*res));
  } else {
    *_err = make_tuple_element_parse_error(_index, std::move(res).error());
  }
}

template <class R, class W, class Target, class ProcessorsType>
inline void read_tuple_element(const R& _r,
                               const typename R::InputVarType& _var,
                               const size_t _index, Target* _slot,
                               std::optional<Error>* _err) {
  read_tuple_element_inline<R, W, Target, ProcessorsType>(_r, _var, _index,
                                                          _slot, _err);
}

/// Handles one missing element of a tuple, default-constructing it when
/// optional or recording a missing-field error when required. Returns true if
/// an error was recorded and iteration should stop.
template <bool _ignore_empty_containers, bool _all_required, class Target>
inline bool handle_missing_tuple_element(const size_t _index, Target* _slot,
                                         size_t& _num_set,
                                         std::optional<Error>* _err) noexcept {
  if (_num_set != _index) {
    return false;
  }
  using CurrentType = std::remove_cvref_t<Target>;
  if constexpr (_all_required ||
                is_required<CurrentType, _ignore_empty_containers>()) {
    *_err = make_nested_error(
        _index,
        "Field " + std::to_string(_index) + " was required, but missing.");
    return true;
  } else if constexpr (std::is_nothrow_default_constructible_v<CurrentType>) {
    ::new (const_cast<CurrentType*>(_slot)) CurrentType();
    ++_num_set;
    return false;
  } else {
    // The default value can throw, for instance a Validator whose
    // default value is invalid.
    try {
      ::new (const_cast<CurrentType*>(_slot)) CurrentType();
      ++_num_set;
      return false;
    } catch (const std::exception& e) {
      *_err = make_nested_error(
          _index,
          "Field " + std::to_string(_index) +
              " was missing, and its default value could not be "
              "constructed: " +
              e.what());
      return true;
    } catch (...) {
      *_err = make_nested_error(
          _index,
          "Field " + std::to_string(_index) +
              " was missing, and its default value could not be "
              "constructed: unknown exception.");
      return true;
    }
  }
}

template <class R, class W, class TupleType, bool _ignore_empty_containers,
          bool _all_required, class ProcessorsType>
class TupleReader {
 private:
  using InputVarType = typename R::InputVarType;
  static constexpr size_t size_ = rfl::tuple_size_v<TupleType>;

 public:
  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _tuple The tuple to read into.
   */
  TupleReader(const R* _r, TupleType* _tuple)
      : num_set_(0), r_(_r), tuple_(_tuple) {}

  /**
   * @brief Handles any fields that were missing from the input.
   *
   * @return An optional error.
   */
  std::optional<Error> handle_missing_fields() const {
    std::optional<Error> err;
    if constexpr (size_ > 0) {
      if (num_set_ < size_) [[unlikely]] {
        handle_missing_fields_impl(
            tuple_, num_set_, &err,
            std::make_integer_sequence<int, static_cast<int>(size_)>());
      }
    }
    return err;
  }

  /**
   * @brief Returns the number of fields that have been set.
   *
   * @return The number of fields set.
   */
  size_t num_set() const { return num_set_; }

  /**
   * @brief Reads a single variable from the input.
   *
   * @param _var The input variable to read from.
   * @return An optional error.
   */
  std::optional<Error> read(const InputVarType& _var) const {
    if (num_set_ == size_) [[unlikely]] {
      return make_tuple_too_many_fields_error(size_);
    }
    if constexpr (size_ == 0) {
      static_cast<void>(_var);
      return std::nullopt;
    } else {
      std::optional<Error> err;
      assign_by_index(
          *r_, static_cast<int>(num_set_), _var, tuple_, &err,
          std::make_integer_sequence<int, static_cast<int>(size_)>());
      if (!err) [[likely]] {
        ++num_set_;
      }
      return err;
    }
  }

  /**
   * @brief Returns the number of fields in the tuple.
   *
   * @return The number of fields.
   */
  static constexpr size_t size() { return size_; }

 private:
  template <int... _is>
  static void assign_by_index(const R& _r, const int _idx,
                              const InputVarType& _var, TupleType* _tuple,
                              std::optional<Error>* _err,
                              std::integer_sequence<int, _is...>) {
    if constexpr (internal::tuple::is_rfl_tuple_v<TupleType>) {
      auto* const data =
          internal::tuple::StorageAccess<TupleType>::data(*_tuple);
      constexpr auto& pos =
          internal::tuple::StorageAccess<TupleType>::positions;
      if constexpr (size_ <= 4) {
        static_cast<void>(
            ((_idx == _is
                  ? (read_tuple_element_inline<
                         R, W,
                         std::remove_reference_t<
                             rfl::tuple_element_t<_is, TupleType>>,
                         ProcessorsType>(
                         _r, _var, static_cast<std::size_t>(_is),
                         &internal::tuple::element_at<
                             rfl::tuple_element_t<_is, TupleType>>(
                             data, pos[static_cast<std::size_t>(_is)]),
                         _err),
                     true)
                  : false) ||
             ...));
      } else {
        static_cast<void>(
            ((_idx == _is
                  ? (read_tuple_element<
                         R, W,
                         std::remove_reference_t<
                             rfl::tuple_element_t<_is, TupleType>>,
                         ProcessorsType>(
                         _r, _var, static_cast<std::size_t>(_is),
                         &internal::tuple::element_at<
                             rfl::tuple_element_t<_is, TupleType>>(
                             data, pos[static_cast<std::size_t>(_is)]),
                         _err),
                     true)
                  : false) ||
             ...));
      }
    } else if constexpr (size_ <= 4) {
      static_cast<void>(
          ((_idx == _is
                ? (read_tuple_element_inline<
                       R, W,
                       std::remove_reference_t<
                           rfl::tuple_element_t<_is, TupleType>>,
                       ProcessorsType>(_r, _var, static_cast<size_t>(_is),
                                       &(rfl::get<_is>(*_tuple)), _err),
                   true)
                : false) ||
           ...));
    } else {
      static_cast<void>(
          ((_idx == _is
                ? (read_tuple_element<
                       R, W,
                       std::remove_reference_t<
                           rfl::tuple_element_t<_is, TupleType>>,
                       ProcessorsType>(_r, _var, static_cast<size_t>(_is),
                                       &(rfl::get<_is>(*_tuple)), _err),
                   true)
                : false) ||
           ...));
    }
  }

  template <int... _is>
  static RFL_COLD void handle_missing_fields_impl(
      TupleType* _tuple, size_t& _num_set, std::optional<Error>* _err,
      std::integer_sequence<int, _is...>) noexcept {
    if constexpr (internal::tuple::is_rfl_tuple_v<TupleType>) {
      auto* const data =
          internal::tuple::StorageAccess<TupleType>::data(*_tuple);
      constexpr auto& pos =
          internal::tuple::StorageAccess<TupleType>::positions;
      static_cast<void>(
          (handle_missing_tuple_element<_ignore_empty_containers,
                                        _all_required>(
               static_cast<std::size_t>(_is),
               &internal::tuple::element_at<
                   rfl::tuple_element_t<_is, TupleType>>(
                   data, pos[static_cast<std::size_t>(_is)]),
               _num_set, _err) ||
           ...));
    } else {
      static_cast<void>(
          (handle_missing_tuple_element<_ignore_empty_containers,
                                        _all_required>(
               static_cast<std::size_t>(_is), &(rfl::get<_is>(*_tuple)),
               _num_set, _err) ||
           ...));
    }
  }

 private:
  /// Indicates the last field that was set.
  mutable size_t num_set_;

  /// The underlying reader.
  const R* r_;

  /// The underlying tuple.
  TupleType* tuple_;
};

}  // namespace rfl::parsing

#endif
