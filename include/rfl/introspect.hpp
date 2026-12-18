#ifndef RFL_INTROSPECT_HPP_
#define RFL_INTROSPECT_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "Documentation.hpp"
#include "Metadata.hpp"
#include "NamedTuple.hpp"
#include "Processors.hpp"
#include "Result.hpp"
#include "Tuple.hpp"
#include "Validator.hpp"
#include "WireMetadata.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/default_if_missing_v.hpp"
#include "internal/flattened_field_docs.hpp"
#include "internal/is_named_tuple.hpp"
#include "internal/no_optionals_v.hpp"
#include "internal/ptr_named_tuple_t.hpp"
#include "named_tuple_t.hpp"

namespace rfl {

// Forward declarations of field wrappers so `<rfl/introspect.hpp>` remains
// lightweight when callers do not include every wrapper header.
template <class T>
struct Attribute;

template <class T>
struct Commented;

template <class T>
struct DefaultVal;

template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;

template <internal::StringLiteral _description, class T>
struct Description;

template <class T>
class ExtraFields;

template <class T>
class Omittable;

template <class T>
struct Positional;

template <class T>
struct Present;

template <internal::StringLiteral _name, class T>
struct Rename;

template <internal::StringLiteral _name, class T>
struct Short;

// Forward declarations of built-in validator constraint types so
// `<rfl/introspect.hpp>` extracts lossless bounds, size, composite, and regex
// constraints without pulling heavy headers like `<rfl/thirdparty/ctre.hpp>`.
template <auto _threshold>
struct EqualTo;

template <auto _threshold>
struct NotEqualTo;

template <auto _threshold>
struct Minimum;

template <auto _threshold>
struct ExclusiveMinimum;

template <auto _threshold>
struct Maximum;

template <auto _threshold>
struct ExclusiveMaximum;

template <class V>
struct Size;

template <class V>
struct CodePoints;

template <class C, class... Cs>
struct AnyOf;

template <class C, class... Cs>
struct OneOf;

template <internal::StringLiteral _regex, internal::StringLiteral _name>
struct PatternValidator;

namespace internal {

template <class T, bool _skip_serialization, bool _skip_deserialization>
class Skip;

template <class TupleA, class TupleB>
struct TupleTypeCat;

template <class... As, class... Bs>
struct TupleTypeCat<std::tuple<As...>, std::tuple<Bs...>> {
  using type = std::tuple<As..., Bs...>;
};

template <class TupleA, class TupleB>
using tuple_type_cat_t = typename TupleTypeCat<TupleA, TupleB>::type;

}  // namespace internal

/// Unwraps `rfl::Readonly<T>` to its underlying `rfl::NamedTuple`, leaving all
/// other types unchanged (cvref-stripped).
template <class T>
using unwrap_readonly_t = internal::readonly_unwrap_t<T>;

/// Wire key presence semantics of a reflected field.
enum class FieldPresence {
  /// Key must be present on the wire (plain `T` or `rfl::Present<T>`).
  Required,
  /// Key may be omitted and value may be `null` (`std::optional`,
  /// `std::unique_ptr`, `std::shared_ptr`).
  Optional,
  /// Key may be omitted via `rfl::Omittable<T>` (nullability depends on `T`).
  Omittable,
  /// Key may be omitted and falls back to its default (`rfl::DefaultVal<T>`,
  /// `rfl::DefaultIfMissing`, or `rfl::Metadata<T>` `default_if_missing`).
  DefaultVal,
};

/// Lightweight type tag passed when visiting validator constraints.
template <class C>
struct ConstraintTag {
  using type = C;
};

/// Lossless numeric validator threshold preserving full 64-bit signed, 64-bit
/// unsigned, and IEEE-754 double values without narrowing to `int`.
struct BoundValue {
  enum class Kind {
    SignedInt,
    UnsignedInt,
    Floating,
  };

  Kind kind = Kind::SignedInt;
  std::int64_t signed_val = 0;
  std::uint64_t unsigned_val = 0;
  double floating_val = 0.0;

  template <class V>
  static constexpr BoundValue from(const V _v) noexcept {
    using U = std::remove_cvref_t<V>;
    if constexpr (std::is_floating_point_v<U>) {
      return BoundValue{
          .kind = Kind::Floating,
          .signed_val = 0,
          .unsigned_val = 0,
          .floating_val = static_cast<double>(_v),
      };
    } else if constexpr (std::is_unsigned_v<U>) {
      return BoundValue{
          .kind = Kind::UnsignedInt,
          .signed_val = static_cast<std::int64_t>(_v),
          .unsigned_val = static_cast<std::uint64_t>(_v),
          .floating_val = static_cast<double>(_v),
      };
    } else {
      return BoundValue{
          .kind = Kind::SignedInt,
          .signed_val = static_cast<std::int64_t>(_v),
          .unsigned_val = static_cast<std::uint64_t>(_v),
          .floating_val = static_cast<double>(_v),
      };
    }
  }

