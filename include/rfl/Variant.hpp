#ifndef RFL_VARIANT_HPP_
#define RFL_VARIANT_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <new>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

#include "internal/element_index.hpp"
#include "internal/nth_element_t.hpp"
#include "internal/ptr_cast.hpp"
#include "internal/variant/find_max_size.hpp"
#include "internal/variant/is_alternative_type.hpp"
#include "internal/variant/result_t.hpp"

namespace rfl {

template <class... AlternativeTypes>
class Variant;

namespace internal::variant {

struct Access;

template <class Ptr>
constexpr Ptr launder_ptr(void* _ptr) noexcept {
  return std::launder(internal::ptr_cast<Ptr>(_ptr));
}

template <class Ptr>
constexpr Ptr launder_ptr(const void* _ptr) noexcept {
  return std::launder(internal::ptr_cast<Ptr>(_ptr));
}

template <class T>
void destroy_at_raw(void* _ptr) noexcept {
  using RawT = std::remove_cvref_t<T>;
  launder_ptr<RawT*>(_ptr)->~RawT();
}

template <class T>
inline constexpr void (*destroy_fn_v)(void*) noexcept =
    []() consteval -> void (*)(void*) noexcept {
  using RawT = std::remove_cvref_t<T>;
  if constexpr (std::is_destructible_v<RawT> &&
                !std::is_trivially_destructible_v<RawT>) {
    return &destroy_at_raw<RawT>;
  } else {
    return nullptr;
  }
}();

template <class T>
void copy_construct_at_raw(void* _dst, const void* _src) noexcept(
    std::is_nothrow_copy_constructible_v<std::remove_cvref_t<T>>) {
  using RawT = std::remove_cvref_t<T>;
  ::new (_dst) RawT(*launder_ptr<const RawT*>(_src));
}

template <class T>
void move_construct_at_raw(void* _dst, void* _src) noexcept(
    std::is_nothrow_move_constructible_v<std::remove_cvref_t<T>>) {
  using RawT = std::remove_cvref_t<T>;
  ::new (_dst) RawT(std::move(*launder_ptr<RawT*>(_src)));
}

template <class Target, class... Types>
inline constexpr std::array<bool, sizeof...(Types)> kTypeMatches{
    std::is_same_v<Target, std::remove_cvref_t<Types>>...};

template <class T, class... Types>
inline constexpr std::array<bool, sizeof...(Types)> kMutableTypeMatches{
    (std::is_same_v<std::remove_cvref_t<T>, std::remove_cvref_t<Types>> &&
     (std::is_const_v<T> || !std::is_const_v<Types>))...};

}  // namespace internal::variant

template <class... AlternativeTypes>
class Variant {
  friend struct internal::variant::Access;

  static constexpr std::size_t kNumAlts_ = sizeof...(AlternativeTypes);

  static_assert(kNumAlts_ > 0U,
                "rfl::Variant requires at least one alternative type.");
  static_assert(kNumAlts_ < 65535U,
                "rfl::Variant supports at most 65534 alternative types.");

  static constexpr auto max_size_wrapper_ =
      internal::variant::find_max_size<AlternativeTypes...>();

  static constexpr unsigned long num_bytes_ = max_size_wrapper_.size_;

  using DataType = std::array<unsigned char, num_bytes_>;

  using IndexType =
      std::conditional_t<(kNumAlts_ < 255U), std::uint8_t, std::uint16_t>;

  static constexpr IndexType size_ =
      static_cast<IndexType>(sizeof...(AlternativeTypes));
  static constexpr IndexType kValueless =
      (std::numeric_limits<IndexType>::max)();

  static constexpr bool kAllTriviallyDestructible =
      (std::is_trivially_destructible_v<
           std::remove_cvref_t<AlternativeTypes>> &&
       ...);
  static constexpr bool kAllNothrowMoveCtor =
      (std::is_nothrow_move_constructible_v<
           std::remove_cvref_t<AlternativeTypes>> &&
       ...);
  static constexpr bool kAllNothrowCopyCtor =
      (std::is_nothrow_copy_constructible_v<
           std::remove_cvref_t<AlternativeTypes>> &&
       ...);

  template <class F>
  using result_t = internal::variant::result_t<F, AlternativeTypes...>;

