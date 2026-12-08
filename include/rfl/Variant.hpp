#ifndef RFL_VARIANT_HPP_
#define RFL_VARIANT_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "internal/always_inline.hpp"
#include "internal/element_index.hpp"
#include "internal/nth_element_t.hpp"
#include "internal/ptr_cast.hpp"
#include "internal/variant/dispatch.hpp"
#include "internal/variant/find_max_size.hpp"
#include "internal/variant/is_alternative_type.hpp"
#include "internal/variant/result_t.hpp"

namespace rfl {

namespace internal::variant {

struct UninitializedTag {};

template <class T>
RFL_ALWAYS_INLINE T* ptr_as(unsigned char* _data) noexcept {
  return internal::ptr_cast<T*>(_data);
}

template <class T>
RFL_ALWAYS_INLINE const T* ptr_as(const unsigned char* _data) noexcept {
  return internal::ptr_cast<const T*>(_data);
}

template <class T>
RFL_ALWAYS_INLINE void construct_at(unsigned char* _data, const T& _t) {
  ::new (static_cast<void*>(_data)) std::remove_cvref_t<T>(_t);
}

template <class T>
RFL_ALWAYS_INLINE void construct_at(unsigned char* _data, T&& _t) noexcept(
    std::is_nothrow_constructible_v<std::remove_cvref_t<T>, T&&>) {
  ::new (static_cast<void*>(_data))
      std::remove_cvref_t<T>(std::forward<T>(_t));
}

template <class T>
RFL_ALWAYS_INLINE void move_construct_at(unsigned char* _data,
                                         T&& _t) noexcept {
  ::new (static_cast<void*>(_data)) std::remove_cvref_t<T>(std::move(_t));
}

}  // namespace internal::variant

template <class... AlternativeTypes>
class Variant {
  static_assert(sizeof...(AlternativeTypes) > 0,
                "Variant must have at least one alternative type.");

  static constexpr std::size_t num_bytes_ =
      internal::variant::find_max_size<AlternativeTypes...>();

  using DataType = std::array<unsigned char, num_bytes_>;

  using IndexType =
      std::conditional_t<sizeof...(AlternativeTypes) <=
                             std::numeric_limits<std::uint8_t>::max(),
                         std::uint8_t, std::uint16_t>;

  static constexpr IndexType size_ = sizeof...(AlternativeTypes);

  using FirstAlternative = internal::nth_element_t<0, AlternativeTypes...>;

  friend struct internal::variant::Access;

 public:
  /// @brief Default-constructs the Variant, initializing it with the first
  /// alternative type.
  /// @details The first alternative type is default-constructed and stored in
  /// the variant.
  Variant() : index_(0) {
    ::new (static_cast<void*>(data_.data())) FirstAlternative();
  }

  /// @brief Copy-constructs the Variant from another Variant.
  /// @param _other The Variant to copy from.
  /// @details The contained value is copied from the other Variant, preserving
  /// the alternative type.
  Variant(const Variant& _other) : index_(0) { copy_from_other(_other); }

  /// @brief Move-constructs the Variant from another Variant.
  /// @param _other The Variant to move from.
  /// @details The contained value is moved from the other Variant, preserving
  /// the alternative type.
  Variant(Variant&& _other) noexcept : index_(0) {
    move_from_other(std::move(_other));
  }

  /// @brief Constructs the Variant from a value of an alternative type (copy).
  /// @tparam T The type of the value to store.
  /// @param _t The value to copy into the Variant.
  /// @details Only enabled if T is one of the alternative types.
  template <class T>
    requires internal::variant::is_alternative_type_v<T, AlternativeTypes...>
  Variant(const T& _t) : index_(0) {
    using CurrentType = std::remove_cvref_t<T>;
    constexpr int ix =
        internal::element_index<CurrentType, AlternativeTypes...>();
    static_assert(ix != -1, "Type not supported.");
    internal::variant::construct_at<CurrentType>(data_.data(), _t);
    index_ = static_cast<IndexType>(ix);
  }

