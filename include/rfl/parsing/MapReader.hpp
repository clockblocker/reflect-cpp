#ifndef RFL_PARSING_MAPREADER_HPP_
#define RFL_PARSING_MAPREADER_HPP_

#include <charconv>
#include <exception>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/is_validator.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "StringMapKey.hpp"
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
   * @param _errors The error collector.
   */
  MapReader(const R* _r, MapType* _map, FieldErrors<ProcessorsType>* _errors)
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
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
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
      if (variant_probe_suppress_errors()) [[unlikely]] {
        errors_->mark_suppressed_failure();
      } else {
        errors_->emplace_back(wrap_field_error(_name, std::move(res).error()));
      }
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
  static bool is_ascii_space(const char _c) noexcept {
    return _c == ' ' || _c == '\t' || _c == '\n' || _c == '\r' || _c == '\f' ||
           _c == '\v';
  }

  static std::string_view trim_numeric_key(std::string_view _sv) noexcept {
    while (!_sv.empty() && is_ascii_space(_sv.front())) {
      _sv.remove_prefix(1);
    }
    while (!_sv.empty() && is_ascii_space(_sv.back())) {
      _sv.remove_suffix(1);
    }
    if (_sv.size() >= 2 && _sv[0] == '+' && _sv[1] != '-' && _sv[1] != '+' &&
        !is_ascii_space(_sv[1])) {
      _sv.remove_prefix(1);
    }
    return _sv;
  }

  template <class T>
  Result<T> key_to_numeric(const std::string_view _name) const noexcept {
    const std::string_view sv = trim_numeric_key(_name);
    if (sv.empty()) {
      return error("Could not parse numeric map key '" + std::string(_name) +
                   "'.");
    }
    const char* begin = sv.data();
    const char* end = begin + sv.size();
    if constexpr (std::is_same_v<T, bool>) {
      unsigned long long val = 0;
      const auto [ptr, ec] = std::from_chars(begin, end, val);
      if (ec != std::errc{} || ptr != end) {
        return error("Could not parse numeric map key '" + std::string(_name) +
                     "'.");
      }
      return val != 0;
    } else if constexpr (std::is_integral_v<T>) {
      if constexpr (requires(const char* b, const char* e, T& v) {
                      std::from_chars(b, e, v);
                    }) {
        T val{};
        const auto [ptr, ec] = std::from_chars(begin, end, val);
        if (ec != std::errc{} || ptr != end) {
          return error("Could not parse numeric map key '" +
                       std::string(_name) + "'.");
        }
        return val;
      } else {
        using Wide = std::conditional_t<std::is_signed_v<T>, long long,
                                        unsigned long long>;
        Wide val{};
        const auto [ptr, ec] = std::from_chars(begin, end, val);
        if (ec != std::errc{} || ptr != end ||
            val < static_cast<Wide>(std::numeric_limits<T>::min()) ||
            val > static_cast<Wide>(std::numeric_limits<T>::max())) {
          return error("Could not parse numeric map key '" +
                       std::string(_name) + "'.");
        }
        return static_cast<T>(val);
      }
    } else if constexpr (std::is_floating_point_v<T>) {
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L && \
    !defined(__APPLE__)
      constexpr bool has_fp_from_chars =
          requires(const char* b, const char* e, T& v) {
            std::from_chars(b, e, v);
          };
#else
      constexpr bool has_fp_from_chars = false;
#endif
      if constexpr (has_fp_from_chars) {
        T val{};
        const auto [ptr, ec] = std::from_chars(begin, end, val);
        if (ec != std::errc{} || ptr != end) {
          return error("Could not parse numeric map key '" +
                       std::string(_name) + "'.");
        }
        return val;
      } else {
#if RFL_HAS_EXCEPTIONS
        try {
          const auto s = std::string(sv);
          std::size_t idx = 0;
          T val{};
          if constexpr (std::is_same_v<T, float>) {
            val = std::stof(s, &idx);
          } else if constexpr (std::is_same_v<T, long double>) {
            val = std::stold(s, &idx);
          } else {
            val = static_cast<T>(std::stod(s, &idx));
          }
          if (idx != s.size()) {
            return error("Could not parse numeric map key '" +
                         std::string(_name) + "'.");
          }
          return val;
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while parsing map key.");
        }
#else
        const auto s = std::string(sv);
        char* end_ptr = nullptr;
        T val{};
        if constexpr (std::is_same_v<T, float>) {
          val = std::strtof(s.c_str(), &end_ptr);
        } else if constexpr (std::is_same_v<T, long double>) {
          val = std::strtold(s.c_str(), &end_ptr);
        } else {
          val = static_cast<T>(std::strtod(s.c_str(), &end_ptr));
        }
        if (end_ptr != s.c_str() + s.size()) {
          return error("Could not parse numeric map key '" +
                       std::string(_name) + "'.");
        }
        return val;
#endif
      }
    } else {
      static_assert(always_false_v<T>, "Unsupported type");
    }
  }

  Result<std::pair<KeyType, ValueType>> make_key(
      const std::string_view _name, ValueType&& _val) const noexcept {
    const auto to_pair =
        [&](auto&& _key) -> Result<std::pair<KeyType, ValueType>> {
      using K = decltype(_key);
      if constexpr (internal::is_validator_v<KeyType>) {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          return KeyType::from_value(std::forward<K>(_key))
              .transform([&](KeyType&& _validated) {
                return std::make_pair(std::move(_validated), std::move(_val));
              });
#if RFL_HAS_EXCEPTIONS
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while constructing validated map key.");
        }
#endif
      } else {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          return std::make_pair(KeyType(std::forward<K>(_key)),
                                std::move(_val));
#if RFL_HAS_EXCEPTIONS
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while constructing map key.");
        }
#endif
      }
    };

    if constexpr (StringMapKey<KeyType, ProcessorsType>::enabled) {
      return StringMapKey<KeyType, ProcessorsType>::read(std::string(_name))
          .and_then(to_pair);
    } else if constexpr (std::is_integral_v<KeyType> ||
                         std::is_floating_point_v<KeyType>) {
      return key_to_numeric<KeyType>(_name).and_then(to_pair);

    } else if constexpr (internal::has_reflection_type_v<KeyType>) {
      using ReflT = typename KeyType::ReflectionType;

      if constexpr (std::is_integral_v<ReflT> ||
                    std::is_floating_point_v<ReflT>) {
        return key_to_numeric<ReflT>(_name).and_then(to_pair);
      } else {
        return to_pair(std::string(_name));
      }

    } else {
      return std::make_pair(std::string(_name), std::move(_val));
    }
  }

  Result<std::pair<KeyType, ValueType>> get_pair(
      const std::string_view& _name, const InputVarType& _var) const noexcept {
    const auto to_pair = [&](ValueType&& _val) {
      return make_key(_name, std::move(_val));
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
  FieldErrors<ProcessorsType>* errors_;
};

}  // namespace rfl::parsing

#endif
