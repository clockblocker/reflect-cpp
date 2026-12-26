#ifndef RFL_PARSING_DETAIL_MAP_KEY_FORMAT_HPP_
#define RFL_PARSING_DETAIL_MAP_KEY_FORMAT_HPP_

#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../../internal/has_reflection_method_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../StringMapKey.hpp"

namespace rfl::parsing::detail {

/// Single numeric map-key formatter shared by `MapParser::write` and
/// codec-free schema default materialization (F-02 / SIMP-68(5)).
/// Floating-point keys preserve upstream `std::to_string` wire spelling
/// inherited from `9ee4efa9` pending an explicit 1.0 wire-spelling decision
/// (SIMP-86).
template <class NumType, class Fn>
inline void with_numeric_key_view(const NumType& _num, Fn&& _fn) {
  using U = std::remove_cvref_t<NumType>;
  if constexpr (std::is_same_v<U, bool>) {
    _fn(_num ? std::string_view("1") : std::string_view("0"));
  } else if constexpr (std::is_integral_v<U>) {
    char buf[64];
    if constexpr (requires(char* b, char* e, U v) { std::to_chars(b, e, v); }) {
      const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf) - 1, _num);
      static_cast<void>(ec);
      *ptr = '\0';
      _fn(std::string_view(buf, static_cast<std::size_t>(ptr - buf)));
    } else {
      using Wide = std::conditional_t<std::is_signed_v<U>, long long,
                                      unsigned long long>;
      const auto [ptr, ec] =
          std::to_chars(buf, buf + sizeof(buf) - 1, static_cast<Wide>(_num));
      static_cast<void>(ec);
      *ptr = '\0';
      _fn(std::string_view(buf, static_cast<std::size_t>(ptr - buf)));
    }
  } else {
    const auto name = std::to_string(_num);
    _fn(std::string_view(name));
  }
}

/// Single shared map-key projection helper for `MapParser::write_map` and
/// `default_to_generic` (SIMP-86(2)), supporting both `.reflection()` methods
/// and single-member `ReflectionType` aggregates.
template <class ProcessorsType, class KeyType, class Fn>
inline void with_map_key_view(const KeyType& _k, Fn&& _fn) {
  using K = std::remove_cvref_t<KeyType>;
  if constexpr (StringMapKey<K, ProcessorsType>::enabled) {
    const auto name = StringMapKey<K, ProcessorsType>::write(_k);
    _fn(std::string_view(name));
  } else if constexpr (internal::has_reflection_type_v<K>) {
    using ReflT = std::remove_cvref_t<typename K::ReflectionType>;
    const auto emit_reflected = [&](const auto& _raw) {
      if constexpr (std::is_integral_v<ReflT> ||
                    std::is_floating_point_v<ReflT>) {
        with_numeric_key_view(static_cast<ReflT>(_raw), std::forward<Fn>(_fn));
      } else if constexpr (std::is_same_v<std::remove_cvref_t<decltype(_raw)>,
                                          std::string> ||
                           std::is_same_v<std::remove_cvref_t<decltype(_raw)>,
                                          std::string_view>) {
        _fn(std::string_view(_raw));
      } else {
        const ReflT converted(_raw);
        _fn(std::string_view(converted));
      }
    };
    if constexpr (internal::has_reflection_method_v<K>) {
      emit_reflected(_k.reflection());
    } else {
      const auto& [inner] = _k;
      emit_reflected(inner);
    }
  } else if constexpr (std::is_integral_v<K> || std::is_floating_point_v<K>) {
    with_numeric_key_view(_k, std::forward<Fn>(_fn));
  } else {
    _fn(std::string_view(_k));
  }
}

}  // namespace rfl::parsing::detail

#endif
