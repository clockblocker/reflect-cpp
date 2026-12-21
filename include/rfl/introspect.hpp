#ifndef RFL_INTROSPECT_HPP_
#define RFL_INTROSPECT_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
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
#include "common.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/default_if_missing_v.hpp"
#include "internal/flattened_field_docs.hpp"
#include "internal/has_reflection_type_v.hpp"
#include "internal/has_reflector.hpp"
#include "internal/is_named_tuple.hpp"
#include "internal/no_optionals_v.hpp"
#include "internal/ptr_named_tuple_t.hpp"
#include "named_tuple_t.hpp"

namespace rfl {

// Forward declarations of field wrappers so `<rfl/introspect.hpp>` remains
// lightweight when callers do not include every wrapper header.
template <class T>
struct Attribute;

enum class Copyability;

template <class T, Copyability C>
class Box;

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

#ifndef RFL_GENERIC_HPP_
class RFL_API Generic;
#endif

template <class T>
class Object;

template <class T>
class Omittable;

template <class T>
struct Positional;

template <class T>
struct Present;

template <class T>
class Ref;

template <internal::StringLiteral _name, class T>
struct Rename;

template <internal::StringLiteral _name, class T>
struct Short;

template <internal::StringLiteral _discriminator, class... Ts>
struct TaggedUnion;

template <class... AlternativeTypes>
class Variant;

namespace json {
#ifndef RFL_JSON_RAW_HPP_
class RFL_API Raw;
#endif
}  // namespace json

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

template <class T>
  requires std::is_array_v<T>
struct Array;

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

template <class T, Copyability C>
struct FieldTypeInfo<Box<T, C>> : FieldTypeInfo<T> {
  using RawType = Box<T, C>;
};

template <class T>
struct FieldTypeInfo<Ref<T>> : FieldTypeInfo<T> {
  using RawType = Ref<T>;
};

template <class T>
  requires(std::is_same_v<T, std::remove_cvref_t<T>> &&
           !std::is_same_v<std::unwrap_reference_t<T>, T>)
struct FieldTypeInfo<T>
    : FieldTypeInfo<std::remove_reference_t<std::unwrap_reference_t<T>>> {
  using RawType = T;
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

/// Compile-time metadata for `rfl::Literal<Names...>`.
template <class T>
struct LiteralInfo {
  static constexpr bool is_literal = false;
  static constexpr std::size_t size = 0;
  static constexpr bool is_single = false;
  static constexpr std::array<std::string_view, 0> values{};

  static constexpr std::span<const std::string_view> names() noexcept {
    return {};
  }
};

template <class T>
  requires(!std::is_same_v<T, std::remove_cvref_t<T>>)
struct LiteralInfo<T> : LiteralInfo<std::remove_cvref_t<T>> {};

template <internal::StringLiteral... _names>
struct LiteralInfo<Literal<_names...>> {
  static constexpr bool is_literal = true;
  static constexpr std::size_t size = sizeof...(_names);
  static constexpr bool is_single = (sizeof...(_names) == 1);
  static constexpr std::array<std::string_view, sizeof...(_names)> values = {
      _names.string_view()...};

  static constexpr std::span<const std::string_view> names() noexcept {
    return values;
  }
};

/// True if `std::remove_cvref_t<T>` is a specialization of `rfl::Literal`.
template <class T>
inline constexpr bool is_literal_v = LiteralInfo<T>::is_literal;

/// High-level wire representation category of a C++ type in `reflect-cpp`.
enum class WireTypeKind {
  /// `rfl::Nothing`, `std::nullptr_t`, or `std::nullopt_t`.
  Null,
  /// `bool` or `std::atomic_flag`.
  Boolean,
  /// Signed or unsigned integral type (excluding `bool`).
  Integer,
  /// Floating-point type (`float`, `double`, `long double`).
  Floating,
  /// Text string wire type (`std::string`, `std::string_view`, `std::wstring`,
  /// `std::filesystem::path`, `std::chrono::time_point`, `std::bitset`, or
  /// `rfl::Timestamp`).
  String,
  /// Binary byte buffer (`rfl::Bytestring` / `rfl::Vectorstring`).
  Bytes,
  /// Scoped or unscoped enum (excluding `std::byte`).
  Enum,
  /// Fixed string literal set (`rfl::Literal<Names...>`).
  Literal,
  /// Homogeneous sequence (`std::vector`, `std::array`, `std::span`, C array,
  /// `std::deque`, `std::list`, `std::forward_list`, `std::set`,
  /// `std::unordered_set`, or non-string-keyed / multi-map container).
  Array,
  /// Fixed heterogeneous tuple (`std::tuple`, `rfl::Tuple`, `std::pair`).
  Tuple,
  /// Dynamic string-keyed map/object (`rfl::Object`, `rfl::ExtraFields`,
  /// `std::map<std::string, V>`, `std::unordered_map<std::string, V>`).
  Map,
  /// Fixed-schema reflected struct, `rfl::NamedTuple`, or `rfl::Readonly<...>`.
  Struct,
  /// Sum type (`std::variant`, `rfl::Variant`, `rfl::TaggedUnion`,
  /// `rfl::Result`, `std::expected`).
  Variant,
  /// Dynamic untyped wire value (`rfl::Generic`, `rfl::json::Raw`).
  Any,
  /// Unclassified or unsupported type (e.g. opaque non-aggregate class, raw
  /// pointer, `std::byte`, processor-dependent `std::chrono::duration`).
  Unknown,
};

/// Plain, non-templated summary of a type's wire representation category.
struct WireTypeSummary {
  WireTypeKind kind = WireTypeKind::Unknown;
  WireTypeKind element_kind = WireTypeKind::Unknown;
  std::size_t fixed_size = 0;
  bool has_fixed_size = false;
  bool is_signed_integer = false;
  bool is_unsigned_integer = false;
  bool is_named_tuple = false;
  bool is_readonly = false;
  bool is_rfl_object = false;
  bool is_tagged_union = false;
  bool is_raw_json = false;
  bool is_generic = false;
  bool uses_custom_reflection = false;

  constexpr bool is_number() const noexcept {
    return kind == WireTypeKind::Integer || kind == WireTypeKind::Floating;
  }

  constexpr bool is_object_like() const noexcept {
    return kind == WireTypeKind::Struct || kind == WireTypeKind::Map;
  }

  constexpr bool operator==(const WireTypeSummary&) const noexcept = default;
};

template <class T>
struct WireTypeInfo;

namespace internal {

template <class T>
inline constexpr bool is_readonly_wrapper_v = requires {
  typename std::remove_cvref_t<T>::RflReadonlyTag;
  typename std::remove_cvref_t<T>::NamedTupleType;
};

template <class U>
concept IsWireAtomicFlag =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(U& _f) {
      { _f.test_and_set() } -> std::same_as<bool>;
      _f.clear();
    };

template <class U>
concept IsWireAtomic =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(const U& _a) {
      typename U::value_type;
      { _a.is_lock_free() } -> std::same_as<bool>;
      { _a.load() } -> std::same_as<typename U::value_type>;
    };

template <class U>
concept IsWireFilepath =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(const U& _p) {
      typename U::value_type;
      typename U::string_type;
      typename U::format;
      { U::preferred_separator };
      { _p.u8string() };
      { _p.root_path() } -> std::same_as<U>;
      { _p.lexically_normal() } -> std::same_as<U>;
    };

template <class U>
concept IsWireTimePoint =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(const U& _tp) {
      typename U::clock;
      typename U::duration;
      typename U::rep;
      typename U::period;
      { _tp.time_since_epoch() } -> std::same_as<typename U::duration>;
      { U::min() } -> std::same_as<U>;
      { U::max() } -> std::same_as<U>;
    };

template <class U>
concept IsWireDuration =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(const U& _d) {
      typename U::rep;
      typename U::period;
      { U::period::num };
      { U::period::den };
      { _d.count() } -> std::same_as<typename U::rep>;
      { U::zero() } -> std::same_as<U>;
      { U::min() } -> std::same_as<U>;
      { U::max() } -> std::same_as<U>;
    };

template <class U>
concept IsWireBitset =
    std::is_class_v<U> && !std::is_aggregate_v<U> &&
    requires(const U& _b, std::size_t _i) {
      { _b.size() } -> std::same_as<std::size_t>;
      { _b.count() } -> std::same_as<std::size_t>;
      { _b.test(_i) } -> std::same_as<bool>;
      { _b.to_ulong() } -> std::same_as<unsigned long>;
      { _b.to_ullong() } -> std::same_as<unsigned long long>;
      { _b.to_string() } -> std::same_as<std::string>;
    };

template <class U>
concept IsWireStdVariant =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(const U& _v) {
      { _v.index() } -> std::same_as<std::size_t>;
      { _v.valueless_by_exception() } -> std::same_as<bool>;
    };

template <class U>
concept IsWireStdExpected =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(const U& _e) {
      typename U::value_type;
      typename U::error_type;
      typename U::unexpected_type;
      { _e.has_value() } -> std::same_as<bool>;
      { _e.error() };
    };

template <class U>
concept IsWireUniqueStringMap =
    std::is_class_v<U> && !std::is_aggregate_v<U> &&
    requires(const U& _m, const typename U::key_type& _k) {
      typename U::key_type;
      typename U::mapped_type;
      requires std::is_same_v<typename U::key_type, std::string>;
      _m.at(_k);
      _m.begin();
      _m.end();
    };

template <class U>
concept IsWireIterableContainer =
    std::is_class_v<U> && !std::is_aggregate_v<U> && requires(const U& _c) {
      typename U::value_type;
      _c.begin();
      _c.end();
    };

template <class U>
concept HasWireReflectorType = requires {
  typename Reflector<U>::ReflType;
  requires !std::is_same_v<
      unwrap_readonly_t<
          typename FieldTypeInfo<typename Reflector<U>::ReflType>::ValueType>,
      U>;
};

template <class U>
concept HasWireMemberReflectionType =
    std::is_class_v<U> && has_reflection_type_v<U> && requires {
      requires !std::is_same_v<
          unwrap_readonly_t<
              typename FieldTypeInfo<typename U::ReflectionType>::ValueType>,
          U>;
    };

struct WireTypeClassifyBase {
  using ReflectedType = void;
  using KeyType = void;
  using ElementType = void;
  static constexpr WireTypeKind kind = WireTypeKind::Unknown;
  static constexpr std::size_t fixed_size = 0;
  static constexpr bool has_fixed_size = false;
  static constexpr std::string_view discriminator{};
  static constexpr bool is_signed_integer = false;
  static constexpr bool is_unsigned_integer = false;
  static constexpr bool is_named_tuple = false;
  static constexpr bool is_rfl_object = false;
  static constexpr bool is_extra_fields = false;
  static constexpr bool is_tagged_union = false;
  static constexpr bool is_raw_json = false;
  static constexpr bool is_generic = false;
  static constexpr bool is_bytestring = false;
  static constexpr bool is_vectorstring = false;
  static constexpr bool uses_custom_reflection = false;
};

enum class PrimaryWireCategory {
  Unknown,
  Boolean,
  Integer,
  Floating,
  Enum,
  String,
  BoundedArray,
  Atomic,
  Variant,
  Reflector,
  ReflectionType,
  UniqueStringMap,
  IterableContainer,
  AggregateStruct,
};

template <class U, int _depth>
consteval PrimaryWireCategory classify_primary_wire_category() noexcept {
  if constexpr (std::is_same_v<U, bool>) {
    return PrimaryWireCategory::Boolean;
  } else if constexpr (std::is_integral_v<U>) {
    return PrimaryWireCategory::Integer;
  } else if constexpr (std::is_floating_point_v<U>) {
    return PrimaryWireCategory::Floating;
  } else if constexpr (std::is_enum_v<U> && !std::is_same_v<U, std::byte>) {
    return PrimaryWireCategory::Enum;
  } else if constexpr (std::is_same_v<U, std::string> ||
                       std::is_same_v<U, std::string_view> ||
                       std::is_same_v<U, std::wstring>) {
    return PrimaryWireCategory::String;
  } else if constexpr (std::is_bounded_array_v<U>) {
    return PrimaryWireCategory::BoundedArray;
  } else if constexpr (IsWireAtomicFlag<U>) {
    return PrimaryWireCategory::Boolean;
  } else if constexpr (IsWireAtomic<U>) {
    return (_depth < 8) ? PrimaryWireCategory::Atomic
                        : PrimaryWireCategory::Unknown;
  } else if constexpr (IsWireFilepath<U> || IsWireTimePoint<U> ||
                       IsWireBitset<U>) {
    return PrimaryWireCategory::String;
  } else if constexpr (IsWireDuration<U>) {
    return PrimaryWireCategory::Unknown;
  } else if constexpr (IsWireStdVariant<U> || IsWireStdExpected<U>) {
    return PrimaryWireCategory::Variant;
  } else if constexpr (HasWireReflectorType<U>) {
    return (_depth < 8) ? PrimaryWireCategory::Reflector
                        : PrimaryWireCategory::Unknown;
  } else if constexpr (HasWireMemberReflectionType<U>) {
    return (_depth < 8) ? PrimaryWireCategory::ReflectionType
                        : PrimaryWireCategory::Unknown;
  } else if constexpr (IsWireUniqueStringMap<U>) {
    return PrimaryWireCategory::UniqueStringMap;
  } else if constexpr (IsWireIterableContainer<U>) {
    return PrimaryWireCategory::IterableContainer;
  } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                       !std::is_union_v<U>) {
    return PrimaryWireCategory::AggregateStruct;
  } else {
    return PrimaryWireCategory::Unknown;
  }
}

template <class U, int _depth>
struct WireTypeClassify;

template <class U, int _depth, PrimaryWireCategory _cat>
struct WireTypeClassifyPrimary : WireTypeClassifyBase {
  using ReflectedType = U;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::Boolean>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  static constexpr WireTypeKind kind = WireTypeKind::Boolean;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::Integer>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  static constexpr WireTypeKind kind = WireTypeKind::Integer;
  static constexpr bool is_signed_integer = std::is_signed_v<U>;
  static constexpr bool is_unsigned_integer = std::is_unsigned_v<U>;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::Floating>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  static constexpr WireTypeKind kind = WireTypeKind::Floating;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::Enum>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  static constexpr WireTypeKind kind = WireTypeKind::Enum;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::String>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  static constexpr WireTypeKind kind = WireTypeKind::String;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::BoundedArray>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  using ElementType = std::remove_extent_t<U>;
  static constexpr WireTypeKind kind = WireTypeKind::Array;
  static constexpr std::size_t fixed_size = std::extent_v<U>;
  static constexpr bool has_fixed_size = true;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::Atomic>
    : WireTypeClassify<
          unwrap_readonly_t<
              typename FieldTypeInfo<typename U::value_type>::ValueType>,
          _depth + 1> {};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::Variant>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  static constexpr WireTypeKind kind = WireTypeKind::Variant;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::Reflector>
    : WireTypeClassify<
          unwrap_readonly_t<typename FieldTypeInfo<
              typename Reflector<U>::ReflType>::ValueType>,
          _depth + 1> {
  static constexpr bool uses_custom_reflection = true;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::ReflectionType>
    : WireTypeClassify<
          unwrap_readonly_t<
              typename FieldTypeInfo<typename U::ReflectionType>::ValueType>,
          _depth + 1> {
  static constexpr bool uses_custom_reflection = true;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::UniqueStringMap>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  using KeyType = std::string;
  using ElementType = typename U::mapped_type;
  static constexpr WireTypeKind kind = WireTypeKind::Map;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth,
                               PrimaryWireCategory::IterableContainer>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  using ElementType = typename U::value_type;
  static constexpr WireTypeKind kind = WireTypeKind::Array;
};

template <class U, int _depth>
struct WireTypeClassifyPrimary<U, _depth, PrimaryWireCategory::AggregateStruct>
    : WireTypeClassifyBase {
  using ReflectedType = U;
  static constexpr WireTypeKind kind = WireTypeKind::Struct;
};

template <class U, int _depth>
struct WireTypeClassify
    : WireTypeClassifyPrimary<U, _depth,
                              classify_primary_wire_category<U, _depth>()> {};

template <int _depth>
struct WireTypeClassify<void, _depth> : WireTypeClassifyBase {};

template <int _depth>
struct WireTypeClassify<Nothing, _depth> : WireTypeClassifyBase {
  using ReflectedType = Nothing;
  static constexpr WireTypeKind kind = WireTypeKind::Null;
};

template <int _depth>
struct WireTypeClassify<std::nullptr_t, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::nullptr_t;
  static constexpr WireTypeKind kind = WireTypeKind::Null;
};

template <int _depth>
struct WireTypeClassify<std::nullopt_t, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::nullopt_t;
  static constexpr WireTypeKind kind = WireTypeKind::Null;
};

template <int _depth>
struct WireTypeClassify<Generic, _depth> : WireTypeClassifyBase {
  using ReflectedType = Generic;
  static constexpr WireTypeKind kind = WireTypeKind::Any;
  static constexpr bool is_generic = true;
};

template <int _depth>
struct WireTypeClassify<json::Raw, _depth> : WireTypeClassifyBase {
  using ReflectedType = json::Raw;
  static constexpr WireTypeKind kind = WireTypeKind::Any;
  static constexpr bool is_raw_json = true;
};

template <StringLiteral... _names, int _depth>
struct WireTypeClassify<Literal<_names...>, _depth> : WireTypeClassifyBase {
  using ReflectedType = Literal<_names...>;
  static constexpr WireTypeKind kind = WireTypeKind::Literal;
};

template <class... Fs, int _depth>
struct WireTypeClassify<NamedTuple<Fs...>, _depth> : WireTypeClassifyBase {
  using ReflectedType = NamedTuple<Fs...>;
  static constexpr WireTypeKind kind = WireTypeKind::Struct;
  static constexpr bool is_named_tuple = true;
};

template <class V, int _depth>
struct WireTypeClassify<Object<V>, _depth> : WireTypeClassifyBase {
  using ReflectedType = Object<V>;
  using KeyType = std::string;
  using ElementType = V;
  static constexpr WireTypeKind kind = WireTypeKind::Map;
  static constexpr bool is_rfl_object = true;
};

template <class V, int _depth>
struct WireTypeClassify<ExtraFields<V>, _depth> : WireTypeClassifyBase {
  using ReflectedType = ExtraFields<V>;
  using KeyType = std::string;
  using ElementType = V;
  static constexpr WireTypeKind kind = WireTypeKind::Map;
  static constexpr bool is_extra_fields = true;
};

template <int _depth>
struct WireTypeClassify<std::vector<std::byte>, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::vector<std::byte>;
  static constexpr WireTypeKind kind = WireTypeKind::Bytes;
  static constexpr bool is_bytestring = true;
};

template <int _depth>
struct WireTypeClassify<std::vector<char>, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::vector<char>;
  static constexpr WireTypeKind kind = WireTypeKind::Bytes;
  static constexpr bool is_vectorstring = true;
};