  /// @brief Constructs the Variant from a value of an alternative type (move).
  /// @tparam T The type of the value to store.
  /// @param _t The value to move into the Variant.
  /// @details Only enabled if T is one of the alternative types.
  template <class T>
    requires(!std::is_lvalue_reference_v<T> && !std::is_const_v<T> &&
             internal::variant::is_alternative_type_v<T, AlternativeTypes...>)
  Variant(T&& _t) noexcept(
      std::is_nothrow_constructible_v<std::remove_cvref_t<T>, T&&>)
      : index_(0) {
    using CurrentType = std::remove_cvref_t<T>;
    constexpr int ix =
        internal::element_index<CurrentType, AlternativeTypes...>();
    static_assert(ix != -1, "Type not supported.");
    internal::variant::construct_at<CurrentType>(data_.data(),
                                                 std::forward<T>(_t));
    index_ = static_cast<IndexType>(ix);
  }

  /// @brief Destroys the contained value if necessary.
  /// @details Calls the destructor of the contained alternative type if it is
  /// destructible.
  ~Variant() { destroy_if_necessary(); }

  /// @brief Emplaces a new element of type T into the variant.
  /// @tparam T The type to emplace.
  /// @tparam Args The argument types for T's constructor.
  /// @param _args The arguments to forward to T's constructor.
  /// @return Reference to the newly emplaced value.
  template <class T, class... Args>
  constexpr T& emplace(Args&&... _args) {
    using CurrentType = std::remove_cvref_t<T>;
    constexpr int ix =
        internal::element_index<CurrentType, AlternativeTypes...>();
    static_assert(ix != -1, "Type not supported.");
    auto t = CurrentType{std::forward<Args>(_args)...};
    destroy_if_necessary();
    internal::variant::move_construct_at<CurrentType>(data_.data(),
                                                      std::move(t));
    index_ = static_cast<IndexType>(ix);
    return *internal::variant::ptr_as<CurrentType>(data_.data());
  }

  /// @brief Emplaces a new element of the N-th alternative type into the
  /// variant.
  /// @tparam _i The index of the alternative type.
  /// @tparam Args The argument types for the constructor.
  /// @param _args The arguments to forward to the constructor.
  /// @return Reference to the newly emplaced value.
  template <int _i, class... Args>
  constexpr auto& emplace(Args&&... _args) {
    static_assert(_i >= 0 && _i < static_cast<int>(sizeof...(AlternativeTypes)),
                  "Index out of bounds.");
    using T = internal::nth_element_t<_i, AlternativeTypes...>;
    auto t = T{std::forward<Args>(_args)...};
    destroy_if_necessary();
    internal::variant::move_construct_at<std::remove_cvref_t<T>>(data_.data(),
                                                                 std::move(t));
    index_ = static_cast<IndexType>(_i);
    return *internal::variant::ptr_as<T>(data_.data());
  }

  /// @brief Returns the index of the currently held alternative.
  /// @return The index of the contained alternative type.
  constexpr int index() const noexcept { return index_; }

  /// @brief Assigns a value of an alternative type to the Variant (copy).
  /// @tparam T The type of the value to assign.
  /// @param _t The value to assign.
  /// @return Reference to this Variant.
  template <class T>
    requires internal::variant::is_alternative_type_v<T, AlternativeTypes...>
  Variant& operator=(const T& _t) {
    using CurrentType = std::remove_cvref_t<T>;
    constexpr int ix =
        internal::element_index<CurrentType, AlternativeTypes...>();
    static_assert(ix != -1, "Type not supported.");
    auto temp = CurrentType(_t);
    destroy_if_necessary();
    internal::variant::move_construct_at<CurrentType>(data_.data(),
                                                      std::move(temp));
    index_ = static_cast<IndexType>(ix);
    return *this;
  }

