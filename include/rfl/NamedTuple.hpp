#ifndef RFL_NAMEDTUPLE_HPP_
#define RFL_NAMEDTUPLE_HPP_

#include <algorithm>
#include <array>
#include <compare>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Field.hpp"
#include "Literal.hpp"
#include "Tuple.hpp"
#include "apply.hpp"
#include "get.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/find_index.hpp"
#include "internal/is_extra_fields.hpp"
#include "make_field.hpp"
#include "make_from_tuple.hpp"
#include "tuple_cat.hpp"

namespace rfl {

/// A named tuple behaves like a tuple,
/// but the fields have explicit names, which
/// allows for reflection.
/// It is one of the core types in the library, and is used as the underlying
/// type for structs. When we reflect a struct, we get a named tuple where each
/// field corresponds to a field in the struct, and the field names are the same
/// as the struct's field names. IMPORTANT: We have two template
/// specializations. One with fields, one without fields.
template <class... FieldTypes>
class NamedTuple;

namespace internal::named_tuple {

template <StringLiteral _name, class FType>
inline auto to_fields_tuple(Field<_name, FType>&& _f) {
  return rfl::Tuple<Field<_name, FType>>(std::move(_f));
}

template <StringLiteral _name, class FType>
inline auto to_fields_tuple(const Field<_name, FType>& _f) {
  return rfl::Tuple<Field<_name, FType>>(_f);
}

template <class... TupContent>
inline auto to_fields_tuple(rfl::Tuple<TupContent...>&& _t) {
  return std::move(_t);
}

template <class... TupContent>
inline auto to_fields_tuple(const rfl::Tuple<TupContent...>& _t) {
  return _t;
}

template <class... TupContent>
inline auto to_fields_tuple(NamedTuple<TupContent...>&& _nt) {
  return std::move(_nt).fields();
}

template <class... TupContent>
inline auto to_fields_tuple(const NamedTuple<TupContent...>& _nt) {
  return _nt.fields();
}

template <std::size_t _m>
consteval int find_last_replacement_index(
    const std::string_view _target_name,
    const std::array<std::string_view, _m>& _rep_names) noexcept {
  for (int i = static_cast<int>(_m) - 1; i >= 0; --i) {
    if (_rep_names[static_cast<std::size_t>(i)] == _target_name) {
      return i;
    }
  }
  return -1;
}

template <std::size_t _n, std::size_t _m>
consteval bool all_replacements_match(
    const std::array<std::string_view, _n>& _target_names,
    const std::array<std::string_view, _m>& _rep_names) noexcept {
  for (std::size_t j = 0; j < _m; ++j) {
    bool found = false;
    for (std::size_t i = 0; i < _n; ++i) {
      if (_target_names[i] == _rep_names[j]) {
        found = true;
        break;
      }
    }
    if (!found) {
      return false;
    }
  }
  return true;
}

}  // namespace internal::named_tuple

// ----------------------------------------------------------------------------

template <class... FieldTypes>
class NamedTuple {
  template <int _i>
  struct Index {};

  static constexpr auto seq_ =
      std::make_integer_sequence<int, sizeof...(FieldTypes)>();

  template <class OtherNT>
  static constexpr bool is_single_field_value_type_v =
      (sizeof...(FieldTypes) == 1) &&
      (std::is_same_v<
           std::remove_cvref_t<typename std::remove_cvref_t<FieldTypes>::Type>,
           OtherNT> &&
       ...);

 public:
  using Fields = rfl::Tuple<std::remove_cvref_t<FieldTypes>...>;
  using Names = Literal<std::remove_cvref_t<FieldTypes>::name_...>;
  using Values = rfl::Tuple<typename std::remove_cvref_t<FieldTypes>::Type...>;

 public:
  /// @brief Construct NamedTuple from values of each field type.
  /// @param _values Rvalue references to the values for each field.
  NamedTuple(typename std::remove_cvref<FieldTypes>::type::Type&&... _values)
      : values_(
            std::forward<typename std::remove_cvref<FieldTypes>::type::Type>(
                _values)...) {}

  /// @brief Construct NamedTuple from values of each field type.
  /// @param _values Const lvalue references to the values for each field.
  NamedTuple(
      const typename std::remove_cvref<FieldTypes>::type::Type&... _values)
      : values_(_values...) {}

  /// @brief Construct NamedTuple from fields (rvalue).
  /// @param _fields Rvalue references to fields.
  NamedTuple(FieldTypes&&... _fields)
      : values_(std::move(_fields.value_)...) {}

  /// @brief Construct NamedTuple from fields (const lvalue).
  /// @param _fields Const lvalue references to fields.
  NamedTuple(const FieldTypes&... _fields)
      : values_(_fields.value_...) {}

  /// @brief Construct NamedTuple from a tuple containing fields (rvalue).
  /// @param _tup Tuple of fields.
  NamedTuple(rfl::Tuple<FieldTypes...>&& _tup)
      : NamedTuple(rfl::make_from_tuple<NamedTuple<FieldTypes...>>(
            std::forward<rfl::Tuple<FieldTypes...>>(_tup))) {}

  /// @brief Construct NamedTuple from a tuple containing fields (const lvalue).
  /// @param _tup Tuple of fields.
  NamedTuple(const rfl::Tuple<FieldTypes...>& _tup)
      : NamedTuple(rfl::make_from_tuple<NamedTuple<FieldTypes...>>(_tup)) {}

  /// @brief Copy constructor.
  /// @param _other Another NamedTuple to copy from.
  NamedTuple(const NamedTuple<FieldTypes...>& _other) = default;

  /// @brief Move constructor.
  /// @param _other Another NamedTuple to move from.
  NamedTuple(NamedTuple<FieldTypes...>&& _other) = default;

