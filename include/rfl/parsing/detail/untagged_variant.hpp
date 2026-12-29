#ifndef RFL_PARSING_DETAIL_UNTAGGED_VARIANT_HPP_
#define RFL_PARSING_DETAIL_UNTAGGED_VARIANT_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../Result.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/nth_element_t.hpp"
#include "../Parser_base.hpp"
#include "../ReadOwnership.hpp"
#include "../cold_errors.hpp"

namespace rfl::parsing::detail {

struct TokMask {
  static constexpr std::uint8_t kNull = 1U << 0;
  static constexpr std::uint8_t kBool = 1U << 1;
  static constexpr std::uint8_t kInt = 1U << 2;
  static constexpr std::uint8_t kFloat = 1U << 3;
  static constexpr std::uint8_t kString = 1U << 4;
  static constexpr std::uint8_t kArray = 1U << 5;
  static constexpr std::uint8_t kObject = 1U << 6;
  static constexpr std::uint8_t kAny = 0x7FU;
};

/// Single-owner compile-time token mask query. Delegates directly to
/// `Parser<R, W, U, ProcessorsType>::expected_tok_mask<Depth>()` when the
/// primary default parser is active (never custom `Parser` specializations),
/// and conservatively returns `TokMask::kAny` for everything else.
template <class R, class W, class T, class ProcessorsType, int Depth = 0>
consteval std::uint8_t variant_expected_tok_mask() noexcept {
  if constexpr (Depth >= 8) {
    return TokMask::kAny;
  } else {
    using P = Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>;
    if constexpr (requires { typename P::DefaultDispatch; }) {
      if constexpr (std::is_same_v<typename P::DefaultDispatch, P> &&
                    requires { P::template expected_tok_mask<Depth>(); }) {
        return P::template expected_tok_mask<Depth>();
      } else {
        return TokMask::kAny;
      }
    } else {
      return TokMask::kAny;
    }
  }
}

template <class VariantType, class R, class W, class ProcessorsType,
          class... AlternativeTypes>
class UntaggedVariantReader {
  using InputVarType = typename R::InputVarType;
  static constexpr std::size_t kN = sizeof...(AlternativeTypes);
  static constexpr bool kHasTokMask =
      requires(const R& r, const InputVarType& v) {
        { r.token_kind_mask(v) } -> std::convertible_to<std::uint8_t>;
      };

  template <int _i>
  static void read_one_alternative(const R& _r, const InputVarType& _var,
                                   std::optional<VariantType>* _result,
                                   std::vector<Error>* _errors) {
    if (!*_result && !reader_has_syntax_error(_r)) {
      using AltType =
          std::remove_cvref_t<internal::nth_element_t<_i, AlternativeTypes...>>;
      auto res =
          read_alternative<Parser<R, W, AltType, ProcessorsType>,
                           ProcessorsType>(_r, _var);
      if (res) {
        _result->emplace(std::move(*res));
      } else {
        notify_reader_rewind(_r);
        push_variant_error(*_errors, kN, std::move(res).error());
      }
    }
  }

  template <int _i>
  static void read_one_alternative_filtered(const R& _r,
                                            const InputVarType& _var,
                                            const std::uint8_t _tok,
                                            std::optional<VariantType>* _result,
                                            std::array<bool, kN>* _tried,
                                            std::vector<Error>* _errors) {
    if (!*_result && !reader_has_syntax_error(_r)) {
      using AltType =
          std::remove_cvref_t<internal::nth_element_t<_i, AlternativeTypes...>>;
      constexpr std::uint8_t kAllowed =
          variant_expected_tok_mask<R, W, AltType, ProcessorsType>();
      if ((kAllowed & _tok) == 0U) {
        return;
      }
      (*_tried)[static_cast<std::size_t>(_i)] = true;
      read_one_alternative<_i>(_r, _var, _result, _errors);
    }
  }

  template <int... _is>
  RFL_COLD static Result<VariantType> finish_filtered_all_fail(
      const R& _r, const InputVarType& _var, const std::array<bool, kN>& _tried,
      std::vector<Error> _tried_errors,
      std::integer_sequence<int, _is...>) {
    if (reader_has_syntax_error(_r)) [[unlikely]] {
      return Unexpected<Error>(Error("Could not parse document."));
    }
    std::vector<Error> full_errors;
    std::size_t err_idx = 0U;
    std::optional<VariantType> matched;
    const auto collect = [&]<int _i>() {
      if (matched || reader_has_syntax_error(_r)) return;
      if (_tried[static_cast<std::size_t>(_i)]) {
        push_variant_error(full_errors, kN, std::move(_tried_errors[err_idx++]));
      } else {
        read_one_alternative<_i>(_r, _var, &matched, &full_errors);
      }
    };
    (collect.template operator()<_is>(), ...);
    if (reader_has_syntax_error(_r)) [[unlikely]] {
      return Unexpected<Error>(Error("Could not parse document."));
    }
    if (matched) {
      return std::move(*matched);
    }
    return Unexpected<Error>(finish_variant_errors(std::move(full_errors)));
  }

  template <int... _is>
  static Result<VariantType> read_impl(const R& _r, const InputVarType& _var,
                                       std::integer_sequence<int, _is...> seq) {
    std::optional<VariantType> result;
    constexpr bool kUseFiltered = []() consteval {
      if constexpr (kHasTokMask && kN > 1U) {
        constexpr std::uint8_t kUnionMask =
            (std::uint8_t{0U} | ... |
             variant_expected_tok_mask<R, W, AlternativeTypes,
                                       ProcessorsType>());
        return ((variant_expected_tok_mask<R, W, AlternativeTypes,
                                           ProcessorsType>() != kUnionMask) ||
                ...);
      } else {
        return false;
      }
    }();
    if constexpr (kUseFiltered) {
      const std::uint8_t tok = _r.token_kind_mask(_var);
      std::array<bool, kN> tried{};
      std::vector<Error> errors;
      (read_one_alternative_filtered<_is>(_r, _var, tok, &result, &tried,
                                          &errors),
       ...);
      if (reader_has_syntax_error(_r)) [[unlikely]] {
        return Unexpected<Error>(Error("Could not parse document."));
      }
      if (result) {
        return std::move(*result);
      }
      return finish_filtered_all_fail(_r, _var, tried, std::move(errors), seq);
    } else {
      std::vector<Error> errors;
      (read_one_alternative<_is>(_r, _var, &result, &errors), ...);
      if (reader_has_syntax_error(_r)) [[unlikely]] {
        return Unexpected<Error>(Error("Could not parse document."));
      }
      if (result) {
        return std::move(*result);
      }
      return Unexpected<Error>(finish_variant_errors(std::move(errors)));
    }
  }

 public:
  static Result<VariantType> read(const R& _r, const InputVarType& _var) {
    return read_impl(_r, _var, std::make_integer_sequence<int, kN>());
  }
};

}  // namespace rfl::parsing::detail

#endif
