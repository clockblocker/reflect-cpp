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

template <class... Active>
struct ActiveProcessors {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    return std::forward<NamedTupleType>(_named_tuple);
  }
};

template <class Head, class... Tail>
struct ActiveProcessors<Head, Tail...> {
  template <class T, class NamedTupleType>
  static auto process(NamedTupleType&& _named_tuple) {
    if constexpr (sizeof...(Tail) == 0) {
      return Head::template process<T>(
          std::forward<NamedTupleType>(_named_tuple));
    } else {
      return ActiveProcessors<Tail...>::template process<T>(
          Head::template process<T>(
              std::forward<NamedTupleType>(_named_tuple)));
    }
  }
};

template <class ActiveList, class... Remaining>
struct FilterActiveProcessors {
  using type = ActiveList;
};

template <class... Active, class Head, class... Tail>
struct FilterActiveProcessors<ActiveProcessors<Active...>, Head, Tail...>
    : FilterActiveProcessors<
          std::conditional_t<is_marker_processor_v<Head>,
                             ActiveProcessors<Active...>,
                             ActiveProcessors<Active..., Head>>,
          Tail...> {};

}  // namespace internal

/// Represents a collection of processors that transform named tuples sequentially.
/// Processors are applied from left to right, each transforming the output of the previous one.
template <class... Ps>
struct Processors {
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
      using Active = typename internal::FilterActiveProcessors<
          internal::ActiveProcessors<>, Ps...>::type;
      return Active::template process<T>(
          std::forward<NamedTupleType>(_named_tuple));
    }
  }
};

}  // namespace rfl

#endif