  /// @brief Copy constructor from another NamedTuple with possibly different
  /// field types.
  /// @param _other Another NamedTuple to copy from.
  template <class... OtherFieldTypes>
    requires(!is_single_field_value_type_v<NamedTuple<OtherFieldTypes...>>)
  NamedTuple(const NamedTuple<OtherFieldTypes...>& _other)
      : values_(retrieve_values(_other, seq_)) {}

  /// @brief Move constructor from another NamedTuple with possibly different
  /// field types.
  /// @param _other Another NamedTuple to move from.
  template <class... OtherFieldTypes>
    requires(!is_single_field_value_type_v<NamedTuple<OtherFieldTypes...>>)
  NamedTuple(NamedTuple<OtherFieldTypes...>&& _other)
      : values_(retrieve_values(
            std::forward<NamedTuple<OtherFieldTypes...>>(_other), seq_)) {}

  /// @brief Destructor.
  ~NamedTuple() = default;

  /// @brief Returns a new NamedTuple with additional fields (rvalue overload).
  /// @tparam _name Name of the field to add.
  /// @tparam FType Type of the field to add.
  /// @tparam Tail Additional fields to add.
  /// @param _head Field to add.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <internal::StringLiteral _name, class FType, class... Tail>
  auto add(Field<_name, FType>&& _head, Tail&&... _tail) && {
    using Head = Field<_name, FType>;
    if constexpr (sizeof...(Tail) > 0) {
      return std::move(*this).add_tuple(rfl::tuple_cat(
          internal::named_tuple::to_fields_tuple(std::forward<Head>(_head)),
          internal::named_tuple::to_fields_tuple(
              std::forward<Tail>(_tail))...));
    } else {
      return NamedTuple<FieldTypes..., std::remove_cvref_t<Head>>(
          std::move(*this).make_fields(seq_, std::forward<Head>(_head)));
    }
  }

  /// @brief Returns a new NamedTuple with additional fields (const lvalue
  /// overload).
  /// @tparam _name Name of the field to add.
  /// @tparam FType Type of the field to add.
  /// @tparam Tail Additional fields to add.
  /// @param _head Field to add.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <internal::StringLiteral _name, class FType, class... Tail>
  auto add(Field<_name, FType> _head, const Tail&... _tail) const& {
    using Head = Field<_name, FType>;
    if constexpr (sizeof...(Tail) > 0) {
      return add_tuple(rfl::tuple_cat(
          internal::named_tuple::to_fields_tuple(std::move(_head)),
          internal::named_tuple::to_fields_tuple(_tail)...));
    } else {
      return NamedTuple<FieldTypes..., std::remove_cvref_t<Head>>(
          make_fields(seq_, std::move(_head)));
    }
  }

  /// @brief Add fields from a tuple (rvalue overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @tparam Tail Additional fields to add.
  /// @param _tuple Tuple of fields to add.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent, class... Tail>
  auto add(rfl::Tuple<TupContent...>&& _tuple, Tail&&... _tail) && {
    if constexpr (sizeof...(Tail) > 0) {
      return std::move(*this).add_tuple(rfl::tuple_cat(
          std::forward<rfl::Tuple<TupContent...>>(_tuple),
          internal::named_tuple::to_fields_tuple(
              std::forward<Tail>(_tail))...));
    } else {
      return std::move(*this).add_tuple(
          std::forward<rfl::Tuple<TupContent...>>(_tuple));
    }
  }

  /// @brief Add fields from a tuple (const lvalue overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @tparam Tail Additional fields to add.
  /// @param _tuple Tuple of fields to add.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent, class... Tail>
  auto add(rfl::Tuple<TupContent...> _tuple, const Tail&... _tail) const& {
    if constexpr (sizeof...(Tail) > 0) {
      return add_tuple(rfl::tuple_cat(
          std::move(_tuple),
          internal::named_tuple::to_fields_tuple(_tail)...));
    } else {
      return add_tuple(std::move(_tuple));
    }
  }

  /// @brief Add fields from another NamedTuple (rvalue overload).
  /// @tparam TupContent Types of the NamedTuple fields.
  /// @tparam Tail Additional fields to add.
  /// @param _named_tuple NamedTuple to add fields from.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent, class... Tail>
  auto add(NamedTuple<TupContent...>&& _named_tuple, Tail&&... _tail) && {
    return std::move(*this).add(
        std::forward<rfl::Tuple<TupContent...>>(
            std::forward<NamedTuple<TupContent...>>(_named_tuple).fields()),
        std::forward<Tail>(_tail)...);
  }

  /// @brief Add fields from another NamedTuple (const lvalue overload).
  /// @tparam TupContent Types of the NamedTuple fields.
  /// @tparam Tail Additional fields to add.
  /// @param _named_tuple NamedTuple to add fields from.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent, class... Tail>
  auto add(NamedTuple<TupContent...> _named_tuple,
           const Tail&... _tail) const& {
    return add(std::move(_named_tuple).fields(), _tail...);
  }

  /// @brief Applies a function to each field, returning a new NamedTuple with
  /// the results (rvalue overload).
  /// @tparam F Callable type.
  /// @param _f Function to apply to each field. Must return a NamedTuple.
  /// @return New NamedTuple with fields from the results of _f.
  template <typename F>
  auto and_then(const F& _f) && {
    const auto transform_field = [&_f](auto... _fields) {
      return rfl::tuple_cat(_f(std::move(_fields)).fields()...);
    };
    const auto to_nt = []<class... NewFields>(rfl::Tuple<NewFields...>&& _tup) {
      return NamedTuple<NewFields...>(std::move(_tup));
    };
    auto new_fields = rfl::apply(transform_field, std::move(*this).fields());
    return to_nt(std::move(new_fields));
  }

