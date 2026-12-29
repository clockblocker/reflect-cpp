#ifndef RFL_PARSING_PARSER_BITSET_HPP_
#define RFL_PARSING_PARSER_BITSET_HPP_

#include <bitset>
#include <cstddef>
#include <map>
#include <string>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/bitset.hpp"
#include "Parser_base.hpp"

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

// Text formats use strings; binary formats can select Bytestring. Both
// representations use the normal parser path to retain parent metadata.
template <class R, class W, std::size_t N, class ProcessorsType,
          class Representation = std::string>
struct ParserBitset {
  using DefaultDispatch = Parser<R, W, std::bitset<N>, ProcessorsType>;
  struct DefaultToSchemaTag {};
  using DefaultSchemaTarget = std::bitset<N>;
  static DefaultToSchemaTag to_schema(DefaultToSchemaTag);
  using BitsetRepresentation = Representation;
  using Type = std::bitset<N>;
  using ReprParser = Parser<R, W, Representation, ProcessorsType>;

  static Result<Type> read(const R& _r,
                           const typename R::InputVarType& _var) noexcept {
    return guarded_parser_read<ReprParser>(_r, _var).and_then([](const auto& _value) {
      if constexpr (std::is_same_v<Representation, std::string>) {
        return internal::bitset_from_string<N>(_value);
      } else {
        return internal::bitset_from_bytes<N>(_value);
      }
    });
  }

  template <class P>
  static void write(const W& _w, const Type& _bits, const P& _parent) {
    if constexpr (std::is_same_v<Representation, std::string>) {
      ReprParser::write(_w, _bits.to_string(), _parent);
    } else {
      ReprParser::write(_w, internal::bitset_to_bytes<Representation>(_bits),
                        _parent);
    }
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` (SIMP-80 / CP43-3).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);
};

template <class R, class W, std::size_t N, class ProcessorsType>
struct Parser<R, W, std::bitset<N>, ProcessorsType>
    : ParserBitset<R, W, N, ProcessorsType> {};

}  // namespace rfl::parsing

#endif
