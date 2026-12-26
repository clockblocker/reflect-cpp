#ifndef RFL_YAML_READER_HPP_
#define RFL_YAML_READER_HPP_

#include <yaml-cpp/yaml.h>

#include <array>
#include <cstdint>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "../Result.hpp"
#include "../always_false.hpp"
#include "../common.hpp"
#include "../parsing/to_single_error_message.hpp"
#include "../parsing/wrap_error.hpp"

namespace rfl {
namespace yaml {

struct Reader {
  struct YAMLInputArray {
    /// @brief Constructs a YAMLInputArray from a YAML::Node.
    /// @param _node The YAML node representing a sequence.
    YAMLInputArray(const YAML::Node& _node) : node_(_node) {}
    YAML::Node node_;
  };

  struct YAMLInputObject {
    /// @brief Constructs a YAMLInputObject from a YAML::Node.
    /// @param _node The YAML node representing a mapping.
    YAMLInputObject(const YAML::Node& _node) : node_(_node) {}
    YAML::Node node_;
  };

  struct YAMLInputVar {
    /// @brief Constructs a YAMLInputVar from a YAML::Node.
    /// @param _node The YAML node representing a generic value.
    YAMLInputVar(const YAML::Node& _node) : node_(_node) {}
    YAML::Node node_;
  };

  using InputArrayType = YAMLInputArray;
  using InputObjectType = YAMLInputObject;
  using InputVarType = YAMLInputVar;

  static constexpr bool supports_no_duplicate_keys = true;

  /// @brief Compile-time check for custom constructor from YAML object.
  /// @tparam T The type to check.
  template <class T>
  static constexpr bool has_custom_constructor =
      (requires(InputVarType var) { T::from_yaml_obj(var); });

  /// @brief Constructs a Reader from a YAML string view.
  /// @param _yaml_str The YAML document as a string view.
  Reader(const std::string_view& _yaml_str) noexcept : yaml_str_(_yaml_str) {}

  /// @brief Retrieves an element from a YAML sequence by index.
  /// @param _idx The index of the element in the array.
  /// @param _arr The YAMLInputArray representing the sequence.
  /// @return Result containing the InputVarType or an error if out of bounds.
  rfl::Result<InputVarType> get_field_from_array(
      const size_t _idx, const InputArrayType& _arr) const noexcept {
    if (_idx >= _arr.node_.size()) {
      return error("Index " + std::to_string(_idx) + " of of bounds.");
    }
    return InputVarType(_arr.node_[_idx]);
  }

  /// @brief Retrieves a field from a YAML mapping by name.
  /// @param _name The name of the field.
  /// @param _obj The YAMLInputObject representing the mapping.
  /// @return Result containing the InputVarType or an error if the field does
  /// not exist.
  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType& _obj) const noexcept {
    auto var = InputVarType(_obj.node_[_name]);
    if (!var.node_) {
      return error("Object contains no field named '" + _name + "'.");
    }
    return var;
  }

  /// @brief Checks if a YAMLInputVar is empty or null.
  /// @param _var The variable to check.
  /// @return True if the node is empty or null, false otherwise.
  bool is_empty(const InputVarType& _var) const noexcept {
    return !_var.node_ || _var.node_.IsNull();
  }