template <class T, class Alloc, int _depth>
  requires(!std::is_same_v<std::vector<T, Alloc>, std::vector<std::byte>> &&
           !std::is_same_v<std::vector<T, Alloc>, std::vector<char>>)
struct WireTypeClassify<std::vector<T, Alloc>, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::vector<T, Alloc>;
  using ElementType = T;
  static constexpr WireTypeKind kind = WireTypeKind::Array;
};

template <class T, std::size_t N, int _depth>
struct WireTypeClassify<std::array<T, N>, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::array<T, N>;
  using ElementType = T;
  static constexpr WireTypeKind kind = WireTypeKind::Array;
  static constexpr std::size_t fixed_size = N;
  static constexpr bool has_fixed_size = true;
};

template <class T, std::size_t E, int _depth>
struct WireTypeClassify<std::span<T, E>, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::span<T, E>;
  using ElementType = std::remove_cv_t<T>;
  static constexpr WireTypeKind kind = WireTypeKind::Array;
  static constexpr std::size_t fixed_size = (E == std::dynamic_extent) ? 0 : E;
  static constexpr bool has_fixed_size = (E != std::dynamic_extent);
};

template <class T, int _depth>
  requires std::is_array_v<T>
struct WireTypeClassify<Array<T>, _depth> : WireTypeClassifyBase {
  using ReflectedType = Array<T>;
  using ElementType = std::remove_extent_t<T>;
  static constexpr WireTypeKind kind = WireTypeKind::Array;
  static constexpr std::size_t fixed_size = std::extent_v<T>;
  static constexpr bool has_fixed_size = std::is_bounded_array_v<T>;
};

