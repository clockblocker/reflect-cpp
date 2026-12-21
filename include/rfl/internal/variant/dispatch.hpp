#ifndef RFL_INTERNAL_VARIANT_DISPATCH_HPP_
#define RFL_INTERNAL_VARIANT_DISPATCH_HPP_

#include <array>
#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>

#include "../always_inline.hpp"
#include "../ptr_cast.hpp"

// MSVC /W4 /WX emits C4714 when it declines to inline a __forceinline
// function, including at template instantiation sites outside header-local
// warning push/pop regions. Use plain inline on MSVC while keeping
// RFL_ALWAYS_INLINE on Clang/GCC for flat jump-table merging and zero emitted
// dispatch helper symbols.
#if defined(_MSC_VER) && !defined(__clang__)
#define RFL_VARIANT_DISPATCH_INLINE inline
#else
#define RFL_VARIANT_DISPATCH_INLINE RFL_ALWAYS_INLINE
#endif

namespace rfl::internal::variant {

struct Access;

[[noreturn]] RFL_VARIANT_DISPATCH_INLINE void unreachable() noexcept {
#if defined(_MSC_VER) && !defined(__clang__)
  __assume(false);
#elif defined(__GNUC__) || defined(__clang__)
  __builtin_unreachable();
#else
  for (;;) {
  }
#endif
}

struct GetIfPlan {
  int first_index = -1;
  std::size_t count = 0;
};

template <bool _is_const_variant, class T, class... AlternativeTypes>
consteval std::array<bool, sizeof...(AlternativeTypes)> get_if_matches() {
  if constexpr (sizeof...(AlternativeTypes) == 0) {
    return {};
  } else {
    constexpr std::array<bool, sizeof...(AlternativeTypes)> exact{
        std::is_same_v<T, AlternativeTypes>...};
    for (const bool m : exact) {
      if (m) {
        return exact;
      }
    }
    if constexpr (_is_const_variant) {
      return {(std::is_same_v<std::remove_cv_t<T>,
                              std::remove_cv_t<AlternativeTypes>> &&
               std::is_convertible_v<const AlternativeTypes*, const T*>)...};
    } else {
      return {(std::is_same_v<std::remove_cv_t<T>,
                              std::remove_cv_t<AlternativeTypes>> &&
               std::is_convertible_v<AlternativeTypes*, T*>)...};
    }
  }
}

template <std::size_t _n>
consteval GetIfPlan analyze_get_if_matches(
    const std::array<bool, _n>& _matches) {
  GetIfPlan plan{};
  if constexpr (_n > 0) {
    for (std::size_t i = 0; i < _n; ++i) {
      if (_matches[i]) {
        if (plan.first_index == -1) {
          plan.first_index = static_cast<int>(i);
        }
        ++plan.count;
      }
    }
  }
  return plan;
}

template <bool _is_const, class ResultType>
struct VisitAction {
  template <class Alt, class StoragePtr, class F>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(StoragePtr _data,
                                                      F&& _f) {
    using Ptr = std::conditional_t<_is_const, const Alt*, Alt*>;
    if constexpr (std::is_void_v<ResultType>) {
      std::forward<F>(_f)(*internal::ptr_cast<Ptr>(_data));
    } else {
      return std::forward<F>(_f)(*internal::ptr_cast<Ptr>(_data));
    }
  }
};

struct CopyAction {
  template <class Alt>
  RFL_VARIANT_DISPATCH_INLINE static void apply(unsigned char* _dst,
                                                const unsigned char* _src) {
    ::new (static_cast<void*>(_dst))
        Alt(*internal::ptr_cast<const Alt*>(_src));
  }
};

struct MoveAction {
  template <class Alt>
  RFL_VARIANT_DISPATCH_INLINE static void apply(unsigned char* _dst,
                                                unsigned char* _src) noexcept {
    ::new (static_cast<void*>(_dst))
        Alt(std::move(*internal::ptr_cast<Alt*>(_src)));
  }
};

struct DestroyAction {
  template <class Alt>
  RFL_VARIANT_DISPATCH_INLINE static void apply(unsigned char* _data) noexcept {
    if constexpr (!std::is_trivially_destructible_v<Alt> &&
                  std::is_destructible_v<Alt>) {
      internal::ptr_cast<Alt*>(_data)->~Alt();
    }
  }
};

struct EqualsAction {
  template <class Alt>
  RFL_VARIANT_DISPATCH_INLINE static bool apply(const unsigned char* _lhs,
                                                const unsigned char* _rhs) {
    return *internal::ptr_cast<const Alt*>(_lhs) ==
           *internal::ptr_cast<const Alt*>(_rhs);
  }
};

// Inline multi-way switch dispatcher over a variant's active index.
// Avoids function-pointer trampoline tables (which block inlining/constant
// folding and bloat symbols on small variants) and avoids nth_element_t or
// integer_sequence folds (O(K/16) instantiations with zero extra symbols).
template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class... Ts>
struct SwitchDispatch;

template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class T0>
struct SwitchDispatch<_noexcept, Action, ResultType, _offset, T0> {
  template <class... Args>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(
      std::size_t, Args&&... _args) noexcept(_noexcept) {
    if constexpr (std::is_void_v<ResultType>) {
      Action::template apply<T0>(std::forward<Args>(_args)...);
    } else {
      return Action::template apply<T0>(std::forward<Args>(_args)...);
    }
  }
};

template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class T0, class T1>
struct SwitchDispatch<_noexcept, Action, ResultType, _offset, T0, T1> {
  template <class... Args>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(
      const std::size_t _index, Args&&... _args) noexcept(_noexcept) {
    if (_index == _offset) {
      if constexpr (std::is_void_v<ResultType>) {
        Action::template apply<T0>(std::forward<Args>(_args)...);
        return;
      } else {
        return Action::template apply<T0>(std::forward<Args>(_args)...);
      }
    }
    if constexpr (std::is_void_v<ResultType>) {
      Action::template apply<T1>(std::forward<Args>(_args)...);
    } else {
      return Action::template apply<T1>(std::forward<Args>(_args)...);
    }
  }
};

#define RFL_VARIANT_CASE(K, T)                                     \
  case _offset + (K):                                              \
    if constexpr (std::is_void_v<ResultType>) {                    \
      Action::template apply<T>(std::forward<Args>(_args)...);     \
      return;                                                      \
    } else {                                                       \
      return Action::template apply<T>(std::forward<Args>(_args)...); \
    }

template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class T0, class T1, class T2>
struct SwitchDispatch<_noexcept, Action, ResultType, _offset, T0, T1, T2> {
  template <class... Args>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(
      const std::size_t _index, Args&&... _args) noexcept(_noexcept) {
    switch (_index) {
      RFL_VARIANT_CASE(0, T0)
      RFL_VARIANT_CASE(1, T1)
      RFL_VARIANT_CASE(2, T2)
      default:
        unreachable();
    }
  }
};

template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class T0, class T1, class T2, class T3>
struct SwitchDispatch<_noexcept, Action, ResultType, _offset, T0, T1, T2, T3> {
  template <class... Args>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(
      const std::size_t _index, Args&&... _args) noexcept(_noexcept) {
    switch (_index) {
      RFL_VARIANT_CASE(0, T0)
      RFL_VARIANT_CASE(1, T1)
      RFL_VARIANT_CASE(2, T2)
      RFL_VARIANT_CASE(3, T3)
      default:
        unreachable();
    }
  }
};

template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class T0, class T1, class T2, class T3, class T4, class... Rest>
struct SwitchDispatch<_noexcept, Action, ResultType, _offset, T0, T1, T2, T3,
                      T4, Rest...> {
  template <class... Args>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(
      const std::size_t _index, Args&&... _args) noexcept(_noexcept) {
    switch (_index) {
      RFL_VARIANT_CASE(0, T0)
      RFL_VARIANT_CASE(1, T1)
      RFL_VARIANT_CASE(2, T2)
      RFL_VARIANT_CASE(3, T3)
      default:
        if constexpr (std::is_void_v<ResultType>) {
          SwitchDispatch<_noexcept, Action, ResultType, _offset + 4, T4,
                         Rest...>::apply(_index, std::forward<Args>(_args)...);
          return;
        } else {
          return SwitchDispatch<_noexcept, Action, ResultType, _offset + 4, T4,
                                Rest...>::apply(_index,
                                                std::forward<Args>(_args)...);
        }
    }
  }
};

template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class T0, class T1, class T2, class T3, class T4, class T5, class T6,
          class T7, class... Rest>
struct SwitchDispatch<_noexcept, Action, ResultType, _offset, T0, T1, T2, T3,
                      T4, T5, T6, T7, Rest...> {
  template <class... Args>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(
      const std::size_t _index, Args&&... _args) noexcept(_noexcept) {
    switch (_index) {
      RFL_VARIANT_CASE(0, T0)
      RFL_VARIANT_CASE(1, T1)
      RFL_VARIANT_CASE(2, T2)
      RFL_VARIANT_CASE(3, T3)
      RFL_VARIANT_CASE(4, T4)
      RFL_VARIANT_CASE(5, T5)
      RFL_VARIANT_CASE(6, T6)
      RFL_VARIANT_CASE(7, T7)
      default:
        if constexpr (sizeof...(Rest) == 0) {
          unreachable();
        } else if constexpr (std::is_void_v<ResultType>) {
          SwitchDispatch<_noexcept, Action, ResultType, _offset + 8,
                         Rest...>::apply(_index, std::forward<Args>(_args)...);
          return;
        } else {
          return SwitchDispatch<_noexcept, Action, ResultType, _offset + 8,
                                Rest...>::apply(_index,
                                                std::forward<Args>(_args)...);
        }
    }
  }
};

template <bool _noexcept, class Action, class ResultType, std::size_t _offset,
          class T0, class T1, class T2, class T3, class T4, class T5, class T6,
          class T7, class T8, class T9, class T10, class T11, class T12,
          class T13, class T14, class T15, class... Rest>
struct SwitchDispatch<_noexcept, Action, ResultType, _offset, T0, T1, T2, T3,
                      T4, T5, T6, T7, T8, T9, T10, T11, T12, T13, T14, T15,
                      Rest...> {
  template <class... Args>
  RFL_VARIANT_DISPATCH_INLINE static ResultType apply(
      const std::size_t _index, Args&&... _args) noexcept(_noexcept) {
    switch (_index) {
      RFL_VARIANT_CASE(0, T0)
      RFL_VARIANT_CASE(1, T1)
      RFL_VARIANT_CASE(2, T2)
      RFL_VARIANT_CASE(3, T3)
      RFL_VARIANT_CASE(4, T4)
      RFL_VARIANT_CASE(5, T5)
      RFL_VARIANT_CASE(6, T6)
      RFL_VARIANT_CASE(7, T7)
      RFL_VARIANT_CASE(8, T8)
      RFL_VARIANT_CASE(9, T9)
      RFL_VARIANT_CASE(10, T10)
      RFL_VARIANT_CASE(11, T11)
      RFL_VARIANT_CASE(12, T12)
      RFL_VARIANT_CASE(13, T13)
      RFL_VARIANT_CASE(14, T14)
      RFL_VARIANT_CASE(15, T15)
      default:
        if constexpr (sizeof...(Rest) == 0) {
          unreachable();
        } else if constexpr (std::is_void_v<ResultType>) {
          SwitchDispatch<_noexcept, Action, ResultType, _offset + 16,
                         Rest...>::apply(_index, std::forward<Args>(_args)...);
          return;
        } else {
          return SwitchDispatch<_noexcept, Action, ResultType, _offset + 16,
                                Rest...>::apply(_index,
                                                std::forward<Args>(_args)...);
        }
    }
  }
};

#undef RFL_VARIANT_CASE
#undef RFL_VARIANT_DISPATCH_INLINE

}  // namespace rfl::internal::variant

#endif