  /// @brief Returns a TokMask-compatible bitmask describing which untagged
  /// variant alternatives could possibly match this YAML node.
  ///
  /// Bit layout matches `rfl::parsing::detail::TokMask`:
  ///   kNull=1<<0, kBool=1<<1, kInt=1<<2, kFloat=1<<3,
  ///   kString=1<<4, kArray=1<<5, kObject=1<<6, kAny=0x7F.
  ///
  /// Plain YAML scalars are untyped at the YAML::Node level (any scalar could
  /// decode as bool, int, float, or string under YAML 1.1/1.2 rules), and
  /// YAML::NodeType::Null decodes to `"null"` for `std::string` targets as well
  /// as empty for optional/pointer targets, so neither valid match is pruned.
  std::uint8_t token_kind_mask(const InputVarType& _var) const noexcept {
    constexpr std::uint8_t kNull = 1U << 0;
    constexpr std::uint8_t kBool = 1U << 1;
    constexpr std::uint8_t kInt = 1U << 2;
    constexpr std::uint8_t kFloat = 1U << 3;
    constexpr std::uint8_t kString = 1U << 4;
    constexpr std::uint8_t kArray = 1U << 5;
    constexpr std::uint8_t kObject = 1U << 6;
    constexpr std::uint8_t kAny = 0x7FU;
    if (!_var.node_.IsDefined()) {
      return kNull;
    }
    switch (_var.node_.Type()) {
      case YAML::NodeType::Null:
        return static_cast<std::uint8_t>(kNull | kString);
      case YAML::NodeType::Scalar:
        return static_cast<std::uint8_t>(kBool | kInt | kFloat | kString);
      case YAML::NodeType::Sequence:
        return kArray;
      case YAML::NodeType::Map:
        return kObject;
      case YAML::NodeType::Undefined:
        return kNull;
    }
    return kAny;
  }

  /// @brief Converts a YAMLInputVar to a basic C++ type (string, bool, float,
  /// or int).
  /// @tparam T The target type.
  /// @param _var The YAMLInputVar to convert.
  /// @return Result containing the converted value or an error if conversion
  /// fails.
  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    try {
      if (!_var.node_.IsDefined()) {
        return error("Could not cast undefined YAML node.");
      }
      const auto node_type = _var.node_.Type();
      using Target = std::remove_cvref_t<T>;
      if constexpr (std::is_same_v<Target, std::string>) {
        if (node_type == YAML::NodeType::Null) {
          return std::string("null");
        }
        if (node_type != YAML::NodeType::Scalar) {
          return error("Could not cast to string.");
        }
        auto result = _var.node_.Scalar();
        // In case of multi-line YAML literal strings, yaml-cpp may parse an
        // extra new line which is not there intentionally. This may break
        // multiple re-serialization checks, for this reason we trim trailing
        // new-lines here.
        //
        // This is only done for literal blocks which doesn't have tags or
        // anchors
        const auto pos = _var.node_.Mark().pos;
        if (_var.node_.Tag() == "!" && pos >= 0 &&
            static_cast<size_t>(pos) < yaml_str_.size() &&
            yaml_str_[static_cast<size_t>(pos)] == '|') {
          auto last_non_new_line = result.find_last_not_of("\r\n");
          if (last_non_new_line != std::string::npos) {
            result = result.substr(0, last_non_new_line + 1);
          }
        }
        return result;

      } else if constexpr (std::is_same_v<Target, bool>) {
        if (node_type != YAML::NodeType::Scalar) {
          return error("Could not cast to bool.");
        }
        bool value = false;
        if (!YAML::convert<bool>::decode(_var.node_, value)) {
          return error("Could not cast to bool.");
        }
        return value;

      } else if constexpr (std::is_floating_point_v<Target>) {
        if (node_type != YAML::NodeType::Scalar) {
          return error("Could not cast to floating-point value.");
        }
        Target value{};
        if (!YAML::convert<Target>::decode(_var.node_, value)) {
          return error("Could not cast to floating-point value.");
        }
        return value;

      } else if constexpr (std::is_unsigned_v<Target>) {
        if (node_type != YAML::NodeType::Scalar) {
          return error("Could not cast to uint.");
        }
        const auto& scalar = _var.node_.Scalar();
        const auto first = scalar.find_first_not_of(" \t\r\n\v\f");
        if (first != std::string::npos && scalar[first] == '-') {
          return error("Could not cast to uint.");
        }
        uint64_t value = 0;
        if (!YAML::convert<uint64_t>::decode(_var.node_, value)) {
          return error("Could not cast to uint.");
        }
        if constexpr (static_cast<uint64_t>(
                          (std::numeric_limits<Target>::max)()) <
                      (std::numeric_limits<uint64_t>::max)()) {
          if (value >
              static_cast<uint64_t>((std::numeric_limits<Target>::max)())) {
            return error("Integer is out of range for the target type.");
          }
        }
        return static_cast<Target>(value);

      } else if constexpr (std::is_integral_v<Target>) {
        if (node_type != YAML::NodeType::Scalar) {
          return error("Could not cast to int.");
        }
        int64_t value = 0;
        if (!YAML::convert<int64_t>::decode(_var.node_, value)) {
          return error("Could not cast to int.");
        }
        if constexpr ((std::numeric_limits<Target>::min)() >
                          (std::numeric_limits<int64_t>::min)() ||
                      (std::numeric_limits<Target>::max)() <
                          (std::numeric_limits<int64_t>::max)()) {
          if (value <
                  static_cast<int64_t>((std::numeric_limits<Target>::min)()) ||
              value >
                  static_cast<int64_t>((std::numeric_limits<Target>::max)())) {
            return error("Integer is out of range for the target type.");
          }
        }
        return static_cast<Target>(value);

      } else {
        static_assert(rfl::always_false_v<T>, "Unsupported type.");
      }

    } catch (const std::exception& e) {
      return error(e.what());
    }
  }

