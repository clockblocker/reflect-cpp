#ifndef RFL_RPC_VALIDATION_HPP_
#define RFL_RPC_VALIDATION_HPP_

#include <concepts>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../Size.hpp"
#include "../Validator.hpp"
#include "../comparisons.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/ptr_named_tuple_t.hpp"
#include "../named_tuple_t.hpp"
#include "Types.hpp"

namespace rfl::rpc {

/// A single step in a field path: a wire-cased field name or a 0-based array
/// index. Matches `rfl::ErrorDetail::PathSegment` and Standard Schema v1's
/// path segment representation.
using PathSegment = rfl::ErrorDetail::PathSegment;

/// A single structured validation issue (`{ message, path }`), matching
/// Standard Schema v1's issue shape. `path` uses wire-cased field names
/// (post-processors such as `rfl::SnakeCaseToCamelCase`) and 0-based array
/// indices, or `{}` for root-level issues.
struct Issue {
  std::string message{};
  std::vector<PathSegment> path{};

  bool operator==(const Issue&) const = default;
};

/// Converts every structured failure in `_err` into an `Issue`, preserving
/// wire-cased field names and array indices. Guarantees a non-empty vector.
inline std::vector<Issue> issues_from(rfl::Error&& _err) {
  std::string fallback = _err.what();
  auto details = std::move(_err).details();
  std::vector<Issue> out;
  out.reserve(details.empty() ? 1U : details.size());
  for (auto& detail : details) {
    out.push_back(Issue{.message = std::move(detail.message),
                        .path = std::move(detail.path)});
  }
  if (out.empty()) {
    out.push_back(Issue{
        .message = fallback.empty() ? std::string("Invalid params")
                                    : std::move(fallback),
        .path = {},
    });
  }
  return out;
}

inline std::vector<Issue> issues_from(const rfl::Error& _err) {
  const auto details = _err.details();
  std::vector<Issue> out;
  out.reserve(details.empty() ? 1U : details.size());
  for (const auto& detail : details) {
    out.push_back(Issue{.message = detail.message, .path = detail.path});
  }
  if (out.empty()) {
    const std::string& fallback = _err.what();
    out.push_back(Issue{
        .message = fallback.empty() ? std::string("Invalid params") : fallback,
        .path = {},
    });
  }
  return out;
}

/// Builds an `rfl::Unexpected<rfl::Error>` from structured `ErrorDetail`s,
/// preserving exact paths while summarizing messages with `"; "`.
inline rfl::Unexpected<rfl::Error> details_error(
    std::vector<rfl::ErrorDetail> _details) {
  std::string what;
  for (const auto& detail : _details) {
    if (!what.empty()) what += "; ";
    what += detail.message;
  }
  if (what.empty()) {
    what = "Invalid params";
  }
  return rfl::error(rfl::Error(std::move(what), std::move(_details)));
}

/// Standard structured validation failure carrying one or more field-pointed
/// `Issue`s.
///
/// Declaring `rfl::rpc::InvalidParams` in a `rfl::rpc::Procedure`'s error list
/// causes `rfl::rpc::Router` to automatically map decode and two-stage `check`
/// errors into `InvalidParams` (unless overridden by `Router::on_decode_error`).
///
/// - On JSON-RPC 2.0 (`<rfl/rpc/jsonrpc.hpp>`), emits error code `-32602`
///   (`Invalid params`) with `{"_tag":"InvalidParams","issues":[...]}` in
///   `error.data`.
/// - On Effect v4 (`<rfl/rpc/effect.hpp>`), emits a typed `Cause::Fail` with
///   `{"_tag":"InvalidParams","issues":[...]}`.
struct InvalidParams {
  rfl::Validator<std::vector<Issue>, rfl::Size<rfl::Minimum<1>>> issues;

  static InvalidParams from_issues(
      std::vector<Issue> _issues,
      std::string _fallback_message = "Invalid params") {
    if (_issues.empty()) {
      _issues.push_back(
          Issue{.message = std::move(_fallback_message), .path = {}});
    }
    auto validated = decltype(issues)::from_value(std::move(_issues));
    return InvalidParams{.issues = std::move(*validated)};
  }

