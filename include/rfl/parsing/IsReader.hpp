#ifndef RFL_PARSING_ISREADER_HPP_
#define RFL_PARSING_ISREADER_HPP_

#include <concepts>
#include <optional>
#include <string_view>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "SupportsTaggedUnions.hpp"
#include "schemaful/IsSchemafulReader.hpp"

namespace rfl {
namespace parsing {

/**
 * @brief A mock reader for arrays.
 *
 * @tparam R The reader type.
 */
template <class R>
struct MockArrayReader {
  std::optional<Error> read(typename R::InputVarType&) const {
    return std::nullopt;
  }
};

/**
 * @brief A mock reader for objects.
 *
 * @tparam R The reader type.
 */
template <class R>
struct MockObjectReader {
  void read(const std::string_view&, typename R::InputVarType&) const {}
};

}  // namespace parsing

namespace internal {

/// Reader-only requirements independent of the target type T so compilers
/// cache satisfaction once per Reader type R rather than per (R, T) pair.
template <class R>
concept IsReaderBase =
    (parsing::SupportsTaggedUnions<R> ||
     parsing::schemaful::IsSchemafulReader<R>) &&
    requires(R r, parsing::MockArrayReader<R> array_reader,
             parsing::MockObjectReader<R> object_reader,
             typename R::InputArrayType arr, typename R::InputObjectType obj,
             typename R::InputVarType var) {
      /// Any Reader needs to define the following:
      ///
      /// 1) An InputArrayType, which must be an array-like data structure.
      /// 2) An InputObjectType, which must contain key-value pairs.
      /// 3) An InputVarType, which must be able to represent either
      ///    InputArrayType, InputObjectType or a basic type (bool, integral,
      ///    floating point, std::string).
      /// 4) A static constexpr bool has_custom_constructor, that determines
      ///    whether the class in question as a custom constructor, which might
      ///    be called something like from_json_obj(...).

      /// Determines whether a variable is empty (the NULL type).
      { r.is_empty(var) } -> std::same_as<bool>;

      /// Iterates through an array and writes the contained vars into
      /// an array reader.
      /// An array reader may optionally provide reserve(size_t), returning
      /// std::optional<Error>, to receive the element count before reading.
      { r.read_array(array_reader, arr) } -> std::same_as<std::optional<Error>>;

      /// Iterates through an object and writes the key-value pairs into an
      /// object reader. This is what we use to handle structs and named tuples,
      /// making it a very important function.
      {
        r.read_object(object_reader, obj)
      } -> std::same_as<std::optional<Error>>;

      /// Casts var as an InputArrayType.
      {
        r.to_array(var)
      } -> std::same_as<rfl::Result<typename R::InputArrayType>>;

      /// Casts var as an InputObjectType.
      {
        r.to_object(var)
      } -> std::same_as<rfl::Result<typename R::InputObjectType>>;
    };

}  // namespace internal

namespace parsing {

/**
 * @brief A reader for a specific format.
 *
 * @tparam R The reader type.
 * @tparam T The type to be read.
 */
template <class R, class T>
concept IsReader =
    !std::is_void_v<T> && internal::IsReaderBase<R> &&
    requires(R r, typename R::InputVarType var) {
      /// Transforms var to a basic type (bool, integral,
      /// floating point, std::string)
      {
        r.template to_basic_type<internal::wrap_in_rfl_array_t<T>>(var)
      } -> std::same_as<rfl::Result<internal::wrap_in_rfl_array_t<T>>>;

      /// Uses the custom constructor, if it has been determined that T has one
      /// (see above).
      {
        r.template use_custom_constructor<internal::wrap_in_rfl_array_t<T>>(var)
      } -> std::same_as<rfl::Result<internal::wrap_in_rfl_array_t<T>>>;
    };

}  // namespace parsing
}  // namespace rfl

#endif