template <class... Ts, int _depth>
struct WireTypeClassify<std::tuple<Ts...>, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::tuple<Ts...>;
  static constexpr WireTypeKind kind = WireTypeKind::Tuple;
  static constexpr std::size_t fixed_size = sizeof...(Ts);
  static constexpr bool has_fixed_size = true;
};

template <class... Ts, int _depth>
struct WireTypeClassify<Tuple<Ts...>, _depth> : WireTypeClassifyBase {
  using ReflectedType = Tuple<Ts...>;
  static constexpr WireTypeKind kind = WireTypeKind::Tuple;
  static constexpr std::size_t fixed_size = sizeof...(Ts);
  static constexpr bool has_fixed_size = true;
};

template <class A, class B, int _depth>
struct WireTypeClassify<std::pair<A, B>, _depth> : WireTypeClassifyBase {
  using ReflectedType = std::pair<A, B>;
  static constexpr WireTypeKind kind = WireTypeKind::Tuple;
  static constexpr std::size_t fixed_size = 2;
  static constexpr bool has_fixed_size = true;
};

template <class... Ts, int _depth>
struct WireTypeClassify<Variant<Ts...>, _depth> : WireTypeClassifyBase {
  using ReflectedType = Variant<Ts...>;
  static constexpr WireTypeKind kind = WireTypeKind::Variant;
};

