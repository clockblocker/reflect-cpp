#ifndef RFL_INTERNAL_FASTBUILTINVALIDATOR_HPP_
#define RFL_INTERNAL_FASTBUILTINVALIDATOR_HPP_

namespace rfl::internal {

/// Exact-type opt-in trait for built-in pure-predicate validators whose
/// `validate(T)` performs no value transformation/normalization and can be
/// checked directly via `check(const T&) noexcept` without constructing
/// intermediate `Result<T>` / `Error` objects.
///
/// Specialized ONLY on exact built-in template instantiations (never detected
/// via inherited member lookup) so derived user validators, normalizing
/// validators, or arbitrary user types with coincidental member names always
/// fall back to `ValidationType::validate`.
template <class Constraint>
struct FastBuiltinValidator {
  static constexpr bool kSupported = false;
};

}  // namespace rfl::internal

#endif
