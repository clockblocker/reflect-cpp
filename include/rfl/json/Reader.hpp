#ifndef RFL_JSON_READER_HPP_
#define RFL_JSON_READER_HPP_

#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/base64.hpp"
#include "../internal/exceptions.hpp"
#include "../parsing/variant_probe_state.hpp"
#include "internal/JsonDom.hpp"

namespace rfl {
namespace json {

/// Reader class for deserializing JSON (JavaScript Object Notation) data via
/// the native zero-dependency JSON DOM representation (used by custom
/// `from_json_obj` constructors, custom `Parser` specializations, and exotic
/// non-direct schemas).
struct Reader {
  struct InputArray {
    explicit InputArray(const internal::JsonDomNode* _val) noexcept
        : val_(_val) {}
    const internal::JsonDomNode* val_;
  };

  struct InputObject {
    explicit InputObject(const internal::JsonDomNode* _val) noexcept
        : val_(_val) {}
    const internal::JsonDomNode* val_;
  };

  struct InputVar {
    InputVar() noexcept : val_(nullptr) {}
    explicit InputVar(const internal::JsonDomNode* _val) noexcept
        : val_(_val) {}
    const internal::JsonDomNode* val_;
  };

  using InputArrayType = InputArray;
  using InputObjectType = InputObject;
  using InputVarType = InputVar;

  /// Compile-time flag indicating whether type T has a custom constructor from
  /// JSON (`T::from_json_obj(InputVarType)`).
  template <class T>
  static constexpr bool has_custom_constructor =
      (requires(InputVarType var) { T::from_json_obj(var); });

  rfl::Result<InputVarType> get_field_from_array(
      const size_t _idx, const InputArrayType _arr) const noexcept {
    if (!_arr.val_ || !_arr.val_->is_arr() || _idx >= _arr.val_->arr_size()) {
      if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
        return error(Error());
      }
      return error("Index " + std::to_string(_idx) + " of of bounds.");
    }
    const auto* it = _arr.val_->arr_head();
    for (size_t i = 0; i < _idx; ++i) {
      it = it->next;
    }
    return InputVarType(it->val);
  }

  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType _obj) const noexcept {
    if (_obj.val_ && _obj.val_->is_obj()) {
      for (const auto* it = _obj.val_->obj_head(); it; it = it->next) {
        if (it->key_sv() == _name) {
          return InputVarType(it->val);
        }
      }
    }
    if (parsing::variant_probe_suppress_errors()) [[unlikely]] {
      return error(Error());
    }
    return error("Object contains no field named '" + _name + "'.");
  }

  bool is_empty(const InputVarType _var) const noexcept {
    return !_var.val_ || _var.val_->is_null();
  }

  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    if constexpr (requires { _array_reader.reserve(_arr.val_->arr_size()); }) {
      if (auto err = _array_reader.reserve(_arr.val_->arr_size())) {
        return err;
      }
    }
    for (const auto* it = _arr.val_->arr_head(); it; it = it->next) {
      auto err = _array_reader.read(InputVarType(it->val));
      if (err) {
        return err;
      }
    }
    return std::nullopt;
  }

  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    for (const auto* it = _obj.val_->obj_head(); it; it = it->next) {
      _object_reader.read(it->key_sv(), InputVarType(it->val));
    }
    return std::nullopt;
  }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType _var) const noexcept {
    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      if (!_var.val_ || !_var.val_->is_str()) {
        return parsing::probe_error("Could not cast to string.");
      }
      const auto sv = _var.val_->as_str();
      return std::string(sv.data(), sv.size());

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, Bytestring>()) {
      if (!_var.val_ || !_var.val_->is_str()) {
        return parsing::probe_error("Could not cast to a Base64 string.");
      }
      return rfl::internal::decode_base64(_var.val_->as_str());

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      if (!_var.val_ || !_var.val_->is_bool()) {
        return parsing::probe_error("Could not cast to boolean.");
      }
      return _var.val_->as_bool();

    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      if (!_var.val_ || !_var.val_->is_num()) {
        return parsing::probe_error("Could not cast to double.");
      }
      return static_cast<T>(_var.val_->as_num());

    } else if constexpr (std::is_unsigned<std::remove_cvref_t<T>>()) {
      if (!_var.val_ || !_var.val_->is_uint()) {
        return parsing::probe_error("Could not cast to uint.");
      }
      const auto value = _var.val_->as_uint();
      if (value > static_cast<std::uint64_t>(
                      (std::numeric_limits<std::remove_cvref_t<T>>::max)())) {
        return parsing::probe_error(
            "Integer is out of range for the target type.");
      }
      return static_cast<T>(value);

    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      using Target = std::remove_cvref_t<T>;
      if (!_var.val_) {
        return parsing::probe_error("Could not cast to int.");
      }
      if (_var.val_->is_uint()) {
        const auto value = _var.val_->as_uint();
        if (value >
            static_cast<std::uint64_t>((std::numeric_limits<Target>::max)())) {
          return parsing::probe_error(
              "Integer is out of range for the target type.");
        }
        return static_cast<Target>(value);
      }
      if (!_var.val_->is_sint()) {
        return parsing::probe_error("Could not cast to int.");
      }
      const auto value = _var.val_->as_sint();
      if (value < (std::numeric_limits<Target>::min)() ||
          value > (std::numeric_limits<Target>::max)()) {
        return parsing::probe_error(
            "Integer is out of range for the target type.");
      }
      return static_cast<Target>(value);

    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  rfl::Result<InputArrayType> to_array(const InputVarType _var) const noexcept {
    if (!_var.val_ || !_var.val_->is_arr()) {
      return parsing::probe_error("Could not cast to array!");
    }
    return InputArrayType(_var.val_);
  }

  rfl::Result<InputObjectType> to_object(
      const InputVarType _var) const noexcept {
    if (!_var.val_ || !_var.val_->is_obj()) {
      return parsing::probe_error("Could not cast to object!");
    }
    return InputObjectType(_var.val_);
  }

  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType _var) const noexcept {
    const parsing::VariantProbeSuspendGuard suspend_probe;
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      return T::from_json_obj(_var);
#if RFL_HAS_EXCEPTIONS
    } catch (std::exception& e) {
      return error(e.what());
    }
#endif
  }
};

}  // namespace json
}  // namespace rfl

#endif
