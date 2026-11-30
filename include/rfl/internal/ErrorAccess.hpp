#ifndef RFL_INTERNAL_ERRORACCESS_HPP_
#define RFL_INTERNAL_ERRORACCESS_HPP_

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Error.hpp"
#include "cold.hpp"

namespace rfl::internal {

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

  static std::size_t detail_count(const Error& _err) {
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
