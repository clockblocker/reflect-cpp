#ifndef RFL_ATOMIC_ISATOMIC_HPP_
#define RFL_ATOMIC_ISATOMIC_HPP_

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>
#include <utility>

#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "../internal/bind_to_tuple.hpp"
#include "../internal/is_field.hpp"
#include "../internal/is_flatten_field.hpp"
#include "../named_tuple_t.hpp"
#include "../to_view.hpp"

namespace rfl::atomic {

namespace internal {

template <class T>
struct is_named_tuple_spec : std::false_type {};

template <class... Fields>
struct is_named_tuple_spec<NamedTuple<Fields...>> : std::true_type {};

template <class T>
struct IsAtomicValue {
  static constexpr bool value = false;
};

template <class T>
struct IsAtomicValue<std::atomic<T>> {
  static constexpr bool value = true;
};

template <>
struct IsAtomicValue<std::atomic_flag> {
  static constexpr bool value = true;
};

template <class T, std::size_t N>
struct IsAtomicValue<std::array<T, N>>
    : IsAtomicValue<std::remove_cvref_t<T>> {};

template <class T, std::size_t N>
struct IsAtomicValue<T[N]> : IsAtomicValue<std::remove_cvref_t<T>> {};

template <class... Fields>
struct IsAtomicValue<NamedTuple<Fields...>> {
  static constexpr bool value =
      (false || ... || IsAtomicValue<typename Fields::Type>::value);
};

template <class T>
struct IsAtomicFlattened : IsAtomicValue<T> {};

template <class... Fields>
struct IsAtomicFlattened<NamedTuple<Fields...>> {
  static constexpr bool value =
      (false || ... ||
       IsAtomicValue<std::remove_cvref_t<typename Fields::Type>>::value);
};

template <class T>
constexpr bool is_atomic_field() {
  using U = std::remove_cvref_t<T>;
  if constexpr (rfl::internal::is_field<U>::value) {
    return IsAtomicValue<std::remove_cvref_t<typename U::Type>>::value;
  } else if constexpr (rfl::internal::is_flatten_field<U>::value) {
    return IsAtomicFlattened<std::remove_cvref_t<
        std::remove_pointer_t<typename U::Type>>>::value;
  } else if constexpr (std::is_array_v<U>) {
    // named_tuple_t<S> wraps C-array struct members into rfl::internal::Array,
    // which is not an aggregate and has no is_atomic specialization.
    return false;
  } else {
    return IsAtomicValue<U>::value;
  }
}

struct IsAtomicVisitor {
  template <class... Fields>
  constexpr auto operator()(Fields&...) const noexcept
      -> std::bool_constant<(false || ... || is_atomic_field<Fields>())> {
    return {};
  }
};

template <class T>
  requires(!is_named_tuple_spec<std::remove_cvref_t<T>>::value &&
           std::is_class_v<T> && std::is_aggregate_v<T>)
struct IsAtomicValue<T> {
  static constexpr bool value = decltype(rfl::internal::apply_to_fields(
      std::declval<std::remove_cvref_t<T>&>(), IsAtomicVisitor{}))::value;
};

}  // namespace internal

template <class T>
struct is_atomic;

template <class T>
struct is_atomic {
  static constexpr bool value = false;
  using RemoveAtomicT = T;
  static void set(RemoveAtomicT&& val, T* _t) { *_t = std::forward<T>(val); }
};

template <class T>
struct is_atomic<std::atomic<T>> {
  static constexpr bool value = true;
  using RemoveAtomicT = T;
  static void set(RemoveAtomicT&& val, std::atomic<T>* _t) {
    _t->store(std::forward<RemoveAtomicT>(val), std::memory_order_relaxed);
  }
};

template <>
struct is_atomic<std::atomic_flag> {
  static constexpr bool value = true;
  using RemoveAtomicT = bool;
  static void set(RemoveAtomicT&& val, std::atomic_flag* _t) {
    if (val) {
      _t->test_and_set(std::memory_order_relaxed);
    } else {
      _t->clear(std::memory_order_relaxed);
    }
  }
};

template <class T, size_t N>
struct is_atomic<std::array<T, N>> {
  using Type = std::remove_cvref_t<T>;

  static constexpr bool value = is_atomic<Type>::value;
  using RemoveAtomicT = std::array<typename is_atomic<Type>::RemoveAtomicT, N>;
  static void set(RemoveAtomicT&& val, std::array<T, N>* _t) {
    for (size_t i = 0; i < N; ++i) {
      is_atomic<T>::set(
          std::forward<typename is_atomic<Type>::RemoveAtomicT>(val[i]),
          &((*_t)[i]));
    }
  }
};

template <class T, size_t N>
struct is_atomic<T[N]> {
  using Type = std::remove_cvref_t<T>;

