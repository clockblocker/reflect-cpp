#ifndef RFL_INTERNAL_ERROR_HPP_
#define RFL_INTERNAL_ERROR_HPP_

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "cold.hpp"

namespace rfl::internal {

/// Describes a single failure contained in an Error: where it occurred and
/// what went wrong.
struct ErrorDetail {
  /// A field name or an array index.
  using PathSegment = std::variant<std::string, size_t>;

  /// The location of the failure, starting from the root of the value being
  /// read. Field names are spelled as they appear in the input, that is, after
  /// processors such as rfl::SnakeCaseToCamelCase have been applied. An empty
  /// path refers to the root value itself.
  std::vector<PathSegment> path;

  /// The message describing the failure, without the "Failed to parse field
  /// '...': " prefixes that Error::what() contains for every level of nesting.
  std::string message;

  bool operator==(const ErrorDetail&) const = default;
};

struct ErrorAccess;

/// Defines the error class to be returned when something went wrong.
/// This is used throughout reflect-cpp for error handling.
class Error {
 public:
  /// Default constructor - creates an empty error.
  Error() = default;

  /// Constructs an error with a message (copy).
  /// @param _what The error message describing what went wrong
  Error(const std::string& _what) : what_(_what) {}

  /// Constructs an error with a message (move).
  /// @param _what The error message describing what went wrong (will be moved)
  Error(std::string&& _what) : what_(std::move(_what)) {}

  /// Constructs an error with a message and the individual failures it
  /// summarizes.
  /// @param _what The error message describing what went wrong
  /// @param _details The individual failures, see details()
  Error(std::string _what, std::vector<ErrorDetail> _details)
      : what_(std::move(_what)),
        details_(make_optional_details(std::move(_details))) {}

  /// Destructor.
  ~Error() = default;

  /// Copy constructor.
  /// @param e The error to copy from
  Error(const Error& e) = default;

  /// Move constructor.
  /// @param e The error to move from
  Error(Error&& e) noexcept = default;

  /// Copy assignment operator.
  /// @param _other The error to copy from
  /// @return Reference to this error
  Error& operator=(const Error& _other) = default;

  /// Move assignment operator.
  /// @param _other The error to move from
  /// @return Reference to this error
  Error& operator=(Error&& _other) noexcept = default;

  /// Returns the error message, equivalent to .what() in std::exception.
  const std::string& what() const& { return what_; }
  /// Moves the error message out of Error object and leaves what_ in a moved
  /// from state
  std::string what() && { return std::move(what_); }

  /// Returns the individual failures summarized by what(), each with the
  /// location at which it occurred. An error that was constructed from a
  /// message only is reported as a single failure at the root.
  std::vector<ErrorDetail> details() const& {
    if (!details_.has_value()) {
      return {ErrorDetail{.path = {}, .message = what_}};
    }
    return to_public_details(*details_);
  }

  /// Moves the individual failures out of the Error object and leaves it in a
  /// moved from state.
  std::vector<ErrorDetail> details() && {
    if (!details_.has_value()) {
      return {ErrorDetail{.path = {}, .message = std::move(what_)}};
    }
    auto result = std::move(*details_);
    reverse_paths(result);
    return result;
  }

 private:
  friend struct ErrorAccess;
  /// Either nothing or a heap-allocated vector of details, deep-copied along
  /// with the Error. Holding nothing is the common case: it means that the
  /// Error is just its message, and it does not allocate.
  ///
  /// Errors are created and destroyed in many places, mostly as part of
  /// rfl::Result. Deleting and copying the details out of line keeps that code
  /// small, which matters for the performance of successful reads.
  class OptionalDetails {
   public:
    /// Holds nothing.
    OptionalDetails() = default;

    /// Holds a heap-allocated vector containing _details.
    explicit OptionalDetails(std::vector<ErrorDetail>&& _details)
        : ptr_(new std::vector<ErrorDetail>(std::move(_details))) {}

    /// Holds a copy of the details _other holds, if any.
    OptionalDetails(const OptionalDetails& _other) : ptr_(copy(_other.ptr_)) {}

    OptionalDetails(OptionalDetails&&) noexcept = default;

    /// Holds a copy of the details _other holds, if any.
    OptionalDetails& operator=(const OptionalDetails& _other) {
      ptr_ = copy(_other.ptr_);
      return *this;
    }