  constexpr bool is_floating() const noexcept { return kind == Kind::Floating; }
  constexpr bool is_signed() const noexcept { return kind == Kind::SignedInt; }
  constexpr bool is_unsigned() const noexcept {
    return kind == Kind::UnsignedInt;
  }
  constexpr bool is_integer() const noexcept { return kind != Kind::Floating; }

  constexpr bool operator==(const BoundValue&) const noexcept = default;
};

/// Lossless comparison bounds collected from value, size, or code-point
/// validators.
struct NumericBounds {
  std::optional<BoundValue> minimum{};
  std::optional<BoundValue> exclusive_minimum{};
  std::optional<BoundValue> maximum{};
  std::optional<BoundValue> exclusive_maximum{};
  std::optional<BoundValue> equal_to{};
  std::optional<BoundValue> not_equal_to{};

  constexpr bool empty() const noexcept {
    return !minimum && !exclusive_minimum && !maximum && !exclusive_maximum &&
           !equal_to && !not_equal_to;
  }

  constexpr bool operator==(const NumericBounds&) const noexcept = default;
};

/// Non-templated summary of lossless constraints extracted from a validator or
/// field type (flattening top-level and nested `rfl::AllOf`, `rfl::Size`,
/// `rfl::CodePoints`, and `rfl::PatternValidator`).
struct FieldConstraints {
  NumericBounds value{};
  NumericBounds size{};
  NumericBounds code_points{};
  std::string_view pattern{};
  std::string_view pattern_name{};
  bool has_any_of = false;
  bool has_one_of = false;
  bool has_custom = false;

  constexpr bool empty() const noexcept {
    return value.empty() && size.empty() && code_points.empty() &&
           pattern.empty() && !has_any_of && !has_one_of && !has_custom;
  }

  constexpr bool operator==(const FieldConstraints&) const noexcept = default;
};

/// Discriminator for lossless runtime constraint trees (`rfl::ConstraintNode`).
enum class ConstraintKind {
  EqualTo,
  NotEqualTo,
  Minimum,
  ExclusiveMinimum,
  Maximum,
  ExclusiveMaximum,
  Size,
  CodePoints,
  Pattern,
  AllOf,
  AnyOf,
  OneOf,
  Custom,
};

/// Lossless runtime tree node preserving arbitrary nested composite validator
/// structures (`rfl::AllOf`, `rfl::AnyOf`, `rfl::OneOf`, `rfl::Size`,
/// `rfl::CodePoints`, `rfl::PatternValidator`, and custom validators).
struct ConstraintNode {
  ConstraintKind kind = ConstraintKind::Custom;
  std::optional<BoundValue> bound{};
  std::string_view pattern{};
  std::string_view pattern_name{};
  std::vector<ConstraintNode> children{};
};

namespace internal {

template <class C>
struct ExtractNumericBound {
  static constexpr void apply(NumericBounds&, bool& _has_any_of,
                              bool& _has_one_of, bool& _has_custom) noexcept {
    (void)_has_any_of;
    (void)_has_one_of;
    _has_custom = true;
  }
};

template <auto _v>
struct ExtractNumericBound<Minimum<_v>> {
  static constexpr void apply(NumericBounds& _b, bool&, bool&, bool&) noexcept {
    _b.minimum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractNumericBound<ExclusiveMinimum<_v>> {
  static constexpr void apply(NumericBounds& _b, bool&, bool&, bool&) noexcept {
    _b.exclusive_minimum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractNumericBound<Maximum<_v>> {
  static constexpr void apply(NumericBounds& _b, bool&, bool&, bool&) noexcept {
    _b.maximum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractNumericBound<ExclusiveMaximum<_v>> {
  static constexpr void apply(NumericBounds& _b, bool&, bool&, bool&) noexcept {
    _b.exclusive_maximum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractNumericBound<EqualTo<_v>> {
  static constexpr void apply(NumericBounds& _b, bool&, bool&, bool&) noexcept {
    _b.equal_to = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractNumericBound<NotEqualTo<_v>> {
  static constexpr void apply(NumericBounds& _b, bool&, bool&, bool&) noexcept {
    _b.not_equal_to = BoundValue::from(_v);
  }
};

template <class C, class... Cs>
struct ExtractNumericBound<AllOf<C, Cs...>> {
  static constexpr void apply(NumericBounds& _b, bool& _has_any_of,
                              bool& _has_one_of, bool& _has_custom) noexcept {
    ExtractNumericBound<C>::apply(_b, _has_any_of, _has_one_of, _has_custom);
    (ExtractNumericBound<Cs>::apply(_b, _has_any_of, _has_one_of, _has_custom),
     ...);
  }
};

template <class C, class... Cs>
struct ExtractNumericBound<AnyOf<C, Cs...>> {
  static constexpr void apply(NumericBounds&, bool& _has_any_of, bool&,
                              bool&) noexcept {
    _has_any_of = true;
  }
};

template <class C, class... Cs>
struct ExtractNumericBound<OneOf<C, Cs...>> {
  static constexpr void apply(NumericBounds&, bool&, bool& _has_one_of,
                              bool&) noexcept {
    _has_one_of = true;
  }
};

template <class C>
struct ExtractConstraint {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.has_custom = true;
  }
};

template <auto _v>
struct ExtractConstraint<Minimum<_v>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.value.minimum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractConstraint<ExclusiveMinimum<_v>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.value.exclusive_minimum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractConstraint<Maximum<_v>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.value.maximum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractConstraint<ExclusiveMaximum<_v>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.value.exclusive_maximum = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractConstraint<EqualTo<_v>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.value.equal_to = BoundValue::from(_v);
  }
};

template <auto _v>
struct ExtractConstraint<NotEqualTo<_v>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.value.not_equal_to = BoundValue::from(_v);
  }
};

template <class Inner>
struct ExtractConstraint<Size<Inner>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    ExtractNumericBound<Inner>::apply(_out.size, _out.has_any_of,
                                      _out.has_one_of, _out.has_custom);
  }
};

template <class Inner>
struct ExtractConstraint<CodePoints<Inner>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    ExtractNumericBound<Inner>::apply(_out.code_points, _out.has_any_of,
                                      _out.has_one_of, _out.has_custom);
  }
};

template <StringLiteral _regex, StringLiteral _name>
struct ExtractConstraint<PatternValidator<_regex, _name>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.pattern = _regex.string_view();
    _out.pattern_name = _name.string_view();
  }
};

template <class C, class... Cs>
struct ExtractConstraint<AllOf<C, Cs...>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    ExtractConstraint<C>::apply(_out);
    (ExtractConstraint<Cs>::apply(_out), ...);
  }
};

