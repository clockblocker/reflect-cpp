#ifndef RFL_TUPLE_HPP_
#define RFL_TUPLE_HPP_

#include <compare>
#include <cstddef>
#include <new>
#include <tuple>
#include <type_traits>
#include <utility>

#include "internal/nth_element_t.hpp"
#include "internal/ptr_cast.hpp"
#include "internal/tuple/calculate_positions.hpp"

namespace rfl {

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

}  // namespace internal::tuple

template <class... FieldTypes>
class Tuple;

/// Specialization for empty Tuple.
template <>
class Tuple<> {
 public:
  /// Default constructor for empty Tuple.
  Tuple() {}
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
  Tuple(Types&&... _t) noexcept(
      (std::is_nothrow_move_constructible_v<Types> && ...)) {
    move_from_types(std::move(_t)..., seq_);
  }

  /// Default constructor. Initializes each element with its default
  /// constructor.
  Tuple() : Tuple(Types()...) {}

  /// Copy constructor. Copies all elements from another Tuple.
  /// @param _other The Tuple to copy from.
  Tuple(const Tuple& _other) { copy_from_other(_other, seq_); }

  /// Move constructor. Moves all elements from another Tuple.
  /// @param _other The Tuple to move from.
  Tuple(Tuple&& _other) noexcept(
      (std::is_nothrow_move_constructible_v<Types> && ...)) {
    move_from_other(std::move(_other), seq_);
  }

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
    if constexpr ((std::is_copy_assignable_v<Types> && ...)) {
      assign_copy(_other, seq_);
    } else {
      auto temp = Tuple(_other);
      destroy_if_necessary(seq_);
      commit_move_from_other(std::move(temp), seq_);
    }
    return *this;
  }

  /// Move assignment operator. Assigns from another Tuple by move.
  /// @param _other The Tuple to move from.
  /// @return Reference to this Tuple.
  Tuple& operator=(Tuple&& _other) noexcept(
      (std::is_move_assignable_v<Types> && ...)
          ? (std::is_nothrow_move_assignable_v<Types> && ...)
          : true) {
    if (this == &_other) {
      return *this;
    }
    if constexpr ((std::is_move_assignable_v<Types> && ...)) {
      assign_move(std::move(_other), seq_);
    } else {
      destroy_if_necessary(seq_);
      commit_move_from_other(std::move(_other), seq_);
    }
    return *this;
  }

  /// Equality operator. Compares two Tuples for equality.
  /// @tparam OtherTypes The types of the other Tuple.
  /// @param _other The Tuple to compare with.
  /// @return True if all elements are equal, false otherwise.
  template <class... OtherTypes>
  bool operator==(const Tuple<OtherTypes...>& _other) const noexcept {
    static_assert(sizeof...(Types) == sizeof...(OtherTypes),
                  "The size of the two tuples must be the same.");
    if constexpr (sizeof...(Types) == sizeof...(OtherTypes)) {
      return is_equal(_other, seq_);
    } else {
      return false;
    }
  }

  /// Three-way comparison operator. Compares two Tuples lexicographically.
  /// @tparam OtherTypes The types of the other Tuple.
  /// @param _other The Tuple to compare with.
  /// @return The comparison result according to the common comparison category.
  template <class... OtherTypes>
  auto operator<=>(const Tuple<OtherTypes...>& _other) const noexcept {
    static_assert(sizeof...(Types) == sizeof...(OtherTypes),
                  "The size of the two tuples must be the same.");
    if constexpr (sizeof...(Types) == sizeof...(OtherTypes)) {
      return compare_three_way(_other, seq_);
    }
  }

 private:
  /// Compares all elements for equality with another Tuple.
  template <class... OtherTypes, size_t... _is>
  bool is_equal(const Tuple<OtherTypes...>& _other,
                std::index_sequence<_is...>) const noexcept {
    return (static_cast<bool>(
                *internal::ptr_cast<const Types*>(data_ + positions_[_is]) ==
                *internal::ptr_cast<const OtherTypes*>(
                    _other.data_ + Tuple<OtherTypes...>::positions_[_is])) &&
            ...);
  }

  /// Compares all elements three-way with another Tuple.
  template <class... OtherTypes, size_t... _is>
  auto compare_three_way(const Tuple<OtherTypes...>& _other,
                         std::index_sequence<_is...>) const noexcept {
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

  template <size_t... _is>
  void assign_copy(const Tuple& _other, std::index_sequence<_is...>) {
    ((*internal::ptr_cast<Types*>(data_ + positions_[_is]) =
          *internal::ptr_cast<const Types*>(_other.data_ + positions_[_is])),
     ...);
  }

  template <size_t... _is>
  void assign_move(Tuple&& _other, std::index_sequence<_is...>) noexcept(
      (std::is_nothrow_move_assignable_v<Types> && ...)) {
    ((*internal::ptr_cast<Types*>(data_ + positions_[_is]) = std::move(
          *internal::ptr_cast<Types*>(_other.data_ + positions_[_is]))),
     ...);
  }

  /// Fail-closed commit used only after destroy_if_necessary() when an element
  /// is non-assignable (Tuple has no valueless state). Truly noexcept whenever
  /// all elements are nothrow-move-constructible.
  template <size_t... _is>
  void commit_move_from_other(Tuple&& _other,
                              std::index_sequence<_is...> _seq) noexcept {
    move_from_other(std::move(_other), _seq);
  }

  /// Moves all elements from another Tuple.
  template <size_t... _is>
  void move_from_other(Tuple&& _other, std::index_sequence<_is...>) noexcept(
      (std::is_nothrow_move_constructible_v<Types> && ...)) {
    if constexpr ((std::is_nothrow_move_constructible_v<Types> && ...)) {
      (::new (static_cast<void*>(data_ + positions_[_is]))
           Types(std::move(*internal::ptr_cast<Types*>(_other.data_ +
                                                       positions_[_is]))),
       ...);
    } else {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
      size_t constructed = 0;
      try {
        ((::new (static_cast<void*>(data_ + positions_[_is]))
              Types(std::move(*internal::ptr_cast<Types*>(_other.data_ +
                                                          positions_[_is]))),
          ++constructed),
         ...);
      } catch (...) {
        destroy_prefix(constructed, seq_);
        throw;
      }
#else
      (::new (static_cast<void*>(data_ + positions_[_is]))
           Types(std::move(*internal::ptr_cast<Types*>(_other.data_ +
                                                       positions_[_is]))),
       ...);
#endif
    }
  }

  /// Moves all elements from provided arguments.
  template <size_t... _is>
  void move_from_types(Types&&... _types, std::index_sequence<_is...>) noexcept(
      (std::is_nothrow_move_constructible_v<Types> && ...)) {
    if constexpr ((std::is_nothrow_move_constructible_v<Types> && ...)) {
      (::new (static_cast<void*>(data_ + positions_[_is]))
           Types(std::move(_types)),
       ...);
    } else {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
      size_t constructed = 0;
      try {
        ((::new (static_cast<void*>(data_ + positions_[_is]))
              Types(std::move(_types)),
          ++constructed),
         ...);
      } catch (...) {
        destroy_prefix(constructed, seq_);
        throw;
      }
#else
      (::new (static_cast<void*>(data_ + positions_[_is]))
           Types(std::move(_types)),
       ...);
#endif
    }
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
