#ifndef TEST_JSON_DOM_HPP_
#define TEST_JSON_DOM_HPP_

#include <rfl/json.hpp>
#include <string_view>

// Compare against the tree reader even when read<T> would take the direct path.
// The same suite runs before and after the switch from yyjson to the native
// DOM.
namespace test_json_dom {

template <class T, class... Ps>
auto read_via_dom(const std::string_view _json) {
#ifdef RFL_JSON_FLAGS_HPP_
  return rfl::json::internal::read_dom_fallback<T, Ps...>(_json, 0);
#else
  return rfl::json::internal::read_yyjson_fallback<T, Ps...>(_json, 0);
#endif
}

#ifdef RFL_JSON_FLAGS_HPP_
inline constexpr auto comments_and_trailing_commas =
    rfl::json::allow_comments | rfl::json::allow_trailing_commas;
#else
inline constexpr auto comments_and_trailing_commas =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
#endif

}  // namespace test_json_dom

#endif