template <StringLiteral _discriminator, class... Ts, int _depth>
struct WireTypeClassify<TaggedUnion<_discriminator, Ts...>, _depth>
    : WireTypeClassifyBase {
  using ReflectedType = TaggedUnion<_discriminator, Ts...>;
  static constexpr WireTypeKind kind = WireTypeKind::Variant;
  static constexpr bool is_tagged_union = true;
  static constexpr std::string_view discriminator = _discriminator.string_view();
};

template <class T, int _depth>
struct WireTypeClassify<Result<T>, _depth> : WireTypeClassifyBase {
  using ReflectedType = Result<T>;
  static constexpr WireTypeKind kind = WireTypeKind::Variant;
};

template <class Elem>
struct WireElementHelper {
  using ValueType = unwrap_readonly_t<typename FieldTypeInfo<Elem>::ValueType>;
  static constexpr WireTypeKind kind = WireTypeInfo<Elem>::kind;
};

template <>
struct WireElementHelper<void> {
  using ValueType = void;
  static constexpr WireTypeKind kind = WireTypeKind::Unknown;
};

}  // namespace internal

/// Compile-time wire-type and element classification for any C++ type `T`
/// supported by `reflect-cpp` (automatically peeling `rfl::FieldTypeInfo<T>`
/// wrappers and `rfl::Readonly<...>`).
///
/// Consumers (such as protocol/schema/doc exporters) can classify fields,
/// sequence element types, maps, literals, enums, structs, variants, and raw
/// dynamic payloads without maintaining private type-trait detectors.
template <class T>
struct WireTypeInfo {
  using RawType = std::remove_cvref_t<T>;
  using ValueType = typename FieldTypeInfo<RawType>::ValueType;
  using Type = unwrap_readonly_t<ValueType>;