template <class C, class... Cs>
struct ExtractConstraint<AnyOf<C, Cs...>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.has_any_of = true;
  }
};

template <class C, class... Cs>
struct ExtractConstraint<OneOf<C, Cs...>> {
  static constexpr void apply(FieldConstraints& _out) noexcept {
    _out.has_one_of = true;
  }
};

template <class Tuple>
constexpr FieldConstraints extract_tuple_constraints() noexcept {
  FieldConstraints out{};
  if constexpr (std::tuple_size_v<Tuple> > 0) {
    [&]<std::size_t... _is>(std::index_sequence<_is...>) {
      (ExtractConstraint<std::tuple_element_t<_is, Tuple>>::apply(out), ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
  }
  return out;
}

template <class C>
struct DescribeConstraintNode {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::Custom};
  }
};

template <auto _v>
struct DescribeConstraintNode<Minimum<_v>> {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::Minimum,
                          .bound = BoundValue::from(_v)};
  }
};

template <auto _v>
struct DescribeConstraintNode<ExclusiveMinimum<_v>> {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::ExclusiveMinimum,
                          .bound = BoundValue::from(_v)};
  }
};

template <auto _v>
struct DescribeConstraintNode<Maximum<_v>> {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::Maximum,
                          .bound = BoundValue::from(_v)};
  }
};

template <auto _v>
struct DescribeConstraintNode<ExclusiveMaximum<_v>> {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::ExclusiveMaximum,
                          .bound = BoundValue::from(_v)};
  }
};

template <auto _v>
struct DescribeConstraintNode<EqualTo<_v>> {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::EqualTo,
                          .bound = BoundValue::from(_v)};
  }
};

template <auto _v>
struct DescribeConstraintNode<NotEqualTo<_v>> {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::NotEqualTo,
                          .bound = BoundValue::from(_v)};
  }
};

template <class Inner>
struct DescribeConstraintNode<Size<Inner>> {
  static ConstraintNode build() {
    ConstraintNode node{.kind = ConstraintKind::Size};
    node.children.push_back(DescribeConstraintNode<Inner>::build());
    return node;
  }
};

template <class Inner>
struct DescribeConstraintNode<CodePoints<Inner>> {
  static ConstraintNode build() {
    ConstraintNode node{.kind = ConstraintKind::CodePoints};
    node.children.push_back(DescribeConstraintNode<Inner>::build());
    return node;
  }
};

template <StringLiteral _regex, StringLiteral _name>
struct DescribeConstraintNode<PatternValidator<_regex, _name>> {
  static ConstraintNode build() {
    return ConstraintNode{.kind = ConstraintKind::Pattern,
                          .pattern = _regex.string_view(),
                          .pattern_name = _name.string_view()};
  }
};

