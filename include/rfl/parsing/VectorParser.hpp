#ifndef RFL_PARSING_VECTORPARSER_HPP_
#define RFL_PARSING_VECTORPARSER_HPP_

#include <cstddef>
#include <iterator>
#include <map>
#include <string>
#include <type_traits>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../Vectorstring.hpp"
#include "../always_false.hpp"
#include "../internal/max_depth.hpp"
#include "MapParser.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "VectorReader.hpp"
#include "detail/adaptive_reserve.hpp"
#include "detail/treat_as_map.hpp"
#include "is_forward_list.hpp"

namespace rfl {
namespace parsing {

namespace schema {
struct Type;
}  // namespace schema

/// This can be used for data structures that would be expressed as array in
/// serialized format (std::vector, std::set, std::deque, ...),
/// but also includes map-like types, when the key is not of type
/// std::string.
template <class R, class W, class VecType, class ProcessorsType>
  requires AreReaderAndWriter<R, W, VecType>
struct VectorParser {
 public:
  using DefaultDispatch = Parser<R, W, VecType, ProcessorsType>;
  struct DefaultToSchemaTag {};
  using DefaultSchemaTarget = VecType;
  static DefaultToSchemaTag to_schema(DefaultToSchemaTag);
  using InputArrayType = typename R::InputArrayType;
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using T = typename VecType::value_type;

  static_assert(!std::is_same_v<std::remove_cvref_t<VecType>, Bytestring>,
                "Cannot be a bytestring.");
  static_assert(!std::is_same_v<std::remove_cvref_t<VecType>, Vectorstring>,
                "Cannot be a vectorstring.");

  /**
   * @brief Reads a vector-like type from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed type or an error.
   */
  static Result<VecType> read(const R& _r, const InputVarType& _var) {
    if constexpr (treat_as_map()) {
      return MapParser<R, W, VecType, ProcessorsType>::read(_r, _var);
    } else if constexpr (is_forward_list<VecType>()) {
      const auto to_forward_list = [](auto&& vec) -> std::forward_list<T> {
        std::forward_list<T> list;
        for (auto it = vec.rbegin(); it != vec.rend(); ++it) {
          list.emplace_front(std::move(*it));
        }
        return list;
      };
      return Parser<R, W, std::vector<T>, ProcessorsType>::read(_r, _var)
          .transform(to_forward_list);
    } else {
      const auto parse = [&](const InputArrayType& _arr) -> Result<VecType> {
        if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
          const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
              depth_guard;
          if (depth_guard.exceeded()) {
            return error(depth_guard.make_error());
          }
          VecType vec;
          auto vector_reader =
              VectorReader<R, W, VecType, ProcessorsType>(&_r, &vec);
          auto err = _r.read_array(vector_reader, _arr);
          if (err) {
            return error(std::move(*err));
          }
          return vec;
        } else {
          VecType vec;
          auto vector_reader =
              VectorReader<R, W, VecType, ProcessorsType>(&_r, &vec);
          auto err = _r.read_array(vector_reader, _arr);
          if (err) {
            return error(std::move(*err));
          }
          return vec;
        }
      };
      return _r.to_array(_var).and_then(parse);
    }
  }

  /**
   * @brief Writes a vector-like type to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _vec The vector-like type to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const VecType& _vec, const P& _parent) {
    if constexpr (treat_as_map()) {
      MapParser<R, W, VecType, ProcessorsType>::write(_w, _vec, _parent);
    } else {
      const std::size_t total = [&]() -> std::size_t {
        if constexpr (requires { static_cast<std::size_t>(_vec.size()); }) {
          return static_cast<std::size_t>(_vec.size());
        } else {
          return static_cast<std::size_t>(
              std::distance(_vec.begin(), _vec.end()));
        }
      }();
      auto arr = ParentType::add_array(_w, total, _parent);
      const auto new_parent = typename ParentType::Array{&arr};
      if constexpr (detail::HasReserveHint<W>) {
        detail::AdaptiveReserveSampler sampler(total, _w.current_size());
        for (const auto& v : _vec) {
          Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(
              _w, v, new_parent);
          sampler.after_element(_w);
        }
      } else {
        for (const auto& v : _vec) {
          Parser<R, W, std::remove_cvref_t<T>, ProcessorsType>::write(
              _w, v, new_parent);
        }
      }
      _w.end_array(&arr);
    }
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` (SIMP-80 / CP43-3).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);

 private:
  static constexpr bool treat_as_map() {
    return detail::treat_as_map<VecType, ProcessorsType>();
  }
};

}  // namespace parsing
}  // namespace rfl

#endif