 private:
  using Classify = internal::WireTypeClassify<Type, 0>;
  using ElemHelper = internal::WireElementHelper<typename Classify::ElementType>;

 public:
  /// Concrete wire type after unwrapping `Readonly`, `std::atomic`,
  /// `rfl::Reflector`, and `T::ReflectionType`. When `is_struct` is true,
  /// `ReflectedType` can be passed directly to `rfl::for_each_field` /
  /// `rfl::named_tuple_t`.
  using ReflectedType = typename Classify::ReflectedType;

  /// Key type for string-keyed maps (`std::string`), or `void` otherwise.
  using KeyType = typename Classify::KeyType;

  /// Element type for `Array`, or mapped value type for `Map`; `void`
  /// otherwise.
  using ElementType = typename Classify::ElementType;

  /// Unwrapped value type of `ElementType` (`FieldTypeInfo` + `Readonly`
  /// peeled), or `void` when `ElementType` is `void`.
  using ElementValueType = typename ElemHelper::ValueType;

  static constexpr WireTypeKind kind = Classify::kind;
  static constexpr WireTypeKind element_kind = ElemHelper::kind;
  static constexpr std::size_t fixed_size = Classify::fixed_size;
  static constexpr bool has_fixed_size = Classify::has_fixed_size;
  static constexpr std::string_view discriminator = Classify::discriminator;

