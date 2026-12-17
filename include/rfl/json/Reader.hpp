#ifndef RFL_JSON_READER_HPP_
#define RFL_JSON_READER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/base64.hpp"
#include "../internal/exceptions.hpp"
#include "../parsing/to_single_error_message.hpp"
#include "../parsing/variant_probe_state.hpp"
#include "../parsing/wrap_error.hpp"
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

  /// Advertises support for the opt-in rfl::NoDuplicateKeys processor.
  static constexpr bool supports_no_duplicate_keys = true;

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
    if constexpr (is_no_duplicate_keys<ObjectReader>()) {
      SeenStringViews seen_keys(_obj.val_->obj_size());
      std::vector<Error> duplicate_errors;
      for (const auto* it = _obj.val_->obj_head(); it; it = it->next) {
        const auto name = it->key_sv();
        if (!seen_keys.insert(name)) {
          auto dup_err = parsing::make_nested_error(
              std::string(name), "Duplicate key '" + std::string(name) + "'.");
          if constexpr (requires {
                          _object_reader.add_error(std::move(dup_err));
                        }) {
            _object_reader.add_error(std::move(dup_err));
          } else {
            duplicate_errors.emplace_back(std::move(dup_err));
          }
          continue;
        }
        _object_reader.read(name, InputVarType(it->val));
      }
      if (!duplicate_errors.empty()) {
        return parsing::to_single_error(std::move(duplicate_errors));
      }
      return std::nullopt;
    } else {
      for (const auto* it = _obj.val_->obj_head(); it; it = it->next) {
        _object_reader.read(it->key_sv(), InputVarType(it->val));
      }
      return std::nullopt;
    }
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

 private:
  /// Compact duplicate-key tracker avoiding <unordered_set> in this core
  /// header. Uses an inline stack array for objects with <= 16 keys (zero heap
  /// allocations) and falls back to an open-addressed FNV-1a table for larger
  /// objects.
  class SeenStringViews {
   public:
    explicit SeenStringViews(const size_t _expected) {
      if (_expected > kInlineCap) {
        size_t cap = 64;
        while (cap / 2 < _expected &&
               cap <= (std::numeric_limits<size_t>::max() >> 1)) {
          cap <<= 1;
        }
        table_.resize(cap);
        occupied_.resize(cap, 0);
      }
    }

    bool insert(const std::string_view _key) {
      if (table_.empty()) {
        for (size_t i = 0; i < inline_size_; ++i) {
          if (inline_[i] == _key) return false;
        }
        if (inline_size_ < kInlineCap) {
          inline_[inline_size_++] = _key;
          return true;
        }
        table_.resize(64);
        occupied_.resize(64, 0);
        for (size_t i = 0; i < inline_size_; ++i) {
          insert_into_table(inline_[i]);
        }
      }
      return insert_into_table(_key);
    }

   private:
    static constexpr size_t kInlineCap = 16;

    static size_t fnv1a(const std::string_view _s) noexcept {
      uint64_t h = 14695981039346656037ULL;
      for (const unsigned char c : _s) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ULL;
      }
      return static_cast<size_t>(h);
    }

    bool insert_into_table(const std::string_view _key) {
      if (table_size_ * 2 >= table_.size()) {
        rehash(table_.size() * 2);
      }
      const size_t mask = table_.size() - 1;
      size_t idx = fnv1a(_key) & mask;
      while (occupied_[idx]) {
        if (table_[idx] == _key) return false;
        idx = (idx + 1) & mask;
      }
      occupied_[idx] = 1;
      table_[idx] = _key;
      ++table_size_;
      return true;
    }

    void rehash(const size_t _new_cap) {
      std::vector<std::string_view> old_table = std::move(table_);
      std::vector<unsigned char> old_occ = std::move(occupied_);
      table_.assign(_new_cap, std::string_view{});
      occupied_.assign(_new_cap, 0);
      table_size_ = 0;
      for (size_t i = 0; i < old_table.size(); ++i) {
        if (old_occ[i]) insert_into_table(old_table[i]);
      }
    }

    std::array<std::string_view, kInlineCap> inline_{};
    size_t inline_size_ = 0;
    std::vector<std::string_view> table_;
    std::vector<unsigned char> occupied_;
    size_t table_size_ = 0;
  };

  template <class ObjectReader>
  static constexpr bool is_no_duplicate_keys() noexcept {
    if constexpr (requires { ObjectReader::no_duplicate_keys; }) {
      return ObjectReader::no_duplicate_keys;
    } else {
      return false;
    }
  }
};

}  // namespace json
}  // namespace rfl

#endif