  /// @brief Applies a function to each field, returning a new NamedTuple with
  /// the results (const lvalue overload).
  /// @tparam F Callable type.
  /// @param _f Function to apply to each field. Must return a NamedTuple.
  /// @return New NamedTuple with fields from the results of _f.
  template <typename F>
  auto and_then(const F& _f) const& {
    const auto transform_field = [&_f](auto... _fields) {
      return rfl::tuple_cat(_f(std::move(_fields)).fields()...);
    };
    const auto to_nt = []<class... NewFields>(rfl::Tuple<NewFields...>&& _tup) {
      return NamedTuple<NewFields...>(std::move(_tup));
    };
    auto new_fields = rfl::apply(transform_field, fields());
    return to_nt(std::move(new_fields));
  }

  /// @brief Invokes a callable object once for each field in order.
  /// @tparam F Callable type.
  /// @param _f Function to apply to each field.
  template <typename F>
  void apply(F&& _f) const& {
    const auto apply_to_field = [&_f](const auto&... fields) {
      ((_f(fields)), ...);
    };
    rfl::apply(apply_to_field, fields());
  }

  /// @brief Returns a tuple containing the fields (rvalue overload).
  /// @return Tuple of fields.
  Fields fields() && { return std::move(*this).make_fields(seq_); }

  /// @brief Returns a tuple containing the fields (const lvalue overload).
  /// @return Tuple of fields.
  Fields fields() const& { return make_fields(seq_); }

  /// @brief Gets a field by index (mutable).
  /// @tparam _index Index of the field.
  /// @return Reference to the field.
  template <int _index>
  auto& get() {
    return rfl::get<_index>(*this);
  }

  /// @brief Gets a field by name (mutable).
  /// @tparam _field_name Name of the field.
  /// @return Reference to the field.
  template <internal::StringLiteral _field_name>
  auto& get() {
    return rfl::get<_field_name>(*this);
  }

  /// @brief Gets a field by the field type (mutable).
  /// @tparam Field Field type.
  /// @return Reference to the field.
  template <class Field>
  auto& get() {
    return rfl::get<Field>(*this);
  }

  /// @brief Gets a field by index (const).
  /// @tparam _index Index of the field.
  /// @return Const reference to the field.
  template <int _index>
  const auto& get() const {
    return rfl::get<_index>(*this);
  }

  /// @brief Gets a field by name (const).
  /// @tparam _field_name Name of the field.
  /// @return Const reference to the field.
  template <internal::StringLiteral _field_name>
  const auto& get() const {
    return rfl::get<_field_name>(*this);
  }

  /// @brief Gets a field by the field type (const).
  /// @tparam Field Field type.
  /// @return Const reference to the field.
  template <class Field>
  const auto& get() const {
    return rfl::get<Field>(*this);
  }

  /// @brief Returns the results wrapped in a field.
  /// @tparam _field_name Name of the field.
  /// @return Field containing the value.
  template <internal::StringLiteral _field_name>
  auto get_field() const {
    return rfl::make_field<_field_name>(rfl::get<_field_name>(*this));
  }

  /// @brief Copy assignment operator.
  /// @param _other NamedTuple to copy from.
  /// @return Reference to this NamedTuple.
  NamedTuple<FieldTypes...>& operator=(
      const NamedTuple<FieldTypes...>& _other) = default;

  /// @brief Move assignment operator.
  /// @param _other NamedTuple to move from.
  /// @return Reference to this NamedTuple.
  NamedTuple<FieldTypes...>& operator=(NamedTuple<FieldTypes...>&& _other) =
      default;

  /// @brief Equality operator.
  /// @param _other NamedTuple to compare with.
  /// @return True if equal, false otherwise.
  inline auto operator==(const rfl::NamedTuple<FieldTypes...>& _other) const {
    return values() == _other.values();
  }

  /// @brief Three-way comparison operator.
  /// @param _other NamedTuple to compare with.
  /// @return Comparison result.
  inline auto operator<=>(const rfl::NamedTuple<FieldTypes...>& _other) const {
    return values() <=> _other.values();
  }

  /// @brief Returns the number of fields, counting ExtraFields individually.
  /// @return Number of fields.
  size_t num_fields() const {
    if constexpr (pos_extra_fields() == -1) {
      return size();
    } else {
      return calc_num_fields<pos_extra_fields()>();
    }
  }

  /// @brief Returns the position of the extra fields, or -1 if there aren't
  /// any.
  /// @return Position of extra fields or -1.
  constexpr static int pos_extra_fields() { return pos_extra_fields_; }

  /// @brief Replaces one or several fields, returning a new version with the
  /// non-replaced fields left unchanged (rvalue overload).
  /// @tparam _name Name of the field to replace.
  /// @tparam FType Type of the field to replace.
  /// @tparam OtherRFields Other fields to replace.
  /// @param _field Field to replace.
  /// @param _other_fields Other fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <internal::StringLiteral _name, class FType, class... OtherRFields>
  auto replace(Field<_name, FType>&& _field,
               OtherRFields&&... _other_fields) && {
    using RField = Field<_name, FType>;
    constexpr auto num_other_fields = sizeof...(OtherRFields);
    if constexpr (num_other_fields == 0) {
      return std::move(*this).template replace_value<RField>(
          std::move(_field.value_));
    } else {
      return std::move(*this).replace_tuple(rfl::tuple_cat(
          internal::named_tuple::to_fields_tuple(std::move(_field)),
          internal::named_tuple::to_fields_tuple(
              std::forward<OtherRFields>(_other_fields))...));
    }
  }