 public:
  /// @brief Default-constructs the Variant, initializing it with the first
  /// alternative type.
  /// @details The first alternative type is default-constructed directly in
  /// place without zero-initializing the rest of the storage buffer.
  Variant() noexcept(
      std::is_nothrow_default_constructible_v<std::remove_cvref_t<
          internal::nth_element_t<0, AlternativeTypes...>>>)
      : index_(kValueless) {
    using FirstAlternative =
        std::remove_cvref_t<internal::nth_element_t<0, AlternativeTypes...>>;
    ::new (static_cast<void*>(data_.data())) FirstAlternative();
    index_ = 0;
  }

  /// @brief Copy-constructs the Variant from another Variant.
  /// @param _other The Variant to copy from.
  /// @details The contained value is copied from the other Variant, preserving
  /// the alternative type.
  Variant(const Variant& _other) : index_(kValueless) {
    copy_from_other(_other);
  }

  /// @brief Move-constructs the Variant from another Variant.
  /// @param _other The Variant to move from.
  /// @details The contained value is moved from the other Variant, preserving
  /// the alternative type.
  Variant(Variant&& _other) noexcept(kAllNothrowMoveCtor) : index_(kValueless) {
    move_from_other(std::move(_other));
  }

  /// @brief Constructs the Variant from a value of an alternative type (copy).
  /// @tparam T The type of the value to store.
  /// @param _t The value to copy into the Variant.
  /// @details Only enabled if T is one of the alternative types.
  template <class T>
    requires internal::variant::is_alternative_type_v<T, AlternativeTypes...>
  Variant(const T& _t) : index_(kValueless) {
    copy_from_type(_t);
  }

  /// @brief Constructs the Variant from a value of an alternative type (move).
  /// @tparam T The type of the value to store.
  /// @param _t The value to move into the Variant.
  /// @details Only enabled if T is one of the alternative types.
  template <class T>
    requires internal::variant::is_alternative_type_v<T, AlternativeTypes...>
  Variant(T&& _t) noexcept(
      std::is_nothrow_constructible_v<std::remove_cvref_t<T>, T&&>)
      : index_(kValueless) {
    move_from_type(std::forward<T>(_t));
  }

  /// @brief Constructs the Variant in-place at alternative index `_i`.
  template <std::size_t _i, class... Args>
    requires(_i < sizeof...(AlternativeTypes) &&
             std::is_constructible_v<
                 std::remove_cvref_t<
                     internal::nth_element_t<_i, AlternativeTypes...>>,
                 Args...>)
  explicit Variant(std::in_place_index_t<_i>, Args&&... _args) noexcept(
      std::is_nothrow_constructible_v<
          std::remove_cvref_t<internal::nth_element_t<_i, AlternativeTypes...>>,
          Args...>)
      : index_(kValueless) {
    using CurrentType =
        std::remove_cvref_t<internal::nth_element_t<_i, AlternativeTypes...>>;
    ::new (static_cast<void*>(data_.data()))
        CurrentType(std::forward<Args>(_args)...);
    index_ = static_cast<IndexType>(_i);
  }

  /// @brief Destroys the contained value if necessary. Trivial when all
  /// alternative types are trivially destructible.
  ~Variant()
    requires(kAllTriviallyDestructible)
  = default;

  /// @brief Destroys the contained value if necessary.
  /// @details Calls the destructor of the contained alternative type if it is
  /// destructible.
  ~Variant() noexcept
    requires(!kAllTriviallyDestructible)
  {
    destroy_if_necessary();
  }

  /// @brief Emplaces a new element of type T into the variant.
  /// @tparam T The type to emplace.
  /// @tparam Args The argument types for T's constructor.
  /// @param _args The arguments to forward to T's constructor.
  /// @return Reference to the newly emplaced value.
  template <class T, class... Args>
    requires(!std::is_reference_v<T> && !std::is_const_v<T> &&
             !std::is_volatile_v<T> &&
             internal::variant::is_alternative_type_v<T, AlternativeTypes...>)
  constexpr T& emplace(Args&&... _args) {
    auto t = T{std::forward<Args>(_args)...};
    destroy_if_necessary();
    if constexpr (std::is_move_constructible_v<T>) {
      move_from_type(std::move(t));
    } else {
      copy_from_type(t);
    }
    return *internal::variant::launder_ptr<T*>(data_.data());
  }