  /// @brief Converts a YAMLInputVar to a YAMLInputArray if it is a sequence.
  /// @param _var The variable to convert.
  /// @return Result containing the InputArrayType or an error if not a
  /// sequence.
  rfl::Result<InputArrayType> to_array(
      const InputVarType& _var) const noexcept {
    if (!_var.node_.IsDefined() || !_var.node_.IsSequence()) {
      return error("Could not cast to sequence!");
    }
    return InputArrayType(_var.node_);
  }

  /// @brief Reads each element of a YAML sequence using a provided ArrayReader.
  /// @tparam ArrayReader The type of the array reader functor.
  /// @param _array_reader The functor to process each element.
  /// @param _arr The YAMLInputArray to read from.
  /// @return Optional error if any element fails to be read, otherwise nullopt.
  template <class ArrayReader>
  std::optional<Error> read_array(const ArrayReader& _array_reader,
                                  const InputArrayType& _arr) const noexcept {
    const ActiveNodeGuard guard(_arr.node_);
    if (guard.is_cycle()) {
      return Error("Recursive YAML alias detected.");
    }
    if constexpr (requires { _array_reader.reserve(_arr.node_.size()); }) {
      if (auto err = _array_reader.reserve(_arr.node_.size())) {
        return err;
      }
    }
    for (size_t i = 0; i < _arr.node_.size(); ++i) {
      auto err = _array_reader.read(_arr.node_[i]);
      if (err) {
        return err;
      }
    }
    return std::nullopt;
  }