    OptionalDetails& operator=(OptionalDetails&&) noexcept = default;

    bool has_value() const { return ptr_ != nullptr; }

    /// Must only be called if has_value() is true.
    const std::vector<ErrorDetail>& operator*() const { return *ptr_; }

    /// Must only be called if has_value() is true.
    std::vector<ErrorDetail>& operator*() { return *ptr_; }

   private:
    struct Delete {
      RFL_COLD void operator()(std::vector<ErrorDetail>* _ptr) const {
        delete _ptr;
      }
    };

    using Ptr = std::unique_ptr<std::vector<ErrorDetail>, Delete>;

    RFL_COLD static Ptr copy(const Ptr& _ptr) {
      return _ptr ? Ptr(new std::vector<ErrorDetail>(*_ptr)) : nullptr;
    }

    Ptr ptr_;
  };

  RFL_COLD static void reverse_paths(std::vector<ErrorDetail>& _details) {
    for (auto& detail : _details) {
      std::reverse(detail.path.begin(), detail.path.end());
    }
  }

  RFL_COLD static OptionalDetails make_optional_details(
      std::vector<ErrorDetail>&& _details) {
    if (_details.empty()) {
      return OptionalDetails();
    }
    reverse_paths(_details);
    return OptionalDetails(std::move(_details));
  }

  RFL_COLD static std::vector<ErrorDetail> to_public_details(
      const std::vector<ErrorDetail>& _reversed) {
    std::vector<ErrorDetail> result;
    result.reserve(_reversed.size());
    for (const auto& detail : _reversed) {
      result.push_back(ErrorDetail{
          .path = std::vector<ErrorDetail::PathSegment>(detail.path.rbegin(),
                                                        detail.path.rend()),
          .message = detail.message});
    }
    return result;
  }

 private:
  /// Documents what went wrong
  std::string what_;

  /// The individual failures summarized by what_. Holds nothing, unless what_
  /// was assembled from failures at nested locations. Stored with each
  /// detail's path in leaf-to-root order so wrapping errors during unwinding
  /// appends segments in O(1) amortized time instead of inserting at the front.
  OptionalDetails details_;
};

/// Internal helpers operating directly on Error's reversed-path detail storage
/// so parsing wrappers and error aggregation avoid O(D^2) path shifting or
/// repeated reversal across nesting levels.
struct ErrorAccess {
  RFL_COLD static Error from_reversed_details(
      std::string _what, std::vector<ErrorDetail> _reversed_details) {
    Error err(std::move(_what));
    if (!_reversed_details.empty()) {
      err.details_ = Error::OptionalDetails(std::move(_reversed_details));
    }
    return err;
  }

  static size_t detail_count(const Error& _err) {
    return _err.details_.has_value() ? (*_err.details_).size() : 1;
  }

  RFL_COLD static void append_reversed_details(
      Error&& _err, std::vector<ErrorDetail>& _out) {
    if (!_err.details_.has_value()) {
      _out.push_back(
          ErrorDetail{.path = {}, .message = std::move(_err.what_)});
      return;
    }
    for (auto& detail : *_err.details_) {
      _out.push_back(std::move(detail));
    }
  }

  RFL_COLD static void prepend_path_segment(
      Error& _err, const std::string_view _prefix,
      const ErrorDetail::PathSegment& _segment) {
    if (!_err.details_.has_value()) {
      std::vector<ErrorDetail> details;
      details.push_back(
          ErrorDetail{.path = {_segment}, .message = _err.what_});
      _err.details_ = Error::OptionalDetails(std::move(details));
    } else {
      for (auto& detail : *_err.details_) {
        detail.path.push_back(_segment);
      }
    }
    if (!_prefix.empty()) {
      _err.what_.insert(0, _prefix.data(), _prefix.size());
    }
  }

  RFL_COLD static void prepend_prefix(Error& _err,
                                      const std::string_view _prefix) {
    if (_prefix.empty()) {
      return;
    }
    _err.what_.insert(0, _prefix.data(), _prefix.size());
    if (_err.details_.has_value()) {
      for (auto& detail : *_err.details_) {
        if (detail.path.empty()) {
          detail.message.insert(0, _prefix.data(), _prefix.size());
        }
      }
    }
  }
};

}  // namespace rfl::internal

#endif
