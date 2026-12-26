#ifndef RFL_INTERNAL_JSONCONS_READER_HPP_
#define RFL_INTERNAL_JSONCONS_READER_HPP_

#include <cstddef>
#include <cstdint>
#include <exception>
// Silence a -Wmaybe-uninitialized false positive in jsoncons
// (utility/bigint.hpp).
#ifdef __GNUC__
#ifndef __clang__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif
#include <jsoncons/json.hpp>
#ifdef __GNUC__
#ifndef __clang__
#pragma GCC diagnostic pop
#endif
#endif
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../Vectorstring.hpp"
#include "../always_false.hpp"
#include "is_bitset.hpp"
#include "ptr_cast.hpp"

namespace rfl::internal {

/// Shared `jsoncons::json`-backed Reader implementation used by both
/// `rfl::cbor::Reader` and `rfl::ubjson::Reader`.
///
/// Binary byte strings read directly from `jsoncons::json::as_byte_string_view()`
/// (avoiding an intermediate `std::vector<std::uint8_t>` allocation + copy).
template <class InputArray, class InputObject, class InputVar,
          bool SupportBitset, bool AllowArrayFallbackForBytes,
          bool UseDoubleFloatErrorMsg>
class JsonconsReaderBase {
 public:
  using InputArrayType = InputArray;
  using InputObjectType = InputObject;
  using InputVarType = InputVar;

  rfl::Result<InputVarType> get_field_from_array(
      const std::size_t _idx, const InputArrayType& _arr) const noexcept {
    if (_idx >= _arr.val_->size()) {
      return error("Index out of range.");
    }
    return InputVarType{&_arr.val_->at(_idx)};
  }

  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType& _obj) const noexcept {
    if (!_obj.val_->is_object()) {
      return error("Field name '" + _name + "' not found.");
    }
    const auto it = _obj.val_->find(_name);
    if (it != _obj.val_->object_range().end()) {
      return InputVarType{&it->value()};
    }
    return error("Field name '" + _name + "' not found.");
  }

  bool is_empty(const InputVarType& _var) const noexcept {
    return _var.val_->is_null();
  }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    using BareT = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<BareT, std::string>) {
      if (!_var.val_->is_string()) {
        return error("Could not cast to string.");
      }
      return _var.val_->template as<std::string>();

    } else if constexpr (SupportBitset && is_bitset_v<T>) {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
      try {
        return _var.val_->template as<T>();
      } catch (const std::exception& e) {
        return error(e.what());
      }
#else
      return _var.val_->template as<T>();
#endif

    } else if constexpr (std::is_same_v<BareT, rfl::Bytestring> ||
                         std::is_same_v<BareT, rfl::Vectorstring>) {
      using VectorType = BareT;
      using ValueType = typename VectorType::value_type;
      if (_var.val_->is_byte_string()) {
        const auto bsv = _var.val_->as_byte_string_view();
        if (bsv.size() == 0U) {
          return VectorType{};
        }
        const auto data = ptr_cast<const ValueType*>(bsv.data());
        return VectorType(data, data + bsv.size());
      }
      if constexpr (AllowArrayFallbackForBytes) {
        if (_var.val_->template is<std::vector<std::uint8_t>>()) {
          const auto vec = _var.val_->template as<std::vector<std::uint8_t>>();
          if (vec.empty()) {
            return VectorType{};
          }
          const auto data = ptr_cast<const ValueType*>(vec.data());
          return VectorType(data, data + vec.size());
        }
      }
      if constexpr (std::is_same_v<BareT, rfl::Bytestring>) {
        return error("Could not cast to bytestring.");
      } else {
        return error("Could not cast to vectorstring.");
      }

    } else if constexpr (std::is_same_v<BareT, bool>) {
      if (!_var.val_->is_bool()) {
        return error("Could not cast to boolean.");
      }
      return _var.val_->template as<bool>();

    } else if constexpr (std::is_floating_point_v<BareT>) {
      if (_var.val_->is_double()) {
        return static_cast<T>(_var.val_->template as<double>());
      }
      if constexpr (UseDoubleFloatErrorMsg) {
        return error("Could not cast to double.");
      } else {
        return error("Could not cast to floating point value.");
      }

    } else if constexpr (std::is_integral_v<BareT>) {
      if (_var.val_->is_int64()) {
        return static_cast<T>(_var.val_->template as<std::int64_t>());
      }
      if (_var.val_->is_uint64()) {
        return static_cast<T>(_var.val_->template as<std::uint64_t>());
      }
      return error("Could not cast to integer.");

    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  rfl::Result<InputArrayType> to_array(
      const InputVarType& _var) const noexcept {
    if (!_var.val_->is_array()) {
      return error("Could not cast to an array.");
    }
    return InputArrayType{_var.val_};
  }

  rfl::Result<InputObjectType> to_object(
      const InputVarType& _var) const noexcept {
    if (!_var.val_->is_object()) {
      return error("Could not cast to an object.");
    }
    return InputObjectType{_var.val_};
  }

  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    if constexpr (requires { _array_reader.reserve(_arr.val_->size()); }) {
      if (auto err = _array_reader.reserve(_arr.val_->size())) {
        return err;
      }
    }
    for (auto& val : _arr.val_->array_range()) {
      auto err = _array_reader.read(InputVarType{&val});
      if (err) {
        return err;
      }
    }
    return std::nullopt;
  }

  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const noexcept {
    for (auto& kv : _obj.val_->object_range()) {
      if constexpr (requires { _object_reader.stopped(); }) {
        if (_object_reader.stopped()) {
          break;
        }
      }
      _object_reader.read(kv.key(), InputVarType{&kv.value()});
    }
    return std::nullopt;
  }
};

}  // namespace rfl::internal

#endif
