#ifndef RFL_NAMEDTUPLE_HPP_
#define RFL_NAMEDTUPLE_HPP_

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Field.hpp"
#include "Literal.hpp"
#include "Tuple.hpp"
#include "apply.hpp"
#include "default.hpp"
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

namespace internal {

struct from_values_t {
  explicit from_values_t() = default;
};

inline constexpr from_values_t from_values{};

struct from_values_tuple_t {
  explicit from_values_tuple_t() = default;
};

inline constexpr from_values_tuple_t from_values_tuple{};

/// Finds the position of rfl::ExtraFields in a field pack, returning -1 if none
/// is present or -2 if more than one is present.
template <class... FieldTypes>
consteval int find_extra_fields() noexcept {
  if constexpr (sizeof...(FieldTypes) == 0) {
    return -1;
  } else {
    constexpr std::array<bool, sizeof...(FieldTypes)> flags{
        is_extra_fields_v<typename std::remove_cvref_t<FieldTypes>::Type>...};
    int idx = -1;
    for (std::size_t i = 0; i < flags.size(); ++i) {
      if (flags[i]) {
        if (idx != -1) {
          return -2;
        }
        idx = static_cast<int>(i);
      }
    }
    return idx;
  }
}

template <class T>
struct is_named_tuple_source : std::false_type {};

template <StringLiteral _name, class FType>
struct is_named_tuple_source<Field<_name, FType>> : std::true_type {};

template <class... Fs>
struct is_named_tuple_source<NamedTuple<Fs...>> : std::true_type {};

template <class... Fs>
struct is_named_tuple_source<rfl::Tuple<Fs...>> : std::true_type {};

template <class T>
inline constexpr bool is_named_tuple_source_v =
    is_named_tuple_source<std::remove_cvref_t<T>>::value;

}  // namespace internal

// ----------------------------------------------------------------------------

template <class... FieldTypes>
class NamedTuple {
  static constexpr auto seq_ =
      std::make_integer_sequence<int, sizeof...(FieldTypes)>();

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
  NamedTuple(const FieldTypes&... _fields) : values_(_fields.value_...) {}

  /// @brief Construct NamedTuple from a tuple containing fields (rvalue).
  /// @param _tup Tuple of fields.
  NamedTuple(rfl::Tuple<FieldTypes...>&& _tup)
      : NamedTuple(rfl::make_from_tuple<NamedTuple<FieldTypes...>>(
            std::forward<rfl::Tuple<FieldTypes...>>(_tup))) {}

  /// @brief Construct NamedTuple from a tuple containing fields (const lvalue).
  /// @param _tup Tuple of fields.
  NamedTuple(const rfl::Tuple<FieldTypes...>& _tup)
      : NamedTuple(rfl::make_from_tuple<NamedTuple<FieldTypes...>>(_tup)) {}

  /// @brief Construct NamedTuple directly from its Values tuple (rvalue).
  explicit NamedTuple(internal::from_values_tuple_t, Values&& _values) noexcept(
      std::is_nothrow_move_constructible_v<Values>)
      : values_(std::move(_values)) {}

  /// @brief Construct NamedTuple directly from its Values tuple (const lvalue).
  explicit NamedTuple(internal::from_values_tuple_t, const Values& _values)
      : values_(_values) {}

  /// @brief Construct NamedTuple directly from raw field values.
  template <class... Args>
    requires(sizeof...(Args) == sizeof...(FieldTypes))
  explicit NamedTuple(internal::from_values_t, Args&&... _args)
      : values_(std::forward<Args>(_args)...) {}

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
  NamedTuple(const NamedTuple<OtherFieldTypes...>& _other)
      : values_(retrieve_const_value<FieldTypes>(_other)...) {}

  /// @brief Move constructor from another NamedTuple with possibly different
  /// field types.
  /// @param _other Another NamedTuple to move from.
  template <class... OtherFieldTypes>
  NamedTuple(NamedTuple<OtherFieldTypes...>&& _other)
      : values_(retrieve_moved_value<FieldTypes>(std::move(_other))...) {}

