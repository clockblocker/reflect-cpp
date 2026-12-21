#ifndef RFL_TUPLE_HPP_
#define RFL_TUPLE_HPP_

#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <new>
#include <tuple>
#include <type_traits>
#include <utility>

#include "internal/nth_element_t.hpp"
#include "internal/ptr_cast.hpp"
#include "internal/tuple/calculate_positions.hpp"

namespace rfl {

template <class... FieldTypes>
class Tuple;

namespace internal::tuple {

template <class T>
  requires(std::is_trivially_destructible_v<std::remove_cv_t<T>> ||
           !std::is_destructible_v<std::remove_cv_t<T>>)
inline void destroy_element(unsigned char*) noexcept {}

template <class T>
  requires(std::is_destructible_v<std::remove_cv_t<T>> &&
           !std::is_trivially_destructible_v<std::remove_cv_t<T>>)
inline void destroy_element(unsigned char* _ptr) noexcept {
  using RawT = std::remove_cv_t<T>;
  internal::ptr_cast<T*>(_ptr)->~RawT();
}

template <class T>
concept BooleanTestable =
    std::convertible_to<T, bool> && requires(T&& _t) {
      { !std::forward<T>(_t) } -> std::convertible_to<bool>;
    };

template <class T, class U>
concept TupleElementEqualityComparable =
    requires(const T& _a, const U& _b) {
      { _a == _b } -> BooleanTestable;
    };

template <class T, class U>
concept TupleElementThreeWayComparable =
    requires(const T& _a, const U& _b) {
      _a <=> _b;
      requires !std::is_void_v<
          std::common_comparison_category_t<decltype(_a <=> _b)>>;
    };

template <class Lhs, class Rhs>
inline constexpr bool tuple_equality_comparable_v = false;

template <class... Ts, class... Us>
  requires(sizeof...(Ts) == sizeof...(Us))
inline constexpr bool
    tuple_equality_comparable_v<rfl::Tuple<Ts...>, rfl::Tuple<Us...>> =
        (TupleElementEqualityComparable<Ts, Us> && ...);

template <class Lhs, class Rhs>
inline constexpr bool tuple_three_way_comparable_v = false;

template <class... Ts, class... Us>
  requires(sizeof...(Ts) == sizeof...(Us))
inline constexpr bool
    tuple_three_way_comparable_v<rfl::Tuple<Ts...>, rfl::Tuple<Us...>> =
        (TupleElementThreeWayComparable<Ts, Us> && ...);

template <class Lhs, class Rhs>
inline constexpr bool tuple_nothrow_equality_comparable_v = false;

template <class... Ts, class... Us>
  requires(sizeof...(Ts) == sizeof...(Us) &&
           tuple_equality_comparable_v<rfl::Tuple<Ts...>, rfl::Tuple<Us...>>)
inline constexpr bool
    tuple_nothrow_equality_comparable_v<rfl::Tuple<Ts...>, rfl::Tuple<Us...>> =
        (noexcept(static_cast<bool>(std::declval<const Ts&>() ==
                                    std::declval<const Us&>())) &&
         ...);

template <class Lhs, class Rhs>
inline constexpr bool tuple_nothrow_three_way_comparable_v = false;

template <class... Ts, class... Us>
  requires(sizeof...(Ts) == sizeof...(Us) &&
           tuple_three_way_comparable_v<rfl::Tuple<Ts...>, rfl::Tuple<Us...>>)
inline constexpr bool tuple_nothrow_three_way_comparable_v<rfl::Tuple<Ts...>,
                                                           rfl::Tuple<Us...>> =
    (noexcept(std::declval<const Ts&>() <=> std::declval<const Us&>()) && ...);

}  // namespace internal::tuple

/// Specialization for empty Tuple.
template <>
class Tuple<> {
 public:
  /// Default constructor for empty Tuple.
  constexpr Tuple() noexcept = default;

  constexpr bool operator==(const Tuple<>&) const noexcept { return true; }

  constexpr auto operator<=>(const Tuple<>&) const noexcept {
    return std::strong_ordering::equal;
  }
};

/// Tuple class template for arbitrary types.
template <class... Types>
class Tuple {
  template <class... OtherTypes>
  friend class Tuple;

  static constexpr size_t size_ = sizeof...(Types);

  static constexpr auto positions_ =
      internal::tuple::calculate_positions<Types...>();

  static constexpr auto seq_ = std::make_index_sequence<size_>{};

  static constexpr size_t num_bytes_ = positions_[size_];

  using DataType = unsigned char[num_bytes_];

 public:
  /// Constructs a Tuple by copying from the provided arguments.
  /// @param _t The values to copy into the Tuple.
  Tuple(const Types&... _t) { copy_from_types(_t..., seq_); }