template <class C, class... Cs>
struct DescribeConstraintNode<AllOf<C, Cs...>> {
  static ConstraintNode build() {
    ConstraintNode node{.kind = ConstraintKind::AllOf};
    node.children.reserve(1 + sizeof...(Cs));
    node.children.push_back(DescribeConstraintNode<C>::build());
    (node.children.push_back(DescribeConstraintNode<Cs>::build()), ...);
    return node;
  }
};

template <class C, class... Cs>
struct DescribeConstraintNode<AnyOf<C, Cs...>> {
  static ConstraintNode build() {
    ConstraintNode node{.kind = ConstraintKind::AnyOf};
    node.children.reserve(1 + sizeof...(Cs));
    node.children.push_back(DescribeConstraintNode<C>::build());
    (node.children.push_back(DescribeConstraintNode<Cs>::build()), ...);
    return node;
  }
};

template <class C, class... Cs>
struct DescribeConstraintNode<OneOf<C, Cs...>> {
  static ConstraintNode build() {
    ConstraintNode node{.kind = ConstraintKind::OneOf};
    node.children.reserve(1 + sizeof...(Cs));
    node.children.push_back(DescribeConstraintNode<C>::build());
    (node.children.push_back(DescribeConstraintNode<Cs>::build()), ...);
    return node;
  }
};

template <class Tuple, std::size_t... _is, class Fn>
constexpr void for_each_tuple_type_impl(std::index_sequence<_is...>, Fn&& _fn) {
  (_fn(ConstraintTag<std::tuple_element_t<_is, Tuple>>{}), ...);
}

template <class Tuple, class Fn>
constexpr void for_each_tuple_type(Fn&& _fn) {
  constexpr std::size_t kN = std::tuple_size_v<Tuple>;
  if constexpr (kN > 0) {
    for_each_tuple_type_impl<Tuple>(std::make_index_sequence<kN>{},
                                    std::forward<Fn>(_fn));
  } else {
    (void)_fn;
  }
}

}  // namespace internal

/// Recursively peels `reflect-cpp` field wrappers (`rfl::Omittable`,
/// `rfl::Present`, `std::optional`, `std::unique_ptr`, `std::shared_ptr`,
/// `rfl::DefaultVal`, `rfl::Description`, `rfl::Deprecated`, `rfl::Rename`,
/// `rfl::Positional`, `rfl::Short`, `rfl::Attribute`, `rfl::Commented`,
/// `rfl::Skip*`, `rfl::ExtraFields`, and `rfl::Validator`) to expose
/// presence, nullability, unwrapped value type, inline documentation, skip
/// flags, and attached validator constraints.
template <class T>
struct FieldTypeInfo {
  using RawType = std::remove_cvref_t<T>;
  using ValueType = RawType;
  using ValidatedType = RawType;
  using Constraints = std::tuple<>;

  static constexpr FieldPresence presence = FieldPresence::Required;
  static constexpr bool nullable = false;
  static constexpr bool has_validator = false;
  static constexpr bool is_extra_fields = false;
  static constexpr bool skip_read = false;
  static constexpr bool skip_write = false;
  static constexpr std::string_view inline_description = {};
  static constexpr std::string_view inline_deprecation_message = {};
};

template <class T>
  requires(!std::is_same_v<T, std::remove_cvref_t<T>>)
struct FieldTypeInfo<T> : FieldTypeInfo<std::remove_cvref_t<T>> {};

template <class T>
struct FieldTypeInfo<Omittable<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Omittable<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Omittable;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<Present<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Present<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Required;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<std::optional<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = std::optional<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = true;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T, class Deleter>
struct FieldTypeInfo<std::unique_ptr<T, Deleter>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = std::unique_ptr<T, Deleter>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = true;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<std::shared_ptr<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = std::shared_ptr<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = true;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<DefaultVal<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = DefaultVal<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::DefaultVal;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <internal::StringLiteral _description, class T>
struct FieldTypeInfo<Description<_description, T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Description<_description, T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      _description.string_view().empty() ? Inner::inline_description
                                         : _description.string_view();
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct FieldTypeInfo<Deprecated<_deprecation_message, _description, T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Deprecated<_deprecation_message, _description, T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      _description.string_view().empty() ? Inner::inline_description
                                         : _description.string_view();
  static constexpr std::string_view inline_deprecation_message =
      _deprecation_message.string_view().empty()
          ? Inner::inline_deprecation_message
          : _deprecation_message.string_view();
};

template <internal::StringLiteral _name, class T>
struct FieldTypeInfo<Rename<_name, T>> : FieldTypeInfo<T> {
  using RawType = Rename<_name, T>;
};

template <internal::StringLiteral _name, class T>
struct FieldTypeInfo<Short<_name, T>> : FieldTypeInfo<T> {
  using RawType = Short<_name, T>;
};

template <class T>
struct FieldTypeInfo<Positional<T>> : FieldTypeInfo<T> {
  using RawType = Positional<T>;
};