  /// @brief Destructor.
  ~NamedTuple() = default;

  /// @brief Returns a new NamedTuple with additional fields (rvalue overload).
  /// @tparam Head First field, tuple of fields, or NamedTuple to add.
  /// @tparam Tail Additional fields, tuples of fields, or NamedTuples to add.
  /// @param _head First source to add.
  /// @param _tail Additional sources to add.
  /// @return New NamedTuple with added fields.
  template <class Head, class... Tail>
    requires(internal::is_named_tuple_source_v<Head> && ... &&
             internal::is_named_tuple_source_v<Tail>)
  auto add(Head&& _head, Tail&&... _tail) &&;

  /// @brief Returns a new NamedTuple with additional fields (const lvalue
  /// overload).
  /// @tparam Head First field, tuple of fields, or NamedTuple to add.
  /// @tparam Tail Additional fields, tuples of fields, or NamedTuples to add.
  /// @param _head First source to add.
  /// @param _tail Additional sources to add.
  /// @return New NamedTuple with added fields.
  template <class Head, class... Tail>
    requires(internal::is_named_tuple_source_v<Head> && ... &&
             internal::is_named_tuple_source_v<Tail>)
  auto add(Head&& _head, Tail&&... _tail) const&;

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
  NamedTuple<FieldTypes...>& operator=(
      NamedTuple<FieldTypes...>&& _other) noexcept = default;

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
  /// @tparam Head First field, tuple of fields, or NamedTuple to replace.
  /// @tparam Tail Additional replacement sources.
  /// @param _head First replacement source.
  /// @param _tail Additional replacement sources.
  /// @return New NamedTuple with replaced fields.
  template <class Head, class... Tail>
    requires(internal::is_named_tuple_source_v<Head> && ... &&
             internal::is_named_tuple_source_v<Tail>)
  auto replace(Head&& _head, Tail&&... _tail) &&;

  /// @brief Replaces one or several fields, returning a new version with the
  /// non-replaced fields left unchanged (const lvalue overload).
  /// @tparam Head First field, tuple of fields, or NamedTuple to replace.
  /// @tparam Tail Additional replacement sources.
  /// @param _head First replacement source.
  /// @param _tail Additional replacement sources.
  /// @return New NamedTuple with replaced fields.
  template <class Head, class... Tail>
    requires(internal::is_named_tuple_source_v<Head> && ... &&
             internal::is_named_tuple_source_v<Tail>)
  auto replace(Head&& _head, Tail&&... _tail) const&;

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
  /// @brief Calculates the number of fields, counting ExtraFields individually.
  /// @tparam _pos Position of ExtraFields.
  /// @return Number of fields.
  template <int _pos>
  size_t calc_num_fields() const {
    const auto& extra_fields = get<_pos>();
    if constexpr (std::is_pointer_v<
                      std::remove_cvref_t<decltype(extra_fields)>>) {
      return size() + extra_fields->size() - 1;
    } else {
      return size() + extra_fields.size() - 1;
    }
  }

  /// @brief Generates the fields for the NamedTuple (rvalue overload).
  /// @tparam _is Indices of the fields.
  /// @return Tuple of fields.
  template <int... _is>
  auto make_fields(std::integer_sequence<int, _is...>) && {
    return rfl::make_tuple(
        std::remove_cvref_t<FieldTypes>(std::move(rfl::get<_is>(values_)))...);
  }

  /// @brief Generates the fields for the NamedTuple (const lvalue overload).
  /// @tparam _is Indices of the fields.
  /// @return Tuple of fields.
  template <int... _is>
  auto make_fields(std::integer_sequence<int, _is...>) const& {
    return rfl::make_tuple(
        std::remove_cvref_t<FieldTypes>(rfl::get<_is>(values_))...);
  }

