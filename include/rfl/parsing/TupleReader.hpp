#ifndef RFL_PARSING_TUPLEREADER_HPP_
#define RFL_PARSING_TUPLEREADER_HPP_

#include <array>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../internal/is_array.hpp"
#include "AreReaderAndWriter.hpp"
#include "EffectGuard.hpp"
#include "Parser_base.hpp"
#include "cold_errors.hpp"
#include "is_required.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

template <class R, class W, class TupleType, bool _ignore_empty_containers,
          bool _all_required, class ProcessorsType>
class TupleReader {
 private:
  using InputVarType = typename R::InputVarType;
  static constexpr size_t size_ = rfl::tuple_size_v<TupleType>;

  struct ElementOps {
    std::optional<Error> (*read)(const R&, const InputVarType&, TupleType*);
    std::optional<Error> (*init_default)(const R&, TupleType*) noexcept;
    bool required;
  };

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
   * @brief Handles any fields that were missing from the input in O(remaining)
   * using direct indexed dispatch with no O(K^2) suffix expansion.
   *
   * @return An optional error.
   */
  std::optional<Error> handle_missing_fields() const {
    if constexpr (size_ == 0) {
      return std::nullopt;
    } else {
      while (num_set_ < size_) {
        const auto& op = kOps[num_set_];
        if (op.required) {
          return make_tuple_missing_required_error(num_set_);
        }
        if (auto err = op.init_default(*r_, tuple_)) {
          return err;
        }
        ++num_set_;
      }
      return std::nullopt;
    }
  }

  /**
   * @brief Returns the number of fields that have been set.
   *
   * @return The number of fields set.
   */
  size_t num_set() const { return num_set_; }

  /**
   * @brief Reads a single variable from the input in O(1) using the known
   * element index.
   *
   * @param _var The input variable to read from.
   * @return An optional error.
   */
  std::optional<Error> read(const InputVarType& _var) const {
    if constexpr (size_ == 0) {
      return make_tuple_too_many_fields_error(size_);
    } else {
      if (num_set_ == size_) {
        return make_tuple_too_many_fields_error(size_);
      }
      if (auto err = kOps[num_set_].read(*r_, _var, tuple_)) {
        return err;
      }
      ++num_set_;
      return std::nullopt;
    }
  }

  /**
   * @brief Returns the number of fields in the tuple.
   *
   * @return The number of fields.
   */
  static constexpr size_t size() { return size_; }

 private:
  template <size_t _i>
  static std::optional<Error> read_element(const R& _r,
                                           const InputVarType& _var,
                                           TupleType* _tuple) {
    using CurrentType =
        std::remove_cvref_t<rfl::tuple_element_t<_i, TupleType>>;
    auto res = guarded_parser_read<Parser<R, W, CurrentType, ProcessorsType>>(
        _r, _var);
    if (res) {
      move_to(&(rfl::get<_i>(*_tuple)), &(*res));
      return std::nullopt;
    }
    return make_tuple_element_parse_error(_i, std::move(res).error());
  }

  template <size_t _i>
  static std::optional<Error> init_default_element(
      const R& _r, TupleType* _tuple) noexcept {
    using CurrentType =
        std::remove_cvref_t<rfl::tuple_element_t<_i, TupleType>>;
    if constexpr (_all_required ||
                  is_required<CurrentType, _ignore_empty_containers>()) {
      return make_tuple_missing_required_error(_i);
    } else {
      if constexpr (!is_provably_pure_default_init_v<CurrentType>) {
        if (!guard_observable_effect(_r)) [[unlikely]] {
          return Error("Could not parse document.");
        }
      }
      if constexpr (std::is_nothrow_default_constructible_v<CurrentType>) {
        ::new (const_cast<CurrentType*>(&(rfl::get<_i>(*_tuple))))
            CurrentType();
        return std::nullopt;
      } else {
        try {
          ::new (const_cast<CurrentType*>(&(rfl::get<_i>(*_tuple))))
              CurrentType();
          return std::nullopt;
        } catch (const std::exception& e) {
          return make_tuple_default_ctor_error(_i, e.what());
        } catch (...) {
          return make_tuple_default_ctor_error(_i, "unknown exception.");
        }
      }
    }
  }

  template <size_t _i>
  static consteval ElementOps make_op() {
    using CurrentType =
        std::remove_cvref_t<rfl::tuple_element_t<_i, TupleType>>;
    constexpr bool req =
        _all_required || is_required<CurrentType, _ignore_empty_containers>();
    return ElementOps{&read_element<_i>,
                      req ? nullptr : &init_default_element<_i>, req};
  }

  static constexpr auto kOps = []() consteval {
    return []<size_t... _is>(std::index_sequence<_is...>) consteval {
      return std::array<ElementOps, size_>{make_op<_is>()...};
    }(std::make_index_sequence<size_>{});
  }();

  template <class Target, class Source>
  static void move_to(Target* _t, Source* _s) {
    if constexpr (std::is_const_v<Target>) {
      return move_to(const_cast<std::remove_const_t<Target>*>(_t), _s);
    } else if constexpr (!internal::is_array_v<Source> &&
                         !std::is_array_v<Target>) {
      ::new (_t) Target(std::move(*_s));
    } else if constexpr (internal::is_array_v<Source>) {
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
  /// Indicates the last field that was set.
  mutable size_t num_set_;

  /// The underlying reader.
  const R* r_;

  /// The underlying tuple.
  TupleType* tuple_;
};

}  // namespace rfl::parsing

#endif