template <class T>
struct FieldTypeInfo<Attribute<T>> : FieldTypeInfo<T> {
  using RawType = Attribute<T>;
};

template <class T>
struct FieldTypeInfo<Commented<T>> : FieldTypeInfo<T> {
  using RawType = Commented<T>;
};

template <class T, bool _skip_serialization, bool _skip_deserialization>
struct FieldTypeInfo<
    internal::Skip<T, _skip_serialization, _skip_deserialization>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = internal::Skip<T, _skip_serialization, _skip_deserialization>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = _skip_deserialization || Inner::skip_read;
  static constexpr bool skip_write = _skip_serialization || Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<ExtraFields<T>> {
  using RawType = ExtraFields<T>;
  using ValueType = ExtraFields<T>;
  using ValidatedType = ExtraFields<T>;
  using Constraints = std::tuple<>;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = false;
  static constexpr bool has_validator = false;
  static constexpr bool is_extra_fields = true;
  static constexpr bool skip_read = false;
  static constexpr bool skip_write = false;
  static constexpr std::string_view inline_description = {};
  static constexpr std::string_view inline_deprecation_message = {};
};

template <class T, class V, class... Vs>
struct FieldTypeInfo<Validator<T, V, Vs...>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Validator<T, V, Vs...>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = Validator<T, V, Vs...>;
  using Constraints =
      internal::tuple_type_cat_t<std::tuple<V, Vs...>,
                                 typename Inner::Constraints>;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = true;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

/// Plain, non-templated runtime view of a reflected field's processed wire
/// name, pre-processor name, presence, nullability, skip flags, documentation,
/// and matched out-of-band `rfl::FieldMeta`.
///
/// Consumers (such as protocol catalog or documentation exporters) can pass
/// `const rfl::FieldInfo&` into non-templated formatting functions to avoid
/// instantiating per-field template specializations across large DTO surfaces.
struct FieldInfo {
  /// Zero-based index of this field in the processed `NamedTuple`.
  std::size_t index = 0;

  /// Processed wire name (after processors `Ps...`, `rfl::Rename`, and
  /// `rfl::Metadata<T>::fields` `rename`).
  std::string_view name{};

  /// Pre-processor C++ member name (or wire name for `NamedTuple` / synthetic
  /// processor fields).
  std::string_view raw_name{};

  /// Wire presence requirement for this field's key.
  FieldPresence presence = FieldPresence::Required;

  /// Whether explicit `null` is accepted for this field's value.
  bool nullable = false;

  /// Whether the field is wrapped in one or more `rfl::Validator`s.
  bool has_validator = false;

  /// Whether the field represents `rfl::ExtraFields<T>`.
  bool is_extra_fields = false;

  /// Whether deserialization skips this field (inline `rfl::Skip*` or
  /// `rfl::Metadata<T>::fields` `skip_read`).
  bool skip_read = false;

  /// Whether serialization skips this field (inline `rfl::Skip*` or
  /// `rfl::Metadata<T>::fields` `skip_write`).
  bool skip_write = false;

  /// Effective description (resolved under the active documentation policy:
  /// `rfl::Documentation<T, Catalog>` > `rfl::Metadata<T>` > `rfl::Flatten`
  /// substruct fallback > inline `rfl::Description` / `rfl::Deprecated`).
  std::string_view description{};

  /// Effective deprecation message (resolved under the active documentation
  /// policy: `rfl::Documentation<T, Catalog>` > `rfl::Metadata<T>` >
  /// `rfl::Flatten` substruct fallback > inline `rfl::Deprecated`).
  std::string_view deprecation_message{};

  /// Matched out-of-band `rfl::FieldMeta` entry (when active under the
  /// documentation policy), if any.
  std::optional<FieldMeta> metadata{};

  /// Lossless summary of validator constraints extracted from this field.
  FieldConstraints constraints{};

  /// Matched out-of-band `rfl::FieldWireMeta` entry, if any.
  std::optional<FieldWireMeta> wire_metadata{};

  /// Resolved out-of-band `rfl::FieldDoc` entry under the active documentation
  /// policy (including `rfl::Flatten<Sub>` fallback), if any.
  std::optional<FieldDoc> doc{};

  constexpr bool is_required() const noexcept {
    return presence == FieldPresence::Required;
  }

  constexpr bool is_optional() const noexcept {
    return presence != FieldPresence::Required;
  }

  constexpr bool is_deprecated() const noexcept {
    return !deprecation_message.empty();
  }
};