  /// Constructs a Tuple by moving from the provided arguments.
  /// @param _t The values to move into the Tuple.
  Tuple(Types&&... _t) noexcept { move_from_types(std::move(_t)..., seq_); }

  /// Default constructor. Value-initializes each element when all element types
  /// are default-constructible.
  Tuple() noexcept((std::is_nothrow_default_constructible_v<Types> && ...))
    requires(std::is_default_constructible_v<Types> && ...)
  {
    default_construct(seq_);
  }

  /// Copy constructor. Copies all elements from another Tuple.
  /// @param _other The Tuple to copy from.
  Tuple(const Tuple& _other) { copy_from_other(_other, seq_); }

  /// Move constructor. Moves all elements from another Tuple.
  /// @param _other The Tuple to move from.
  Tuple(Tuple&& _other) noexcept { move_from_other(std::move(_other), seq_); }

  /// Destructor. Trivial when all elements are trivially destructible.
  ~Tuple()
    requires(std::is_trivially_destructible_v<Types> && ...)
  = default;

  /// Destructor. Destroys all elements if necessary.
  ~Tuple()
    requires(!(std::is_trivially_destructible_v<Types> && ...))
  {
    destroy_if_necessary(seq_);
  }

  /// Gets an element by index (mutable).
  /// @tparam _index The index of the element to access.
  /// @return Reference to the element at the specified index.
  template <int _index>
  constexpr auto& get() {
    static_assert(_index >= 0 && static_cast<size_t>(_index) < size_,
                  "Tuple index out of bounds.");
    using Type = internal::nth_element_t<_index, Types...>;
    return *internal::ptr_cast<Type*>(data_ +
                                      positions_[static_cast<size_t>(_index)]);
  }

  /// Gets an element by index (const).
  /// @tparam _index The index of the element to access.
  /// @return Const reference to the element at the specified index.
  template <int _index>
  constexpr const auto& get() const {
    static_assert(_index >= 0 && static_cast<size_t>(_index) < size_,
                  "Tuple index out of bounds.");
    using Type = internal::nth_element_t<_index, Types...>;
    return *internal::ptr_cast<const Type*>(
        data_ + positions_[static_cast<size_t>(_index)]);
  }

  /// Copy assignment operator. Assigns from another Tuple by copy.
  /// @param _other The Tuple to copy from.
  /// @return Reference to this Tuple.
  Tuple& operator=(const Tuple& _other) {
    if (this == &_other) {
      return *this;
    }
    auto temp = Tuple(_other);
    destroy_if_necessary(seq_);
    move_from_other(std::move(temp), seq_);
    return *this;
  }

  /// Move assignment operator. Assigns from another Tuple by move.
  /// @param _other The Tuple to move from.
  /// @return Reference to this Tuple.
  Tuple& operator=(Tuple&& _other) noexcept {
    if (this == &_other) {
      return *this;
    }
    destroy_if_necessary(seq_);
    move_from_other(std::move(_other), seq_);
    return *this;
  }

  /// Equality operator. Compares two Tuples for equality.
  /// @tparam OtherTypes The types of the other Tuple.
  /// @param _other The Tuple to compare with.
  /// @return True if all elements are equal, false otherwise.
  template <class... OtherTypes>
    requires internal::tuple::tuple_equality_comparable_v<
        Tuple<Types...>, Tuple<OtherTypes...>>
  bool operator==(const Tuple<OtherTypes...>& _other) const
      noexcept(internal::tuple::tuple_nothrow_equality_comparable_v<
               Tuple<Types...>, Tuple<OtherTypes...>>) {
    return is_equal(_other, seq_);
  }

  /// Three-way comparison operator. Compares two Tuples lexicographically.
  /// @tparam OtherTypes The types of the other Tuple.
  /// @param _other The Tuple to compare with.
  /// @return The comparison result according to the common comparison category.
  template <class... OtherTypes>
    requires internal::tuple::tuple_three_way_comparable_v<
        Tuple<Types...>, Tuple<OtherTypes...>>
  auto operator<=>(const Tuple<OtherTypes...>& _other) const
      noexcept(internal::tuple::tuple_nothrow_three_way_comparable_v<
               Tuple<Types...>, Tuple<OtherTypes...>>) {
    return compare_three_way(_other, seq_);
  }

 private:
  /// Compares all elements for equality with another Tuple.
  template <class... OtherTypes, size_t... _is>
  bool is_equal(const Tuple<OtherTypes...>& _other,
                std::index_sequence<_is...>) const
      noexcept(internal::tuple::tuple_nothrow_equality_comparable_v<
               Tuple<Types...>, Tuple<OtherTypes...>>) {
    return (static_cast<bool>(
                *internal::ptr_cast<const Types*>(data_ + positions_[_is]) ==
                *internal::ptr_cast<const OtherTypes*>(
                    _other.data_ + Tuple<OtherTypes...>::positions_[_is])) &&
            ...);
  }

