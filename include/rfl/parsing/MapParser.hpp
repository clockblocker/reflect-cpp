#ifndef RFL_PARSING_MAPPARSER_HPP_
#define RFL_PARSING_MAPPARSER_HPP_

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/fail_fast_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_basic_type.hpp"
#include "../internal/max_depth.hpp"
#include "FieldErrors.hpp"
#include "MapReader.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "detail/adaptive_reserve.hpp"
#include "detail/map_key_format.hpp"
#include "StringMapKey.hpp"
#include "SupportsTypedMapReader.hpp"
#include "SupportsTypedMapWriter.hpp"
#include "TypedMapReader.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "to_single_error_message.hpp"

namespace rfl {
namespace parsing {

template <class R, class W, class MapType, class ProcessorsType>
  requires AreReaderAndWriter<R, W, MapType>
struct MapParser {
 public:
  using InputObjectType = typename R::InputObjectType;
  using InputVarType = typename R::InputVarType;

  using KeyType = std::remove_cvref_t<typename MapType::value_type::first_type>;
  using ValueType =
      std::remove_cvref_t<typename MapType::value_type::second_type>;

  using ParentType = Parent<W>;

  /**
   * @brief Reads a map from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed map or an error.
   */
  static Result<MapType> read(const R& _r, const InputVarType& _var) {
    const auto to_map = [&](auto obj) -> Result<MapType> {
      return make_map(_r, obj);
    };
    if constexpr (schemaful::IsSchemafulReader<R>) {
      return _r.to_map(_var).and_then(to_map);
    } else {
      return _r.to_object(_var).and_then(to_map);
    }
  }

  /**
   * @brief Writes a map to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _m The map to write.
   * @param _parent The parent object.
   */
  template <class P>
  static RFL_ALWAYS_INLINE void write(const W& _w, const MapType& _m,
                                      const P& _parent) {
    if constexpr (SupportsTypedMapWriter<W>) {
      write_typed_map(_w, _m, _parent);
    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      write_map(_w, _m, _parent);
    } else {
      write_object(_w, _m, _parent);
    }
  }

 private:
  static Result<MapType> make_map(const R& _r, const auto& _obj_or_map) {
    if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
      const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
          depth_guard;
      if (depth_guard.exceeded()) {
        return error(depth_guard.make_error());
      }
      return make_map_impl(_r, _obj_or_map);
    } else {
      return make_map_impl(_r, _obj_or_map);
    }
  }

