#ifndef RFL_AVRO_PARSER_HPP_
#define RFL_AVRO_PARSER_HPP_

#include <cstddef>
#include <map>
#include <string>
#include <type_traits>

#include "../Generic.hpp"
#include "../NamedTuple.hpp"
#include "../Tuple.hpp"
#include "../always_false.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../parsing/AreReaderAndWriter.hpp"
#include "../parsing/Parser.hpp"
#include "Reader.hpp"
#include "Writer.hpp"
#include "detail/is_avro_union_type.hpp"

namespace rfl {
namespace parsing {

template <std::size_t N, class ProcessorsType>
struct Parser<avro::Reader, avro::Writer, std::bitset<N>, ProcessorsType>
    : ParserBitset<avro::Reader, avro::Writer, N, ProcessorsType,
                   Bytestring> {};

/// AVRO requires us to explicitly set all fields. Because
/// of that, we require all of the fields and then set them to nullptr, if
/// necessary.
template <class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<avro::Reader, avro::Writer,
                              NamedTuple<FieldTypes...>>
struct Parser<avro::Reader, avro::Writer, NamedTuple<FieldTypes...>,
              ProcessorsType>
    : public NamedTupleParser<
          avro::Reader, avro::Writer,
          /*_ignore_empty_containers=*/false,
          /*_all_required=*/true,
          /*_no_field_names=*/internal::no_field_names_v<ProcessorsType>,
          ProcessorsType, FieldTypes...> {
  using DefaultNamedTupleDispatch = Parser;
};

template <class ProcessorsType, class... Ts>
  requires AreReaderAndWriter<avro::Reader, avro::Writer, rfl::Tuple<Ts...>>
struct Parser<avro::Reader, avro::Writer, rfl::Tuple<Ts...>, ProcessorsType>
    : public TupleParser<avro::Reader, avro::Writer,
                         /*_ignore_empty_containers=*/false,
                         /*_all_required=*/true, ProcessorsType,
                         rfl::Tuple<Ts...>> {};

template <class ProcessorsType, class... Ts>
  requires AreReaderAndWriter<avro::Reader, avro::Writer, std::tuple<Ts...>>
struct Parser<avro::Reader, avro::Writer, std::tuple<Ts...>, ProcessorsType>
    : public TupleParser<avro::Reader, avro::Writer,
                         /*_ignore_empty_containers=*/false,
                         /*_all_required=*/true, ProcessorsType,
                         std::tuple<Ts...>> {};

/// Avro strictly forbids unions directly inside unions, so `Omittable`
/// wrapping a nullable/variant/nested-Omittable type cannot encode 3-state
/// absent/null/value semantics without silently discarding distinctions or
/// inventing synthetic wrapper records. Reject uniformly across read, write,
/// and schema generation (while keeping 1-level `Omittable<NonNullable>`).
template <class T, class ProcessorsType>
  requires(AreReaderAndWriter<avro::Reader, avro::Writer, Omittable<T>> &&
           avro_detail::is_avro_union_type<T>())
struct Parser<avro::Reader, avro::Writer, Omittable<T>, ProcessorsType> {
  static Result<Omittable<T>> read(
      const avro::Reader&, const typename avro::Reader::InputVarType&) {
    static_assert(
        always_false_v<T>,
        "rfl::Omittable wrapping an optional, smart pointer, variant, or "
        "nested Omittable is unsupported in Avro (Avro forbids unions inside "
        "unions).");
    return error("Unsupported");
  }

  template <class P>
  static void write(const avro::Writer&, const Omittable<T>&, const P&) {
    static_assert(
        always_false_v<T>,
        "rfl::Omittable wrapping an optional, smart pointer, variant, or "
        "nested Omittable is unsupported in Avro (Avro forbids unions inside "
        "unions).");
  }

  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>*) {
    static_assert(
        always_false_v<T>,
        "rfl::Omittable wrapping an optional, smart pointer, variant, or "
        "nested Omittable is unsupported in Avro (Avro forbids unions inside "
        "unions).");
    return SchemaType{};
  }
};

template <class ProcessorsType>
  requires AreReaderAndWriter<avro::Reader, avro::Writer, Generic>
struct Parser<avro::Reader, avro::Writer, Generic, ProcessorsType> {
  template <class T>
  static Result<Generic> read(const avro::Reader&, const T&) {
    static_assert(always_false_v<T>, "Generics are unsupported in Avro.");
    return error("Unsupported");
  }

  template <class P>
  static void write(const avro::Writer&, const Generic&, const P&) {
    static_assert(always_false_v<P>, "Generics are unsupported in Avro.");
  }
};

}  // namespace parsing
}  // namespace rfl

namespace rfl {
namespace avro {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

}
}  // namespace rfl

#endif
