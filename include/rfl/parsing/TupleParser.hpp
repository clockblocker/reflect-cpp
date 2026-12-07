#ifndef RFL_PARSING_TUPLEPARSER_HPP_
#define RFL_PARSING_TUPLEPARSER_HPP_

#include <cstddef>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../always_false.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/ptr_cast.hpp"
#include "Parent.hpp"
#include "TupleReader.hpp"
#include "call_destructors_on_tuple_where_necessary.hpp"
#include "schema/Type.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/tuple_to_named_tuple.hpp"
#include "schemaful/tuple_to_named_tuple_t.hpp"

namespace rfl::parsing {

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          class ProcessorsType, class TupleType>
  requires AreReaderAndWriter<R, W, TupleType>
struct TupleParser {
 public:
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
          if constexpr (sizeof...(_is) == 0) {
            static_cast<void>(_named_tuple);
            return TupleType{};
          } else {
            using Values = typename NamedTupleType::Values;
            auto* const data = internal::tuple::StorageAccess<Values>::data(
                _named_tuple.values());
            constexpr auto& pos =
                internal::tuple::StorageAccess<Values>::positions;
            return TupleType(
                std::move(internal::tuple::element_at<
                          rfl::tuple_element_t<_is, Values>>(
                    data, pos[static_cast<std::size_t>(_is)]))...);
          }
        }(std::make_integer_sequence<int, NamedTupleType::size()>());
      };
      return Parser<R, W, NamedTupleType, ProcessorsType>::read(_r, _var)
          .transform(to_tuple);

    } else {
      const auto parse = [&](const InputArrayType& _arr) -> Result<TupleType> {
        alignas(TupleType) unsigned char buf[sizeof(TupleType)]{};
        auto ptr = internal::ptr_cast<TupleType*>(&buf);
        const auto tuple_reader =
            TupleReader<R, W, TupleType, _ignore_empty_containers,
                        _all_required, ProcessorsType>(&_r, ptr);
        auto err = _r.read_array(tuple_reader, _arr);
        if (err) {
          call_destructors_on_tuple_where_necessary(tuple_reader.num_set(),
                                                    ptr);
          return error(std::move(*err));
        }
        err = tuple_reader.handle_missing_fields();
        if (err) {
          call_destructors_on_tuple_where_necessary(tuple_reader.num_set(),
                                                    ptr);
          return error(std::move(*err));
        }
        auto res = Result<TupleType>(std::move(*ptr));
        call_destructors_on_tuple_where_necessary(tuple_reader.num_set(), ptr);
        return res;
      };

      return _r.to_array(_var).and_then(parse);
    }
  }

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
      if constexpr (size > 0) {
        const auto new_parent = typename ParentType::Array{&arr};
        to_array(_w, _tup, new_parent,
                 std::make_integer_sequence<int, static_cast<int>(size)>());
      } else {
        static_cast<void>(_tup);
      }
      _w.end_array(&arr);
    }
  }

  /**
   * @brief Generates the schema for the tuple.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    constexpr auto size = rfl::tuple_size_v<TupleType>;
    std::vector<schema::Type> types;
    if constexpr (size > 0) {
      types.reserve(size);
      build_schema(_definitions, &types,
                   std::make_integer_sequence<int, static_cast<int>(size)>());
    } else {
      static_cast<void>(_definitions);
    }
    return schema::Type{schema::Type::Tuple{.types_ = std::move(types)}};
  }

 private:
  /**
   * @brief Builds the schema for the tuple.
   *
   * @tparam _is The indices of the elements.
   * @param _definitions The map of definitions to add to.
   * @param _types The vector of types to add the generated schemas to.
   * @param seq The integer sequence of indices.
   */
  template <int... _is>
  static void build_schema(std::map<std::string, schema::Type>* _definitions,
                           std::vector<schema::Type>* _types,
                           std::integer_sequence<int, _is...>) noexcept {
    (_types->push_back(
         Parser<R, W,
                std::remove_cvref_t<rfl::tuple_element_t<_is, TupleType>>,
                ProcessorsType>::to_schema(_definitions)),
     ...);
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
  static void to_array(const W& _w, const TupleType& _tup, const P& _parent,
                       std::integer_sequence<int, _is...>) {
    if constexpr (internal::tuple::is_rfl_tuple_v<TupleType>) {
      const auto* const data =
          internal::tuple::StorageAccess<TupleType>::data(_tup);
      constexpr auto& pos =
          internal::tuple::StorageAccess<TupleType>::positions;
      (Parser<R, W, std::remove_cvref_t<rfl::tuple_element_t<_is, TupleType>>,
              ProcessorsType>::
           write(_w,
                 internal::tuple::element_at<
                     rfl::tuple_element_t<_is, TupleType>>(
                     data, pos[static_cast<std::size_t>(_is)]),
                 _parent),
       ...);
    } else {
      (Parser<R, W, std::remove_cvref_t<rfl::tuple_element_t<_is, TupleType>>,
              ProcessorsType>::write(_w, rfl::get<_is>(_tup), _parent),
       ...);
    }
  }
};

}  // namespace rfl::parsing

#endif
