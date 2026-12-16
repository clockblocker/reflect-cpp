#ifndef RFL_PARSING_VARIANT_PROBE_STATE_HPP_
#define RFL_PARSING_VARIANT_PROBE_STATE_HPP_

#include "../Result.hpp"

namespace rfl::parsing {

/// Thread-local state for zero-allocation untagged-variant probing.
///
/// Kept strictly internal to rfl::parsing (never intercepting public
/// rfl::error(...)) so deserialized Error payloads in ParserResult and user
/// Reflector/from_reflection/Validator code are never altered.
///
/// When an untagged variant with >1 alternative probes alternatives,
/// probe_depth > 0 allows built-in readers and parsers to return empty Errors
/// without heap allocation; if all alternatives fail, the outermost variant
/// runs a cold diagnostic pass under VariantDiagnosticGuard so Error::what()
/// and Error::details() are bit-for-bit identical.
struct VariantProbeState {
  unsigned int probe_depth = 0;
  unsigned int diagnostic_depth = 0;
};

inline thread_local VariantProbeState variant_probe_state_{};

inline bool variant_probe_suppress_errors() noexcept {
  return variant_probe_state_.probe_depth > 0 &&
         variant_probe_state_.diagnostic_depth == 0;
}

inline bool variant_probe_is_diagnosing() noexcept {
  return variant_probe_state_.diagnostic_depth > 0;
}

inline Unexpected<Error> probe_error(const char* _msg) noexcept {
  if (variant_probe_suppress_errors()) [[unlikely]] {
    return rfl::error(Error());
  }
  return rfl::error(Error(_msg));
}

class VariantProbeGuard {
 public:
  VariantProbeGuard() noexcept { ++variant_probe_state_.probe_depth; }

  ~VariantProbeGuard() noexcept { --variant_probe_state_.probe_depth; }

  VariantProbeGuard(const VariantProbeGuard&) = delete;
  VariantProbeGuard& operator=(const VariantProbeGuard&) = delete;
};

class VariantDiagnosticGuard {
 public:
  VariantDiagnosticGuard() noexcept { ++variant_probe_state_.diagnostic_depth; }

  ~VariantDiagnosticGuard() noexcept {
    --variant_probe_state_.diagnostic_depth;
  }

  VariantDiagnosticGuard(const VariantDiagnosticGuard&) = delete;
  VariantDiagnosticGuard& operator=(const VariantDiagnosticGuard&) = delete;
};

class VariantProbeSuspendGuard {
 public:
  VariantProbeSuspendGuard() noexcept : saved_(variant_probe_state_) {
    if (saved_.probe_depth != 0 || saved_.diagnostic_depth != 0) [[unlikely]] {
      variant_probe_state_ = VariantProbeState{};
    }
  }

  ~VariantProbeSuspendGuard() noexcept {
    if (saved_.probe_depth != 0 || saved_.diagnostic_depth != 0) [[unlikely]] {
      variant_probe_state_ = saved_;
    }
  }

  VariantProbeSuspendGuard(const VariantProbeSuspendGuard&) = delete;
  VariantProbeSuspendGuard& operator=(const VariantProbeSuspendGuard&) = delete;

 private:
  VariantProbeState saved_;
};

}  // namespace rfl::parsing

#endif