  /// @brief Replaces one or several fields, returning a new version with the
  /// non-replaced fields left unchanged (const lvalue overload).
  /// @tparam _name Name of the field to replace.
  /// @tparam FType Type of the field to replace.
  /// @tparam OtherRFields Other fields to replace.
  /// @param _field Field to replace.
  /// @param _other_fields Other fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <internal::StringLiteral _name, class FType, class... OtherRFields>
  auto replace(Field<_name, FType> _field,
               const OtherRFields&... _other_fields) const& {
    using RField = Field<_name, FType>;
    constexpr auto num_other_fields = sizeof...(OtherRFields);
    if constexpr (num_other_fields == 0) {
      return replace_value<RField>(std::move(_field.value_));
    } else {
      return replace_tuple(rfl::tuple_cat(
          internal::named_tuple::to_fields_tuple(std::move(_field)),
          internal::named_tuple::to_fields_tuple(_other_fields)...));
    }
  }

  /// @brief Replace fields from a tuple (rvalue overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @tparam Tail Additional fields to replace.
  /// @param _tuple Tuple of fields to replace.
  /// @param _tail Additional fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <class... TupContent, class... Tail>
  auto replace(rfl::Tuple<TupContent...>&& _tuple, Tail&&... _tail) && {
    if constexpr (sizeof...(Tail) > 0) {
      return std::move(*this).replace_tuple(rfl::tuple_cat(
          std::forward<rfl::Tuple<TupContent...>>(_tuple),
          internal::named_tuple::to_fields_tuple(
              std::forward<Tail>(_tail))...));
    } else {
      return std::move(*this).replace_tuple(
          std::forward<rfl::Tuple<TupContent...>>(_tuple));
    }
  }

  /// @brief Replace fields from a tuple (const lvalue overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @tparam Tail Additional fields to replace.
  /// @param _tuple Tuple of fields to replace.
  /// @param _tail Additional fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <class... TupContent, class... Tail>
  auto replace(rfl::Tuple<TupContent...> _tuple, const Tail&... _tail) const& {
    if constexpr (sizeof...(Tail) > 0) {
      return replace_tuple(rfl::tuple_cat(
          std::move(_tuple),
          internal::named_tuple::to_fields_tuple(_tail)...));
    } else {
      return replace_tuple(std::move(_tuple));
    }
  }

  /// @brief Replace fields from another NamedTuple (rvalue overload).
  /// @tparam TupContent Types of the NamedTuple fields.
  /// @tparam Tail Additional fields to replace.
  /// @param _named_tuple NamedTuple to replace fields from.
  /// @param _tail Additional fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <class... TupContent, class... Tail>
  auto replace(NamedTuple<TupContent...>&& _named_tuple, Tail&&... _tail) && {
    return std::move(*this).replace(
        std::forward<NamedTuple<TupContent...>>(_named_tuple).fields(),
        std::forward<Tail>(_tail)...);
  }

  /// @brief Replace fields from another NamedTuple (const lvalue overload).
  /// @tparam TupContent Types of the NamedTuple fields.
  /// @tparam Tail Additional fields to replace.
  /// @param _named_tuple NamedTuple to replace fields from.
  /// @param _tail Additional fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <class... TupContent, class... Tail>
  auto replace(NamedTuple<TupContent...> _named_tuple,
               const Tail&... _tail) const& {
    return replace(std::move(_named_tuple).fields(), _tail...);
  }

  /// @brief Returns the size of the NamedTuple (number of fields, not counting
  /// ExtraFields individually).
  /// @return Number of fields.
  static constexpr size_t size() { return rfl::tuple_size_v<Values>; }

  /// @brief Applies a function to every field, returning a new NamedTuple with
  /// the results (rvalue overload).
  /// @tparam F Callable type.
  /// @param _f Function to apply to each field.
  /// @return New NamedTuple with transformed fields.
  template <typename F>
  auto transform(const F& _f) && {
    const auto transform_field = [&_f](auto... fields) {
      return rfl::make_tuple(_f(std::move(fields))...);
    };
    const auto to_nt = []<class... NewFields>(rfl::Tuple<NewFields...>&& _tup) {
      return NamedTuple<NewFields...>(std::move(_tup));
    };
    auto new_fields = rfl::apply(transform_field, std::move(*this).fields());
    return to_nt(std::move(new_fields));
  }

  /// @brief Applies a function to every field, returning a new NamedTuple with
  /// the results (const lvalue overload).
  /// @tparam F Callable type.
  /// @param _f Function to apply to each field.
  /// @return New NamedTuple with transformed fields.
  template <typename F>
  auto transform(const F& _f) const& {
    const auto transform_field = [&_f](auto... fields) {
      return rfl::make_tuple(_f(std::move(fields))...);
    };
    const auto to_nt = []<class... NewFields>(rfl::Tuple<NewFields...>&& _tup) {
      return NamedTuple<NewFields...>(std::move(_tup));
    };
    auto new_fields = rfl::apply(transform_field, fields());
    return to_nt(std::move(new_fields));
  }

  /// @brief Returns the underlying rfl::Tuple of values (mutable).
  /// @return Reference to the tuple of values.
  Values& values() { return values_; }

  /// @brief Returns the underlying rfl::Tuple of values (const).
  /// @return Const reference to the tuple of values.
  const Values& values() const { return values_; }

 private:
  /// @brief Adds the elements of a tuple to a newly created NamedTuple (rvalue
  /// overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @param _tuple Tuple of fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent>
  constexpr auto add_tuple(rfl::Tuple<TupContent...>&& _tuple) && {
    if constexpr (sizeof...(TupContent) == 0) {
      return std::move(*this);
    } else {
      return [&]<int... _is, int... _js>(
                 std::integer_sequence<int, _is...>,
                 std::integer_sequence<int, _js...>) {
        return NamedTuple<FieldTypes..., std::remove_cvref_t<TupContent>...>(
            FieldTypes(std::move(rfl::get<_is>(values_)))...,
            std::move(rfl::get<_js>(_tuple))...);
      }(seq_, std::make_integer_sequence<int, sizeof...(TupContent)>());
    }
  }