  /// @brief Assigns a value of an alternative type to the Variant (move).
  /// @tparam T The type of the value to assign.
  /// @param _t The value to assign.
  /// @return Reference to this Variant.
  template <class T>
    requires(!std::is_lvalue_reference_v<T> && !std::is_const_v<T> &&
             internal::variant::is_alternative_type_v<T, AlternativeTypes...>)
  Variant& operator=(T&& _t) noexcept {
    using CurrentType = std::remove_cvref_t<T>;
    constexpr int ix =
        internal::element_index<CurrentType, AlternativeTypes...>();
    static_assert(ix != -1, "Type not supported.");
    destroy_if_necessary();
    internal::variant::construct_at<CurrentType>(data_.data(),
                                                 std::forward<T>(_t));
    index_ = static_cast<IndexType>(ix);
    return *this;
  }

  /// @brief Copy-assigns from another Variant.
  /// @param _other The Variant to copy from.
  /// @return Reference to this Variant.
  Variant& operator=(const Variant& _other) {
    if (this == &_other) {
      return *this;
    }
    auto temp = Variant(_other);
    destroy_if_necessary();
    move_from_other(std::move(temp));
    return *this;
  }

  /// @brief Move-assigns from another Variant.
  /// @param _other The Variant to move from.
  /// @return Reference to this Variant.
  Variant& operator=(Variant&& _other) noexcept {
    if (this == &_other) {
      return *this;
    }
    destroy_if_necessary();
    move_from_other(std::move(_other));
    return *this;
  }

  /// @brief Swaps the contents of this Variant with another.
  /// @param _other The Variant to swap with.
  /// @details Exchanges the contained values and types between the two
  /// Variants.
  void swap(Variant& _other) noexcept {
    if (this == &_other) {
      return;
    }
    auto temp = Variant(std::move(*this));
    *this = std::move(_other);
    _other = std::move(temp);
  }

  /// @brief Visits the contained value with a visitor function.
  /// @tparam F The visitor type.
  /// @param _f The visitor function or functor.
  /// @return The result of the visitor, or void.
  template <class F>
    requires internal::variant::visit_invocable<F, AlternativeTypes...>
  internal::variant::visit_result_t<F, FirstAlternative&> visit(F&& _f) {
    using ResultType = internal::variant::visit_result_t<F, FirstAlternative&>;
    return internal::variant::SwitchDispatch<
        false, internal::variant::VisitAction<false, ResultType>, ResultType, 0,
        AlternativeTypes...>::apply(static_cast<std::size_t>(index_),
                                    data_.data(), std::forward<F>(_f));
  }

  /// @brief Visits the contained value with a visitor function (const
  /// overload).
  /// @tparam F The visitor type.
  /// @param _f The visitor function or functor.
  /// @return The result of the visitor, or void.
  template <class F>
    requires internal::variant::visit_const_invocable<F, AlternativeTypes...>
  decltype(auto) visit(F&& _f) const {
    using ResultType =
        internal::variant::visit_result_t<F, const FirstAlternative&>;
    return internal::variant::SwitchDispatch<
        false, internal::variant::VisitAction<true, ResultType>, ResultType, 0,
        AlternativeTypes...>::apply(static_cast<std::size_t>(index_),
                                    data_.data(), std::forward<F>(_f));
  }

 private:
  explicit Variant(internal::variant::UninitializedTag,
                   const IndexType _index) noexcept
      : index_(_index) {}

  /// @brief Copies the value from another Variant.
  /// @param _other The Variant to copy from.
  void copy_from_other(const Variant& _other) {
    internal::variant::SwitchDispatch<
        false, internal::variant::CopyAction, void, 0,
        AlternativeTypes...>::apply(static_cast<std::size_t>(_other.index_),
                                    data_.data(), _other.data_.data());
    index_ = _other.index_;
  }

  /// @brief Destroys the contained value if it is destructible.
  void destroy_if_necessary() noexcept {
    if constexpr (!(std::is_trivially_destructible_v<AlternativeTypes> &&
                    ...)) {
      internal::variant::SwitchDispatch<
          true, internal::variant::DestroyAction, void, 0,
          AlternativeTypes...>::apply(static_cast<std::size_t>(index_),
                                      data_.data());
    }
  }

