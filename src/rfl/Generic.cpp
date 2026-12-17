/*

MIT License

Copyright (c) 2023-2024 Code17 GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "rfl/Generic.hpp"
#include "rfl/internal/exceptions.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "rfl/internal/cold.hpp"

namespace rfl {

namespace {

thread_local int g_generic_destroy_depth = 0;

RFL_COLD void drain_generic_iterative(Generic& _root) noexcept {
  auto is_nonempty_container = [](const Generic& _g) noexcept {
    if (const auto* obj = std::get_if<Generic::Object>(&_g.get())) {
      return !obj->empty();
    }
    if (const auto* arr = std::get_if<Generic::Array>(&_g.get())) {
      return !arr->empty();
    }
    return false;
  };
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    std::vector<Generic> worklist;
    auto drain_children = [&](Generic& _node) {
      if (auto* obj = std::get_if<Generic::Object>(&_node.get())) {
        for (auto& kv : *obj) {
          if (is_nonempty_container(kv.second)) {
            worklist.push_back(std::move(kv.second));
            kv.second.get().emplace<std::nullopt_t>(std::nullopt);
          }
        }
        obj->clear();
      } else if (auto* arr = std::get_if<Generic::Array>(&_node.get())) {
        for (auto& elem : *arr) {
          if (is_nonempty_container(elem)) {
            worklist.push_back(std::move(elem));
            elem.get().emplace<std::nullopt_t>(std::nullopt);
          }
        }
        arr->clear();
      }
    };
    drain_children(_root);
    while (!worklist.empty()) {
      Generic cur = std::move(worklist.back());
      worklist.pop_back();
      drain_children(cur);
    }
#if RFL_HAS_EXCEPTIONS
  } catch (...) {
  }
#endif
}

}  // namespace

Generic::Generic() noexcept : value_(std::nullopt) {}

Generic::Generic(Generic&& _other) noexcept = default;

Generic::Generic(const Generic& _other) = default;

Generic::Generic(const VariantType& _value) : value_(_value) {}

Generic::Generic(VariantType&& _value) noexcept : value_(std::move(_value)) {}

Generic::Generic(const ReflectionType& _r) : value_(from_reflection_type(_r)) {}

Generic::Generic(ReflectionType&& _r) noexcept
    : value_(from_reflection_type(std::move(_r))) {}

Generic::~Generic() {
  if (const auto* obj = std::get_if<Object>(&value_)) {
    if (obj->empty()) return;
  } else if (const auto* arr = std::get_if<Array>(&value_)) {
    if (arr->empty()) return;
  } else {
    return;
  }
  struct DepthGuard {
    int& d;
    explicit DepthGuard(int& _d) noexcept : d(_d) { ++d; }
    ~DepthGuard() noexcept { --d; }
  };
  const DepthGuard guard(g_generic_destroy_depth);
  if (guard.d >= 64) [[unlikely]] {
    drain_generic_iterative(*this);
  }
  value_.emplace<std::nullopt_t>(std::nullopt);
}

Generic::VariantType Generic::from_reflection_type(
    const ReflectionType& _r) noexcept {
  if (!_r) {
    return std::nullopt;
  } else {
    return std::visit([](const auto& _v) -> VariantType { return _v; }, *_r);
  }
}

Generic::VariantType Generic::from_reflection_type(
    ReflectionType&& _r) noexcept {
  if (!_r) {
    return std::nullopt;
  } else {
    return std::visit(
        [](auto&& _v) noexcept -> VariantType {
          using T = std::remove_cvref_t<decltype(_v)>;
          return VariantType(std::in_place_type<T>, std::move(_v));
        },
        std::move(*_r));
  }
}

bool Generic::is_null() const noexcept {
  return std::get_if<std::nullopt_t>(&value_) && true;
}

bool Generic::is_same(const Generic& _lhs, const Generic& _rhs) {
  if (_lhs.value_.index() != _rhs.value_.index()) {
    return false;
  }
  return std::visit(
      [&](const auto& _val) -> bool {
        using T = std::remove_cvref_t<decltype(_val)>;
        if constexpr (std::is_same_v<T, std::nullopt_t>) {
          // Both alternatives are null, which we consider equal.
          return true;
        } else {
          // The indices are equal, so _rhs holds the same alternative.
          return _val == std::get<T>(_rhs.value_);
        }
      },
      _lhs.value_);
}

Generic& Generic::operator=(const VariantType& _value) {
  value_ = _value;
  return *this;
}

Generic& Generic::operator=(VariantType&& _value) noexcept {
  value_ = std::move(_value);
  return *this;
}

Generic& Generic::operator=(const ReflectionType& _value) {
  value_ = from_reflection_type(_value);
  return *this;
}

Generic& Generic::operator=(ReflectionType&& _value) noexcept {
  value_ = from_reflection_type(std::move(_value));
  return *this;
}

Generic& Generic::operator=(const Generic& _other) = default;

Generic& Generic::operator=(Generic&& _other) = default;

Generic::ReflectionType Generic::reflection() const noexcept {
  return std::visit([](const auto& _v) -> ReflectionType { return _v; },
                    value_);
}

Result<double> Generic::to_double() const noexcept {
  if (auto* ptr = std::get_if<double>(&value_)) return *ptr;
  if (auto* ptr = std::get_if<int64_t>(&value_)) {
    auto _d = static_cast<double>(*ptr);
    if (static_cast<int64_t>(_d) == *ptr) {
      return _d;
    }
    return error(
        "rfl::Generic: Could not cast the underlying value to a double "
        "without loss of precision.");
  }
  return error(
      "rfl::Generic: Could not cast the underlying value to a double.");
}

Result<int> Generic::to_int() const noexcept {
  if (auto* ptr = std::get_if<int64_t>(&value_)) {
    if (*ptr < static_cast<int64_t>(std::numeric_limits<int>::min()) ||
        *ptr > static_cast<int64_t>(std::numeric_limits<int>::max())) {
      return error("rfl::Generic: int64_t value out of range for int.");
    }
    return static_cast<int>(*ptr);
  }
  return error(
      "rfl::Generic: Could not cast the underlying value to an integer.");
}

Result<int64_t> Generic::to_int64() const noexcept {
  if (auto* ptr = std::get_if<int64_t>(&value_)) return *ptr;
  return error(
      "rfl::Generic: Could not cast the underlying value to an int64.");
}

Result<Generic::Object> Generic::to_object() const noexcept {
  if (auto* ptr = std::get_if<Object>(&value_)) return *ptr;
  return error(
      "rfl::Generic: Could not cast the underlying value to an "
      "rfl::Generic::Object.");
}

Result<std::nullopt_t> Generic::to_null() const noexcept {
  if (auto* ptr = std::get_if<std::nullopt_t>(&value_)) return *ptr;
  return error(
      "rfl::Generic: Could not cast the underlying value to "
      "rfl::Generic::Null.");
}

/// Casts the underlying value to a string or returns an rfl::Error, if the
/// underlying value is not a string.
Result<std::string> Generic::to_string() const noexcept {
  if (auto* ptr = std::get_if<std::string>(&value_)) return *ptr;
  return error(
      "rfl::Generic: Could not cast the underlying value to a "
      "string.");
}

}  // namespace rfl
