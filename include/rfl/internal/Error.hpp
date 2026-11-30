#ifndef RFL_INTERNAL_ERROR_HPP_
#define RFL_INTERNAL_ERROR_HPP_

#include <cstddef>
#include <memory>
#include <string>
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
  template <class Detail = ErrorDetail>
  Error(std::string _what, std::vector<ErrorDetail> _details)
      : what_(std::move(_what)),
        details_(make_optional_details<Detail>(std::move(_details))) {}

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
  template <class Detail = ErrorDetail>
  std::vector<Detail> details() const& {
    if (!details_.has_value()) {
      return {Detail{.path = {}, .message = what_}};
    }
    return to_public_details<Detail>(*details_);
  }

  /// Moves the individual failures out of the Error object and leaves it in a
  /// moved from state.
  template <class Detail = ErrorDetail>
  std::vector<Detail> details() && {
    if (!details_.has_value()) {
      return {Detail{.path = {}, .message = std::move(what_)}};
    }
    auto result = std::move(*details_);
    reverse_paths<Detail>(result);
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

  template <class Detail = ErrorDetail>
  RFL_COLD static void reverse_paths(std::vector<Detail>& _details) {
    for (auto& detail : _details) {
      const std::size_t n = detail.path.size();
      for (std::size_t i = 0; i < n / 2; ++i) {
        auto tmp = std::move(detail.path[i]);
        detail.path[i] = std::move(detail.path[n - 1 - i]);
        detail.path[n - 1 - i] = std::move(tmp);
      }
    }
  }

  template <class Detail = ErrorDetail>
  RFL_COLD static OptionalDetails make_optional_details(
      std::vector<Detail>&& _details) {
    if (_details.empty()) {
      return OptionalDetails();
    }
    reverse_paths(_details);
    return OptionalDetails(std::move(_details));
  }

  template <class Detail = ErrorDetail>
  RFL_COLD static std::vector<Detail> to_public_details(
      const std::vector<Detail>& _reversed) {
    std::vector<Detail> result;
    result.reserve(_reversed.size());
    for (const auto& detail : _reversed) {
      std::vector<typename Detail::PathSegment> path;
      path.reserve(detail.path.size());
      for (std::size_t i = detail.path.size(); i > 0; --i) {
        path.push_back(detail.path[i - 1]);
      }
      result.push_back(
          Detail{.path = std::move(path), .message = detail.message});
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

}  // namespace rfl::internal

#endif
