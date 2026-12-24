#ifndef RFL_INTERNAL_PROCESSORS_HPP_
#define RFL_INTERNAL_PROCESSORS_HPP_

#include <type_traits>
#include <utility>

namespace rfl {

namespace internal {

template <class P>
inline constexpr bool is_marker_processor_v = requires {
  requires P::is_marker_processor;
};

template <class T, class P>
struct ProcessorStep {};

template <class Value>
struct ProcessorPipe {
  Value value_;

  constexpr Value&& take() && noexcept {
    return std::forward<Value>(value_);
  }

  template <class T, class P>
  friend auto operator|(ProcessorPipe&& _pipe, ProcessorStep<T, P>) {
    using Next = decltype(P::template process<T>(
        std::forward<Value>(_pipe.value_)));
    return ProcessorPipe<Next>{
        P::template process<T>(std::forward<Value>(_pipe.value_))};
  }
};

template <class... Active>
struct ActiveProcessors {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    if constexpr (sizeof...(Active) == 0) {
      return std::forward<NamedTupleType>(_named_tuple);
    } else {
      return (ProcessorPipe<NamedTupleType&&>{
                  std::forward<NamedTupleType>(_named_tuple)} |
              ... | ProcessorStep<T, Active>{})
          .take();
    }
  }
};

template <class P1>
struct ActiveProcessors<P1> {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    return P1::template process<T>(std::forward<NamedTupleType>(_named_tuple));
  }
};

template <class P1, class P2>
struct ActiveProcessors<P1, P2> {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    return P2::template process<T>(
        P1::template process<T>(std::forward<NamedTupleType>(_named_tuple)));
  }
};

template <class P1, class P2, class P3>
struct ActiveProcessors<P1, P2, P3> {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    return P3::template process<T>(P2::template process<T>(
        P1::template process<T>(std::forward<NamedTupleType>(_named_tuple))));
  }
};

template <class P1, class P2, class P3, class P4>
struct ActiveProcessors<P1, P2, P3, P4> {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    return P4::template process<T>(
        P3::template process<T>(P2::template process<T>(
            P1::template process<T>(
                std::forward<NamedTupleType>(_named_tuple)))));
  }
};

template <class... P1s, class... P2s>
ActiveProcessors<P1s..., P2s...> operator+(ActiveProcessors<P1s...>,
                                           ActiveProcessors<P2s...>) noexcept;

template <class P>
using active_processor_list_t =
    std::conditional_t<is_marker_processor_v<P>, ActiveProcessors<>,
                       ActiveProcessors<P>>;

}  // namespace internal

/// Represents a collection of processors that transform named tuples sequentially.
/// Processors are applied from left to right, each transforming the output of the previous one.
template <class... Ps>
struct Processors {
  // A transforming processor may permute equal-typed fields or rebind a
  // pointer while leaving the named tuple type unchanged.
  static constexpr bool preserves_bindings =
      (internal::is_marker_processor_v<Ps> && ...);

  /// Processes a named tuple by applying all non-marker processors in order.
  /// @tparam T The type of the struct being processed
  /// @tparam NamedTupleType The type of the named tuple
  /// @param _named_tuple The named tuple to process
  /// @return The transformed named tuple after all processors have been applied
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    if constexpr ((internal::is_marker_processor_v<Ps> && ...)) {
      return std::forward<NamedTupleType>(_named_tuple);
    } else {
      using Active = decltype((internal::ActiveProcessors<>{} + ... +
                               internal::active_processor_list_t<Ps>{}));
      return Active::template process<T>(
          std::forward<NamedTupleType>(_named_tuple));
    }
  }
};

}  // namespace rfl

#endif
