#ifndef RFL_INTERNAL_ERROR_HPP_
#define RFL_INTERNAL_ERROR_HPP_

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "../common.hpp"
#include "cold.hpp"

namespace rfl::parsing {
class ErrorTreeAccess;
}  // namespace rfl::parsing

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

/// Defines the error class to be returned when something went wrong.
/// This is used throughout reflect-cpp for error handling.
class Error {
 public:
  struct Storage;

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
  RFL_API Error(std::string _what, std::vector<ErrorDetail> _details);

  /// Destructor.
  ~Error() = default;

  /// Copy constructor.
  /// @param e The error to copy from
  Error(const Error& e)
      : what_(e.what_),
        storage_(e.storage_ ? copy_storage(e.storage_) : nullptr) {}

  /// Move constructor.
  /// @param e The error to move from
  Error(Error&& e) noexcept = default;

  /// Copy assignment operator (strong exception safety).
  /// @param _other The error to copy from
  /// @return Reference to this error
  Error& operator=(const Error& _other) {
    if (this != &_other) {
      StoragePtr next_storage =
          _other.storage_ ? copy_storage(_other.storage_) : nullptr;
      std::string next_what = _other.what_;
      what_ = std::move(next_what);
      storage_ = std::move(next_storage);
    }
    return *this;
  }

  /// Move assignment operator.
  /// @param _other The error to move from
  /// @return Reference to this error
  Error& operator=(Error&& _other) noexcept = default;

  /// Returns the error message, equivalent to .what() in std::exception.
  const std::string& what() const& {
    if (storage_) [[unlikely]] {
      return materialize_what_const();
    }
    return what_;
  }

  /// Moves the error message out of Error object and leaves what_ in a moved
  /// from state.
  std::string what() && {
    if (storage_) [[unlikely]] {
      return materialize_what_move();
    }
    return std::move(what_);
  }

  /// Returns the individual failures summarized by what(), each with the
  /// location at which it occurred. An error that was constructed from a
  /// message only is reported as a single failure at the root.
  std::vector<ErrorDetail> details() const& {
    if (!storage_) {
      return {ErrorDetail{.path = {}, .message = what_}};
    }
    return materialize_details_const();
  }

  /// Moves the individual failures out of the Error object and leaves it in a
  /// moved from state.
  std::vector<ErrorDetail> details() && {
    if (!storage_) {
      return {ErrorDetail{.path = {}, .message = std::move(what_)}};
    }
    return materialize_details_move();
  }

 private:
  friend class ::rfl::parsing::ErrorTreeAccess;

  struct StorageDelete {
    RFL_API RFL_COLD void operator()(Storage* _ptr) const noexcept;
  };

  using StoragePtr = std::unique_ptr<Storage, StorageDelete>;

  explicit Error(StoragePtr&& _storage) noexcept
      : storage_(std::move(_storage)) {}

  RFL_API RFL_COLD static StoragePtr copy_storage(const StoragePtr& _ptr);
  RFL_API RFL_COLD const std::string& materialize_what_const() const;
  RFL_API RFL_COLD std::string materialize_what_move();
  RFL_API RFL_COLD std::vector<ErrorDetail> materialize_details_const() const;
  RFL_API RFL_COLD std::vector<ErrorDetail> materialize_details_move();

  /// Documents what went wrong (empty when deferred inside `storage_`).
  std::string what_;

  /// Optional out-of-line details or deferred error tree. Null for root errors
  /// and never allocated on successful reads.
  StoragePtr storage_;
};

}  // namespace rfl::internal

#endif