  /// @brief Emplaces a new element of the N-th alternative type into the
  /// variant.
  /// @tparam _i The index of the alternative type.
  /// @tparam Args The argument types for the constructor.
  /// @param _args The arguments to forward to the constructor.
  /// @return Reference to the newly emplaced value.
  template <int _i, class... Args>
  constexpr auto& emplace(Args&&... _args) {
    using T = internal::nth_element_t<_i, AlternativeTypes...>;
    return emplace<T>(std::forward<Args>(_args)...);
  }

  /// @brief Returns true if the Variant holds no value due to an exception
  /// during an earlier alternative-changing assignment or emplacement.
  constexpr bool valueless_by_exception() const noexcept {
    return index_ == kValueless;
  }

  /// @brief Returns the index of the currently held alternative, or -1 if
  /// `valueless_by_exception()`.
  constexpr int index() const noexcept {
    return index_ == kValueless ? -1 : static_cast<int>(index_);
  }

  /// @brief Assigns a value of an alternative type to the Variant (copy).
  /// @tparam T The type of the value to assign.
  /// @param _t The value to assign.
  /// @return Reference to this Variant.
  template <class T>
    requires internal::variant::is_alternative_type_v<T, AlternativeTypes...>
  Variant& operator=(const T& _t) {
    using CurrentType = std::remove_cvref_t<T>;
    constexpr IndexType kTarget = static_cast<IndexType>(
        internal::element_index<CurrentType,
                                std::remove_cvref_t<AlternativeTypes>...>());
    if constexpr (std::is_copy_assignable_v<CurrentType>) {
      if (index_ == kTarget) {
        *internal::variant::launder_ptr<CurrentType*>(data_.data()) = _t;
        return *this;
      }
    }
    if (index_ == kValueless) {
      copy_from_type(_t);
      return *this;
    }
    if constexpr (std::is_move_constructible_v<CurrentType>) {
      // Stage into a temporary before destroying the current alternative so
      // assigning from a subobject/member of the held alternative cannot
      // trigger a use-after-free (SIMP-85), and a throwing copy leaves *this
      // unchanged (strong guarantee). If the final move throws, index_ stays
      // kValueless (basic guarantee).
      auto temp = CurrentType(_t);
      destroy_if_necessary();
      move_from_type(std::move(temp));
    } else {
      // Copy-only alternative: still stage before destroying *this so
      // assigning from a subobject/member of the held alternative cannot
      // trigger a use-after-free (SIMP-100).
      auto temp = CurrentType(_t);
      destroy_if_necessary();
      copy_from_type(temp);
    }
    return *this;
  }

  /// @brief Assigns a value of an alternative type to the Variant (move).
  /// @tparam T The type of the value to assign.
  /// @param _t The value to assign.
  /// @return Reference to this Variant.
  template <class T>
    requires(internal::variant::is_alternative_type_v<T, AlternativeTypes...> &&
             !std::is_lvalue_reference_v<T> &&
             !std::is_const_v<std::remove_reference_t<T>> &&
             !std::is_volatile_v<std::remove_reference_t<T>> &&
             std::is_move_constructible_v<std::remove_cvref_t<T>>)
  Variant& operator=(T&& _t) noexcept(
      std::is_nothrow_constructible_v<std::remove_cvref_t<T>, T&&> &&
      std::is_nothrow_move_constructible_v<std::remove_cvref_t<T>> &&
      (!std::is_assignable_v<std::remove_cvref_t<T>&, T&&> ||
       std::is_nothrow_assignable_v<std::remove_cvref_t<T>&, T&&>)) {
    using CurrentType = std::remove_cvref_t<T>;
    constexpr IndexType kTarget = static_cast<IndexType>(
        internal::element_index<CurrentType,
                                std::remove_cvref_t<AlternativeTypes>...>());
    if constexpr (std::is_assignable_v<CurrentType&, T&&>) {
      if (index_ == kTarget) {
        *internal::variant::launder_ptr<CurrentType*>(data_.data()) =
            std::forward<T>(_t);
        return *this;
      }
    }
    if (index_ == kValueless) {
      move_from_type(std::forward<T>(_t));
      return *this;
    }
    // Stage before destroying so `_t` aliasing a member of the currently
    // held alternative remains alive during construction (SIMP-85).
    auto temp = CurrentType(std::forward<T>(_t));
    destroy_if_necessary();
    move_from_type(std::move(temp));
    return *this;
  }