  /// @brief Adds the elements of a tuple to a newly created NamedTuple (const
  /// lvalue overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @param _tuple Tuple of fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent>
  constexpr auto add_tuple(rfl::Tuple<TupContent...>&& _tuple) const& {
    if constexpr (sizeof...(TupContent) == 0) {
      return *this;
    } else {
      return [&]<int... _is, int... _js>(
                 std::integer_sequence<int, _is...>,
                 std::integer_sequence<int, _js...>) {
        return NamedTuple<FieldTypes..., std::remove_cvref_t<TupContent>...>(
            FieldTypes(rfl::get<_is>(values_))...,
            std::move(rfl::get<_js>(_tuple))...);
      }(seq_, std::make_integer_sequence<int, sizeof...(TupContent)>());
    }
  }

  /// @brief Calculates the number of fields, counting ExtraFields individually.
  /// @tparam _pos Position of ExtraFields.
  /// @return Number of fields.
  template <int _pos>
  size_t calc_num_fields() const {
    const auto& raw = get<_pos>();
    using RawT = std::remove_cvref_t<decltype(raw)>;
    if constexpr (std::is_pointer_v<RawT>) {
      if (!raw) {
        return size() - 1;
      }
      const auto& inner = *raw;
      using InnerT = std::remove_cvref_t<decltype(inner)>;
      if constexpr (std::is_pointer_v<InnerT>) {
        return inner ? size() + internal::unwrap_field_value(*inner).size() - 1
                     : size() - 1;
      } else {
        return size() + internal::unwrap_field_value(inner).size() - 1;
      }
    } else {
      const auto& extra_fields = internal::unwrap_field_value(raw);
      return size() + extra_fields.size() - 1;
    }
  }

  /// @brief Finds the position of the extra fields, or -1 if there aren't any.
  /// O(1) template instantiation depth so wide records (e.g. 1,024 fields)
  /// never exhaust compiler recursion limits.
  /// @return Position of ExtraFields or -1.
  template <class FT>
  static constexpr bool is_extra_slot_v =
      internal::is_extra_fields_v<std::remove_cvref_t<FT>> ||
      (std::is_pointer_v<std::remove_cvref_t<FT>> &&
       internal::is_extra_fields_v<
           std::remove_pointer_t<std::remove_cvref_t<FT>>>);

  constexpr static int find_extra_fields() {
    constexpr std::array<bool, sizeof...(FieldTypes)> is_extra{
        is_extra_slot_v<typename FieldTypes::Type>...};
    constexpr std::size_t extra_count =
        (static_cast<std::size_t>(is_extra_slot_v<typename FieldTypes::Type>) +
         ... + std::size_t{0});
    static_assert(extra_count <= 1,
                  "There can only be one rfl::ExtraFields in any struct or "
                  "named tuple.");
    for (std::size_t i = 0; i < is_extra.size(); ++i) {
      if (is_extra[i]) return static_cast<int>(i);
    }
    return -1;
  }

  /// @brief Generates the fields for the NamedTuple (rvalue overload).
  /// @tparam _is Indices of the fields.
  /// @tparam AdditionalArgs Additional arguments to append.
  /// @param _args Additional fields to append.
  /// @return Tuple of fields.
  template <int... _is, class... AdditionalArgs>
  auto make_fields(std::integer_sequence<int, _is...>,
                   AdditionalArgs&&... _args) && {
    const auto wrap = [this]<int _i>(Index<_i>) {
      using FieldType = internal::nth_element_t<_i, FieldTypes...>;
      return FieldType(std::move(rfl::get<_i>(values_)));
    };
    return rfl::make_tuple(wrap(Index<_is>{})...,
                           std::forward<AdditionalArgs>(_args)...);
  }

  /// @brief Generates the fields for the NamedTuple (const lvalue overload).
  /// @tparam _is Indices of the fields.
  /// @tparam AdditionalArgs Additional arguments to append.
  /// @param _args Additional fields to append.
  /// @return Tuple of fields.
  template <int... _is, class... AdditionalArgs>
  auto make_fields(std::integer_sequence<int, _is...>,
                   AdditionalArgs&&... _args) const& {
    const auto wrap = [this]<int _i>(Index<_i>) {
      using FieldType = internal::nth_element_t<_i, FieldTypes...>;
      return FieldType(rfl::get<_i>(values_));
    };
    return rfl::make_tuple(wrap(Index<_is>{})...,
                           std::forward<AdditionalArgs>(_args)...);
  }

  /// @brief Generates a new NamedTuple with one value replaced with a new
  /// value (rvalue values overload).
  /// @tparam _index Index of the field to replace.
  /// @tparam T Value to replace with.
  /// @tparam _is Indices of the fields.
  /// @param _values Tuple of values to move unreplaced fields from.
  /// @param _val Value to replace with.
  /// @return New NamedTuple with replaced value.
  template <int _index, class T, int... _is>
  auto make_replaced(Values&& _values, T&& _val,
                     std::integer_sequence<int, _is...>) const {
    const auto wrap = [&]<int _i>(Index<_i>) {
      using FieldType = internal::nth_element_t<_i, FieldTypes...>;
      if constexpr (_i == _index) {
        return FieldType(std::forward<T>(_val));
      } else {
        return FieldType(std::move(rfl::get<_i>(_values)));
      }
    };
    return NamedTuple<FieldTypes...>(wrap(Index<_is>{})...);
  }