  static constexpr bool is_null = (kind == WireTypeKind::Null);
  static constexpr bool is_boolean = (kind == WireTypeKind::Boolean);
  static constexpr bool is_integer = (kind == WireTypeKind::Integer);
  static constexpr bool is_signed_integer = Classify::is_signed_integer;
  static constexpr bool is_unsigned_integer = Classify::is_unsigned_integer;
  static constexpr bool is_floating = (kind == WireTypeKind::Floating);
  static constexpr bool is_number = (is_integer || is_floating);
  static constexpr bool is_string = (kind == WireTypeKind::String);
  static constexpr bool is_bytes = (kind == WireTypeKind::Bytes);
  static constexpr bool is_enum = (kind == WireTypeKind::Enum);
  static constexpr bool is_literal = (kind == WireTypeKind::Literal);
  static constexpr bool is_array = (kind == WireTypeKind::Array);
  static constexpr bool is_tuple = (kind == WireTypeKind::Tuple);
  static constexpr bool is_map = (kind == WireTypeKind::Map);
  static constexpr bool is_string_keyed_map = is_map;
  static constexpr bool is_struct = (kind == WireTypeKind::Struct);
  static constexpr bool is_object_like = (is_struct || is_map);
  static constexpr bool is_variant = (kind == WireTypeKind::Variant);
  static constexpr bool is_any = (kind == WireTypeKind::Any);
  static constexpr bool is_unknown = (kind == WireTypeKind::Unknown);