  /// @brief Retrieves a single field value by name from another NamedTuple
  /// without materializing an intermediate tuple of fields (const lvalue).
  template <class TargetField, class... OtherFieldTypes>
  static decltype(auto) retrieve_const_value(
      const NamedTuple<OtherFieldTypes...>& _other) {
    using CleanTarget = std::remove_cvref_t<TargetField>;
    using DstType = typename CleanTarget::Type;
    constexpr int index =
        internal::find_index<CleanTarget::name_,
                             typename NamedTuple<OtherFieldTypes...>::Fields>();
    const auto& val = rfl::get<index>(_other.values());
    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(val)>,
                                 std::remove_cvref_t<DstType>>) {
      return val;
    } else if constexpr (std::is_same_v<std::remove_cvref_t<decltype(val)>,
                                        Default>) {
      return DstType();
    } else {
      return static_cast<DstType>(val);
    }
  }

  /// @brief Retrieves a single field value by name from another NamedTuple
  /// without materializing an intermediate tuple of fields (rvalue).
  template <class TargetField, class... OtherFieldTypes>
  static decltype(auto) retrieve_moved_value(
      NamedTuple<OtherFieldTypes...>&& _other) {
    using CleanTarget = std::remove_cvref_t<TargetField>;
    using DstType = typename CleanTarget::Type;
    constexpr int index =
        internal::find_index<CleanTarget::name_,
                             typename NamedTuple<OtherFieldTypes...>::Fields>();
    auto& val = rfl::get<index>(_other.values());
    using ValNoRef = std::remove_reference_t<decltype(val)>;
    if constexpr (std::is_same_v<ValNoRef, DstType>) {
      return std::move(val);
    } else if constexpr (std::is_same_v<std::remove_cv_t<ValNoRef>, Default>) {
      return DstType();
    } else if constexpr (std::is_const_v<ValNoRef>) {
      return static_cast<DstType>(val);
    } else {
      return static_cast<DstType>(std::move(val));
    }
  }

 private:
  /// @brief The values actually contained in the NamedTuple.
  Values values_;

  /// @brief The position of rfl::ExtraFields, or -1 if there aren't any.
  constexpr static int pos_extra_fields_ =
      internal::find_extra_fields<FieldTypes...>();

  static_assert(pos_extra_fields_ != -2,
                "There can only be one rfl::ExtraFields in any struct or "
                "named tuple.");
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

  /// @brief Construct empty NamedTuple directly from its Values tuple (rvalue).
  explicit NamedTuple(internal::from_values_tuple_t, Values&&) noexcept {}

  /// @brief Construct empty NamedTuple directly from its Values tuple (const
  /// lvalue).
  explicit NamedTuple(internal::from_values_tuple_t, const Values&) noexcept {}

  /// @brief Construct empty NamedTuple directly from zero values.
  explicit NamedTuple(internal::from_values_t) noexcept {}

  /// @brief Destructor.
  ~NamedTuple() = default;

  /// @brief Returns a new NamedTuple with additional fields.
  /// @tparam Head First field, tuple of fields, or NamedTuple to add.
  /// @tparam Tail Additional fields, tuples of fields, or NamedTuples to add.
  /// @param _head First source to add.
  /// @param _tail Additional sources to add.
  /// @return New NamedTuple with added fields.
  template <class Head, class... Tail>
    requires(internal::is_named_tuple_source_v<Head> && ... &&
             internal::is_named_tuple_source_v<Tail>)
  auto add(Head&& _head, Tail&&... _tail) const;

  /// @brief Applies a function to each field, returning a new NamedTuple
  /// (always empty).
  /// @tparam F Callable type.
  /// @return Empty NamedTuple.
  template <typename F>
  auto and_then(const F&) const {
    return NamedTuple<>();
  }

  /// @brief Does nothing at all (for empty NamedTuple).
  /// @tparam F Callable type.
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
  /// @return Empty NamedTuple.
  template <typename F>
  auto transform(const F&) const {
    return NamedTuple<>();
  }

  /// @brief Returns an empty tuple of values.
  /// @return Empty tuple.
  auto values() const { return rfl::Tuple(); }
};

// ----------------------------------------------------------------------------

namespace internal {

template <class T>
struct NamedTupleSourceTraits;

template <StringLiteral _name, class FType>
struct NamedTupleSourceTraits<Field<_name, FType>> {
  static constexpr std::size_t size = 1;
  using AsNamedTuple = NamedTuple<Field<_name, FType>>;