  static Result<MapType> make_map_impl(const R& _r, const auto& _obj_or_map) {
    if constexpr (!is_standard_map_container_v<MapType>) {
      if (!guard_observable_effect(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
    }
    MapType map;
    if constexpr (SupportsTypedMapReader<
                      R, std::remove_cvref_t<decltype(_obj_or_map)>>) {
      const auto reader =
          TypedMapReader<R, W, MapType, ProcessorsType>{&_r, &map};
      if (auto err = _r.read_typed_map(reader, _obj_or_map)) {
        return error(std::move(*err));
      }
      if (reader_has_syntax_error(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      return map;
    } else {
      FieldErrors<ProcessorsType> errors;
      const auto map_reader =
          MapReader<R, W, MapType, ProcessorsType>(&_r, &map, &errors);
      if constexpr (schemaful::IsSchemafulReader<R>) {
        auto err = _r.read_map(map_reader, _obj_or_map);
        if (err) {
          return error(std::move(*err));
        }
      } else {
        auto err = _r.read_object(map_reader, _obj_or_map);
        if (err) {
          return error(std::move(*err));
        }
      }
      if (reader_has_syntax_error(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      if constexpr (internal::fail_fast_v<ProcessorsType>) {
        if (auto err = std::move(errors).error()) {
          return error(std::move(*err));
        }
      } else {
        if (errors.size() != 0) {
          return error(to_single_error(std::move(errors)));
        }
      }
      return map;
    }
  }

  template <class NumType, class Fn>
  static void with_numeric_key_view(const NumType& _num, Fn&& _fn) {
    detail::with_numeric_key_view(_num, std::forward<Fn>(_fn));
  }

  template <class P>
  static void write_typed_map(const W& _w, const MapType& _m,
                              const P& _parent) {
    const auto write_entries = [&](auto* map) {
      for (const auto& [key, value] : _m) {
        auto entry = _w.map_entry(map);
        const auto parent = typename ParentType::template MapEntry<
            typename W::OutputMapEntryType>{&entry};
        if constexpr (StringMapKey<KeyType, ProcessorsType>::enabled) {
          const auto name = StringMapKey<KeyType, ProcessorsType>::write(key);
          Parser<R, W, std::string, ProcessorsType>::write(_w, name, parent);
        } else {
          Parser<R, W, KeyType, ProcessorsType>::write(_w, key, parent);
        }
        Parser<R, W, ValueType, ProcessorsType>::write(_w, value, parent);
      }
    };
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      auto map = ParentType::add_map(_w, _m.size(), _parent);
      write_entries(&map);
      _w.end_map(&map);
    } else {
      auto map = ParentType::add_object(_w, _m.size(), _parent);
      write_entries(&map);
      _w.end_object(&map);
    }
  }

  template <class P>
  static void write_map(const W& _w, const MapType& _m, const P& _parent) {
    auto m = ParentType::add_map(_w, _m.size(), _parent);

    using ParentMapType =
        typename ParentType::template Map<typename W::OutputMapType>;

    for (const auto& [k, v] : _m) {
      detail::with_map_key_view<ProcessorsType>(
          k, [&](const std::string_view name) {
            const auto new_parent = ParentMapType{name, &m};
            Parser<R, W, std::remove_cvref_t<ValueType>, ProcessorsType>::write(
                _w, v, new_parent);
          });
    }
    _w.end_map(&m);
  }

  template <class U>
  static consteval bool is_custom_value_writer() noexcept {
    using ValParser = Parser<R, W, U, ProcessorsType>;
    if constexpr (requires { typename ValParser::DefaultDispatch; }) {
      return !std::is_same_v<typename ValParser::DefaultDispatch, ValParser>;
    } else {
      return true;
    }
  }

  static RFL_ALWAYS_INLINE void write_object_value(
      const W& _w, const ValueType& _v,
      const typename ParentType::Object& _parent) {
    if constexpr (internal::is_basic_type_v<ValueType> &&
                  !internal::has_write_reflector<ValueType> &&
                  !is_custom_value_writer<ValueType>()) {
      ParentType::add_value(_w, _v, _parent);
    } else {
      Parser<R, W, ValueType, ProcessorsType>::write(_w, _v, _parent);
    }
  }

  template <class P>
  static RFL_ALWAYS_INLINE void write_object(const W& _w, const MapType& _m,
                                             const P& _parent) {
    const std::size_t total = _m.size();
    if (total == 0U) {
      ParentType::add_empty_object(_w, _parent);
      return;
    }
    write_object_nonempty(_w, _m, total, _parent);
  }

  template <class P>
  static void write_object_nonempty(const W& _w, const MapType& _m,
                                    const std::size_t total,
                                    const P& _parent) {
    auto obj = ParentType::add_object(_w, total, _parent);
    if constexpr (detail::HasReserveHint<W>) {
      if (total >= detail::AdaptiveReserveSampler::kMinTotal) {
        detail::AdaptiveReserveSampler sampler(total, _w.current_size());
        for (const auto& [k, v] : _m) {
          detail::with_map_key_view<ProcessorsType>(
              k, [&](const std::string_view name) {
                const auto new_parent = typename ParentType::Object{name, &obj};
                write_object_value(_w, v, new_parent);
              });
          sampler.after_element(_w);
        }
      } else {
        for (const auto& [k, v] : _m) {
          detail::with_map_key_view<ProcessorsType>(
              k, [&](const std::string_view name) {
                const auto new_parent = typename ParentType::Object{name, &obj};
                write_object_value(_w, v, new_parent);
              });
        }
      }
    } else {
      for (const auto& [k, v] : _m) {
        detail::with_map_key_view<ProcessorsType>(
            k, [&](const std::string_view name) {
              const auto new_parent = typename ParentType::Object{name, &obj};
              write_object_value(_w, v, new_parent);
            });
      }
    }
    _w.end_object(&obj);
  }
};

}  // namespace parsing
}  // namespace rfl

#endif