  static constexpr bool is_named_tuple = Classify::is_named_tuple;
  static constexpr bool is_readonly = internal::is_readonly_wrapper_v<ValueType>;
  static constexpr bool is_rfl_object = Classify::is_rfl_object;
  static constexpr bool is_extra_fields = Classify::is_extra_fields;
  static constexpr bool is_tagged_union = Classify::is_tagged_union;
  static constexpr bool is_raw_json = Classify::is_raw_json;
  static constexpr bool is_generic = Classify::is_generic;
  static constexpr bool is_bytestring = Classify::is_bytestring;
  static constexpr bool is_vectorstring = Classify::is_vectorstring;
  static constexpr bool uses_custom_reflection =
      Classify::uses_custom_reflection;

  static constexpr WireTypeSummary summary() noexcept {
    return WireTypeSummary{
        .kind = kind,
        .element_kind = element_kind,
        .fixed_size = fixed_size,
        .has_fixed_size = has_fixed_size,
        .is_signed_integer = is_signed_integer,
        .is_unsigned_integer = is_unsigned_integer,
        .is_named_tuple = is_named_tuple,
        .is_readonly = is_readonly,
        .is_rfl_object = is_rfl_object,
        .is_tagged_union = is_tagged_union,
        .is_raw_json = is_raw_json,
        .is_generic = is_generic,
        .uses_custom_reflection = uses_custom_reflection,
    };
  }
};

/// Shorthand for `rfl::WireTypeInfo<T>::kind`.
template <class T>
inline constexpr WireTypeKind wire_type_kind_v = WireTypeInfo<T>::kind;

/// True if `T` (after unwrapping field wrappers and `Readonly`) classifies as a
/// fixed-schema reflected struct or `rfl::NamedTuple`.
template <class T>
inline constexpr bool is_reflected_struct_v = WireTypeInfo<T>::is_struct;

/// True if `T` (after unwrapping field wrappers and `Readonly`) is an
/// `rfl::NamedTuple` (including `rfl::Pick`, `rfl::Omit`, `rfl::Extend`, etc.).
template <class T>
inline constexpr bool is_named_tuple_v = WireTypeInfo<T>::is_named_tuple;

/// True if `T` (after unwrapping field wrappers) is `rfl::Object<V>`.
template <class T>
inline constexpr bool is_rfl_object_v = WireTypeInfo<T>::is_rfl_object;

/// True if `T` (after unwrapping field wrappers) classifies as a homogeneous
/// wire array/sequence.
template <class T>
inline constexpr bool is_wire_array_v = WireTypeInfo<T>::is_array;

/// True if `T` (after unwrapping field wrappers) classifies as a dynamic
/// string-keyed wire map (`rfl::Object`, `rfl::ExtraFields`,
/// `std::map<std::string, V>`, `std::unordered_map<std::string, V>`).
template <class T>
inline constexpr bool is_wire_map_v = WireTypeInfo<T>::is_map;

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

  /// Non-templated wire-type and element classification summary for this
  /// field's unwrapped value type.
  WireTypeSummary wire_type{};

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
  using WireInfo = WireTypeInfo<ValueType>;

  static constexpr std::size_t field_index = Index;
  static constexpr bool field_has_validator = Info::has_validator;
  static constexpr bool field_is_extra_fields = Info::is_extra_fields;
  static constexpr WireTypeKind wire_type_kind = WireInfo::kind;
  static constexpr WireTypeKind element_wire_type_kind =
      WireInfo::element_kind;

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
  WireTypeSummary wire_type;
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
      .wire_type = _spec.wire_type,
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
        .wire_type = WireTypeInfo<typename Info::ValueType>::summary(),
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
