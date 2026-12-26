#ifndef RFL_PARSING_PARSER_ARRAY_HPP_
#define RFL_PARSING_PARSER_ARRAY_HPP_

#include <array>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <type_traits>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/ptr_cast.hpp"
#include "ArrayReader.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "call_destructors_on_array_where_necessary.hpp"

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

template <class T>
struct is_array : std::false_type {};

template <class T, size_t _size>
struct is_array<std::array<T, _size>> : std::true_type {
  using element_type = T;
  static constexpr size_t size = _size;
};

template <class T>
constexpr bool is_array_v = is_array<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, size_t _size, class ProcessorsType>
struct ParserArray {
 public:
  using DefaultDispatch = Parser<R, W, std::array<T, _size>, ProcessorsType>;
  struct DefaultToSchemaTag {};
  using DefaultSchemaTarget = std::array<T, _size>;
  static DefaultToSchemaTag to_schema(DefaultToSchemaTag);
  using InputArrayType = typename R::InputArrayType;
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /**
   * @brief Reads a std::array from the input.
   * @param _r The reader to use.
   * @param _var The input variable to read.
   * @return A Result containing the parsed array or an error.
   */
  static Result<std::array<T, _size>> read(const R& _r,
                                           const InputVarType& _var) {
    alignas(
        std::array<T, _size>) unsigned char buf[sizeof(std::array<T, _size>)];
    auto ptr = internal::ptr_cast<std::array<T, _size>*>(&buf);
    const auto array_reader =
        ArrayReader<R, W, ProcessorsType, T, _size>(&_r, ptr);
    struct ArrayGuard {
      const ArrayReader<R, W, ProcessorsType, T, _size>& reader;
      std::array<T, _size>* ptr;
      ~ArrayGuard() {
        call_destructors_on_array_where_necessary(reader.num_set(), ptr);
      }
    } guard{array_reader, ptr};
    std::optional<Error> err;
    try {
      err = [&]() -> std::optional<Error> {
        if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
          const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
              depth_guard;
          if (depth_guard.exceeded()) {
            return depth_guard.make_error();
          }
          if constexpr (requires {
                          _r.template read_fixed_array<_size>(array_reader,
                                                              _var);
                        }) {
            return _r.template read_fixed_array<_size>(array_reader, _var);
          } else {
            const auto arr = _r.to_array(_var);
            if (!arr) {
              return arr.error();
            }
            return _r.read_array(array_reader, *arr);
          }
        } else {
          if constexpr (requires {
                          _r.template read_fixed_array<_size>(array_reader,
                                                              _var);
                        }) {
            return _r.template read_fixed_array<_size>(array_reader, _var);
          } else {
            const auto arr = _r.to_array(_var);
            if (!arr) {
              return arr.error();
            }
            return _r.read_array(array_reader, *arr);
          }
        }
      }();
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while reading array.");
    }
    if (err) {
      return error(std::move(*err));
    }
    err = array_reader.check_size();
    if (err) {
      return error(std::move(*err));
    }
    try {
      return Result<std::array<T, _size>>(std::move(*ptr));
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while moving array.");
    }
  }

  /**
   * @brief Writes a std::array to the output.
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _arr The array to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const std::array<T, _size>& _arr,
                    const P& _parent) {
    auto arr = ParentType::add_fixed_array(_w, _size, _parent);
    const auto new_parent = typename ParentType::Array{&arr};
    for (const auto& e : _arr) {
      Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(_w, e,
                                                                  new_parent);
    }
    _w.end_array(&arr);
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` (SIMP-80 / CP43-3).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);
};

}  // namespace rfl::parsing

#endif
