#ifndef RFL_PARSING_PARSER_SKIP_HPP_
#define RFL_PARSING_PARSER_SKIP_HPP_

#include <type_traits>

#include "../Result.hpp"
#include "../internal/Skip.hpp"
#include "EffectGuard.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "read_and_wrap.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"

namespace rfl::parsing {

template <class T>
struct is_skip : std::false_type {};

template <class T, bool _skip_serialization, bool _skip_deserialization>
struct is_skip<internal::Skip<T, _skip_serialization, _skip_deserialization>>
    : std::true_type {};

template <class T>
constexpr bool is_skip_v = is_skip<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, bool _skip_serialization,
          bool _skip_deserialization, class ProcessorsType>
struct ParserSkip {
  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;

  /**
   * @brief Reads a value and skips it if required.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed value or an error.
   */
  static Result<internal::Skip<T, _skip_serialization, _skip_deserialization>>
  read(const R& _r, const InputVarType& _var) {
    static_assert(!schemaful::IsSchemafulReader<R>,
                  "rfl::Skip is unsupported on schemaful formats.");
    if constexpr (_skip_deserialization) {
      if constexpr (std::is_default_constructible_v<std::remove_cvref_t<T>>) {
        if constexpr (!is_provably_pure_default_init_v<
                          std::remove_cvref_t<T>>) {
          if (!guard_observable_effect(_r)) [[unlikely]] {
            return error("Could not parse document.");
          }
        }
        // The default value can throw, for instance a Validator whose default
        // value is invalid.
        try {
          return internal::Skip<T, _skip_serialization, _skip_deserialization>(
              std::remove_cvref_t<T>());
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while default-constructing skipped field.");
        }
      } else {
        return error(
            "Cannot deserialize non-default-constructible SkipDeserialization "
            "field without a default-constructed record.");
      }
    } else {
      return read_and_wrap<
          internal::Skip<T, _skip_serialization, _skip_deserialization>,
          std::remove_cvref_t<T>, R, W, ProcessorsType>(
          _r, _var, "Unknown exception while moving skipped field.");
    }
  }

  /**
   * @brief Writes a value and skips it if required.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _skip The value to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w,
                    const internal::Skip<T, _skip_serialization,
                                         _skip_deserialization>& _skip,
                    const P& _parent) {
    static_assert(!schemaful::IsSchemafulWriter<W>,
                  "rfl::Skip is unsupported on schemaful formats.");
    if constexpr (_skip_serialization) {
      ParentType::add_null(_w, _parent);
    } else {
      Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(
          _w, _skip.value(), _parent);
    }
  }

};

}  // namespace rfl::parsing

#endif
