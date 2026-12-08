#ifndef RFL_ALLOF_HPP_
#define RFL_ALLOF_HPP_

#include <exception>
#include <new>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

namespace internal {

template <class Constraint, class T>
inline bool all_of_step(T& _value, unsigned char* _err_buf) {
  auto r = Constraint::validate(std::move(_value));
  if (r) {
    _value = std::move(*r);
    return true;
  }
  ::new (static_cast<void*>(_err_buf)) Error(std::move(r.error()));
  return false;
}

}  // namespace internal

/// Requires that all of the constraints C and Cs be true.
template <class C, class... Cs>
struct AllOf {
  /// Validates that all constraints are satisfied.
  /// @param _value The value to validate
  /// @return The value if all constraints pass, otherwise an error
  template <class T>
  static rfl::Result<T> validate(T _value) noexcept {
    try {
      if constexpr (sizeof...(Cs) == 0) {
        return C::validate(std::move(_value));
      } else if constexpr (std::is_move_assignable_v<T> &&
                           std::is_nothrow_move_constructible_v<Error>) {
        alignas(Error) unsigned char err_buf[sizeof(Error)];
        if (internal::all_of_step<C>(_value, err_buf) &&
            (internal::all_of_step<Cs>(_value, err_buf) && ...)) {
          return std::move(_value);
        }
        auto* ep = std::launder(reinterpret_cast<Error*>(err_buf));
        rfl::Result<T> out = error(std::move(*ep));
        ep->~Error();
        return out;
      } else {
        std::optional<rfl::Result<T>> cur(C::validate(std::move(_value)));
        if (*cur) {
          (void)(((cur.emplace(Cs::validate(std::move(**cur)))),
                  static_cast<bool>(*cur)) &&
                 ...);
        }
        return std::move(*cur);
      }
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception during validation.");
    }
  }

  /// Converts the validator to a JSON schema type.
  /// @return A ValidationType representing all-of schema
  template <class T>
  static parsing::schema::ValidationType to_schema() {
    using ValidationType = parsing::schema::ValidationType;
    const auto types = std::vector<ValidationType>(
        {C::template to_schema<T>(), Cs::template to_schema<T>()...});
    return ValidationType{ValidationType::AllOf{.types_ = types}};
  }
};

}  // namespace rfl

#endif