  /// @brief Copy-assigns from another Variant.
  /// @param _other The Variant to copy from.
  /// @return Reference to this Variant.
  Variant& operator=(const Variant& _other) {
    if (this == &_other) {
      return *this;
    }
    if (_other.valueless_by_exception()) {
      destroy_if_necessary();
      return *this;
    }
    if constexpr (kAllTriviallyDestructible && kAllNothrowCopyCtor) {
      index_ = kValueless;
      copy_from_other(_other);
      return *this;
    } else {
      if (index_ == kValueless) {
        copy_from_other(_other);
        return *this;
      }
      if constexpr ((std::is_move_constructible_v<
                         std::remove_cvref_t<AlternativeTypes>> &&
                     ...)) {
        auto temp = Variant(_other);
        destroy_if_necessary();
        move_from_other(std::move(temp));
      } else {
        auto temp = Variant(_other);
        destroy_if_necessary();
        copy_from_other(temp);
      }
      return *this;
    }
  }

  /// @brief Move-assigns from another Variant.
  /// @param _other The Variant to move from.
  /// @return Reference to this Variant.
  Variant& operator=(Variant&& _other) noexcept(kAllNothrowMoveCtor) {
    if (this == &_other) {
      return *this;
    }
    if (_other.valueless_by_exception()) {
      destroy_if_necessary();
      return *this;
    }
    if constexpr (kAllTriviallyDestructible && kAllNothrowMoveCtor) {
      index_ = kValueless;
      move_from_other(std::move(_other));
      return *this;
    } else {
      if (index_ == kValueless) {
        move_from_other(std::move(_other));
        return *this;
      }
      // Preserve staging when non-trivial destructors or throwing moves exist
      // so recursive variants (e.g., schema::Type) cannot trigger UAF when
      // `_other` is owned by `*this` (SIMP-85) and a throwing first move keeps
      // the strong exception guarantee.
      auto temp = Variant(std::move(_other));
      destroy_if_necessary();
      move_from_other(std::move(temp));
      return *this;
    }
  }

  /// @brief Swaps the contents of this Variant with another.
  /// @param _other The Variant to swap with.
  /// @details Exchanges the contained values and types between the two
  /// Variants.
  void swap(Variant& _other) noexcept(kAllNothrowMoveCtor) {
    if (this == &_other) {
      return;
    }
    if (valueless_by_exception() && _other.valueless_by_exception()) {
      return;
    }
    if (valueless_by_exception()) {
      move_from_other(std::move(_other));
      _other.destroy_if_necessary();
      return;
    }
    if (_other.valueless_by_exception()) {
      _other.move_from_other(std::move(*this));
      destroy_if_necessary();
      return;
    }
    auto temp = Variant(std::move(*this));
    destroy_if_necessary();
    move_from_other(std::move(_other));
    _other.destroy_if_necessary();
    _other.move_from_other(std::move(temp));
  }

  /// @brief Visits the contained value with a visitor function.
  /// @tparam F The visitor type.
  /// @param _f The visitor function or functor.
  /// @return The result of the visitor, or void.
  template <class F>
  result_t<F> visit(F&& _f) {
    return dispatch_visit<Variant, result_t<F>>(this, _f);
  }

  /// @brief Visits the contained value with a visitor function (const
  /// overload).
  /// @tparam F The visitor type.
  /// @param _f The visitor function or functor.
  /// @return The result of the visitor, or void.
  template <class F>
  result_t<F> visit(F&& _f) const {
    return dispatch_visit<const Variant, result_t<F>>(this, _f);
  }

 private:
  [[noreturn]] static void throw_bad_variant_access() {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    throw std::bad_variant_access();
#else
    std::terminate();
#endif
  }