/// Typed descriptor passed to the visitor in `rfl::for_each_field<T, Ps...>`.
///
/// Inherits publicly from `rfl::FieldInfo`, so consumers can either inspect
/// compile-time type aliases (`OwnerType`, `FieldType`, `ValueType`,
/// `ValidatedType`, `Constraints`) or upcast to `const rfl::FieldInfo&` for
/// shared, non-templated runtime formatting.
template <class Owner, class RawFieldType, std::size_t Index>
struct FieldDescriptor : FieldInfo {
  using OwnerType = Owner;
  using FieldType = RawFieldType;
  using Info = FieldTypeInfo<RawFieldType>;
  using ValueType = typename Info::ValueType;
  using ValidatedType = typename Info::ValidatedType;
  using Constraints = typename Info::Constraints;

  static constexpr std::size_t field_index = Index;
  static constexpr bool field_has_validator = Info::has_validator;
  static constexpr bool field_is_extra_fields = Info::is_extra_fields;

  constexpr const FieldInfo& info() const noexcept { return *this; }

  /// Invokes `_fn(rfl::ConstraintTag<C>{})` for each validator constraint type
  /// `C` attached to this field.
  template <class Fn>
  static constexpr void for_each_constraint(Fn&& _fn) {
    internal::for_each_tuple_type<Constraints>(std::forward<Fn>(_fn));
  }
};

/// Extracts lossless flat `FieldConstraints` from either a wrapped field type
/// (e.g. `std::optional<rfl::Validator<...>>`), a bare `rfl::Validator`, or a
/// standalone constraint type (e.g. `rfl::Minimum<V>`, `rfl::Size<...>`,
/// `rfl::AllOf<...>`).
template <class T>
constexpr FieldConstraints extract_constraints() noexcept {
  using Raw = std::remove_cvref_t<T>;
  using Info = FieldTypeInfo<Raw>;
  if constexpr (Info::has_validator) {
    return internal::extract_tuple_constraints<typename Info::Constraints>();
  } else {
    FieldConstraints out{};
    internal::ExtractConstraint<Raw>::apply(out);
    return out;
  }
}

/// Builds a lossless runtime `rfl::ConstraintNode` tree from a wrapped field
/// type, a `rfl::Validator`, or a standalone constraint type (preserving
/// arbitrary nested `AllOf`, `AnyOf`, `OneOf`, `Size`, `CodePoints`, and
/// `PatternValidator` branches). Returns `std::nullopt` for unvalidated plain
/// field types.
template <class T>
inline std::optional<ConstraintNode> describe_constraints() {
  using Raw = std::remove_cvref_t<T>;
  using Info = FieldTypeInfo<Raw>;
  if constexpr (Info::has_validator) {
    using Cs = typename Info::Constraints;
    constexpr std::size_t kN = std::tuple_size_v<Cs>;
    if constexpr (kN == 1) {
      return internal::DescribeConstraintNode<
          std::tuple_element_t<0, Cs>>::build();
    } else {
      ConstraintNode root{.kind = ConstraintKind::AllOf};
      root.children.reserve(kN);
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        (root.children.push_back(
             internal::DescribeConstraintNode<
                 std::tuple_element_t<_is, Cs>>::build()),
         ...);
      }(std::make_index_sequence<kN>{});
      return root;
    }
  } else {
    auto node = internal::DescribeConstraintNode<Raw>::build();
    if (node.kind == ConstraintKind::Custom) {
      return std::nullopt;
    }
    return node;
  }
}

