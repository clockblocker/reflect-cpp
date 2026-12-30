#ifndef RFL_PARSING_PARSER_BASIC_TYPE_HPP_
#define RFL_PARSING_PARSER_BASIC_TYPE_HPP_

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <type_traits>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/integer_bounds_v.hpp"
#include "Parent.hpp"
#include "schema/Type_fwd.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"

namespace rfl::parsing {

template <class T>
inline constexpr bool is_bounded_integer_v = []() {
  using U = std::remove_cvref_t<T>;
  return std::is_integral_v<U> && sizeof(U) <= sizeof(std::int64_t) &&
         !std::is_same_v<U, bool> && !std::is_same_v<U, char> &&
         !std::is_same_v<U, wchar_t> && !std::is_same_v<U, char8_t> &&
         !std::is_same_v<U, char16_t> && !std::is_same_v<U, char32_t>;
}();

/// Default case - anything that cannot be explicitly matched.
template <class R, class W, class T, class ProcessorsType>
struct ParserBasicType {
 public:
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /**
   * @brief Reads a basic type from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed value or an error.
   */
  static RFL_ALWAYS_INLINE Result<T> read(const R& _r,
                                          const InputVarType& _var) noexcept {
    return _r.template to_basic_type<std::remove_cvref_t<T>>(_var);
  }

  /**
   * @brief Writes a basic type to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _var The value to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const T& _var, const P& _parent) {
    ParentType::add_value(_w, _var, _parent);
  }

  /**
   * @brief Generates the schema for the basic type.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  template <class SchemaType = schema::Type>
  static SchemaType to_schema(std::map<std::string, std::type_identity_t<SchemaType>>*) {
    using U = std::remove_cvref_t<T>;
    using Type = SchemaType;
    if constexpr (std::is_same<U, bool>()) {
      return Type{typename Type::Boolean{}};

    } else if constexpr (is_bounded_integer_v<U> &&
                         internal::integer_bounds_v<ProcessorsType> &&
                         !schemaful::IsSchemafulReader<R> &&
                         !schemaful::IsSchemafulWriter<W>) {
      return Type{typename Type::BoundedInteger{
          .minimum_ = std::is_unsigned_v<U>
                          ? std::int64_t{0}
                          : static_cast<std::int64_t>(
                                std::numeric_limits<U>::min()),
          .maximum_ = static_cast<std::uint64_t>(
              std::numeric_limits<U>::max())}};

    } else if constexpr (std::is_same<U, std::int32_t>()) {
      return Type{typename Type::Int32{}};

    } else if constexpr (std::is_same<U, std::int64_t>()) {
      return Type{typename Type::Int64{}};

    } else if constexpr (std::is_same<U, std::uint32_t>()) {
      return Type{typename Type::UInt32{}};

    } else if constexpr (std::is_same<U, std::uint64_t>()) {
      return Type{typename Type::UInt64{}};

    } else if constexpr (std::is_integral<U>()) {
      return Type{typename Type::Integer{}};

    } else if constexpr (std::is_same<U, float>()) {
      return Type{typename Type::Float{}};

    } else if constexpr (std::is_floating_point_v<U>) {
      return Type{typename Type::Double{}};

    } else if constexpr (std::is_same<U, std::string>()) {
      return Type{typename Type::String{}};

    } else {
      static_assert(rfl::always_false_v<U>, "Unsupported type.");
    }
  }
};

}  // namespace rfl::parsing

#endif