  static consteval std::array<std::string_view, 1> names() noexcept {
    return {_name.string_view()};
  }

  template <std::size_t I>
  static auto& value_at(Field<_name, FType>& _f) noexcept {
    static_assert(I == 0);
    return _f.value_;
  }

  template <std::size_t I>
  static const auto& value_at(const Field<_name, FType>& _f) noexcept {
    static_assert(I == 0);
    return _f.value_;
  }
};

template <class... Fs>
struct NamedTupleSourceTraits<NamedTuple<Fs...>> {
  static constexpr std::size_t size = sizeof...(Fs);
  using AsNamedTuple = NamedTuple<Fs...>;

  static consteval std::array<std::string_view, sizeof...(Fs)>
  names() noexcept {
    if constexpr (sizeof...(Fs) == 0) {
      return {};
    } else {
      return {std::remove_cvref_t<Fs>::name_.string_view()...};
    }
  }

  template <std::size_t I>
  static auto& value_at(NamedTuple<Fs...>& _nt) noexcept {
    return rfl::get<static_cast<int>(I)>(_nt.values());
  }

  template <std::size_t I>
  static const auto& value_at(const NamedTuple<Fs...>& _nt) noexcept {
    return rfl::get<static_cast<int>(I)>(_nt.values());
  }
};

template <class... Fs>
struct NamedTupleSourceTraits<rfl::Tuple<Fs...>> {
  static constexpr std::size_t size = sizeof...(Fs);
  using AsNamedTuple = NamedTuple<std::remove_cvref_t<Fs>...>;

  static consteval std::array<std::string_view, sizeof...(Fs)>
  names() noexcept {
    if constexpr (sizeof...(Fs) == 0) {
      return {};
    } else {
      return {std::remove_cvref_t<Fs>::name_.string_view()...};
    }
  }

  template <std::size_t I>
  static auto& value_at(rfl::Tuple<Fs...>& _tup) noexcept {
    return rfl::get<static_cast<int>(I)>(_tup).value_;
  }