namespace internal {

struct StaticFieldSpec {
  std::size_t index;
  std::string_view wire_name;
  std::string_view raw_name;
  FieldPresence base_presence;
  bool nullable;
  bool has_validator;
  bool is_extra_fields;
  bool base_skip_read;
  bool base_skip_write;
  std::string_view inline_description;
  std::string_view inline_deprecation_message;
  FieldConstraints constraints;
};

constexpr FieldInfo make_field_info(
    const StaticFieldSpec& _spec,
    const std::span<const FieldWireMeta> _wire_meta,
    const std::span<const FieldMeta> _legacy_wire_meta,
    const FieldDocLookup& _doc_lookup,
    const std::optional<FieldDoc>& _sub_doc,
    const bool _struct_default_if_missing, const bool _proc_default_if_missing,
    const bool _proc_no_optionals) noexcept {
  const FieldWireMeta* wire_ptr =
      rfl::find_field_wire_metadata(_wire_meta, _spec.wire_name, _spec.raw_name);
  const std::optional<FieldWireMeta> wire_opt =
      wire_ptr ? std::optional<FieldWireMeta>(*wire_ptr) : std::nullopt;
  bool legacy_default_if_missing = false;
  bool legacy_skip_read = false;
  bool legacy_skip_write = false;
  if (!_legacy_wire_meta.empty()) {
    if (const auto lw = find_field_metadata_with_wire(
            _legacy_wire_meta, _spec.wire_name, _spec.raw_name, _wire_meta);
        lw.has_value()) {
      legacy_default_if_missing = lw->default_if_missing;
      legacy_skip_read = lw->skip_read;
      legacy_skip_write = lw->skip_write;
    }
  }
  const auto legacy_meta =
      (_doc_lookup.use_legacy_prose && !_doc_lookup.legacy_meta.empty())
          ? find_field_metadata_with_wire(_doc_lookup.legacy_meta,
                                          _spec.wire_name, _spec.raw_name,
                                          _wire_meta)
          : std::optional<FieldMeta>{};
  const auto effective_doc = merge_field_doc_fallback(
      resolve_field_doc_from_lookup(_doc_lookup, _spec.wire_name,
                                    _spec.raw_name),
      _sub_doc);

  const bool field_default_if_missing =
      (wire_ptr != nullptr && wire_ptr->default_if_missing) ||
      legacy_default_if_missing;
  const bool effective_default_if_missing = _proc_default_if_missing ||
                                            _struct_default_if_missing ||
                                            field_default_if_missing;

  FieldPresence pres = _spec.base_presence;
  if (_proc_no_optionals && !_spec.is_extra_fields &&
      !effective_default_if_missing) {
    pres = FieldPresence::Required;
  } else if (effective_default_if_missing && pres == FieldPresence::Required) {
    pres = FieldPresence::DefaultVal;
  }

  std::string_view desc = _spec.inline_description;
  if (effective_doc.has_value() && !effective_doc->description.empty()) {
    desc = effective_doc->description;
  }

  std::string_view depr = _spec.inline_deprecation_message;
  if (effective_doc.has_value() &&
      !effective_doc->deprecation_message.empty()) {
    depr = effective_doc->deprecation_message;
  }

  const bool skip_read = _spec.base_skip_read ||
                         (wire_ptr != nullptr && wire_ptr->skip_read) ||
                         legacy_skip_read;
  const bool skip_write = _spec.base_skip_write ||
                          (wire_ptr != nullptr && wire_ptr->skip_write) ||
                          legacy_skip_write;

  return FieldInfo{
      .index = _spec.index,
      .name = _spec.wire_name,
      .raw_name = _spec.raw_name,
      .presence = pres,
      .nullable = _spec.nullable,
      .has_validator = _spec.has_validator,
      .is_extra_fields = _spec.is_extra_fields,
      .skip_read = skip_read,
      .skip_write = skip_write,
      .description = desc,
      .deprecation_message = depr,
      .metadata = legacy_meta,
      .constraints = _spec.constraints,
      .wire_metadata = wire_opt,
      .doc = effective_doc,
  };
}

template <class Owner, class FieldTuple, class ProcessorsType, class FlattenOwner,
          std::size_t _flatten_offset, std::size_t... _is, class Fn>
constexpr void visit_fields_impl(
    const std::span<const FieldWireMeta> _wire_meta,
    const std::span<const FieldMeta> _legacy_wire_meta,
    const FieldDocLookup& _doc_lookup,
    const std::span<const std::string_view> _raw_names,
    const bool _struct_default_if_missing, std::index_sequence<_is...>,
    Fn&& _fn) {
  constexpr bool kProcDefaultIfMissing = default_if_missing_v<ProcessorsType>;
  constexpr bool kProcNoOptionals = no_optionals_v<ProcessorsType>;
  using DocPolicy = doc_policy_t<ProcessorsType>;

  auto visit_one = [&]<std::size_t _i>() {
    using F = tuple_element_t<_i, FieldTuple>;
    using RawT = typename F::Type;
    using Info = FieldTypeInfo<RawT>;

    const std::string_view wire_name = F::name();
    const std::string_view raw_name =
        (_i < _raw_names.size() && !_raw_names[_i].empty()) ? _raw_names[_i]
                                                            : wire_name;
    const StaticFieldSpec spec{
        .index = _i,
        .wire_name = wire_name,
        .raw_name = raw_name,
        .base_presence = Info::presence,
        .nullable = Info::nullable,
        .has_validator = Info::has_validator,
        .is_extra_fields = Info::is_extra_fields,
        .base_skip_read = Info::skip_read,
        .base_skip_write = Info::skip_write,
        .inline_description = Info::inline_description,
        .inline_deprecation_message = Info::inline_deprecation_message,
        .constraints =
            Info::has_validator
                ? extract_tuple_constraints<typename Info::Constraints>()
                : FieldConstraints{},
    };
    std::optional<FieldDoc> sub_doc;
    if constexpr (!std::is_void_v<FlattenOwner> && _i >= _flatten_offset) {
      sub_doc = resolve_flattened_substruct_doc<FlattenOwner, DocPolicy,
                                                _i - _flatten_offset>(
          wire_name, raw_name);
    }
    const FieldDescriptor<Owner, RawT, _i> fd{make_field_info(
        spec, _wire_meta, _legacy_wire_meta, _doc_lookup, sub_doc,
        _struct_default_if_missing, kProcDefaultIfMissing, kProcNoOptionals)};
    _fn(fd);
  };

  (visit_one.template operator()<_is>(), ...);
}

template <class RawNT, std::size_t _proc_n>
struct IntrospectRawNamesFromNT {
  static constexpr std::array<std::string_view, _proc_n> kNames =
      []<std::size_t... _is>(std::index_sequence<_is...>) consteval {
        constexpr std::size_t kPrefix = _proc_n - RawNT::size();
        std::array<std::string_view, _proc_n> arr{};
        ((arr[kPrefix + _is] =
              tuple_element_t<_is, typename RawNT::Fields>::name()),
         ...);
        return arr;
      }(std::make_index_sequence<RawNT::size()>{});
};

template <class U, class NT, bool _need_raw_names>
constexpr std::span<const std::string_view> compute_introspect_raw_names() noexcept {
  if constexpr (!_need_raw_names) {
    return {};
  } else if constexpr (is_named_tuple_v<U>) {
    if constexpr (U::size() > 0 && NT::size() >= U::size()) {
      return IntrospectRawNamesFromNT<U, NT::size()>::kNames;
    } else {
      return {};
    }
  } else {
    using RawNT = ptr_named_tuple_t<U>;
    if constexpr (RawNT::size() > 0 && NT::size() >= RawNT::size()) {
      return IntrospectRawNamesFromNT<RawNT, NT::size()>::kNames;
    } else {
      return {};
    }
  }
}

}  // namespace internal

