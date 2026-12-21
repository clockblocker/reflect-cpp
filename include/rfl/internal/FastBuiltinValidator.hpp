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

/// Closed tag for exact built-in validator constraints recognized by direct
/// codecs and diagnostics without pulling heavy validator headers into
/// unrelated translation units.
enum class BuiltinConstraintKind : unsigned char {
  None = 0,
  MinZeroInt = 1,
  MinZeroOther = 2,
  MinOneInt = 3,
  MinOneOther = 4,
  SizeMinOneInt = 5,
  SizeMinOneOther = 6,
};

template <class Constraint>
struct FastBuiltinConstraintKind {
  static constexpr BuiltinConstraintKind value = BuiltinConstraintKind::None;
};

/// Closed tag for exact concrete `rfl::Validator<T, V>` instantiations.
/// `*DiagOnly` variants match integral thresholds of non-`int` NTTP type (safe
/// for diagnostics which never cast a user `Validator` pointer); the non-`Diag`
/// variants match the exact concrete `int`-NTTP types so table-driven readers
/// preserve strict C++20 dynamic-type / aliasing validity.
enum class DirectKnownValidatorKind : unsigned char {
  None = 0,
  NonEmptyString = 1,
  NonEmptyStringDiagOnly = 2,
  NonNegI64 = 3,
  NonNegI64DiagOnly = 4,
};

template <class T>
struct DirectKnownValidatorTrait {
  static constexpr DirectKnownValidatorKind value =
      DirectKnownValidatorKind::None;
};

}  // namespace rfl::internal

#endif