  /// @brief Moves the value from another Variant into this Variant.
  /// @param _other The Variant to move from.
  void move_from_other(Variant&& _other) noexcept {
    internal::variant::SwitchDispatch<
        true, internal::variant::MoveAction, void, 0,
        AlternativeTypes...>::apply(static_cast<std::size_t>(_other.index_),
                                    data_.data(), _other.data_.data());
    index_ = _other.index_;
  }

 private:
  /// Index indicating which of the alternatives is currently contained in the
  /// variant.
  IndexType index_;

  /// The underlying data, can be any of the underlying types.
  alignas(AlternativeTypes...) DataType data_;
};

namespace internal::variant {

template <class T>
inline constexpr bool is_rfl_variant_v = false;

template <class... Types>
inline constexpr bool is_rfl_variant_v<rfl::Variant<Types...>> = true;

template <class VariantType>
struct UninitializedVariant {
  union {
    VariantType value;
  };
  bool constructed = false;

  UninitializedVariant() noexcept {}

  ~UninitializedVariant() noexcept {
    if (constructed) {
      value.~VariantType();
    }
  }

  UninitializedVariant(const UninitializedVariant&) = delete;
  UninitializedVariant& operator=(const UninitializedVariant&) = delete;
};

struct Access {
  template <class... Types>
  static RFL_ALWAYS_INLINE unsigned char* data(
      Variant<Types...>& _v) noexcept {
    return _v.data_.data();
  }

  template <class... Types>
  static RFL_ALWAYS_INLINE const unsigned char* data(
      const Variant<Types...>& _v) noexcept {
    return _v.data_.data();
  }

  template <class... Types>
  static RFL_ALWAYS_INLINE unsigned char* prepare(
      Variant<Types...>* _slot) noexcept {
    using IndexType = typename Variant<Types...>::IndexType;
    ::new (static_cast<void*>(_slot))
        Variant<Types...>(UninitializedTag{}, IndexType{0});
    return _slot->data_.data();
  }

  template <class... Types>
  static RFL_ALWAYS_INLINE bool commit(Variant<Types...>* _slot,
                                       const int _index,
                                       const bool _ok) noexcept {
    using IndexType = typename Variant<Types...>::IndexType;
    if (_ok) [[likely]] {
      _slot->index_ = static_cast<IndexType>(_index);
    }
    return _ok;
  }