  /// @brief Generates a new NamedTuple with one value replaced with a new
  /// value (const lvalue values overload — copies only unreplaced fields).
  /// @tparam _index Index of the field to replace.
  /// @tparam T Value to replace with.
  /// @tparam _is Indices of the fields.
  /// @param _values Tuple of values to copy unreplaced fields from.
  /// @param _val Value to replace with.
  /// @return New NamedTuple with replaced value.
  template <int _index, class T, int... _is>
  auto make_replaced(const Values& _values, T&& _val,
                     std::integer_sequence<int, _is...>) const {
    const auto wrap = [&]<int _i>(Index<_i>) {
      using FieldType = internal::nth_element_t<_i, FieldTypes...>;
      if constexpr (_i == _index) {
        return FieldType(std::forward<T>(_val));
      } else {
        return FieldType(rfl::get<_i>(_values));
      }
    };
    return NamedTuple<FieldTypes...>(wrap(Index<_is>{})...);
  }

  /// @brief Replaces the field signified by the field type (rvalue overload).
  /// @tparam Field Field type to replace.
  /// @tparam T Value to replace with.
  /// @param _val Value to replace with.
  /// @return New NamedTuple with replaced value.
  template <class Field, class T>
  NamedTuple<FieldTypes...> replace_value(T&& _val) && {
    using FieldType = std::remove_cvref_t<Field>;
    constexpr auto index = internal::find_index<FieldType::name_, Fields>();
    return make_replaced<index>(std::move(values_), std::forward<T>(_val),
                                seq_);
  }

  /// @brief Replaces the field signified by the field type (const lvalue
  /// overload).
  /// @tparam Field Field type to replace.
  /// @tparam T Value to replace with.
  /// @param _val Value to replace with.
  /// @return New NamedTuple with replaced value.
  template <class Field, class T>
  NamedTuple<FieldTypes...> replace_value(T&& _val) const& {
    using FieldType = std::remove_cvref_t<Field>;
    constexpr auto index = internal::find_index<FieldType::name_, Fields>();
    return make_replaced<index>(values_, std::forward<T>(_val), seq_);
  }

  /// @brief Replaces fields from a tuple (rvalue overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @param _tuple Tuple of fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <class... TupContent>
  auto replace_tuple(rfl::Tuple<TupContent...>&& _tuple) && {
    if constexpr (sizeof...(TupContent) == 0) {
      return std::move(*this);
    } else {
      constexpr std::array<std::string_view, sizeof...(FieldTypes)>
          target_names{
              std::remove_cvref_t<FieldTypes>::name_.string_view()...};
      constexpr std::array<std::string_view, sizeof...(TupContent)> rep_names{
          std::remove_cvref_t<TupContent>::name_.string_view()...};
      static_assert(internal::named_tuple::all_replacements_match(target_names,
                                                                  rep_names),
                    "Field name not found in NamedTuple::replace.");
      return [&]<int... _is>(std::integer_sequence<int, _is...>) {
        const auto pick = [&]<int _i>(Index<_i>) {
          using FieldType = internal::nth_element_t<_i, FieldTypes...>;
          constexpr int r_idx =
              internal::named_tuple::find_last_replacement_index(
                  FieldType::name_.string_view(), rep_names);
          if constexpr (r_idx >= 0) {
            return FieldType(std::move(rfl::get<r_idx>(_tuple)));
          } else {
            return FieldType(std::move(rfl::get<_i>(values_)));
          }
        };
        return NamedTuple<FieldTypes...>(pick(Index<_is>{})...);
      }(seq_);
    }
  }

  /// @brief Replaces fields from a tuple (const lvalue overload).
  /// @tparam TupContent Types of the tuple contents.
  /// @param _tuple Tuple of fields to replace.
  /// @return New NamedTuple with replaced fields.
  template <class... TupContent>
  auto replace_tuple(rfl::Tuple<TupContent...>&& _tuple) const& {
    if constexpr (sizeof...(TupContent) == 0) {
      return *this;
    } else {
      constexpr std::array<std::string_view, sizeof...(FieldTypes)>
          target_names{
              std::remove_cvref_t<FieldTypes>::name_.string_view()...};
      constexpr std::array<std::string_view, sizeof...(TupContent)> rep_names{
          std::remove_cvref_t<TupContent>::name_.string_view()...};
      static_assert(internal::named_tuple::all_replacements_match(target_names,
                                                                  rep_names),
                    "Field name not found in NamedTuple::replace.");
      return [&]<int... _is>(std::integer_sequence<int, _is...>) {
        const auto pick = [&]<int _i>(Index<_i>) {
          using FieldType = internal::nth_element_t<_i, FieldTypes...>;
          constexpr int r_idx =
              internal::named_tuple::find_last_replacement_index(
                  FieldType::name_.string_view(), rep_names);
          if constexpr (r_idx >= 0) {
            return FieldType(std::move(rfl::get<r_idx>(_tuple)));
          } else {
            return FieldType(rfl::get<_i>(values_));
          }
        };
        return NamedTuple<FieldTypes...>(pick(Index<_is>{})...);
      }(seq_);
    }
  }

  /// @brief Retrieves only the selected values directly from another
  /// NamedTuple's values tuple (const lvalue overload — zero copies of dropped
  /// fields).
  template <class... OtherFieldTypes, int... _is>
  constexpr static Values retrieve_values(
      const NamedTuple<OtherFieldTypes...>& _other,
      std::integer_sequence<int, _is...>) {
    constexpr bool kExactTypes =
        (std::is_same_v<
             typename internal::nth_element_t<_is, FieldTypes...>::Type,
             typename internal::nth_element_t<
                 internal::find_index<
                     internal::nth_element_t<_is, FieldTypes...>::name_,
                     rfl::Tuple<OtherFieldTypes...>>(),
                 OtherFieldTypes...>::Type> &&
         ...);
    if constexpr (kExactTypes) {
      return Values(
          rfl::get<internal::find_index<
              internal::nth_element_t<_is, FieldTypes...>::name_,
              rfl::Tuple<OtherFieldTypes...>>()>(_other.values())...);
    } else {
      const auto get_val = [&]<int _i>(Index<_i>) {
        using FieldType = internal::nth_element_t<_i, FieldTypes...>;
        using T = typename FieldType::Type;
        constexpr auto field_name = FieldType::name_;
        constexpr auto index =
            internal::find_index<field_name, rfl::Tuple<OtherFieldTypes...>>();
        return T(rfl::get<index>(_other.values()));
      };
      return Values(get_val(Index<_is>{})...);
    }
  }

