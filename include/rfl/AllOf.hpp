#ifndef RFL_ALLOF_HPP_
#define RFL_ALLOF_HPP_

#include <concepts>
#include <memory>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "Result.hpp"
#include "internal/validator_fast_path.hpp"
#include "parsing/schema/ValidationType.hpp"

namespace rfl {

namespace internal {

// Unmanaged Error slot: avoids a destructor on the happy path so compilers
// inline multi-constraint AllOf chains cleanly.
union AllOfErrorBox {
  char empty_;
  Error err_;
  AllOfErrorBox() noexcept : empty_{} {}
  ~AllOfErrorBox() noexcept {}
  AllOfErrorBox(const AllOfErrorBox&) = delete;
  AllOfErrorBox& operator=(const AllOfErrorBox&) = delete;
};

template <class Constraint, class T>
inline bool all_of_step(T& _value, AllOfErrorBox& _err_box) {
  auto res = Constraint::validate(std::move(_value));
  if (res) {
    _value = std::move(*res);
    return true;
  }
  std::construct_at(&_err_box.err_, std::move(res).error());
  return false;
}

}  // namespace internal

/// Requires that all of the constraints C and Cs be true.
template <class C, class... Cs>
struct AllOf {
  using Constraints = std::tuple<C, Cs...>;

  /// Zero-Result fast predicate when every constraint in the pack provides
  /// `is_valid`. Custom constraints without `is_valid` fall back to `validate`.
  template <class T>
    requires(requires(const T& _v) {
               { C::is_valid(_v) } -> std::convertible_to<bool>;
             } &&
             (requires(const T& _v) {
               { Cs::is_valid(_v) } -> std::convertible_to<bool>;
             } && ...))
  static constexpr bool is_valid(const T& _value) noexcept(
      noexcept(static_cast<bool>(C::is_valid(_value))) &&
      (noexcept(static_cast<bool>(Cs::is_valid(_value))) && ...)) {
    return static_cast<bool>(C::is_valid(_value)) &&
           (static_cast<bool>(Cs::is_valid(_value)) && ...);
  }

  /// Validates that all constraints are satisfied.
  /// @param _value The value to validate
  /// @return The value if all constraints pass, otherwise an error
  template <class T>
  static rfl::Result<T> validate(T _value) noexcept {
    return internal::run_validated_fast_path<AllOf>(
        std::move(_value), [](T&& _val) -> rfl::Result<T> {
          if constexpr (sizeof...(Cs) == 0) {
            return C::validate(std::move(_val));
          } else if constexpr (std::is_move_assignable_v<T>) {
            internal::AllOfErrorBox err_box;
            if (internal::all_of_step<C>(_val, err_box) &&
                (internal::all_of_step<Cs>(_val, err_box) && ...)) {
              return std::move(_val);
            }
            rfl::Result<T> out = error(std::move(err_box.err_));
            std::destroy_at(&err_box.err_);
            return out;
          } else {
            std::optional<rfl::Result<T>> cur(C::validate(std::move(_val)));
            if (*cur) {
              (void)(static_cast<bool>(
                         cur.emplace(Cs::validate(std::move(**cur)))) &&
                     ...);
            }
            return std::move(*cur);
          }
        });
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