  /// Compares all elements three-way with another Tuple.
  template <class... OtherTypes, size_t... _is>
  auto compare_three_way(const Tuple<OtherTypes...>& _other,
                         std::index_sequence<_is...>) const
      noexcept(internal::tuple::tuple_nothrow_three_way_comparable_v<
               Tuple<Types...>, Tuple<OtherTypes...>>) {
    using OrderingType = std::common_comparison_category_t<
        decltype(std::declval<const Types&>() <=>
                 std::declval<const OtherTypes&>())...>;

    auto ordering = OrderingType::equivalent;
    static_cast<void>(
        (((ordering = static_cast<OrderingType>(
               *internal::ptr_cast<const Types*>(data_ + positions_[_is]) <=>
               *internal::ptr_cast<const OtherTypes*>(
                   _other.data_ + Tuple<OtherTypes...>::positions_[_is]))) !=
          0) ||
         ...));
    return ordering;
  }

  /// Value-initializes all elements in place with exception rollback.
  template <size_t... _is>
  void default_construct(std::index_sequence<_is...>) noexcept(
      (std::is_nothrow_default_constructible_v<Types> && ...)) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    if constexpr (size_ > 1 &&
                  !(std::is_nothrow_default_constructible_v<Types> && ...) &&
                  !(std::is_trivially_destructible_v<Types> && ...)) {
      size_t constructed = 0;
      try {
        ((::new (static_cast<void*>(data_ + positions_[_is])) Types(),
          ++constructed),
         ...);
      } catch (...) {
        destroy_prefix(constructed, seq_);
        throw;
      }
    } else
#endif
    {
      (::new (static_cast<void*>(data_ + positions_[_is])) Types(), ...);
    }
  }

  /// Copies all elements from another Tuple.
  template <size_t... _is>
  void copy_from_other(const Tuple& _other, std::index_sequence<_is...>) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    if constexpr (size_ > 1 &&
                  !(std::is_nothrow_copy_constructible_v<Types> && ...) &&
                  !(std::is_trivially_destructible_v<Types> && ...)) {
      size_t constructed = 0;
      try {
        ((::new (static_cast<void*>(data_ + positions_[_is]))
              Types(*internal::ptr_cast<const Types*>(_other.data_ +
                                                      positions_[_is])),
          ++constructed),
         ...);
      } catch (...) {
        destroy_prefix(constructed, seq_);
        throw;
      }
    } else
#endif
    {
      (::new (static_cast<void*>(data_ + positions_[_is]))
           Types(*internal::ptr_cast<const Types*>(_other.data_ +
                                                   positions_[_is])),
       ...);
    }
  }

  /// Copies all elements from provided arguments.
  template <size_t... _is>
  void copy_from_types(const Types&... _types, std::index_sequence<_is...>) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    if constexpr (size_ > 1 &&
                  !(std::is_nothrow_copy_constructible_v<Types> && ...) &&
                  !(std::is_trivially_destructible_v<Types> && ...)) {
      size_t constructed = 0;
      try {
        ((::new (static_cast<void*>(data_ + positions_[_is])) Types(_types),
          ++constructed),
         ...);
      } catch (...) {
        destroy_prefix(constructed, seq_);
        throw;
      }
    } else
#endif
    {
      (::new (static_cast<void*>(data_ + positions_[_is])) Types(_types), ...);
    }
  }

  /// Destroys all elements if they are non-trivially destructible.
  template <size_t... _is>
  void destroy_if_necessary(std::index_sequence<_is...>) noexcept {
    if constexpr (!(std::is_trivially_destructible_v<Types> && ...)) {
      (internal::tuple::destroy_element<Types>(data_ + positions_[_is]), ...);
    }
  }

  /// Destroys the first _count elements during exception rollback.
  template <size_t... _is>
  void destroy_prefix(size_t _count, std::index_sequence<_is...>) noexcept {
    ((_is < _count
          ? internal::tuple::destroy_element<Types>(data_ + positions_[_is])
          : void()),
     ...);
  }

  /// Moves all elements from another Tuple.
  template <size_t... _is>
  void move_from_other(Tuple&& _other, std::index_sequence<_is...>) noexcept {
    (::new (static_cast<void*>(data_ + positions_[_is]))
         Types(std::move(*internal::ptr_cast<Types*>(_other.data_ +
                                                     positions_[_is]))),
     ...);
  }

  /// Moves all elements from provided arguments.
  template <size_t... _is>
  void move_from_types(Types&&... _types,
                       std::index_sequence<_is...>) noexcept {
    (::new (static_cast<void*>(data_ + positions_[_is]))
         Types(std::move(_types)),
     ...);
  }

 private:
  /// The underlying data, can be any of the underlying types.
  alignas(Types...) DataType data_;
};