  /// @brief Copies the value from another Variant in O(1) via direct branch
  /// (K <= 2) or shared per-type function-pointer table (K >= 3).
  void copy_from_other(const Variant& _other) {
    if (_other.index_ >= size_) {
      index_ = kValueless;
      return;
    }
    if constexpr (size_ == 1) {
      using Alt0 =
          std::remove_cvref_t<internal::nth_element_t<0, AlternativeTypes...>>;
      ::new (static_cast<void*>(data_.data())) Alt0(
          *internal::variant::launder_ptr<const Alt0*>(_other.data_.data()));
    } else if constexpr (size_ == 2) {
      using Alt0 =
          std::remove_cvref_t<internal::nth_element_t<0, AlternativeTypes...>>;
      using Alt1 =
          std::remove_cvref_t<internal::nth_element_t<1, AlternativeTypes...>>;
      if (_other.index_ == 0) {
        ::new (static_cast<void*>(data_.data())) Alt0(
            *internal::variant::launder_ptr<const Alt0*>(_other.data_.data()));
      } else {
        ::new (static_cast<void*>(data_.data())) Alt1(
            *internal::variant::launder_ptr<const Alt1*>(_other.data_.data()));
      }
    } else {
      using CopyFn = void (*)(void*, const void*);
      static constexpr CopyFn kTable[size_] = {
          &internal::variant::copy_construct_at_raw<
              std::remove_cvref_t<AlternativeTypes>>...};
      kTable[_other.index_](data_.data(), _other.data_.data());
    }
    index_ = _other.index_;
  }

  /// @brief Copies a value of type T into the Variant.
  /// @tparam T The type to copy from.
  /// @param _t The value to copy.
  template <class T>
  void copy_from_type(const T& _t) noexcept(
      std::is_nothrow_copy_constructible_v<std::remove_cvref_t<T>>) {
    using CurrentType = std::remove_cvref_t<decltype(_t)>;
    ::new (static_cast<void*>(data_.data())) CurrentType(_t);
    index_ = static_cast<IndexType>(
        internal::element_index<CurrentType,
                                std::remove_cvref_t<AlternativeTypes>...>());
  }

  /// @brief Destroys the currently active alternative (caller proved
  /// `index_ < size_`).
  void destroy_active() noexcept {
    if constexpr (!kAllTriviallyDestructible) {
      if constexpr (size_ == 1) {
        using Alt0 = std::remove_cvref_t<
            internal::nth_element_t<0, AlternativeTypes...>>;
        if constexpr (std::is_destructible_v<Alt0> &&
                      !std::is_trivially_destructible_v<Alt0>) {
          internal::variant::launder_ptr<Alt0*>(data_.data())->~Alt0();
        }
      } else if constexpr (size_ == 2) {
        using Alt0 = std::remove_cvref_t<
            internal::nth_element_t<0, AlternativeTypes...>>;
        using Alt1 = std::remove_cvref_t<
            internal::nth_element_t<1, AlternativeTypes...>>;
        if (index_ == 0) {
          if constexpr (std::is_destructible_v<Alt0> &&
                        !std::is_trivially_destructible_v<Alt0>) {
            internal::variant::launder_ptr<Alt0*>(data_.data())->~Alt0();
          }
        } else {
          if constexpr (std::is_destructible_v<Alt1> &&
                        !std::is_trivially_destructible_v<Alt1>) {
            internal::variant::launder_ptr<Alt1*>(data_.data())->~Alt1();
          }
        }
      } else {
        using DtorFn = void (*)(void*) noexcept;
        static constexpr DtorFn kTable[size_] = {
            internal::variant::destroy_fn_v<AlternativeTypes>...};
        if (const auto fn = kTable[index_]) {
          fn(data_.data());
        }
      }
    }
  }

  /// @brief Destroys the contained value if it is destructible.
  void destroy_if_necessary() noexcept {
    if constexpr (kAllTriviallyDestructible) {
      index_ = kValueless;
    } else {
      if (index_ >= size_) {
        index_ = kValueless;
        return;
      }
      destroy_active();
      index_ = kValueless;
    }
  }

  template <class Self, class ResultType, class Visitor, IndexType _i>
  static ResultType visit_trampoline(Self* _self, Visitor& _f) {
    if constexpr (std::is_void_v<ResultType>) {
      _f(_self->template get_alternative<_i>());
    } else {
      return _f(_self->template get_alternative<_i>());
    }
  }

  template <class Self, class ResultType, class Visitor, IndexType... _is>
  static ResultType dispatch_visit_table(
      Self* _self, Visitor& _f, std::integer_sequence<IndexType, _is...>) {
    using Fn = ResultType (*)(Self*, Visitor&);
    static constexpr Fn kTable[sizeof...(_is)] = {
        &visit_trampoline<Self, ResultType, Visitor, _is>...};
    return kTable[_self->index_](_self, _f);
  }