  template <class... Types>
  static bool equals(const Variant<Types...>& _lhs,
                     const Variant<Types...>& _rhs) {
    if (_lhs.index_ != _rhs.index_) {
      return false;
    }
    return SwitchDispatch<false, EqualsAction, bool, 0, Types...>::apply(
        static_cast<std::size_t>(_lhs.index_), _lhs.data_.data(),
        _rhs.data_.data());
  }
};

}  // namespace internal::variant

/// @brief Concept to check if a type is Variant-based.
/// @tparam V The type to check.
template <typename V>
concept VariantBased = requires(std::decay_t<V> v) {
  []<typename... Args>(Variant<Args...> const&) {}(v);
};

/// @brief Returns a pointer to the contained value if it is of type T,
/// otherwise nullptr.
/// @tparam T The type to check for.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Pointer to the contained value or nullptr.
template <class T, class... Types>
constexpr T* get_if(Variant<Types...>* _v) noexcept {
  if (!_v) {
    return nullptr;
  }
  constexpr auto matches =
      internal::variant::get_if_matches<false, T, Types...>();
  constexpr auto plan = internal::variant::analyze_get_if_matches(matches);
  if constexpr (plan.count == 0) {
    return nullptr;
  } else if constexpr (plan.count == 1) {
    return _v->index() == plan.first_index
               ? internal::variant::ptr_as<T>(
                     internal::variant::Access::data(*_v))
               : nullptr;
  } else {
    const int idx = _v->index();
    if (idx >= 0 && static_cast<std::size_t>(idx) < matches.size() &&
        matches[static_cast<std::size_t>(idx)]) {
      return internal::variant::ptr_as<T>(internal::variant::Access::data(*_v));
    }
    return nullptr;
  }
}

/// @brief Returns a const pointer to the contained value if it is of type T,
/// otherwise nullptr.
/// @tparam T The type to check for.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Const pointer to the contained value or nullptr.
template <class T, class... Types>
constexpr const T* get_if(const Variant<Types...>* _v) noexcept {
  if (!_v) {
    return nullptr;
  }
  constexpr auto matches =
      internal::variant::get_if_matches<true, T, Types...>();
  constexpr auto plan = internal::variant::analyze_get_if_matches(matches);
  if constexpr (plan.count == 0) {
    return nullptr;
  } else if constexpr (plan.count == 1) {
    return _v->index() == plan.first_index
               ? internal::variant::ptr_as<T>(
                     internal::variant::Access::data(*_v))
               : nullptr;
  } else {
    const int idx = _v->index();
    if (idx >= 0 && static_cast<std::size_t>(idx) < matches.size() &&
        matches[static_cast<std::size_t>(idx)]) {
      return internal::variant::ptr_as<T>(internal::variant::Access::data(*_v));
    }
    return nullptr;
  }
}

/// @brief Returns a pointer to the contained value if it is of the N-th
/// alternative type, otherwise nullptr.
/// @tparam _i The index of the alternative type.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Pointer to the contained value or nullptr.
template <int _i, class... Types>
constexpr auto* get_if(Variant<Types...>* _v) noexcept {
  static_assert(_i >= 0 && _i < static_cast<int>(sizeof...(Types)),
                "Index out of bounds.");
  using Target = internal::nth_element_t<_i, Types...>;
  return (_v && _v->index() == _i)
             ? internal::variant::ptr_as<Target>(
                   internal::variant::Access::data(*_v))
             : nullptr;
}

/// @brief Returns a const pointer to the contained value if it is of the N-th
/// alternative type, otherwise nullptr.
/// @tparam _i The index of the alternative type.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Const pointer to the contained value or nullptr.
template <int _i, class... Types>
constexpr auto* get_if(const Variant<Types...>* _v) noexcept {
  static_assert(_i >= 0 && _i < static_cast<int>(sizeof...(Types)),
                "Index out of bounds.");
  using Target = internal::nth_element_t<_i, Types...>;
  return (_v && _v->index() == _i)
             ? internal::variant::ptr_as<Target>(
                   internal::variant::Access::data(*_v))
             : nullptr;
}

/// @brief Returns a reference to the contained value if it is of type T, throws
/// otherwise.
/// @tparam T The type to get.
/// @tparam Types The alternative types.
/// @param _v Reference to the Variant.
/// @return Reference to the contained value.
/// @throws std::runtime_error if the contained value is not of type T.
template <class T, class... Types>
constexpr T& get(Variant<Types...>& _v) {
  auto ptr = get_if<T>(&_v);
  if (!ptr) {
    throw std::runtime_error("Variant does not contain signified type.");
  }
  return *ptr;
}

/// @brief Returns an rvalue reference to the contained value if it is of type
/// T, throws otherwise.
/// @tparam T The type to get.
/// @tparam Types The alternative types.
/// @param _v Rvalue reference to the Variant.
/// @return Rvalue reference to the contained value.
/// @throws std::runtime_error if the contained value is not of type T.
template <class T, class... Types>
constexpr T&& get(Variant<Types...>&& _v) {
  auto ptr = get_if<T>(&_v);
  if (!ptr) {
    throw std::runtime_error("Variant does not contain signified type.");
  }
  return std::move(*ptr);
}

/// @brief Returns a const reference to the contained value if it is of type T,
/// throws otherwise.
/// @tparam T The type to get.
/// @tparam Types The alternative types.
/// @param _v Const reference to the Variant.
/// @return Const reference to the contained value.
/// @throws std::runtime_error if the contained value is not of type T.
template <class T, class... Types>
constexpr const T& get(const Variant<Types...>& _v) {
  auto ptr = get_if<T>(&_v);
  if (!ptr) {
    throw std::runtime_error("Variant does not contain signified type.");
  }
  return *ptr;
}

/// @brief Returns a reference to the contained value if it is of the N-th
/// alternative type, throws otherwise.
/// @tparam _i The index of the alternative type.
/// @tparam Types The alternative types.
/// @param _v Reference to the Variant.
/// @return Reference to the contained value.
/// @throws std::runtime_error if the contained value is not of the N-th type.
template <int _i, class... Types>
constexpr auto& get(Variant<Types...>& _v) {
  auto ptr = get_if<_i>(&_v);
  if (!ptr) {
    throw std::runtime_error("Variant does not contain signified type.");
  }
  return *ptr;
}

/// @brief Returns an rvalue reference to the contained value if it is of the
/// N-th alternative type, throws otherwise.
/// @tparam _i The index of the alternative type.
/// @tparam Types The alternative types.
/// @param _v Rvalue reference to the Variant.
/// @return Rvalue reference to the contained value.
/// @throws std::runtime_error if the contained value is not of the N-th type.
template <int _i, class... Types>
constexpr auto&& get(Variant<Types...>&& _v) {
  auto ptr = get_if<_i>(&_v);
  if (!ptr) {
    throw std::runtime_error("Variant does not contain signified type.");
  }
  return std::move(*ptr);
}

/// @brief Returns a const reference to the contained value if it is of the N-th
/// alternative type, throws otherwise.
/// @tparam _i The index of the alternative type.
/// @tparam Types The alternative types.
/// @param _v Const reference to the Variant.
/// @return Const reference to the contained value.
/// @throws std::runtime_error if the contained value is not of the N-th type.
template <int _i, class... Types>
constexpr const auto& get(const Variant<Types...>& _v) {
  auto ptr = get_if<_i>(&_v);
  if (!ptr) {
    throw std::runtime_error("Variant does not contain signified type.");
  }
  return *ptr;
}

/// @brief Checks if the Variant currently holds a value of type T.
/// @tparam T The type to check for.
/// @tparam Types The alternative types.
/// @param _v Const reference to the Variant.
/// @return True if the Variant holds T, false otherwise.
template <class T, class... Types>
constexpr bool holds_alternative(const Variant<Types...>& _v) noexcept {
  constexpr auto ix = internal::element_index<T, Types...>();
  static_assert(ix != -1, "Type not supported.");
  return ix == _v.index();
}

/// @brief Provides the type of the N-th alternative in a Variant.
/// @tparam N The index of the alternative.
/// @tparam T The Variant type.
template <int N, class T>
struct variant_alternative;

template <int N, class... Types>
struct variant_alternative<N, Variant<Types...>> {
  using type = internal::nth_element_t<N, Types...>;
};

/// @brief Alias for the type of the N-th alternative in a Variant.
/// @tparam N The index of the alternative.
/// @tparam VariantType The Variant type.
template <int N, class VariantType>
using variant_alternative_t =
    typename variant_alternative<N, std::remove_cvref_t<VariantType>>::type;

/// @brief Provides the number of alternatives in a Variant.
/// @tparam T The Variant type.
template <class T>
struct variant_size;

template <class... Types>
struct variant_size<Variant<Types...>>
    : std::integral_constant<size_t, sizeof...(Types)> {};

/// @brief Alias for the number of alternatives in a Variant.
/// @tparam VariantType The Variant type.
template <class VariantType>
constexpr size_t variant_size_v =
    variant_size<std::remove_cvref_t<VariantType>>();

}  // namespace rfl

namespace std {
/// @brief Swaps two Variants.
/// @tparam Types The alternative types.
/// @param _lhs The first Variant.
/// @param _rhs The second Variant.
template <class... Types>
void swap(rfl::Variant<Types...>& _lhs, rfl::Variant<Types...>& _rhs) noexcept {
  _lhs.swap(_rhs);
}
}  // namespace std

#endif