  /// @brief Retrieves only the selected values directly from another
  /// NamedTuple's values tuple (rvalue overload — zero moves of dropped
  /// fields).
  template <class... OtherFieldTypes, int... _is>
  constexpr static Values retrieve_values(
      NamedTuple<OtherFieldTypes...>&& _other,
      std::integer_sequence<int, _is...>) {
    constexpr bool kExactTypes =
        (std::is_same_v<
             typename internal::nth_element_t<_is, FieldTypes...>::Type,
             typename internal::nth_element_t<
                 internal::find_index<
                     internal::nth_element_t<_is, FieldTypes...>::name_,
                     rfl::Tuple<OtherFieldTypes...>>(),
                 OtherFieldTypes...>::Type> &&
         ...);
    if constexpr (kExactTypes) {
      return Values(
          std::move(rfl::get<internal::find_index<
                        internal::nth_element_t<_is, FieldTypes...>::name_,
                        rfl::Tuple<OtherFieldTypes...>>()>(_other.values()))...);
    } else {
      const auto get_val = [&]<int _i>(Index<_i>) {
        using FieldType = internal::nth_element_t<_i, FieldTypes...>;
        using T = typename FieldType::Type;
        constexpr auto field_name = FieldType::name_;
        constexpr auto index =
            internal::find_index<field_name, rfl::Tuple<OtherFieldTypes...>>();
        return T(std::move(rfl::get<index>(_other.values())));
      };
      return Values(get_val(Index<_is>{})...);
    }
  }

 private:
  /// @brief The values actually contained in the NamedTuple.
  Values values_;

  /// @brief The position of rfl::ExtraFields, or -1 if there aren't any.
  constexpr static int pos_extra_fields_ = find_extra_fields();
};

// ----------------------------------------------------------------------------

/// @brief Specialization for empty NamedTuple.
template <>
class NamedTuple<> {
 public:
  using Fields = rfl::Tuple<>;
  using Names = Literal<>;
  using Values = rfl::Tuple<>;

  /// @brief Default constructor for empty NamedTuple.
  NamedTuple() {}

  /// @brief Destructor.
  ~NamedTuple() = default;

  /// @brief Returns a new NamedTuple with additional fields.
  /// @tparam _name Name of the field to add.
  /// @tparam FType Type of the field to add.
  /// @tparam Tail Additional fields to add.
  /// @param _head Field to add.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <internal::StringLiteral _name, class FType, class... Tail>
  auto add(Field<_name, FType> _head, Tail&&... _tail) const {
    if constexpr (sizeof...(Tail) > 0) {
      return make_from_fields(rfl::tuple_cat(
          internal::named_tuple::to_fields_tuple(std::move(_head)),
          internal::named_tuple::to_fields_tuple(
              std::forward<Tail>(_tail))...));
    } else {
      return NamedTuple<Field<_name, FType>>(std::move(_head));
    }
  }

  /// @brief Add fields from a tuple.
  /// @tparam TupContent Types of the tuple contents.
  /// @tparam Tail Additional fields to add.
  /// @param _tuple Tuple of fields to add.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent, class... Tail>
  auto add(rfl::Tuple<TupContent...> _tuple, Tail&&... _tail) const {
    if constexpr (sizeof...(Tail) > 0) {
      return make_from_fields(rfl::tuple_cat(
          std::move(_tuple),
          internal::named_tuple::to_fields_tuple(
              std::forward<Tail>(_tail))...));
    } else {
      return make_from_fields(std::move(_tuple));
    }
  }

  /// @brief Add fields from another NamedTuple.
  /// @tparam TupContent Types of the NamedTuple fields.
  /// @tparam Tail Additional fields to add.
  /// @param _named_tuple NamedTuple to add fields from.
  /// @param _tail Additional fields to add.
  /// @return New NamedTuple with added fields.
  template <class... TupContent, class... Tail>
  auto add(NamedTuple<TupContent...> _named_tuple, Tail&&... _tail) const {
    return add(std::move(_named_tuple).fields(), std::forward<Tail>(_tail)...);
  }

  /// @brief Applies a function to each field, returning a new NamedTuple
  /// (always empty).
  /// @tparam F Callable type.
  /// @param _f Function to apply.
  /// @return Empty NamedTuple.
  template <typename F>
  auto and_then(const F&) const {
    return NamedTuple<>();
  }

  /// @brief Does nothing at all (for empty NamedTuple).
  /// @tparam F Callable type.
  /// @param _f Function to apply.
  template <typename F>
  void apply(F&&) const {}

  /// @brief Returns an empty tuple of fields.
  /// @return Empty tuple.
  auto fields() const { return rfl::Tuple(); }

  /// @brief Must always be 0.
  /// @return 0
  size_t num_fields() const { return 0; }

  /// @brief Must always be -1.
  /// @return -1
  constexpr static int pos_extra_fields() { return -1; }

  /// @brief Must always be 0.
  /// @return 0
  static constexpr size_t size() { return 0; }

  /// @brief Returns an empty NamedTuple.
  /// @tparam F Callable type.
  /// @param _f Function to apply.
  /// @return Empty NamedTuple.
  template <typename F>
  auto transform(const F&) const {
    return NamedTuple<>();
  }

  /// @brief Returns an empty tuple of values.
  /// @return Const reference to an empty tuple.
  const Values& values() const noexcept {
    static const Values kEmpty{};
    return kEmpty;
  }