  /// @brief O(1) visitor dispatch: direct call for K == 1, bucketed switch
  /// (jump table / lookup table) for K <= 32, and static function-pointer table
  /// for K > 32. Returns directly with zero `std::optional` staging.
  template <class Self, class ResultType, class Visitor>
  static ResultType dispatch_visit(Self* _self, Visitor& _f) {
    const IndexType idx = _self->index_;
    if (idx >= size_) [[unlikely]] {
      throw_bad_variant_access();
    }
    if constexpr (size_ == 1) {
      if constexpr (std::is_void_v<ResultType>) {
        _f(_self->template get_alternative<0>());
        return;
      } else {
        return _f(_self->template get_alternative<0>());
      }
    } else if constexpr (size_ <= 32) {
#define RFL_VARIANT_VISIT_CASE(IDX)                                  \
  case static_cast<IndexType>(IDX):                                  \
    if constexpr (static_cast<IndexType>(IDX) < size_) {             \
      if constexpr (std::is_void_v<ResultType>) {                    \
        _f(_self->template get_alternative<static_cast<IndexType>(   \
               IDX)>());                                             \
        return;                                                      \
      } else {                                                       \
        return _f(_self->template get_alternative<                   \
                  static_cast<IndexType>(IDX)>());                   \
      }                                                              \
    } else {                                                         \
      throw_bad_variant_access();                                    \
    }
#define RFL_VARIANT_VISIT_4(BASE)    \
  RFL_VARIANT_VISIT_CASE((BASE) + 0) \
  RFL_VARIANT_VISIT_CASE((BASE) + 1) \
  RFL_VARIANT_VISIT_CASE((BASE) + 2) \
  RFL_VARIANT_VISIT_CASE((BASE) + 3)

      if constexpr (size_ <= 4) {
        switch (idx) {
          RFL_VARIANT_VISIT_4(0)
          default:
            throw_bad_variant_access();
        }
      } else if constexpr (size_ <= 8) {
        switch (idx) {
          RFL_VARIANT_VISIT_4(0)
          RFL_VARIANT_VISIT_4(4)
          default:
            throw_bad_variant_access();
        }
      } else if constexpr (size_ <= 16) {
        switch (idx) {
          RFL_VARIANT_VISIT_4(0)
          RFL_VARIANT_VISIT_4(4)
          RFL_VARIANT_VISIT_4(8)
          RFL_VARIANT_VISIT_4(12)
          default:
            throw_bad_variant_access();
        }
      } else {
        switch (idx) {
          RFL_VARIANT_VISIT_4(0)
          RFL_VARIANT_VISIT_4(4)
          RFL_VARIANT_VISIT_4(8)
          RFL_VARIANT_VISIT_4(12)
          RFL_VARIANT_VISIT_4(16)
          RFL_VARIANT_VISIT_4(20)
          RFL_VARIANT_VISIT_4(24)
          RFL_VARIANT_VISIT_4(28)
          default:
            throw_bad_variant_access();
        }
      }
#undef RFL_VARIANT_VISIT_4
#undef RFL_VARIANT_VISIT_CASE
    } else {
      return dispatch_visit_table<Self, ResultType>(
          _self, _f, std::make_integer_sequence<IndexType, size_>{});
    }
  }

  /// @brief Returns a reference to the contained value of the _i-th alternative
  /// type.
  /// @tparam _i The index of the alternative type.
  /// @return Reference to the contained value.
  template <IndexType _i>
  auto& get_alternative() noexcept {
    using CurrentType = internal::nth_element_t<_i, AlternativeTypes...>;
    return *internal::variant::launder_ptr<CurrentType*>(data_.data());
  }

  /// @brief Returns a const reference to the contained value of the _i-th
  /// alternative type.
  /// @tparam _i The index of the alternative type.
  /// @return Const reference to the contained value.
  template <IndexType _i>
  const auto& get_alternative() const noexcept {
    using CurrentType = internal::nth_element_t<_i, AlternativeTypes...>;
    return *internal::variant::launder_ptr<const CurrentType*>(data_.data());
  }