  static InvalidParams from_error(rfl::Error&& _err) {
    return from_issues(issues_from(std::move(_err)));
  }

  static InvalidParams from_error(const rfl::Error& _err) {
    return from_issues(issues_from(_err));
  }

  std::string summary() const {
    std::string out;
    for (const auto& issue : issues.value()) {
      if (!out.empty()) out += "; ";
      out += issue.message;
    }
    return out.empty() ? std::string("Invalid params") : out;
  }

  bool operator==(const InvalidParams& _other) const {
    return issues.value() == _other.issues.value();
  }
};

template <>
struct ErrorTraits<InvalidParams> {
  static int code(const InvalidParams&) noexcept { return -32602; }
  static std::string message(const InvalidParams& _err) {
    return _err.summary();
  }
};

namespace internal {

template <class Struct, rfl::internal::StringLiteral Field>
inline constexpr bool has_cpp_field_v =
    rfl::internal::ptr_named_tuple_t<Struct>::Names::template contains<Field>();

}  // namespace internal

/// Resolves a C++ struct's member name `Field` to its wire spelling under
/// `WirePs...` (e.g. `rfl::SnakeCaseToCamelCase` or out-of-band
/// `rfl::Metadata<Struct>` renames) at compile time. Fails to compile if
/// `Field` is not a member of `Struct`.
template <class Struct, rfl::internal::StringLiteral Field, class... WirePs>
  requires(internal::has_cpp_field_v<Struct, Field>)
constexpr std::string_view wire_name() noexcept {
  using CppNames = typename rfl::internal::ptr_named_tuple_t<Struct>::Names;
  using WireNames = typename rfl::named_tuple_t<Struct, WirePs...>::Names;
  static_assert(
      CppNames::num_fields_ == WireNames::num_fields_,
      "rfl::rpc::wire_name requires processors that preserve field count.");
  constexpr auto index = CppNames::template value_of<Field>();
  return decltype(WireNames::template name_of<index>())::name_view();
}

namespace internal {

template <class T>
struct UnwrapField {
  using type = std::remove_cvref_t<T>;
};

template <class T>
using unwrap_field_t = typename UnwrapField<std::remove_cvref_t<T>>::type;

template <class T>
struct UnwrapField<std::optional<T>> {
  using type = unwrap_field_t<T>;
};

template <class T>
  requires requires { typename T::ReflectionType; } &&
           (!std::same_as<T, std::remove_cvref_t<typename T::ReflectionType>>)
struct UnwrapField<T> {
  using type = unwrap_field_t<typename T::ReflectionType>;
};

template <class T>
  requires(!requires { typename T::ReflectionType; }) &&
          (!requires { typename T::element_type; }) &&
          requires { typename T::Type; } &&
          (!std::same_as<T, std::remove_cvref_t<typename T::Type>>) &&
          requires(const T& _v) { _v.value(); }
struct UnwrapField<T> {
  using type = unwrap_field_t<typename T::Type>;
};

template <class T>
  requires(!requires { typename T::ReflectionType; }) &&
          requires { typename T::element_type; } &&
          (!std::same_as<T, std::remove_cvref_t<typename T::element_type>>)
struct UnwrapField<T> {
  using type = unwrap_field_t<typename T::element_type>;
};

template <class T>
  requires(!requires { typename T::ReflectionType; }) &&
          (!requires { typename T::Type; }) &&
          (!requires { typename T::element_type; }) &&
          requires(const T& _v) {
            typename std::remove_cvref_t<decltype(_v.ptr())>::element_type;
            _v.get();
          } &&
          (!std::same_as<
              T, std::remove_cvref_t<typename std::remove_cvref_t<
                     decltype(std::declval<const T&>().ptr())>::element_type>>)
struct UnwrapField<T> {
  using type = unwrap_field_t<typename std::remove_cvref_t<
      decltype(std::declval<const T&>().ptr())>::element_type>;
};

template <class Struct, rfl::internal::StringLiteral Field>
  requires(has_cpp_field_v<Struct, Field>)
using unwrapped_member_t = unwrap_field_t<std::remove_pointer_t<
    rfl::tuple_element_t<
        rfl::internal::ptr_named_tuple_t<Struct>::Names::template value_of<
            Field>(),
        typename rfl::internal::ptr_named_tuple_t<Struct>::Values>>>;

template <class Seq>
using unwrapped_element_t =
    unwrap_field_t<typename unwrap_field_t<Seq>::value_type>;

}  // namespace internal

/// Non-owning scoped view into a `FieldIssues` collector rooted at a nested
/// struct or sequence element. Supports arbitrarily nested `.at<"field">()`
/// and `.at<"array">(index)` chains with compile-time field checking.
template <class Target, class... WirePs>
class ScopedFieldIssues {
 public:
  ScopedFieldIssues(std::vector<rfl::ErrorDetail>& _details,
                    std::vector<PathSegment> _prefix)
      : details_(&_details), prefix_(std::move(_prefix)) {}

