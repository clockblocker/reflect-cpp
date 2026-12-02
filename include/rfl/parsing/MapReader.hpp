#ifndef RFL_PARSING_MAPREADER_HPP_
#define RFL_PARSING_MAPREADER_HPP_

#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/is_validator.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "Parser_base.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

template <class R, class W, class MapType, class ProcessorsType>
class MapReader {
 private:
  using InputVarType = typename R::InputVarType;
  using KeyType = std::remove_cvref_t<typename MapType::value_type::first_type>;
  using ValueType =
      std::remove_cvref_t<typename MapType::value_type::second_type>;

 public:
  static constexpr bool no_duplicate_keys =
      internal::no_duplicate_keys_v<ProcessorsType>;
  static_assert(!no_duplicate_keys ||
                    internal::reader_supports_no_duplicate_keys_v<R>,
                "rfl::NoDuplicateKeys is not supported by this reader.");

  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _map The map to write to.
   * @param _errors The vector to collect errors in.
   */
  MapReader(const R* _r, MapType* _map, std::vector<Error>* _errors)
      : r_(_r), map_(_map), errors_(_errors) {}

  ~MapReader() = default;

  /**
   * @brief Reads a single field into the map.
   *
   * @param _name The name of the field.
   * @param _var The input variable to read from.
   */
  void read(const std::string_view& _name,
            const InputVarType& _var) const noexcept {
    auto res = get_pair(_name, _var);
    if (res) {
      if constexpr (requires(MapType& _map,
                             std::pair<KeyType, ValueType>&& _pair) {
                      typename MapType::key_compare;
                      _map.emplace_hint(_map.end(), std::move(_pair));
                    }) {
        map_->emplace_hint(map_->end(), std::move(*res));
      } else {
        map_->emplace(std::move(*res));
      }
    } else {
      errors_->emplace_back(wrap_field_error(_name, std::move(res).error()));
    }
  }

  /**
   * @brief Records a field-level error reported directly by the reader (for
   * example, a duplicate key).
   */
  void add_error(Error&& _err) const {
    errors_->emplace_back(std::move(_err));
  }

 private:
  template <class T>
  Result<T> key_to_numeric(auto& _pair) const noexcept {
    try {
      if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
        return static_cast<T>(std::stoll(_pair.first));
      } else if constexpr (std::is_integral_v<T> && std::is_unsigned_v<T>) {
        return static_cast<T>(std::stoull(_pair.first));
      } else if constexpr (std::is_floating_point_v<T>) {
        return static_cast<T>(std::stod(_pair.first));
      } else {
        static_assert(always_false_v<T>, "Unsupported type");
      }
    } catch (const std::exception& e) {
      return error(e.what(), ErrorKind::invalid_value);
    } catch (...) {
      return error("Unknown exception while parsing map key.",
                   ErrorKind::invalid_value);
    }
  }

  Result<std::pair<KeyType, ValueType>> make_key(auto&& _pair) const noexcept {
    static_assert(std::is_rvalue_reference_v<decltype(_pair)>,
                  "Expected an rvalue");
    const auto to_pair =
        [&](auto&& _key) -> Result<std::pair<KeyType, ValueType>> {
      using K = decltype(_key);
      if constexpr (internal::is_validator_v<KeyType>) {
        try {
          return KeyType::from_value(std::forward<K>(_key))
              .transform([&](KeyType&& _validated) {
                return std::make_pair(std::move(_validated),
                                      std::move(_pair.second));
              });
        } catch (const std::exception& e) {
          return error(e.what(), ErrorKind::invalid_value);
        } catch (...) {
          return error("Unknown exception while constructing validated map key.",
                       ErrorKind::invalid_value);
        }
      } else {
        try {
          return std::make_pair(KeyType(std::forward<K>(_key)),
                                std::move(_pair.second));
        } catch (const std::exception& e) {
          return error(e.what(), ErrorKind::invalid_value);
        } catch (...) {
          return error("Unknown exception while constructing map key.",
                       ErrorKind::invalid_value);
        }
      }
    };

    if constexpr (std::is_integral_v<KeyType> ||
                  std::is_floating_point_v<KeyType>) {
      return key_to_numeric<KeyType>(_pair).and_then(to_pair);

    } else if constexpr (internal::has_reflection_type_v<KeyType>) {
      using ReflT = typename KeyType::ReflectionType;

      if constexpr (std::is_integral_v<ReflT> ||
                    std::is_floating_point_v<ReflT>) {
        return key_to_numeric<ReflT>(_pair).and_then(to_pair);
      } else {
        return to_pair(std::move(_pair.first));
      }

    } else {
      return std::move(_pair);
    }
  }

  Result<std::pair<KeyType, ValueType>> get_pair(
      const std::string_view& _name, const InputVarType& _var) const noexcept {
    const auto to_pair = [&](ValueType&& _val) {
      auto pair = std::make_pair(std::string(_name), std::move(_val));
      return make_key(std::move(pair));
    };
    return Parser<R, W, std::remove_cvref_t<ValueType>, ProcessorsType>::read(
               *r_, _var)
        .and_then(to_pair);
  }

 private:
  /// The underlying reader.
  const R* r_;

  /// The underlying map.
  MapType* map_;

  /// Collects any errors we may have come across.
  std::vector<Error>* errors_;
};

}  // namespace rfl::parsing

#endif
