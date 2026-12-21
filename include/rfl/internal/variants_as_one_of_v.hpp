#ifndef RFL_INTERNAL_VARIANTSASONEOFV_HPP_
#define RFL_INTERNAL_VARIANTSASONEOFV_HPP_

#include <type_traits>

#include "../Processors.hpp"
#include "../VariantsAsOneOf.hpp"

namespace rfl::internal {

template <class T>
struct variants_as_one_of : std::false_type {};

template <>
struct variants_as_one_of<VariantsAsOneOf> : std::true_type {};

template <class... Ps>
struct variants_as_one_of<Processors<Ps...>>
    : std::bool_constant<(variants_as_one_of<std::remove_cvref_t<Ps>>::value ||
                          ...)> {};

template <class T>
inline constexpr bool variants_as_one_of_v =
    variants_as_one_of<std::remove_cvref_t<T>>::value;

namespace variants_as_one_of_detail {

template <class T>
inline constexpr bool is_processors_v = false;

template <class... Ps>
inline constexpr bool is_processors_v<Processors<Ps...>> = true;

template <class... Ps>
struct ProcessorList {
  using type = Processors<Ps...>;
};

template <class... P1s, class... P2s>
ProcessorList<P1s..., P2s...> operator+(ProcessorList<P1s...>,
                                        ProcessorList<P2s...>) noexcept;

template <class T>
struct remove_variants_as_one_of_list {
  using type = ProcessorList<T>;
};

template <>
struct remove_variants_as_one_of_list<VariantsAsOneOf> {
  using type = ProcessorList<>;
};

template <class... Ps>
struct remove_variants_as_one_of_list<Processors<Ps...>> {
  using type = decltype((ProcessorList<>{} + ... +
                         typename remove_variants_as_one_of_list<
                             std::remove_cvref_t<Ps>>::type{}));
};

template <bool NeedsFilter, class... Ps>
struct filter_variants_as_one_of {
  using type = Processors<std::remove_cvref_t<Ps>...>;
};

template <class... Ps>
struct filter_variants_as_one_of<true, Ps...> {
  using type =
      typename decltype((ProcessorList<>{} + ... +
                         typename remove_variants_as_one_of_list<
                             std::remove_cvref_t<Ps>>::type{}))::type;
};

template <class T>
struct remove_variants_as_one_of {
  using type = Processors<T>;
};

template <>
struct remove_variants_as_one_of<VariantsAsOneOf> {
  using type = Processors<>;
};

template <class... Ps>
struct remove_variants_as_one_of<Processors<Ps...>>
    : filter_variants_as_one_of<
          ((std::is_same_v<std::remove_cvref_t<Ps>, VariantsAsOneOf> ||
            is_processors_v<std::remove_cvref_t<Ps>>) ||
           ...),
          Ps...> {};

}  // namespace variants_as_one_of_detail

template <class ProcessorsType>
using remove_variants_as_one_of_t =
    typename variants_as_one_of_detail::remove_variants_as_one_of<
        std::remove_cvref_t<ProcessorsType>>::type;

}  // namespace rfl::internal

#endif
