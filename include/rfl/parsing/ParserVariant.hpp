#ifndef RFL_PARSING_PARSER_VARIANT_HPP_
#define RFL_PARSING_PARSER_VARIANT_HPP_

#include <type_traits>
#include <utility>
#include <variant>

#include "detail/variant_parser.hpp"

namespace rfl::parsing {

template <class T>
struct is_variant : std::false_type {};

template <class... AlternativeTypes>
struct is_variant<std::variant<AlternativeTypes...>> : std::true_type {};

template <class T>
constexpr bool is_variant_v = is_variant<std::remove_cvref_t<T>>::value;

namespace detail {

struct StdVariantAdapter {
  template <class... Ts>
  using Variant = std::variant<Ts...>;

  static constexpr bool is_rfl = false;

  template <class F, class V>
  static decltype(auto) visit(F&& _f, V&& _v) {
    return std::visit(std::forward<F>(_f), std::forward<V>(_v));
  }
};

}  // namespace detail

template <class R, class W, class T, class ProcessorsType>
class ParserVariant;

/**
 * @brief Partial specialization of ParserVariant for std::variant.
 */
template <class R, class W, class... AlternativeTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, std::variant<AlternativeTypes...>>
class ParserVariant<R, W, std::variant<AlternativeTypes...>, ProcessorsType>
    : public detail::VariantParserImpl<detail::StdVariantAdapter, R, W,
                                       ProcessorsType, AlternativeTypes...> {};

}  // namespace rfl::parsing

#endif