  /// Records an issue directly at this scoped path (e.g. an element of a
  /// `std::vector<std::string>` reached via `.at<"tags">(i).add("...")`).
  ScopedFieldIssues& add(std::string _message) {
    details_->push_back(rfl::ErrorDetail{.path = prefix_,
                                         .message = std::move(_message)});
    return *this;
  }

  /// Records an issue on compile-time-checked field `Field` of `Target`,
  /// resolved through `WirePs...`.
  template <rfl::internal::StringLiteral Field>
    requires(internal::has_cpp_field_v<Target, Field>)
  ScopedFieldIssues& add(std::string _message) {
    std::vector<PathSegment> full = prefix_;
    full.emplace_back(std::string(wire_name<Target, Field, WirePs...>()));
    details_->push_back(rfl::ErrorDetail{.path = std::move(full),
                                         .message = std::move(_message)});
    return *this;
  }

  /// Descends into a nested struct field `Field` of `Target`.
  template <rfl::internal::StringLiteral Field>
    requires(internal::has_cpp_field_v<Target, Field>)
  auto at() const {
    using MemberT = internal::unwrapped_member_t<Target, Field>;
    std::vector<PathSegment> next = prefix_;
    next.emplace_back(std::string(wire_name<Target, Field, WirePs...>()));
    return ScopedFieldIssues<MemberT, WirePs...>(*details_, std::move(next));
  }

  /// Descends into element `_index` of a sequence field `Field` of `Target`.
  template <rfl::internal::StringLiteral Field>
    requires(internal::has_cpp_field_v<Target, Field>)
  auto at(const std::size_t _index) const {
    using MemberT = internal::unwrapped_member_t<Target, Field>;
    using ElemT = internal::unwrapped_element_t<MemberT>;
    std::vector<PathSegment> next = prefix_;
    next.emplace_back(std::string(wire_name<Target, Field, WirePs...>()));
    next.emplace_back(_index);
    return ScopedFieldIssues<ElemT, WirePs...>(*details_, std::move(next));
  }

  /// Descends into element `_index` when `Target` itself is a sequence.
  auto index(const std::size_t _index) const {
    using ElemT = internal::unwrapped_element_t<Target>;
    std::vector<PathSegment> next = prefix_;
    next.emplace_back(_index);
    return ScopedFieldIssues<ElemT, WirePs...>(*details_, std::move(next));
  }

 private:
  std::vector<rfl::ErrorDetail>* details_;
  std::vector<PathSegment> prefix_;
};

/// Compile-time-checked builder for structured field validation issues on
/// `Struct` under wire processors `WirePs...`.
///
/// Example:
/// ```cpp
/// rfl::rpc::FieldIssues<CopyRequest, rfl::SnakeCaseToCamelCase> issues;
/// issues.at<"files">(2).add<"input_file">("file does not exist");
/// if (!issues.empty()) return std::move(issues).to_invalid_params();
/// ```
template <class Struct, class... WirePs>
class FieldIssues {
 public:
  /// Records an issue on compile-time-checked field `Field` of `Struct`.
  template <rfl::internal::StringLiteral Field>
    requires(internal::has_cpp_field_v<Struct, Field>)
  FieldIssues& add(std::string _message) {
    details_.push_back(rfl::ErrorDetail{
        .path = {std::string(wire_name<Struct, Field, WirePs...>())},
        .message = std::move(_message)});
    return *this;
  }

