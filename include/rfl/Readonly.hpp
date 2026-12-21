#ifndef RFL_READONLY_HPP_
#define RFL_READONLY_HPP_

#include <compare>
#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "Field.hpp"
#include "NamedTuple.hpp"
#include "Tuple.hpp"
#include "internal/Getter.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/dto_utils.hpp"
#include "internal/find_index.hpp"
#include "to_view.hpp"

namespace rfl {

namespace internal {

template <class... FieldTypes>
class ReadonlyNamedTuple;

template <class T>
struct is_readonly_named_tuple : std::false_type {};

template <class... FieldTypes>
struct is_readonly_named_tuple<ReadonlyNamedTuple<FieldTypes...>>
    : std::true_type {};

template <class T>
inline constexpr bool is_readonly_named_tuple_v =
    is_readonly_named_tuple<std::remove_cvref_t<T>>::value;

template <class T>
concept ReadonlyFieldEqualityComparable = requires(const T& _a, const T& _b) {
  { _a == _b } -> std::convertible_to<bool>;
  { !(_a == _b) } -> std::convertible_to<bool>;
};

template <class T>
concept ReadonlyFieldThreeWayComparable = requires(const T& _a, const T& _b) {
  _a <=> _b;
  requires !std::is_void_v<
      std::common_comparison_category_t<decltype(_a <=> _b)>>;
};

/// Immutable named-tuple DTO exposing strictly `const` field access and
/// `const`-pointer views (`to_view`).
///
/// Semantics:
/// - All field accessors (`get`, `rfl::get`, `values`, `named_tuple`, `apply`,
///   `to_view`, `rfl::to_view`) return `const&` or `const*`, preventing in-place
///   field mutation even through a non-const `ReadonlyNamedTuple` variable.
/// - For value fields (scalars, `std::string`, `std::vector`, nested value
///   structs, `std::optional`, `rfl::Omittable`), C++ `const` propagates deeply.
/// - For pointer/indirection fields (`std::shared_ptr<T>`, `std::unique_ptr<T>`,
///   `rfl::Box<T>`, `rfl::Ref<T>`, `T*`), `const` follows standard C++ shallow
///   constness on the handle (the handle cannot be rebound; pointee mutability
///   follows `T`).
/// - Serialization and JSON Schema match the underlying `rfl::NamedTuple`
///   directly (without emitting OpenAPI `"readOnly": true`, keeping `Readonly`
///   safe for both RPC inputs and outputs).
template <class... FieldTypes>
class ReadonlyNamedTuple {
 public:
  struct RflReadonlyTag {};

  using NamedTupleType = NamedTuple<FieldTypes...>;
  using Fields = typename NamedTupleType::Fields;
  using Names = typename NamedTupleType::Names;
  using Values = typename NamedTupleType::Values;

  ReadonlyNamedTuple()
    requires std::is_default_constructible_v<NamedTupleType>
  = default;

  ReadonlyNamedTuple(const NamedTupleType& _nt) : values_(_nt) {}

  ReadonlyNamedTuple(NamedTupleType&& _nt) noexcept(
      std::is_nothrow_move_constructible_v<NamedTupleType>)
      : values_(std::move(_nt)) {}

  template <class... OtherFieldTypes>
    requires(sizeof...(OtherFieldTypes) > 0 &&
             !std::same_as<NamedTuple<OtherFieldTypes...>, NamedTupleType> &&
             std::is_constructible_v<NamedTupleType,
                                     const NamedTuple<OtherFieldTypes...>&>)
  ReadonlyNamedTuple(const NamedTuple<OtherFieldTypes...>& _other)
      : values_(_other) {}

  template <class... OtherFieldTypes>
    requires(sizeof...(OtherFieldTypes) > 0 &&
             !std::same_as<NamedTuple<OtherFieldTypes...>, NamedTupleType> &&
             std::is_constructible_v<NamedTupleType,
                                     NamedTuple<OtherFieldTypes...>&&>)
  ReadonlyNamedTuple(NamedTuple<OtherFieldTypes...>&& _other)
      : values_(std::move(_other)) {}

