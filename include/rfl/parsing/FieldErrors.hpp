#ifndef RFL_PARSING_FIELDERRORS_HPP_
#define RFL_PARSING_FIELDERRORS_HPP_

#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../internal/fail_fast_v.hpp"
#include "to_single_error_message.hpp"
#include "variant_probe_state.hpp"

namespace rfl::parsing {

class FirstFieldError {
 public:
  bool should_stop() const noexcept { return error_.has_value(); }

  void reserve(std::size_t) noexcept {}

  void mark_suppressed_failure() noexcept {
    if (!error_) {
      error_.emplace();
    }
  }

  void emplace_back(Error _err) {
    if (!error_) {
      error_.emplace(std::move(_err));
    }
  }

  std::optional<Error> error() && noexcept { return std::move(error_); }

 private:
  std::optional<Error> error_;
};

class CollectedFieldErrors {
 public:
  bool should_stop() const noexcept { return suppressed_failure_; }

  void reserve(const std::size_t _n) {
    if (!suppressed_failure_ && !variant_probe_suppress_errors()) {
      errors_.reserve(_n);
    }
  }

  void mark_suppressed_failure() noexcept { suppressed_failure_ = true; }

  void emplace_back(Error _err) {
    if (variant_probe_suppress_errors()) [[unlikely]] {
      suppressed_failure_ = true;
      return;
    }
    errors_.emplace_back(std::move(_err));
  }

  bool empty() const noexcept {
    return !suppressed_failure_ && errors_.empty();
  }

  std::size_t size() const noexcept {
    return suppressed_failure_ ? 1 : errors_.size();
  }

  std::optional<Error> to_optional_error() && {
    if (suppressed_failure_) [[unlikely]] {
      return Error();
    }
    if (!errors_.empty()) [[unlikely]] {
      return to_single_error(std::move(errors_));
    }
    return std::nullopt;
  }

 private:
  std::vector<Error> errors_;
  bool suppressed_failure_ = false;
};

template <class ProcessorsType>
using FieldErrors = std::conditional_t<internal::fail_fast_v<ProcessorsType>,
                                       FirstFieldError, CollectedFieldErrors>;

template <class ProcessorsType>
bool should_stop_on_field_error(
    const FieldErrors<ProcessorsType>& errors) noexcept {
  return errors.should_stop();
}

}  // namespace rfl::parsing

#endif
