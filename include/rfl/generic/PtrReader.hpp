#ifndef RFL_GENERIC_PTR_READER_HPP_
#define RFL_GENERIC_PTR_READER_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "../Generic.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../parsing/variant_probe_state.hpp"
#include "Reader.hpp"

namespace rfl::internal::generic {

/// Internal zero-copy pointer-based Reader for rfl::Generic used by
/// rfl::generic::read / rfl::from_generic so deep trees are traversed in O(N)
/// without breaking public rfl::generic::Reader::InputVarType (by-value
/// Generic) or external Parser<rfl::generic::Reader, ...> specializations.
struct PtrReader {
  using rfl_generic_ptr_reader_tag_ = void;
  using FallbackReaderType = rfl::generic::Reader;

  using InputArrayType = const Generic::Array*;
  using InputObjectType = const Generic::Object*;
  using InputVarType = const Generic*;

  template <class T>
  static constexpr bool has_custom_constructor = false;

  rfl::Result<InputVarType> get_field_from_array(
      const std::size_t _idx, const InputArrayType _arr) const noexcept {
    if (!_arr || _idx >= _arr->size()) {
      if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
        return error(Error());
      }
      return error("Index " + std::to_string(_idx) + " of of bounds.");
    }
    return &(*_arr)[_idx];
  }

  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType _obj) const noexcept {
    if (!_obj) {
      if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
        return error(Error());
      }
      return error("Key named '" + _name + "' not found.");
    }
    if (const auto* found = _obj->find_ptr(std::string_view(_name))) {
      return found;
    }
    if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
      return error(Error());
    }
    return error("Key named '" + _name + "' not found.");
  }

  bool is_empty(const InputVarType _var) const noexcept {
    return !_var || _var->is_null();
  }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType _var) const noexcept {
    if (!_var) {
      return parsing::probe_error("Could not cast null Generic to basic type.");
    }
    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      if (const auto* s = std::get_if<std::string>(&_var->variant())) {
        return *s;
      }
      if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
        return error(Error());
      }
      return _var->to_string();
    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      if (const auto* b = std::get_if<bool>(&_var->variant())) {
        return *b;
      }
      if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
        return error(Error());
      }
      return _var->to_bool();
    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      if (const auto* d = std::get_if<double>(&_var->variant())) {
        return static_cast<T>(*d);
      }
      if (const auto* i = std::get_if<std::int64_t>(&_var->variant())) {
        return static_cast<T>(*i);
      }
      if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
        return error(Error());
      }
      return _var->to_double().transform(
          [](const auto& _v) { return static_cast<T>(_v); });
    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      if (const auto* i = std::get_if<std::int64_t>(&_var->variant())) {
        if constexpr (sizeof(T) > sizeof(int)) {
          return static_cast<T>(*i);
        } else {
          return static_cast<T>(static_cast<int>(*i));
        }
      }
      if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
        return error(Error());
      }
      if constexpr (sizeof(T) > sizeof(int)) {
        return _var->to_int64().transform(
            [](const auto& _v) { return static_cast<T>(_v); });
      } else {
        return _var->to_int().transform(
            [](const auto& _v) { return static_cast<T>(_v); });
      }
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType _arr) const noexcept {
    if (!_arr) {
      return Error("Could not read null Generic::Array.");
    }
    if constexpr (requires { _array_reader.reserve(_arr->size()); }) {
      if (auto err = _array_reader.reserve(_arr->size())) {
        return err;
      }
    }
    for (const auto& v : *_arr) {
      auto err = _array_reader.read(&v);
      if (err) {
        return err;
      }
    }
    return std::nullopt;
  }

  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType _obj) const noexcept {
    if (!_obj) {
      return Error("Could not read null Generic::Object.");
    }
    for (const auto& [k, v] : *_obj) {
      _object_reader.read(std::string_view(k), &v);
    }
    return std::nullopt;
  }

  rfl::Result<InputArrayType> to_array(const InputVarType _var) const noexcept {
    if (!_var) {
      return parsing::probe_error(
          "rfl::Generic: Could not cast the underlying value to an "
          "rfl::Generic::Array.");
    }
    if (const auto* ptr = std::get_if<Generic::Array>(&_var->variant())) {
      return ptr;
    }
    return parsing::probe_error(
        "rfl::Generic: Could not cast the underlying value to an "
        "rfl::Generic::Array.");
  }

  rfl::Result<InputObjectType> to_object(
      const InputVarType _var) const noexcept {
    if (!_var) {
      return parsing::probe_error(
          "rfl::Generic: Could not cast the underlying value to an "
          "rfl::Generic::Object.");
    }
    if (const auto* ptr = std::get_if<Generic::Object>(&_var->variant())) {
      return ptr;
    }
    return parsing::probe_error(
        "rfl::Generic: Could not cast the underlying value to an "
        "rfl::Generic::Object.");
  }

  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType) const noexcept {
    return error("Not supported.");
  }
};

}  // namespace rfl::internal::generic

#endif