  /// @brief Moves the value from another Variant into this Variant in O(1).
  /// @param _other The Variant to move from.
  void move_from_other(Variant&& _other) noexcept(kAllNothrowMoveCtor) {
    if (_other.index_ >= size_) {
      index_ = kValueless;
      return;
    }
    if constexpr (size_ == 1) {
      using Alt0 =
          std::remove_cvref_t<internal::nth_element_t<0, AlternativeTypes...>>;
      ::new (static_cast<void*>(data_.data())) Alt0(
          std::move(*internal::variant::launder_ptr<Alt0*>(_other.data_.data())));
    } else if constexpr (size_ == 2) {
      using Alt0 =
          std::remove_cvref_t<internal::nth_element_t<0, AlternativeTypes...>>;
      using Alt1 =
          std::remove_cvref_t<internal::nth_element_t<1, AlternativeTypes...>>;
      if (_other.index_ == 0) {
        ::new (static_cast<void*>(data_.data())) Alt0(std::move(
            *internal::variant::launder_ptr<Alt0*>(_other.data_.data())));
      } else {
        ::new (static_cast<void*>(data_.data())) Alt1(std::move(
            *internal::variant::launder_ptr<Alt1*>(_other.data_.data())));
      }
    } else {
      using MoveFn = std::conditional_t<kAllNothrowMoveCtor,
                                        void (*)(void*, void*) noexcept,
                                        void (*)(void*, void*)>;
      static constexpr MoveFn kTable[size_] = {
          &internal::variant::move_construct_at_raw<
              std::remove_cvref_t<AlternativeTypes>>...};
      kTable[_other.index_](data_.data(), _other.data_.data());
    }
    index_ = _other.index_;
  }

  /// @brief Moves a value of type T into the Variant.
  /// @tparam T The type to move from.
  /// @param _t The value to move.
  template <class T>
  void move_from_type(T&& _t) noexcept(
      std::is_nothrow_constructible_v<std::remove_cvref_t<T>, T&&>) {
    using CurrentType = std::remove_cvref_t<decltype(_t)>;
    ::new (static_cast<void*>(data_.data())) CurrentType(std::forward<T>(_t));
    index_ = static_cast<IndexType>(
        internal::element_index<CurrentType,
                                std::remove_cvref_t<AlternativeTypes>...>());
  }

 private:
  /// Index indicating which of the alternatives is currently contained in the
  /// variant.
  IndexType index_;

  /// The underlying data, can be any of the underlying types.
  alignas(AlternativeTypes...) DataType data_;
};

/// @brief Concept to check if a type is Variant-based.
/// @tparam V The type to check.
template <typename V>
concept VariantBased = requires(std::decay_t<V> v) {
  []<typename... Args>(Variant<Args...> const&) {}(v);
};

namespace internal::variant {

struct Access {
  template <class T, class... Types>
  static constexpr T* get_if_type(Variant<Types...>* _v) noexcept {
    if (!_v) {
      return nullptr;
    }
    using Target = std::remove_cvref_t<T>;
    constexpr int kCount =
        (0 + ... +
         (std::is_same_v<Target, std::remove_cvref_t<Types>> ? 1 : 0));
    if constexpr (kCount == 0) {
      return nullptr;
    } else if constexpr (kCount == 1) {
      constexpr int kPos =
          internal::element_index<Target, std::remove_cvref_t<Types>...>();
      constexpr auto kIdx =
          static_cast<typename Variant<Types...>::IndexType>(kPos);
      if (_v->index_ != kIdx) {
        return nullptr;
      }
      using Alt = internal::nth_element_t<kPos, Types...>;
      return launder_ptr<Alt*>(_v->data_.data());
    } else {
      if (_v->index_ < Variant<Types...>::size_ &&
          kMutableTypeMatches<T, Types...>[_v->index_]) {
        return launder_ptr<T*>(_v->data_.data());
      }
      return nullptr;
    }
  }