  /// @brief Reads each key-value pair of a YAML mapping using a provided
  /// ObjectReader.
  /// @tparam ObjectReader The type of the object reader functor.
  /// @param _object_reader The functor to process each field.
  /// @param _obj The YAMLInputObject to read from.
  /// @return Optional error if any field fails to be read, otherwise nullopt.
  template <class ObjectReader>
  std::optional<Error> read_object(const ObjectReader& _object_reader,
                                   const InputObjectType& _obj) const {
    const ActiveNodeGuard guard(_obj.node_);
    if (guard.is_cycle()) {
      return Error("Recursive YAML alias detected.");
    }
    constexpr bool check_dups = []() constexpr {
      if constexpr (requires { ObjectReader::no_duplicate_keys; }) {
        return static_cast<bool>(ObjectReader::no_duplicate_keys);
      } else {
        return false;
      }
    }();
    constexpr bool reader_handles_dups = []() constexpr {
      if constexpr (requires { ObjectReader::handles_duplicate_keys; }) {
        return static_cast<bool>(ObjectReader::handles_duplicate_keys);
      } else {
        return false;
      }
    }();
    if constexpr (check_dups && !reader_handles_dups) {
      std::unordered_map<std::string, bool> seen_keys;
      seen_keys.reserve(_obj.node_.size());
      std::vector<Error> duplicate_errors;
      for (const auto& p : _obj.node_) {
        std::string_view key;
        try {
          if (p.first.IsScalar()) {
            key = p.first.Scalar();
          } else if (p.first.IsNull()) {
            key = "null";
          } else {
            return Error("YAML mapping key must be a scalar.");
          }
        } catch (const std::exception& e) {
          return Error(e.what());
        }
        const std::string k(key);
        if (!seen_keys.emplace(k, true).second) {
          auto dup_err =
              parsing::make_nested_error(k, "Duplicate key '" + k + "'.");
          if constexpr (requires {
                          _object_reader.add_error(std::move(dup_err));
                        }) {
            _object_reader.add_error(std::move(dup_err));
          } else {
            duplicate_errors.emplace_back(std::move(dup_err));
          }
          if constexpr (requires { _object_reader.stopped(); }) {
            if (_object_reader.stopped()) {
              break;
            }
          }
          continue;
        }
        _object_reader.read(key, InputVarType(p.second));
        if constexpr (requires { _object_reader.stopped(); }) {
          if (_object_reader.stopped()) {
            break;
          }
        }
      }
      if (!duplicate_errors.empty()) {
        return parsing::to_single_error(std::move(duplicate_errors));
      }
      return std::nullopt;
    } else {
      for (const auto& p : _obj.node_) {
        std::string_view key;
        try {
          if (p.first.IsScalar()) {
            key = p.first.Scalar();
          } else if (p.first.IsNull()) {
            key = "null";
          } else {
            return Error("YAML mapping key must be a scalar.");
          }
        } catch (const std::exception& e) {
          return Error(e.what());
        }
        _object_reader.read(key, InputVarType(p.second));
        if constexpr (requires { _object_reader.stopped(); }) {
          if (_object_reader.stopped()) {
            break;
          }
        }
      }
      return std::nullopt;
    }
  }

  /// @brief Converts a YAMLInputVar to a YAMLInputObject if it is a mapping.
  /// @param _var The variable to convert.
  /// @return Result containing the InputObjectType or an error if not a
  /// mapping.
  rfl::Result<InputObjectType> to_object(
      const InputVarType& _var) const noexcept {
    if (!_var.node_.IsDefined() || !_var.node_.IsMap()) {
      return error("Could not cast to map!");
    }
    return InputObjectType(_var.node_);
  }

  /// @brief Uses a custom constructor to convert a YAMLInputVar to type T.
  /// @tparam T The target type with a static from_yaml_obj method.
  /// @param _var The YAMLInputVar to convert.
  /// @return Result containing the constructed T or an error if construction
  /// fails.
  template <class T>
  rfl::Result<T> use_custom_constructor(
      const InputVarType _var) const noexcept {
    try {
      return T::from_yaml_obj(_var);
    } catch (std::exception& e) {
      return error(e.what());
    }
  }

 private:
  /// @brief RAII guard tracking ancestor YAML nodes on the current thread to
  /// reject cyclic aliases while keeping const Reader instances thread-safe and
  /// allowing non-cyclic (DAG) alias reuse.
  class RFL_API ActiveNodeGuard {
   public:
    explicit ActiveNodeGuard(const YAML::Node& _node);
    ~ActiveNodeGuard();
    ActiveNodeGuard(const ActiveNodeGuard&) = delete;
    ActiveNodeGuard& operator=(const ActiveNodeGuard&) = delete;

    bool is_cycle() const noexcept { return is_cycle_; }

   private:
    bool is_cycle_;
    bool pushed_;
  };

  /// @brief The YAML document as a string view, used for context and error
  /// reporting.
  std::string_view yaml_str_;
};

}  // namespace yaml
}  // namespace rfl

#endif