  template <std::size_t I>
  static const auto& value_at(const rfl::Tuple<Fs...>& _tup) noexcept {
    return rfl::get<static_cast<int>(I)>(_tup).value_;
  }
};

template <class T>
struct is_field_source : std::false_type {};

template <StringLiteral _name, class FType>
struct is_field_source<Field<_name, FType>> : std::true_type {};

template <class T>
inline constexpr bool is_movable_rvalue_v =
    !std::is_lvalue_reference_v<T> &&
    !std::is_const_v<std::remove_reference_t<T>>;

template <std::size_t I, class T>
struct IndexedSourceRef {
  T&& ref;
};

template <class Seq, class... Sources>
struct SourceRefPackImpl;

template <std::size_t... Is, class... Sources>
struct SourceRefPackImpl<std::index_sequence<Is...>, Sources...>
    : IndexedSourceRef<Is, Sources>... {
  constexpr explicit SourceRefPackImpl(Sources&&... _sources) noexcept
      : IndexedSourceRef<Is, Sources>{std::forward<Sources>(_sources)}... {}
};

template <std::size_t I, class T>
constexpr T&& get_source_ref(IndexedSourceRef<I, T>& _slot) noexcept {
  return std::forward<T>(_slot.ref);
}

template <class... NTs>
struct concat_add_named_tuples;

template <class... Fs1, class... Fs2>
struct concat_add_named_tuples<NamedTuple<Fs1...>, NamedTuple<Fs2...>> {
  using type = NamedTuple<Fs1..., Fs2...>;
};

template <class... Fs1, class... Fs2, class... Fs3>
struct concat_add_named_tuples<NamedTuple<Fs1...>, NamedTuple<Fs2...>,
                               NamedTuple<Fs3...>> {
  using type = NamedTuple<Fs1..., Fs2..., Fs3...>;
};

template <class... Fs1, class... Fs2, class... Fs3, class... Fs4>
struct concat_add_named_tuples<NamedTuple<Fs1...>, NamedTuple<Fs2...>,
                               NamedTuple<Fs3...>, NamedTuple<Fs4...>> {
  using type = NamedTuple<Fs1..., Fs2..., Fs3..., Fs4...>;
};

template <std::size_t I, class Pack>
using add_source_nt_at_t = typename NamedTupleSourceTraits<
    std::remove_cvref_t<decltype(rfl::internal::get_source_ref<I>(
        std::declval<Pack&>()))>>::AsNamedTuple;

template <class Pack, std::size_t Begin, std::size_t Count>
struct merge_add_named_tuple_units {
  static constexpr std::size_t q1 = Count / 4;
  static constexpr std::size_t q2 = Count / 2;
  static constexpr std::size_t q3 = (3 * Count) / 4;
  using type = typename concat_add_named_tuples<
      typename merge_add_named_tuple_units<Pack, Begin, q1>::type,
      typename merge_add_named_tuple_units<Pack, Begin + q1, q2 - q1>::type,
      typename merge_add_named_tuple_units<Pack, Begin + q2, q3 - q2>::type,
      typename merge_add_named_tuple_units<Pack, Begin + q3,
                                           Count - q3>::type>::type;
};

template <class Pack, std::size_t Begin>
struct merge_add_named_tuple_units<Pack, Begin, 1> {
  using type = add_source_nt_at_t<Begin, Pack>;
};

template <class Pack, std::size_t Begin>
struct merge_add_named_tuple_units<Pack, Begin, 2> {
  using type =
      typename concat_add_named_tuples<add_source_nt_at_t<Begin, Pack>,
                                       add_source_nt_at_t<Begin + 1, Pack>>::
          type;
};

template <class Pack, std::size_t Begin>
struct merge_add_named_tuple_units<Pack, Begin, 3> {
  using type = typename concat_add_named_tuples<
      add_source_nt_at_t<Begin, Pack>, add_source_nt_at_t<Begin + 1, Pack>,
      add_source_nt_at_t<Begin + 2, Pack>>::type;
};

template <bool TailAllFields, class Pack, class Head, class... Tail>
struct add_result_named_tuple_dispatch {
  using type = typename merge_add_named_tuple_units<Pack, 0,
                                                    1 + sizeof...(Tail)>::type;
};

template <class Pack, class... Fs, class... TailFields>
struct add_result_named_tuple_dispatch<true, Pack, NamedTuple<Fs...>,
                                       TailFields...> {
  using type = NamedTuple<Fs..., TailFields...>;
};

template <class Pack, class S0, class S1>
struct add_result_named_tuple_dispatch<false, Pack, S0, S1> {
  using type = typename concat_add_named_tuples<
      typename NamedTupleSourceTraits<S0>::AsNamedTuple,
      typename NamedTupleSourceTraits<S1>::AsNamedTuple>::type;
};

struct FlatIndex {
  std::size_t source_idx = 0;
  std::size_t elem_idx = 0;
};

template <std::size_t Total>
struct AddPlan {
  std::array<FlatIndex, Total> map{};
};

template <class... CleanSources>
consteval auto compute_add_plan() noexcept {
  constexpr std::array<std::size_t, sizeof...(CleanSources)> sizes{
      NamedTupleSourceTraits<CleanSources>::size...};
  constexpr std::size_t total =
      (std::size_t{0} + ... + NamedTupleSourceTraits<CleanSources>::size);
  AddPlan<total> result{};
  std::size_t out = 0;
  for (std::size_t s = 0; s < sizeof...(CleanSources); ++s) {
    for (std::size_t e = 0; e < sizes[s]; ++e) {
      result.map[out++] = FlatIndex{s, e};
    }
  }
  return result;
}

template <class... CleanSources>
struct AddPlanHolder {
  static constexpr auto plan = compute_add_plan<CleanSources...>();
};

template <std::size_t N>
struct ReplacePlan {
  std::array<FlatIndex, N> map{};
  bool all_found = true;
};

template <std::size_t SrcIdx, class CleanSrc, std::size_t N>
consteval void apply_replace_source(
    const std::array<std::string_view, N>& _dst_names,
    ReplacePlan<N>& _result) noexcept {
  constexpr std::size_t M = NamedTupleSourceTraits<CleanSrc>::size;
  if constexpr (M > 0) {
    constexpr auto rep_names = NamedTupleSourceTraits<CleanSrc>::names();
    for (std::size_t e = 0; e < M; ++e) {
      bool found = false;
      for (std::size_t d = 0; d < N; ++d) {
        if (_dst_names[d] == rep_names[e]) {
          _result.map[d] = FlatIndex{SrcIdx, e};
          found = true;
          break;
        }
      }
      if (!found) {
        _result.all_found = false;
      }
    }
  }
}

template <class DstNT, class... CleanRepSources, std::size_t... Js>
consteval auto compute_replace_plan_impl(std::index_sequence<Js...>) noexcept {
  constexpr std::size_t N = DstNT::size();
  ReplacePlan<N> result{};
  for (std::size_t i = 0; i < N; ++i) {
    result.map[i] = FlatIndex{0, i};
  }
  constexpr auto dst_names = NamedTupleSourceTraits<DstNT>::names();
  (apply_replace_source<Js + 1, CleanRepSources, N>(dst_names, result), ...);
  return result;
}

template <class DstNT, class... CleanRepSources>
consteval auto compute_replace_plan() noexcept {
  return compute_replace_plan_impl<DstNT, CleanRepSources...>(
      std::index_sequence_for<CleanRepSources...>{});
}

template <class DstNT, class... CleanRepSources>
struct ReplacePlanHolder {
  static constexpr auto plan = compute_replace_plan<DstNT, CleanRepSources...>();
};

template <std::size_t Total, std::size_t NumSources>
consteval bool plan_all_movable(
    const std::array<FlatIndex, Total>& _map,
    const std::array<bool, NumSources>& _movable) noexcept {
  for (std::size_t i = 0; i < Total; ++i) {
    if (!_movable[_map[i].source_idx]) {
      return false;
    }
  }
  return true;
}

template <std::size_t Total, std::size_t NumSources>
consteval bool plan_all_lvalue(
    const std::array<FlatIndex, Total>& _map,
    const std::array<bool, NumSources>& _movable) noexcept {
  for (std::size_t i = 0; i < Total; ++i) {
    if (_movable[_map[i].source_idx]) {
      return false;
    }
  }
  return true;
}

template <class ResultNT>
struct all_fields_copy_constructible;

template <class... ResultFieldTypes>
struct all_fields_copy_constructible<NamedTuple<ResultFieldTypes...>> {
  static constexpr bool value =
      (std::is_copy_constructible_v<
           typename std::remove_cvref_t<ResultFieldTypes>::Type> &&
       ...);
};

// rfl::Tuple only exposes homogeneous all-const-ref and all-rvalue-ref
// constructors (no mixed per-element forwarding constructor). When constructing
// a NamedTuple from a mix of lvalue and rvalue sources:
//  - If any result field is non-copy-constructible (e.g. move-only), we must
//    use the all-rvalue-ref path so movable/defaulted fields move directly.
//  - If all fields are copy-constructible and all selected sources are lvalues,
//    or *this (source 0) is an lvalue while not every selected source is an
//    rvalue, prefer the all-const-ref path so unchanged lvalue fields are
//    copied once directly into Tuple rather than copied into a prvalue
//    temporary and then moved.
//  - Otherwise (all selected sources are rvalues, or *this is an rvalue), use
//    the all-rvalue-ref path so *this fields are moved directly with 0 copies.
template <class ResultNT, std::size_t Total, std::size_t NumSources>
consteval bool should_use_copy(
    const std::array<FlatIndex, Total>& _map,
    const std::array<bool, NumSources>& _movable) noexcept {
  if constexpr (!all_fields_copy_constructible<ResultNT>::value) {
    return false;
  } else {
    const bool all_movable = plan_all_movable(_map, _movable);
    const bool all_lvalue = plan_all_lvalue(_map, _movable);
    return all_lvalue || (!all_movable && !_movable[0]);
  }
}

template <std::size_t SourceIdx, std::size_t ElemIdx, class DstType, class Pack>
decltype(auto) get_source_elem_for_move(Pack& _pack) {
  decltype(auto) src = get_source_ref<SourceIdx>(_pack);
  using SrcRef = decltype(src);
  using CleanSrc = std::remove_cvref_t<SrcRef>;
  if constexpr (is_movable_rvalue_v<SrcRef>) {
    auto& val =
        NamedTupleSourceTraits<CleanSrc>::template value_at<ElemIdx>(src);
    using ValNoRef = std::remove_reference_t<decltype(val)>;
    if constexpr (std::is_same_v<ValNoRef, DstType>) {
      return std::move(val);
    } else if constexpr (std::is_same_v<std::remove_cv_t<ValNoRef>, Default>) {
      return DstType();
    } else if constexpr (std::is_const_v<ValNoRef>) {
      return static_cast<DstType>(val);
    } else {
      return static_cast<DstType>(std::move(val));
    }
  } else {
    const auto& val =
        NamedTupleSourceTraits<CleanSrc>::template value_at<ElemIdx>(src);
    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(val)>, Default>) {
      return DstType();
    } else {
      return static_cast<DstType>(val);
    }
  }
}