/// Visits every reflected field of `Struct` (an aggregate struct,
/// `rfl::NamedTuple`, `rfl::Readonly<T>`, or `rfl::Nothing`) after applying
/// processors `Ps...` (including optional documentation policies such as
/// `rfl::CatalogDocs<Catalog>`, `rfl::CatalogDocsOnly<Catalog>`, or
/// `rfl::NoDocs`) and `rfl::WireMetadata<Struct>` / `rfl::Metadata<Struct>`
/// wire traits.
///
/// Usable in `constexpr` / `consteval` contexts whenever the active
/// documentation providers are `constexpr`, and at runtime with out-of-line
/// `.cpp` prose providers.
///
/// The visitor `_fn` is invoked in declaration order with a
/// `rfl::FieldDescriptor<std::remove_cvref_t<Struct>, RawFieldType, Index>`.
template <class Struct, class... Ps, class Fn>
constexpr void for_each_field(Fn&& _fn) {
  using Raw = std::remove_cvref_t<Struct>;
  using U = unwrap_readonly_t<Raw>;
  using ProcessorsType = Processors<Ps...>;
  using DocPolicy = internal::doc_policy_t<ProcessorsType>;
  if constexpr (std::is_same_v<U, Nothing>) {
    (void)_fn;
    return;
  } else {
    using NT = named_tuple_t<U, Ps...>;
    constexpr std::size_t kN = NT::size();
    if constexpr (kN > 0) {
      constexpr auto wire_meta = wire_metadata<Raw>();
      constexpr auto legacy_wire_meta =
          internal::get_constexpr_field_metadata_with_fallback<Raw>();
      internal::assert_valid_constexpr_catalog_docs<Raw, DocPolicy>();
      const auto doc_lookup = internal::make_field_doc_lookup<Raw, DocPolicy>();
      constexpr bool kHasFlattenDocs =
          internal::has_flattened_substruct_docs_v<U, DocPolicy>;
      using FlattenOwner = std::conditional_t<kHasFlattenDocs, U, void>;
      constexpr std::size_t kFlattenOffset = []() consteval -> std::size_t {
        if constexpr (!kHasFlattenDocs) {
          return 0;
        } else if constexpr (internal::is_named_tuple_v<U>) {
          return NT::size() >= U::size() ? (NT::size() - U::size()) : 0;
        } else {
          using RawNT = internal::ptr_named_tuple_t<U>;
          return NT::size() >= RawNT::size() ? (NT::size() - RawNT::size()) : 0;
        }
      }();
      constexpr bool kNeedRawNames =
          (sizeof...(Ps) > 0) ||
          internal::metadata_has_field_renames_v<Raw> ||
          internal::metadata_has_field_renames_v<
              internal::metadata_fallback_target_t<Raw>>;
      constexpr auto raw_names =
          internal::compute_introspect_raw_names<U, NT, kNeedRawNames>();
      internal::visit_fields_impl<Raw, typename NT::Fields, ProcessorsType,
                                  FlattenOwner, kFlattenOffset>(
          wire_meta, legacy_wire_meta, doc_lookup, raw_names,
          struct_default_if_missing_v<Raw>, std::make_index_sequence<kN>{},
          std::forward<Fn>(_fn));
    } else {
      (void)struct_default_if_missing_v<Raw>;
      (void)_fn;
    }
  }
}

}  // namespace rfl

#endif  // RFL_INTROSPECT_HPP_