  static constexpr bool value = is_atomic<Type>::value;
  using RemoveAtomicT = std::array<typename is_atomic<Type>::RemoveAtomicT, N>;
  static void set(RemoveAtomicT&& val, T (*_t)[N]) {
    for (size_t i = 0; i < N; ++i) {
      is_atomic<T>::set(
          std::forward<typename is_atomic<Type>::RemoveAtomicT>(val[i]),
          &((*_t)[i]));
    }
  }
};

template <class... Fields>
struct is_atomic<NamedTuple<Fields...>> {
  static constexpr bool value =
      (false || ... || is_atomic<typename Fields::Type>::value);

  using RemoveAtomicT = NamedTuple<
      rfl::Field<Fields::name_,
                 typename is_atomic<typename Fields::Type>::RemoveAtomicT>...>;

  static void set(RemoveAtomicT&& val, NamedTuple<Fields...>* _t) {
    if constexpr (sizeof...(Fields) > 0) {
      using ValValues = typename RemoveAtomicT::Values;
      using TargetValues = typename NamedTuple<Fields...>::Values;
      auto* const val_data =
          rfl::internal::tuple::StorageAccess<ValValues>::data(val.values());
      constexpr auto& val_pos =
          rfl::internal::tuple::StorageAccess<ValValues>::positions;
      auto* const target_data =
          rfl::internal::tuple::StorageAccess<TargetValues>::data(_t->values());
      constexpr auto& target_pos =
          rfl::internal::tuple::StorageAccess<TargetValues>::positions;
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        (is_atomic<typename Fields::Type>::set(
             std::forward<typename is_atomic<
                 std::remove_cvref_t<typename Fields::Type>>::RemoveAtomicT>(
                 rfl::internal::tuple::element_at<
                     typename is_atomic<typename Fields::Type>::RemoveAtomicT>(
                     val_data, val_pos[_is])),
             &rfl::internal::tuple::element_at<typename Fields::Type>(
                 target_data, target_pos[_is])),
         ...);
      }(std::make_index_sequence<sizeof...(Fields)>{});
    } else {
      static_cast<void>(val);
      static_cast<void>(_t);
    }
  }
};

template <class T>
  requires(std::is_class_v<T> && std::is_aggregate_v<T>)
struct is_atomic<T> {
  static constexpr bool value = is_atomic<named_tuple_t<T>>::value;

  using RemoveAtomicT = typename is_atomic<named_tuple_t<T>>::RemoveAtomicT;

  static void set(RemoveAtomicT&& val, T* _t) {
    using NT = named_tuple_t<T>;
    auto view = to_view(*_t);
    set_fields(std::move(val), view, static_cast<NT*>(nullptr));
  }

 private:
  template <class... ValFields, class... ViewFields, class... NTFields>
  static void set_fields(NamedTuple<ValFields...>&& _val,
                         NamedTuple<ViewFields...>& _view,
                         NamedTuple<NTFields...>*) {
    if constexpr (sizeof...(NTFields) > 0) {
      using ValValues = typename NamedTuple<ValFields...>::Values;
      using ViewValues = typename NamedTuple<ViewFields...>::Values;
      auto* const val_data =
          rfl::internal::tuple::StorageAccess<ValValues>::data(_val.values());
      constexpr auto& val_pos =
          rfl::internal::tuple::StorageAccess<ValValues>::positions;
      auto* const view_data =
          rfl::internal::tuple::StorageAccess<ViewValues>::data(_view.values());
      constexpr auto& view_pos =
          rfl::internal::tuple::StorageAccess<ViewValues>::positions;
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        (is_atomic<std::remove_cvref_t<typename NTFields::Type>>::set(
             std::forward<typename ValFields::Type>(
                 rfl::internal::tuple::element_at<typename ValFields::Type>(
                     val_data, val_pos[_is])),
             rfl::internal::tuple::element_at<
                 typename std::remove_cvref_t<ViewFields>::Type>(
                 view_data, view_pos[_is])),
         ...);
      }(std::make_index_sequence<sizeof...(NTFields)>{});
    } else {
      static_cast<void>(_val);
      static_cast<void>(_view);
    }
  }
};

template <class T>
constexpr bool is_atomic_v =
    internal::IsAtomicValue<std::remove_cvref_t<T>>::value;

}  // namespace rfl::atomic

#endif