  constexpr bool operator==(const NamedTuple<>&) const noexcept { return true; }

  constexpr auto operator<=>(const NamedTuple<>&) const noexcept {
    return std::strong_ordering::equal;
  }

 private:
  template <class... TupContent>
  static auto make_from_fields(rfl::Tuple<TupContent...>&& _t) {
    if constexpr (sizeof...(TupContent) == 0) {
      return NamedTuple<>();
    } else {
      return NamedTuple<std::remove_cvref_t<TupContent>...>(std::move(_t));
    }
  }
};

// ----------------------------------------------------------------------------

/// @brief Operator* to combine two fields into a NamedTuple.
/// @tparam _name1 Name of first field.
/// @tparam Type1 Type of first field.
/// @tparam _name2 Name of second field.
/// @tparam Type2 Type of second field.
/// @param _f1 First field.
/// @param _f2 Second field.
/// @return NamedTuple containing both fields.
template <internal::StringLiteral _name1, class Type1,
          internal::StringLiteral _name2, class Type2>
inline auto operator*(const rfl::Field<_name1, Type1>& _f1,
                      const rfl::Field<_name2, Type2>& _f2) {
  return NamedTuple(_f1, _f2);
}

/// @brief Operator* to add a field to a NamedTuple.
/// @tparam _name Name of the field.
/// @tparam Type Type of the field.
/// @tparam FieldTypes Types of the NamedTuple fields.
/// @param _tup NamedTuple.
/// @param _f Field to add.
/// @return New NamedTuple with the field added.
template <internal::StringLiteral _name, class Type, class... FieldTypes>
inline auto operator*(const NamedTuple<FieldTypes...>& _tup,
                      const rfl::Field<_name, Type>& _f) {
  return _tup.add(_f);
}

/// @brief Operator* to add a NamedTuple to a field.
/// @tparam _name Name of the field.
/// @tparam Type Type of the field.
/// @tparam FieldTypes Types of the NamedTuple fields.
/// @param _f Field to add.
/// @param _tup NamedTuple.
/// @return New NamedTuple with the field prepended.
template <internal::StringLiteral _name, class Type, class... FieldTypes>
inline auto operator*(const rfl::Field<_name, Type>& _f,
                      const NamedTuple<FieldTypes...>& _tup) {
  return NamedTuple(_f).add(_tup);
}

/// @brief Operator* to combine two NamedTuples.
/// @tparam FieldTypes1 Types of the first NamedTuple fields.
/// @tparam FieldTypes2 Types of the second NamedTuple fields.
/// @param _tup1 First NamedTuple.
/// @param _tup2 Second NamedTuple.
/// @return New NamedTuple with all fields from both.
template <class... FieldTypes1, class... FieldTypes2>
inline auto operator*(const NamedTuple<FieldTypes1...>& _tup1,
                      const NamedTuple<FieldTypes2...>& _tup2) {
  return _tup1.add(_tup2);
}

/// @brief Operator* to combine two fields into a NamedTuple (rvalue overload).
/// @tparam _name1 Name of first field.
/// @tparam Type1 Type of first field.
/// @tparam _name2 Name of second field.
/// @tparam Type2 Type of second field.
/// @param _f1 First field (rvalue).
/// @param _f2 Second field (rvalue).
/// @return NamedTuple containing both fields.
template <internal::StringLiteral _name1, class Type1,
          internal::StringLiteral _name2, class Type2>
inline auto operator*(rfl::Field<_name1, Type1>&& _f1,
                      rfl::Field<_name2, Type2>&& _f2) {
  return NamedTuple(std::forward<Field<_name1, Type1>>(_f1),
                    std::forward<Field<_name2, Type2>>(_f2));
}

/// @brief Operator* to add a field to a NamedTuple (rvalue overload).
/// @tparam _name Name of the field.
/// @tparam Type Type of the field.
/// @tparam FieldTypes Types of the NamedTuple fields.
/// @param _tup NamedTuple (rvalue).
/// @param _f Field to add (rvalue).
/// @return New NamedTuple with the field added.
template <internal::StringLiteral _name, class Type, class... FieldTypes>
inline auto operator*(NamedTuple<FieldTypes...>&& _tup,
                      rfl::Field<_name, Type>&& _f) {
  return std::move(_tup).add(std::forward<Field<_name, Type>>(_f));
}

/// @brief Operator* to add a NamedTuple to a field (rvalue overload).
/// @tparam _name Name of the field.
/// @tparam Type Type of the field.
/// @tparam FieldTypes Types of the NamedTuple fields.
/// @param _f Field to add (rvalue).
/// @param _tup NamedTuple (rvalue).
/// @return New NamedTuple with the field prepended.
template <internal::StringLiteral _name, class Type, class... FieldTypes>
inline auto operator*(rfl::Field<_name, Type>&& _f,
                      NamedTuple<FieldTypes...>&& _tup) {
  return NamedTuple(std::forward<Field<_name, Type>>(_f))
      .add(std::forward<NamedTuple<FieldTypes...>>(_tup));
}

/// @brief Operator* to combine two NamedTuples (rvalue overload).
/// @tparam FieldTypes1 Types of the first NamedTuple fields.
/// @tparam FieldTypes2 Types of the second NamedTuple fields.
/// @param _tup1 First NamedTuple (rvalue).
/// @param _tup2 Second NamedTuple (rvalue).
/// @return New NamedTuple with all fields from both.
template <class... FieldTypes1, class... FieldTypes2>
inline auto operator*(NamedTuple<FieldTypes1...>&& _tup1,
                      NamedTuple<FieldTypes2...>&& _tup2) {
  return std::move(_tup1).add(std::forward<NamedTuple<FieldTypes2...>>(_tup2));
}

}  // namespace rfl

#endif  // RFL_NAMEDTUPLE_HPP_
