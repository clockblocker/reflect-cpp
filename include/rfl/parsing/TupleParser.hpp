#ifndef RFL_PARSING_TUPLEPARSER_HPP_
#define RFL_PARSING_TUPLEPARSER_HPP_

#include <cstddef>
#include <map>
#include <string>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../always_false.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/ptr_cast.hpp"
#include "Parser_base.hpp"
#include "Parent.hpp"
#include "TupleReader.hpp"
#include "call_destructors_on_tuple_where_necessary.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/tuple_to_named_tuple.hpp"
#include "schemaful/tuple_to_named_tuple_t.hpp"

namespace rfl::parsing {

namespace schema {
struct Type;
}  // namespace schema

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          class ProcessorsType, class TupleType>
  requires AreReaderAndWriter<R, W, TupleType>
struct TupleParser {
 public:
  using DefaultDispatch = Parser<R, W, TupleType, ProcessorsType>;
  struct DefaultToSchemaTag {};
  using DefaultSchemaTarget = TupleType;
  static DefaultToSchemaTag to_schema(DefaultToSchemaTag);
  using InputArrayType = typename R::InputArrayType;
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /**
   * @brief Reads a tuple from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed tuple or an error.
   */
  static Result<TupleType> read(const R& _r,
                                const InputVarType& _var) noexcept {
    if constexpr (schemaful::IsSchemafulReader<R>) {
      using NamedTupleType = schemaful::tuple_to_named_tuple_t<TupleType>;
      const auto to_tuple = [](auto&& _named_tuple) {
        return [&]<int... _is>(std::integer_sequence<int, _is...>) {
          return TupleType(std::move(rfl::get<_is>(_named_tuple))...);
        }(std::make_integer_sequence<int, NamedTupleType::size()>());
      };
      return guarded_parser_read<Parser<R, W, NamedTupleType, ProcessorsType>>(
                 _r, _var)
          .transform(to_tuple);

    } else {
      const auto parse = [&](const InputArrayType& _arr) -> Result<TupleType> {
        if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
          const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
              depth_guard;
          if (depth_guard.exceeded()) {
            return error(depth_guard.make_error());
          }
          return parse_array(_r, _arr);
        } else {
          return parse_array(_r, _arr);
        }
      };

      return _r.to_array(_var).and_then(parse);
    }
  }

 private:
  static Result<TupleType> parse_array(const R& _r,
                                       const InputArrayType& _arr) noexcept {
    alignas(TupleType) unsigned char buf[sizeof(TupleType)]{};
    auto ptr = internal::ptr_cast<TupleType*>(&buf);
    const auto tuple_reader =
        TupleReader<R, W, TupleType, _ignore_empty_containers, _all_required,
                    ProcessorsType>(&_r, ptr);
    struct TupleGuard {
      const decltype(tuple_reader)& reader;
      TupleType* ptr;
      ~TupleGuard() {
        call_destructors_on_tuple_where_necessary(reader.num_set(), ptr);
      }
    } guard{tuple_reader, ptr};
    try {
      if (auto err = _r.read_array(tuple_reader, _arr)) {
        return error(std::move(*err));
      }
      if (auto err = tuple_reader.handle_missing_fields()) {
        return error(std::move(*err));
      }
      return Result<TupleType>(std::move(*ptr));
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while parsing tuple.");
    }
  }

 public:

  /**
   * @brief Writes a tuple to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _tup The tuple to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const TupleType& _tup, const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      const auto named_tuple = schemaful::tuple_to_named_tuple(_tup);
      Parser<R, W, std::remove_cvref_t<decltype(named_tuple)>,
             ProcessorsType>::write(_w, named_tuple, _parent);

    } else {
      constexpr auto size = rfl::tuple_size_v<TupleType>;
      auto arr = ParentType::add_array(_w, size, _parent);
      const auto new_parent = typename ParentType::Array{&arr};
      to_array(_w, _tup, new_parent, std::make_integer_sequence<int, size>());
      _w.end_array(&arr);
    }
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` (SIMP-80 / CP43-3).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);

 private:
  /**
   * @brief Adds an element of the tuple to the array.
   *
   * @tparam _i The index of the element.
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _tup The tuple to write.
   * @param _parent The parent object.
   */
  template <int _i, class P>
  static RFL_ALWAYS_INLINE void add_to_array(const W& _w, const TupleType& _tup,
                                             const P& _parent) {
    using NewFieldType =
        std::remove_cvref_t<rfl::tuple_element_t<_i, TupleType>>;
    Parser<R, W, NewFieldType, ProcessorsType>::write(_w, rfl::get<_i>(_tup),
                                                      _parent);
  }

  /**
   * @brief Converts the tuple to an array.
   *
   * @tparam _is The indices of the elements.
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _tup The tuple to write.
   * @param _parent The parent object.
   * @param seq The integer sequence of indices.
   */
  template <int... _is, class P>
  static RFL_ALWAYS_INLINE void to_array(const W& _w, const TupleType& _tup,
                                         const P& _parent,
                                         std::integer_sequence<int, _is...>) {
    (add_to_array<_is>(_w, _tup, _parent), ...);
  }
};

}  // namespace rfl::parsing

#endif
