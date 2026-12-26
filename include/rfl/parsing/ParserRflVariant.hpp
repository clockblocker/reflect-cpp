#ifndef RFL_PARSING_PARSER_RFL_VARIANT_HPP_
#define RFL_PARSING_PARSER_RFL_VARIANT_HPP_

#include <type_traits>
#include <utility>

#include "../Variant.hpp"
#include "detail/variant_parser.hpp"

namespace rfl::parsing {

template <class T>
struct is_rfl_variant : std::false_type {};

template <class... T>
struct is_rfl_variant<rfl::Variant<T...>> : std::true_type {};

template <class T>
constexpr bool is_rfl_variant_v = is_rfl_variant<std::remove_cvref_t<T>>::value;

namespace detail {

struct RflVariantAdapter {
  template <class... Ts>
  using Variant = rfl::Variant<Ts...>;

  static constexpr bool is_rfl = true;

  template <class F, class V>
  static decltype(auto) visit(F&& _f, V&& _v) {
    return std::forward<V>(_v).visit(std::forward<F>(_f));
  }
};

}  // namespace detail

template <class R, class W, class T, class ProcessorsType>
class ParserRflVariant;

template <class R, class W, class... AlternativeTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, rfl::Variant<AlternativeTypes...>>
class ParserRflVariant<R, W, rfl::Variant<AlternativeTypes...>, ProcessorsType>
    : public detail::VariantParserImpl<detail::RflVariantAdapter, R, W,
                                       ProcessorsType, AlternativeTypes...> {};

}  // namespace rfl::parsing

#endif