  template <class T, class... Types>
  static constexpr const T* get_if_type(const Variant<Types...>* _v) noexcept {
    if (!_v) {
      return nullptr;
    }
    using Target = std::remove_cvref_t<T>;
    constexpr int kCount =
        (0 + ... +
         (std::is_same_v<Target, std::remove_cvref_t<Types>> ? 1 : 0));
    if constexpr (kCount == 0) {
      return nullptr;
    } else if constexpr (kCount == 1) {
      constexpr int kPos =
          internal::element_index<Target, std::remove_cvref_t<Types>...>();
      constexpr auto kIdx =
          static_cast<typename Variant<Types...>::IndexType>(kPos);
      if (_v->index_ != kIdx) {
        return nullptr;
      }
      using Alt = internal::nth_element_t<kPos, Types...>;
      return launder_ptr<const Alt*>(_v->data_.data());
    } else {
      if (_v->index_ < Variant<Types...>::size_ &&
          kTypeMatches<Target, Types...>[_v->index_]) {
        return launder_ptr<const T*>(_v->data_.data());
      }
      return nullptr;
    }
  }

  template <int _i, class... Types>
  static constexpr auto* get_if_index(Variant<Types...>* _v) noexcept {
    static_assert(_i >= 0 && static_cast<std::size_t>(_i) < sizeof...(Types),
                  "Variant index out of bounds.");
    using Alt = internal::nth_element_t<_i, Types...>;
    constexpr auto kIdx =
        static_cast<typename Variant<Types...>::IndexType>(_i);
    if (!_v || _v->index_ != kIdx) {
      return static_cast<Alt*>(nullptr);
    }
    return launder_ptr<Alt*>(_v->data_.data());
  }

  template <int _i, class... Types>
  static constexpr const auto* get_if_index(
      const Variant<Types...>* _v) noexcept {
    static_assert(_i >= 0 && static_cast<std::size_t>(_i) < sizeof...(Types),
                  "Variant index out of bounds.");
    using Alt = internal::nth_element_t<_i, Types...>;
    constexpr auto kIdx =
        static_cast<typename Variant<Types...>::IndexType>(_i);
    if (!_v || _v->index_ != kIdx) {
      return static_cast<const Alt*>(nullptr);
    }
    return launder_ptr<const Alt*>(_v->data_.data());
  }
};

}  // namespace internal::variant

/// @brief Returns a pointer to the contained value if it is of type T,
/// otherwise nullptr.
/// @tparam T The type to check for.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Pointer to the contained value or nullptr.
template <class T, class... Types>
constexpr T* get_if(Variant<Types...>* _v) noexcept {
  return internal::variant::Access::template get_if_type<T>(_v);
}

/// @brief Returns a const pointer to the contained value if it is of type T,
/// otherwise nullptr.
/// @tparam T The type to check for.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Const pointer to the contained value or nullptr.
template <class T, class... Types>
constexpr const T* get_if(const Variant<Types...>* _v) noexcept {
  return internal::variant::Access::template get_if_type<T>(_v);
}

/// @brief Returns a pointer to the contained value if it is of the N-th
/// alternative type, otherwise nullptr.
/// @tparam _i The index of the alternative type.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Pointer to the contained value or nullptr.
template <int _i, class... Types>
constexpr auto* get_if(Variant<Types...>* _v) noexcept {
  return internal::variant::Access::template get_if_index<_i>(_v);
}

/// @brief Returns a const pointer to the contained value if it is of the N-th
/// alternative type, otherwise nullptr.
/// @tparam _i The index of the alternative type.
/// @tparam Types The alternative types.
/// @param _v Pointer to the Variant.
/// @return Const pointer to the contained value or nullptr.
template <int _i, class... Types>
constexpr auto* get_if(const Variant<Types...>* _v) noexcept {
  return internal::variant::Access::template get_if_index<_i>(_v);
}

namespace internal::variant {
[[noreturn]] inline void throw_bad_get() {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
  throw std::runtime_error("Variant does not contain signified type.");
#else
  std::terminate();
#endif
}
}  // namespace internal::variant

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
    internal::variant::throw_bad_get();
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
    internal::variant::throw_bad_get();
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
    internal::variant::throw_bad_get();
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
    internal::variant::throw_bad_get();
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
    internal::variant::throw_bad_get();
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
    internal::variant::throw_bad_get();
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
  constexpr auto ix = internal::element_index<std::remove_cvref_t<T>,
                                              std::remove_cvref_t<Types>...>();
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
void swap(rfl::Variant<Types...>& _lhs,
          rfl::Variant<Types...>& _rhs) noexcept(noexcept(_lhs.swap(_rhs))) {
  _lhs.swap(_rhs);
}
}  // namespace std

#endif