  /// Records a root-level issue (path `[]`, e.g. cross-field constraint).
  FieldIssues& add_root(std::string _message) {
    details_.push_back(
        rfl::ErrorDetail{.path = {}, .message = std::move(_message)});
    return *this;
  }

  /// Descends into a nested struct field `Field` of `Struct`.
  template <rfl::internal::StringLiteral Field>
    requires(internal::has_cpp_field_v<Struct, Field>)
  auto at() {
    using MemberT = internal::unwrapped_member_t<Struct, Field>;
    return ScopedFieldIssues<MemberT, WirePs...>(
        details_, {std::string(wire_name<Struct, Field, WirePs...>())});
  }

  /// Descends into element `_index` of a sequence field `Field` of `Struct`.
  template <rfl::internal::StringLiteral Field>
    requires(internal::has_cpp_field_v<Struct, Field>)
  auto at(const std::size_t _index) {
    using MemberT = internal::unwrapped_member_t<Struct, Field>;
    using ElemT = internal::unwrapped_element_t<MemberT>;
    return ScopedFieldIssues<ElemT, WirePs...>(
        details_,
        {std::string(wire_name<Struct, Field, WirePs...>()), _index});
  }

  bool empty() const noexcept { return details_.empty(); }
  std::size_t size() const noexcept { return details_.size(); }

  const std::vector<rfl::ErrorDetail>& details() const noexcept {
    return details_;
  }

  /// Converts collected issues into `rfl::Unexpected<rfl::Error>` (preserving
  /// exact field paths for two-stage `Router::add(check, act)` checks).
  rfl::Unexpected<rfl::Error> to_error() && {
    return details_error(std::move(details_));
  }

  rfl::Unexpected<rfl::Error> to_error() const& {
    return details_error(details_);
  }

  /// Converts collected issues into `std::vector<Issue>`.
  std::vector<Issue> to_issues() && {
    std::vector<Issue> out;
    out.reserve(details_.size());
    for (auto& detail : details_) {
      out.push_back(Issue{.message = std::move(detail.message),
                          .path = std::move(detail.path)});
    }
    return out;
  }

  std::vector<Issue> to_issues() const& {
    std::vector<Issue> out;
    out.reserve(details_.size());
    for (const auto& detail : details_) {
      out.push_back(Issue{.message = detail.message, .path = detail.path});
    }
    return out;
  }

  /// Converts collected issues directly into `InvalidParams`.
  InvalidParams to_invalid_params() && {
    return InvalidParams::from_issues(std::move(*this).to_issues());
  }

  InvalidParams to_invalid_params() const& {
    return InvalidParams::from_issues(to_issues());
  }

 private:
  std::vector<rfl::ErrorDetail> details_{};
};

/// Shorthand for a single compile-time-checked field `rfl::Unexpected<rfl::Error>`
/// (for two-stage `check` functions returning `rfl::Result<Checked>`).
template <class Struct, rfl::internal::StringLiteral Field, class... WirePs>
  requires(internal::has_cpp_field_v<Struct, Field>)
rfl::Unexpected<rfl::Error> field_error(std::string _message) {
  FieldIssues<Struct, WirePs...> issues;
  issues.template add<Field>(std::move(_message));
  return std::move(issues).to_error();
}

/// Shorthand for a single compile-time-checked field `InvalidParams` failure
/// (for returning directly from a `Procedure::OutcomeType` handler).
template <class Struct, rfl::internal::StringLiteral Field, class... WirePs>
  requires(internal::has_cpp_field_v<Struct, Field>)
InvalidParams invalid_field(std::string _message) {
  FieldIssues<Struct, WirePs...> issues;
  issues.template add<Field>(std::move(_message));
  return std::move(issues).to_invalid_params();
}

}  // namespace rfl::rpc

#endif