template <std::size_t SourceIdx, std::size_t ElemIdx, class DstType, class Pack>
decltype(auto) get_source_elem_for_copy(Pack& _pack) {
  const auto& src = get_source_ref<SourceIdx>(_pack);
  using CleanSrc = std::remove_cvref_t<decltype(src)>;
  const auto& val =
      NamedTupleSourceTraits<CleanSrc>::template value_at<ElemIdx>(src);
  if constexpr (std::is_same_v<std::remove_cvref_t<decltype(val)>,
                               std::remove_cvref_t<DstType>>) {
    return val;
  } else if constexpr (std::is_same_v<std::remove_cvref_t<decltype(val)>,
                                      Default>) {
    return DstType();
  } else {
    return static_cast<DstType>(val);
  }
}

template <class ResultNT, class PlanHolder, bool UseCopy, class Seq>
struct ConstructNamedTupleFromPlan;

template <class... ResultFieldTypes, class PlanHolder, bool UseCopy,
          std::size_t... Is>
struct ConstructNamedTupleFromPlan<NamedTuple<ResultFieldTypes...>, PlanHolder,
                                   UseCopy, std::index_sequence<Is...>> {
  template <class Pack>
  static NamedTuple<ResultFieldTypes...> make(Pack& _pack) {
    if constexpr (UseCopy) {
      return NamedTuple<ResultFieldTypes...>(
          from_values,
          get_source_elem_for_copy<
              PlanHolder::plan.map[Is].source_idx,
              PlanHolder::plan.map[Is].elem_idx,
              typename std::remove_cvref_t<ResultFieldTypes>::Type>(_pack)...);
    } else {
      return NamedTuple<ResultFieldTypes...>(
          from_values,
          get_source_elem_for_move<
              PlanHolder::plan.map[Is].source_idx,
              PlanHolder::plan.map[Is].elem_idx,
              typename std::remove_cvref_t<ResultFieldTypes>::Type>(_pack)...);
    }
  }
};