/// Gets an element by index from an rfl::Tuple (mutable).
/// @tparam _index The index of the element.
/// @tparam Types The types in the Tuple.
/// @param _tup The Tuple to access.
/// @return Reference to the element at the specified index.
template <int _index, class... Types>
constexpr auto& get(rfl::Tuple<Types...>& _tup) {
  return _tup.template get<_index>();
}

/// Gets an element by index from an rfl::Tuple (const).
/// @tparam _index The index of the element.
/// @tparam Types The types in the Tuple.
/// @param _tup The Tuple to access.
/// @return Const reference to the element at the specified index.
template <int _index, class... Types>
constexpr const auto& get(const rfl::Tuple<Types...>& _tup) {
  return _tup.template get<_index>();
}

/// Gets an element by index from a std::tuple (mutable).
/// @tparam _index The index of the element.
/// @tparam Types The types in the tuple.
/// @param _tup The tuple to access.
/// @return Reference to the element at the specified index.
template <int _index, class... Types>
constexpr auto& get(std::tuple<Types...>& _tup) {
  return std::get<_index>(_tup);
}

/// Gets an element by index from a std::tuple (const).
/// @tparam _index The index of the element.
/// @tparam Types The types in the tuple.
/// @param _tup The tuple to access.
/// @return Const reference to the element at the specified index.
template <int _index, class... Types>
constexpr const auto& get(const std::tuple<Types...>& _tup) {
  return std::get<_index>(_tup);
}

/// Creates an rfl::Tuple from the provided arguments, decaying their types.
/// @tparam Types The types of the arguments.
/// @param _args The arguments to store in the Tuple.
/// @return An rfl::Tuple containing the arguments.
template <class... Types>
auto make_tuple(Types&&... _args) {
  return rfl::Tuple<std::decay_t<Types>...>(std::forward<Types>(_args)...);
}

/// Provides the type of the N-th element of a Tuple.
/// @tparam N The index of the element.
/// @tparam T The Tuple type.
template <int N, class T>
struct tuple_element;

/// Specialization for rfl::Tuple.
/// @tparam N The index of the element.
/// @tparam Ts The types in the Tuple.
template <int N, class... Ts>
struct tuple_element<N, rfl::Tuple<Ts...>> {
  using type = internal::nth_element_t<N, Ts...>;
};

/// Specialization for std::tuple.
/// @tparam N The index of the element.
/// @tparam Ts The types in the tuple.
template <int N, class... Ts>
struct tuple_element<N, std::tuple<Ts...>> {
  using type = internal::nth_element_t<N, Ts...>;
};

/// Alias for the type of the N-th element of a Tuple.
/// @tparam N The index of the element.
/// @tparam T The Tuple type.
template <int N, class T>
using tuple_element_t =
    typename rfl::tuple_element<N, std::remove_cvref_t<T>>::type;

/// Provides the size (number of elements) of a Tuple.
/// @tparam T The Tuple type.
template <class T>
struct tuple_size;

/// Specialization for rfl::Tuple.
/// @tparam Ts The types in the Tuple.
template <class... Ts>
struct tuple_size<rfl::Tuple<Ts...>> {
  static constexpr auto value = sizeof...(Ts);
};

/// Specialization for std::tuple.
/// @tparam Ts The types in the tuple.
template <class... Ts>
struct tuple_size<std::tuple<Ts...>> {
  static constexpr auto value = sizeof...(Ts);
};

/// Alias for the size (number of elements) of a Tuple.
/// @tparam T The Tuple type.
template <class T>
inline constexpr auto tuple_size_v =
    rfl::tuple_size<std::remove_cvref_t<T>>::value;

}  // namespace rfl

namespace std {

/// Gets an element by index from an rfl::Tuple (mutable).
/// @tparam _index The index of the element.
/// @tparam Types The types in the Tuple.
/// @param _tup The Tuple to access.
/// @return Reference to the element at the specified index.
template <int _index, class... Types>
constexpr auto& get(rfl::Tuple<Types...>& _tup) {
  return _tup.template get<_index>();
}

/// Gets an element by index from an rfl::Tuple (const).
/// @tparam _index The index of the element.
/// @tparam Types The types in the Tuple.
/// @param _tup The Tuple to access.
/// @return Const reference to the element at the specified index.
template <int _index, class... Types>
constexpr const auto& get(const rfl::Tuple<Types...>& _tup) {
  return _tup.template get<_index>();
}

}  // namespace std

#endif
