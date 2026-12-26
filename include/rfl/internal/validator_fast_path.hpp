#ifndef RFL_INTERNAL_VALIDATOR_FAST_PATH_HPP_
#define RFL_INTERNAL_VALIDATOR_FAST_PATH_HPP_

#include <concepts>
#include <exception>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "exceptions.hpp"

namespace rfl::internal {

/// Shared `noexcept`-safe fast predicate + exception-guarded fallback runner
/// used by `AllOf`, `AnyOf`, and `OneOf`.
template <class ValidatorT, class T, class FallbackFn>
rfl::Result<std::remove_cvref_t<T>> run_validated_fast_path(
    T&& _value, FallbackFn&& _fallback) noexcept {
  using ValueT = std::remove_cvref_t<T>;
  constexpr bool kNothrowReturn =
      std::is_nothrow_constructible_v<rfl::Result<ValueT>, T&&>;
  if constexpr (requires(const ValueT& _v) {
                  { ValidatorT::is_valid(_v) } -> std::convertible_to<bool>;
                }) {
    if constexpr (noexcept(static_cast<bool>(
                      ValidatorT::is_valid(std::as_const(_value)))) &&
                  kNothrowReturn) {
      if (static_cast<bool>(ValidatorT::is_valid(std::as_const(_value))))
          [[likely]] {
        return std::forward<T>(_value);
      }
    } else {
#if RFL_HAS_EXCEPTIONS
      try {
#endif
        if (static_cast<bool>(ValidatorT::is_valid(std::as_const(_value))))
            [[likely]] {
          return std::forward<T>(_value);
        }
#if RFL_HAS_EXCEPTIONS
      } catch (const std::exception& _e) {
        return error(_e.what());
      } catch (...) {
        return error("Unknown exception during validation.");
      }
#endif
    }
  }
#if RFL_HAS_EXCEPTIONS
  try {
    return std::forward<FallbackFn>(_fallback)(std::forward<T>(_value));
  } catch (const std::exception& _e) {
    return error(_e.what());
  } catch (...) {
    return error("Unknown exception during validation.");
  }
#else
  return std::forward<FallbackFn>(_fallback)(std::forward<T>(_value));
#endif
}

}  // namespace rfl::internal

#endif