template <class Head, class... Tail>
auto add_named_tuple_impl(Head&& _head, Tail&&... _tail) {
  using Pack =
      SourceRefPackImpl<std::make_index_sequence<1 + sizeof...(Tail)>, Head,
                        Tail...>;
  using ResultNT = typename add_result_named_tuple_dispatch<
      (is_field_source<std::remove_cvref_t<Tail>>::value && ...), Pack,
      std::remove_cvref_t<Head>, std::remove_cvref_t<Tail>...>::type;
  constexpr std::size_t total = ResultNT::size();
  if constexpr (total == 0) {
    return NamedTuple<>();
  } else {
    using PlanHolder =
        AddPlanHolder<std::remove_cvref_t<Head>, std::remove_cvref_t<Tail>...>;
    constexpr std::array<bool, 1 + sizeof...(Tail)> movable{
        is_movable_rvalue_v<Head>, is_movable_rvalue_v<Tail>...};
    constexpr bool use_copy =
        should_use_copy<ResultNT>(PlanHolder::plan.map, movable);
    Pack pack(std::forward<Head>(_head), std::forward<Tail>(_tail)...);
    return ConstructNamedTupleFromPlan<
        ResultNT, PlanHolder, use_copy,
        std::make_index_sequence<total>>::make(pack);
  }
}