  ReadonlyNamedTuple(const FieldTypes&... _fields)
    requires(sizeof...(FieldTypes) > 0)
      : values_(_fields...) {}

  ReadonlyNamedTuple(FieldTypes&&... _fields)
    requires(sizeof...(FieldTypes) > 0)
      : values_(std::move(_fields)...) {}

  ReadonlyNamedTuple(
      const typename std::remove_cvref_t<FieldTypes>::Type&... _vals)
    requires(sizeof...(FieldTypes) > 0)
      : values_(_vals...) {}

  ReadonlyNamedTuple(typename std::remove_cvref_t<FieldTypes>::Type&&... _vals)
    requires(sizeof...(FieldTypes) > 0)
      : values_(std::move(_vals)...) {}

  ReadonlyNamedTuple(const rfl::Tuple<FieldTypes...>& _tup)
    requires(sizeof...(FieldTypes) > 0)
      : values_(_tup) {}

  ReadonlyNamedTuple(rfl::Tuple<FieldTypes...>&& _tup)
    requires(sizeof...(FieldTypes) > 0)
      : values_(std::move(_tup)) {}

  /// Constructs from a reflected aggregate struct whose normalized named tuple
  /// matches `NamedTupleType`.
  template <class S>
    requires(!is_readonly_named_tuple_v<S> && !is_named_tuple_v<S> &&
             !is_field_v<S> &&
             !std::same_as<std::remove_cvref_t<S>, rfl::Tuple<FieldTypes...>> &&
             std::is_aggregate_v<std::remove_cvref_t<S>> &&
             !std::is_union_v<std::remove_cvref_t<S>> &&
             !(std::is_convertible_v<std::remove_cvref_t<S>, int> &&
               std::is_convertible_v<std::remove_cvref_t<S>, void*>) &&
             std::same_as<dto_named_tuple_t<S>, NamedTupleType>)
  explicit ReadonlyNamedTuple(S&& _s)
      : values_(dto_project_values_from_view<
                NamedTupleType, !std::is_lvalue_reference_v<S>>(
            dto_to_view(_s))) {}

  ReadonlyNamedTuple(const ReadonlyNamedTuple&) = default;
  ReadonlyNamedTuple(ReadonlyNamedTuple&&) noexcept(
      std::is_nothrow_move_constructible_v<NamedTupleType>) = default;

  ~ReadonlyNamedTuple() = default;

  ReadonlyNamedTuple& operator=(const ReadonlyNamedTuple&) = default;
  ReadonlyNamedTuple& operator=(ReadonlyNamedTuple&&) noexcept(
      std::is_nothrow_move_assignable_v<NamedTupleType>) = default;

  template <int _index>
  const auto& get() const {
    return values_.template get<_index>();
  }

  template <StringLiteral _field_name>
  const auto& get() const {
    return values_.template get<_field_name>();
  }

  template <class Field>
  const auto& get() const {
    return values_.template get<Field>();
  }

  template <StringLiteral _field_name>
  auto get_field() const {
    return values_.template get_field<_field_name>();
  }

  const Values& values() const noexcept { return values_.values(); }

  Fields fields() const { return values_.fields(); }

  const NamedTupleType& named_tuple() const noexcept { return values_; }

  template <typename F>
  void apply(F&& _f) const {
    values_.apply(std::forward<F>(_f));
  }

  /// Returns a zero-copy view of `const` pointers to every field.
  auto to_view() const { return rfl::to_view(values_); }

  /// Functional non-mutating replacement returning a new `ReadonlyNamedTuple`.
  template <class... Args>
    requires(sizeof...(FieldTypes) > 0)
  auto replace(Args&&... _args) const {
    return ReadonlyNamedTuple<FieldTypes...>(
        values_.replace(std::forward<Args>(_args)...));
  }

  /// Functional non-mutating extension returning a new `ReadonlyNamedTuple`.
  template <class... Args>
  auto add(Args&&... _args) const {
    auto next = values_.add(std::forward<Args>(_args)...);
    return wrap_readonly_nt(std::move(next));
  }

  static constexpr std::size_t size() noexcept {
    return NamedTupleType::size();
  }

  std::size_t num_fields() const noexcept { return values_.num_fields(); }

  static constexpr int pos_extra_fields() noexcept {
    return NamedTupleType::pos_extra_fields();
  }

  bool operator==(const ReadonlyNamedTuple& _other) const
    requires(ReadonlyFieldEqualityComparable<
                 typename std::remove_cvref_t<FieldTypes>::Type> &&
             ...)
  {
    if constexpr (sizeof...(FieldTypes) == 0) {
      return true;
    } else {
      return values_ == _other.values_;
    }
  }

  auto operator<=>(const ReadonlyNamedTuple& _other) const
    requires(ReadonlyFieldThreeWayComparable<
                 typename std::remove_cvref_t<FieldTypes>::Type> &&
             ...)
  {
    if constexpr (sizeof...(FieldTypes) == 0) {
      return std::strong_ordering::equal;
    } else {
      return values_ <=> _other.values_;
    }
  }

 private:
  template <class... NewFields>
  static ReadonlyNamedTuple<NewFields...> wrap_readonly_nt(
      NamedTuple<NewFields...>&& _nt) {
    return ReadonlyNamedTuple<NewFields...>(std::move(_nt));
  }

  NamedTupleType values_;
};

template <class... FieldTypes>
struct Getter<ReadonlyNamedTuple<FieldTypes...>> {
  using RoType = ReadonlyNamedTuple<FieldTypes...>;

  template <int _index>
  static inline const auto& get(const RoType& _tup) {
    return _tup.template get<_index>();
  }

  template <StringLiteral _field_name>
  static inline const auto& get(const RoType& _tup) {
    return _tup.template get<_field_name>();
  }

  template <class Field>
  static inline const auto& get(const RoType& _tup) {
    return _tup.template get<Field>();
  }

  template <int _index>
  static inline const auto& get_const(const RoType& _tup) {
    return _tup.template get<_index>();
  }

  template <StringLiteral _field_name>
  static inline const auto& get_const(const RoType& _tup) {
    return _tup.template get<_field_name>();
  }

  template <class Field>
  static inline const auto& get_const(const RoType& _tup) {
    return _tup.template get<Field>();
  }
};

template <class... FieldTypes>
struct dto_named_tuple<ReadonlyNamedTuple<FieldTypes...>> {
  using type = NamedTuple<FieldTypes...>;
};

template <class NT>
struct readonly_from_nt;

template <class... FieldTypes>
struct readonly_from_nt<NamedTuple<FieldTypes...>> {
  using type = ReadonlyNamedTuple<FieldTypes...>;
};

}  // namespace internal

/// Produces an immutable DTO wrapper around a reflected struct,
/// `rfl::NamedTuple`, or existing `rfl::Readonly<T>`.
///
/// - Idempotent: `rfl::Readonly<rfl::Readonly<T>>` is identical to
///   `rfl::Readonly<T>`.
/// - Composes seamlessly with `rfl::Pick`, `rfl::Omit`, `rfl::Extend`,
///   `rfl::Partial`, `rfl::Required`, serialization, validation, and schema
///   generation.
template <class T>
using Readonly =
    typename internal::readonly_from_nt<internal::dto_named_tuple_t<T>>::type;

/// Constructs an owned `rfl::Readonly<T>` from `_t` (copying from lvalues and
/// moving from rvalues).
template <class T>
auto readonly(T&& _t) -> Readonly<std::remove_cvref_t<T>> {
  using Result = Readonly<std::remove_cvref_t<T>>;
  if constexpr (internal::is_readonly_named_tuple_v<T>) {
    return std::forward<T>(_t);
  } else {
    return Result(std::forward<T>(_t));
  }
}

/// Returns a zero-copy view of `const` pointers to every field of `_t`
/// (honoring `rfl::Metadata<T>` wire renames for structs).
template <class T>
auto to_readonly_view(const T& _t) {
  return internal::dto_to_view(_t);
}

template <class T>
void to_readonly_view(const T&&) = delete;

}  // namespace rfl

#endif  // RFL_READONLY_HPP_