template <class DstNT, class... RepSources>
auto replace_named_tuple_impl(DstNT&& _dst, RepSources&&... _reps) {
  using CleanDst = std::remove_cvref_t<DstNT>;
  using PlanHolder =
      ReplacePlanHolder<CleanDst, std::remove_cvref_t<RepSources>...>;
  static_assert(PlanHolder::plan.all_found, "No matching field found.");
  constexpr std::size_t N = CleanDst::size();
  constexpr std::array<bool, 1 + sizeof...(RepSources)> movable{
      is_movable_rvalue_v<DstNT>, is_movable_rvalue_v<RepSources>...};
  constexpr bool use_copy =
      should_use_copy<CleanDst>(PlanHolder::plan.map, movable);
  SourceRefPackImpl<std::make_index_sequence<1 + sizeof...(RepSources)>, DstNT,
                    RepSources...>
      pack(std::forward<DstNT>(_dst), std::forward<RepSources>(_reps)...);
  return ConstructNamedTupleFromPlan<
      CleanDst, PlanHolder, use_copy, std::make_index_sequence<N>>::make(pack);
}

}  // namespace internal

template <class... FieldTypes>
template <class Head, class... Tail>
  requires(internal::is_named_tuple_source_v<Head> && ... &&
           internal::is_named_tuple_source_v<Tail>)
auto NamedTuple<FieldTypes...>::add(Head&& _head, Tail&&... _tail) && {
  return internal::add_named_tuple_impl(std::move(*this),
                                        std::forward<Head>(_head),
                                        std::forward<Tail>(_tail)...);
}

template <class... FieldTypes>
template <class Head, class... Tail>
  requires(internal::is_named_tuple_source_v<Head> && ... &&
           internal::is_named_tuple_source_v<Tail>)
auto NamedTuple<FieldTypes...>::add(Head&& _head, Tail&&... _tail) const& {
  return internal::add_named_tuple_impl(*this, std::forward<Head>(_head),
                                        std::forward<Tail>(_tail)...);
}

template <class... FieldTypes>
template <class Head, class... Tail>
  requires(internal::is_named_tuple_source_v<Head> && ... &&
           internal::is_named_tuple_source_v<Tail>)
auto NamedTuple<FieldTypes...>::replace(Head&& _head, Tail&&... _tail) && {
  return internal::replace_named_tuple_impl(std::move(*this),
                                            std::forward<Head>(_head),
                                            std::forward<Tail>(_tail)...);
}

template <class... FieldTypes>
template <class Head, class... Tail>
  requires(internal::is_named_tuple_source_v<Head> && ... &&
           internal::is_named_tuple_source_v<Tail>)
auto NamedTuple<FieldTypes...>::replace(Head&& _head, Tail&&... _tail) const& {
  return internal::replace_named_tuple_impl(*this, std::forward<Head>(_head),
                                            std::forward<Tail>(_tail)...);
}

template <class Head, class... Tail>
  requires(internal::is_named_tuple_source_v<Head> && ... &&
           internal::is_named_tuple_source_v<Tail>)
auto NamedTuple<>::add(Head&& _head, Tail&&... _tail) const {
  return internal::add_named_tuple_impl(*this, std::forward<Head>(_head),
                                        std::forward<Tail>(_tail)...);
}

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
  return NamedTuple<>().add(_f, _tup);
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
  return std::move(_tup).add(std::move(_f));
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
  return NamedTuple<>().add(std::move(_f), std::move(_tup));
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
  return std::move(_tup1).add(std::move(_tup2));
}

}  // namespace rfl

#endif  // RFL_NAMEDTUPLE_HPP_
