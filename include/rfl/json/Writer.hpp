#ifndef RFL_JSON_WRITER_HPP_
#define RFL_JSON_WRITER_HPP_

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include "../thirdparty/yyjson.h"
#endif

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Bytestring.hpp"
#include "../always_false.hpp"
#include "../common.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/base64.hpp"
#include "../internal/cold.hpp"
#include "internal/DirectJsonBuf.hpp"

namespace rfl {
namespace json {

/// Writer class for serializing C++ objects to JSON (JavaScript Object Notation) format.
/// Uses direct contiguous-buffer serialization for compact default output and
/// yyjson mutable documents when formatting flags or direct `doc()` access are used.
class RFL_API Writer {
 public:
  /// Represents a JSON array being constructed during serialization.
  struct YYJSONOutputArray {
    YYJSONOutputArray(yyjson_mut_val* _val) : val_(_val) {}
    yyjson_mut_val* val_;
    bool has_elem_ = false;
  };

  /// Represents a JSON object being constructed during serialization.
  struct YYJSONOutputObject {
    YYJSONOutputObject(yyjson_mut_val* _val) : val_(_val) {}
    yyjson_mut_val* val_;
    bool has_elem_ = false;
  };

  /// Represents a JSON value being constructed during serialization.
  struct YYJSONOutputVar {
    YYJSONOutputVar(yyjson_mut_val* _val) : val_(_val) {}

    YYJSONOutputVar(YYJSONOutputArray _arr) : val_(_arr.val_) {}

    YYJSONOutputVar(YYJSONOutputObject _obj) : val_(_obj.val_) {}

    yyjson_mut_val* val_;
  };

  using OutputArrayType = YYJSONOutputArray;
  using OutputObjectType = YYJSONOutputObject;
  using OutputVarType = YYJSONOutputVar;

  /// Constructs a new JSON Writer backed by a yyjson mutable document.
  Writer();

  /// Constructs a direct-to-buffer JSON Writer targeting `_buf` (compact RFC 8259).
  explicit Writer(internal::DirectJsonBuf* _buf) noexcept : buf_(_buf) {}

  ~Writer() = default;

  /// Returns the underlying yyjson mutable document (nullptr in direct mode).
  yyjson_mut_doc* doc() const { return doc_.get(); }

  /// Returns the underlying direct output buffer (nullptr in DOM mode).
  internal::DirectJsonBuf* direct_buf() const noexcept { return buf_; }

  /// Creates a JSON array as the root element of the output.
  RFL_ALWAYS_INLINE OutputArrayType array_as_root(const size_t _size) const {
    if (buf_) [[likely]] {
      reserve_array_hint(_size);
      buf_->put('[');
      return OutputArrayType(nullptr);
    }
    return array_as_root_dom(_size);
  }

  /// Creates a JSON object as the root element of the output.
  RFL_ALWAYS_INLINE OutputObjectType object_as_root(const size_t _size) const {
    if (buf_) [[likely]] {
      reserve_object_hint(_size);
      buf_->put('{');
      return OutputObjectType(nullptr);
    }
    return object_as_root_dom(_size);
  }

  /// Creates a null value as the root element of the output.
  RFL_ALWAYS_INLINE OutputVarType null_as_root() const {
    if (buf_) [[likely]] {
      buf_->write_null();
      return OutputVarType(nullptr);
    }
    return null_as_root_dom();
  }

  /// Creates a raw JSON value as the root element of the output.
  RFL_ALWAYS_INLINE OutputVarType raw_as_root(const std::string_view& _str) const {
    if (buf_) [[likely]] {
      write_raw_direct(_str);
      return OutputVarType(nullptr);
    }
    return raw_as_root_dom(_str);
  }

  /// Creates a value as the root element of the output.
  template <class T>
  RFL_ALWAYS_INLINE OutputVarType value_as_root(const T& _var) const {
    if (buf_) [[likely]] {
      write_basic_type(_var);
      return OutputVarType(nullptr);
    }
    return value_as_root_dom(_var);
  }

  /// Adds a nested array to a parent array.
  RFL_ALWAYS_INLINE OutputArrayType add_array_to_array(const size_t _size,
                                            OutputArrayType* _parent) const {
    if (buf_) [[likely]] {
      if (_parent->has_elem_) {
        buf_->put(',');
      } else {
        _parent->has_elem_ = true;
      }
      reserve_array_hint(_size);
      buf_->put('[');
      return OutputArrayType(nullptr);
    }
    return add_array_to_array_dom(_size, _parent);
  }

  /// Adds a nested array to a parent object with the specified field name.
  RFL_ALWAYS_INLINE OutputArrayType add_array_to_object(const std::string_view& _name,
                                             const size_t _size,
                                             OutputObjectType* _parent) const {
    if (buf_) [[likely]] {
      buf_->write_key(_name, _parent->has_elem_);
      _parent->has_elem_ = true;
      reserve_array_hint(_size);
      buf_->put('[');
      return OutputArrayType(nullptr);
    }
    return add_array_to_object_dom(_name, _size, _parent);
  }

  /// Adds a nested object to a parent array.
  RFL_ALWAYS_INLINE OutputObjectType add_object_to_array(const size_t _size,
                                              OutputArrayType* _parent) const {
    if (buf_) [[likely]] {
      if (_parent->has_elem_) {
        buf_->put(',');
      } else {
        _parent->has_elem_ = true;
      }
      reserve_object_hint(_size);
      buf_->put('{');
      return OutputObjectType(nullptr);
    }
    return add_object_to_array_dom(_size, _parent);
  }

  /// Adds a nested object to a parent object with the specified field name.
  RFL_ALWAYS_INLINE OutputObjectType add_object_to_object(
      const std::string_view& _name, const size_t _size,
      OutputObjectType* _parent) const {
    if (buf_) [[likely]] {
      buf_->write_key(_name, _parent->has_elem_);
      _parent->has_elem_ = true;
      reserve_object_hint(_size);
      buf_->put('{');
      return OutputObjectType(nullptr);
    }
    return add_object_to_object_dom(_name, _size, _parent);
  }

  /// Adds a value to a parent array.
  template <class T>
  RFL_ALWAYS_INLINE OutputVarType add_value_to_array(const T& _var,
                                          OutputArrayType* _parent) const {
    if (buf_) [[likely]] {
      if (_parent->has_elem_) {
        buf_->put(',');
      } else {
        _parent->has_elem_ = true;
      }
      write_basic_type(_var);
      return OutputVarType(nullptr);
    }
    return add_value_to_array_dom(_var, _parent);
  }

  /// Adds a value to a parent object with the specified field name.
  template <class T>
  RFL_ALWAYS_INLINE OutputVarType add_value_to_object(const std::string_view& _name,
                                           const T& _var,
                                           OutputObjectType* _parent) const {
    if (buf_) [[likely]] {
      buf_->write_key(_name, _parent->has_elem_);
      _parent->has_elem_ = true;
      write_basic_type(_var);
      return OutputVarType(nullptr);
    }
    return add_value_to_object_dom(_name, _var, _parent);
  }

  /// Adds a null value to a parent array.
  RFL_ALWAYS_INLINE OutputVarType add_null_to_array(OutputArrayType* _parent) const {
    if (buf_) [[likely]] {
      if (_parent->has_elem_) {
        buf_->put(',');
      } else {
        _parent->has_elem_ = true;
      }
      buf_->write_null();
      return OutputVarType(nullptr);
    }
    return add_null_to_array_dom(_parent);
  }

  /// Adds a null value to a parent object with the specified field name.
  RFL_ALWAYS_INLINE OutputVarType add_null_to_object(const std::string_view& _name,
                                          OutputObjectType* _parent) const {
    if (buf_) [[likely]] {
      buf_->write_key(_name, _parent->has_elem_);
      _parent->has_elem_ = true;
      buf_->write_null();
      return OutputVarType(nullptr);
    }
    return add_null_to_object_dom(_name, _parent);
  }

  /// Adds a raw JSON value to a parent array.
  RFL_ALWAYS_INLINE OutputVarType add_raw_to_array(const std::string_view& _str,
                                        OutputArrayType* _parent) const {
    if (buf_) [[likely]] {
      if (_parent->has_elem_) {
        buf_->put(',');
      } else {
        _parent->has_elem_ = true;
      }
      write_raw_direct(_str);
      return OutputVarType(nullptr);
    }
    return add_raw_to_array_dom(_str, _parent);
  }

  /// Adds a raw JSON value to a parent object with the specified field name.
  RFL_ALWAYS_INLINE OutputVarType add_raw_to_object(const std::string_view& _name,
                                         const std::string_view& _str,
                                         OutputObjectType* _parent) const {
    if (buf_) [[likely]] {
      buf_->write_key(_name, _parent->has_elem_);
      _parent->has_elem_ = true;
      write_raw_direct(_str);
      return OutputVarType(nullptr);
    }
    return add_raw_to_object_dom(_name, _str, _parent);
  }

  /// Finalizes a JSON array after all elements have been added.
  RFL_ALWAYS_INLINE void end_array(OutputArrayType*) const {
    if (buf_) [[likely]] {
      buf_->put(']');
    }
  }

  /// Finalizes a JSON object after all fields have been added.
  RFL_ALWAYS_INLINE void end_object(OutputObjectType*) const {
    if (buf_) [[likely]] {
      buf_->put('}');
    }
  }

 private:
  RFL_ALWAYS_INLINE void reserve_array_hint(const size_t _size) const {
    if (_size > 16) [[unlikely]] {
      const std::size_t capped =
          _size > (std::size_t{1} << 18) ? (std::size_t{1} << 18) : _size;
      buf_->ensure(capped * 2 + 2);
    }
  }

  RFL_ALWAYS_INLINE void reserve_object_hint(const size_t _size) const {
    if (_size > 16) [[unlikely]] {
      const std::size_t capped =
          _size > (std::size_t{1} << 16) ? (std::size_t{1} << 16) : _size;
      buf_->ensure(capped * 8 + 2);
    }
  }

  RFL_ALWAYS_INLINE void write_raw_direct(const std::string_view _str) const {
    if (_str.empty()) [[unlikely]] {
      buf_->write_null();
    } else {
      buf_->append(_str.data(), _str.size());
    }
  }

  template <class T>
  RFL_ALWAYS_INLINE void write_basic_type(const T& _var) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, std::string>) {
      buf_->write_string(_var.data(), _var.size());
    } else if constexpr (std::is_same_v<U, Bytestring>) {
      const auto encoded = rfl::internal::encode_base64(_var);
      buf_->ensure(encoded.size() + 2);
      *buf_->ptr++ = '"';
      if (!encoded.empty()) {
        std::memcpy(buf_->ptr, encoded.data(), encoded.size());
        buf_->ptr += encoded.size();
      }
      *buf_->ptr++ = '"';
    } else if constexpr (std::is_same_v<U, bool>) {
      buf_->write_bool(_var);
    } else if constexpr (std::is_floating_point_v<U>) {
      buf_->write_double(static_cast<double>(_var));
    } else if constexpr (std::is_unsigned_v<U>) {
      buf_->write_u64(static_cast<std::uint64_t>(_var));
    } else if constexpr (std::is_integral_v<U>) {
      buf_->write_i64(static_cast<std::int64_t>(_var));
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  template <class T>
  RFL_COLD OutputVarType value_as_root_dom(const T& _var) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, std::string>) {
      return value_as_root_dom_str(_var);
    } else if constexpr (std::is_same_v<U, Bytestring>) {
      return value_as_root_dom_bytes(_var);
    } else if constexpr (std::is_same_v<U, bool>) {
      return value_as_root_dom_bool(_var);
    } else if constexpr (std::is_floating_point_v<U>) {
      return value_as_root_dom_double(static_cast<double>(_var));
    } else if constexpr (std::is_unsigned_v<U>) {
      return value_as_root_dom_u64(static_cast<std::uint64_t>(_var));
    } else if constexpr (std::is_integral_v<U>) {
      return value_as_root_dom_i64(static_cast<std::int64_t>(_var));
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  template <class T>
  RFL_COLD OutputVarType add_value_to_array_dom(
      const T& _var, OutputArrayType* _parent) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, std::string>) {
      return add_value_to_array_dom_str(_var, _parent);
    } else if constexpr (std::is_same_v<U, Bytestring>) {
      return add_value_to_array_dom_bytes(_var, _parent);
    } else if constexpr (std::is_same_v<U, bool>) {
      return add_value_to_array_dom_bool(_var, _parent);
    } else if constexpr (std::is_floating_point_v<U>) {
      return add_value_to_array_dom_double(static_cast<double>(_var), _parent);
    } else if constexpr (std::is_unsigned_v<U>) {
      return add_value_to_array_dom_u64(static_cast<std::uint64_t>(_var),
                                        _parent);
    } else if constexpr (std::is_integral_v<U>) {
      return add_value_to_array_dom_i64(static_cast<std::int64_t>(_var),
                                        _parent);
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  template <class T>
  RFL_COLD OutputVarType add_value_to_object_dom(
      const std::string_view& _name, const T& _var,
      OutputObjectType* _parent) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, std::string>) {
      return add_value_to_object_dom_str(_name, _var, _parent);
    } else if constexpr (std::is_same_v<U, Bytestring>) {
      return add_value_to_object_dom_bytes(_name, _var, _parent);
    } else if constexpr (std::is_same_v<U, bool>) {
      return add_value_to_object_dom_bool(_name, _var, _parent);
    } else if constexpr (std::is_floating_point_v<U>) {
      return add_value_to_object_dom_double(_name, static_cast<double>(_var),
                                            _parent);
    } else if constexpr (std::is_unsigned_v<U>) {
      return add_value_to_object_dom_u64(_name, static_cast<std::uint64_t>(_var),
                                         _parent);
    } else if constexpr (std::is_integral_v<U>) {
      return add_value_to_object_dom_i64(_name, static_cast<std::int64_t>(_var),
                                         _parent);
    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

  RFL_COLD OutputArrayType array_as_root_dom(size_t) const noexcept;
  RFL_COLD OutputObjectType object_as_root_dom(size_t) const noexcept;
  RFL_COLD OutputVarType null_as_root_dom() const noexcept;
  RFL_COLD OutputVarType raw_as_root_dom(const std::string_view& _str) const noexcept;
  RFL_COLD OutputVarType value_as_root_dom_str(std::string_view _v) const noexcept;
  RFL_COLD OutputVarType value_as_root_dom_bytes(const Bytestring& _v) const;
  RFL_COLD OutputVarType value_as_root_dom_bool(bool _v) const noexcept;
  RFL_COLD OutputVarType value_as_root_dom_double(double _v) const noexcept;
  RFL_COLD OutputVarType value_as_root_dom_u64(std::uint64_t _v) const noexcept;
  RFL_COLD OutputVarType value_as_root_dom_i64(std::int64_t _v) const noexcept;
  RFL_COLD OutputArrayType add_array_to_array_dom(size_t, OutputArrayType* _parent) const;
  RFL_COLD OutputArrayType add_array_to_object_dom(const std::string_view& _name, size_t,
                                                   OutputObjectType* _parent) const;
  RFL_COLD OutputObjectType add_object_to_array_dom(size_t,
                                                    OutputArrayType* _parent) const;
  RFL_COLD OutputObjectType add_object_to_object_dom(const std::string_view& _name,
                                                     size_t,
                                                     OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_value_to_array_dom_str(std::string_view _v,
                                                    OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_value_to_array_dom_bytes(const Bytestring& _v,
                                                      OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_value_to_array_dom_bool(bool _v,
                                                     OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_value_to_array_dom_double(double _v,
                                                       OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_value_to_array_dom_u64(std::uint64_t _v,
                                                    OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_value_to_array_dom_i64(std::int64_t _v,
                                                    OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_value_to_object_dom_str(const std::string_view& _name,
                                                     std::string_view _v,
                                                     OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_value_to_object_dom_bytes(const std::string_view& _name,
                                                       const Bytestring& _v,
                                                       OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_value_to_object_dom_bool(const std::string_view& _name,
                                                      bool _v,
                                                      OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_value_to_object_dom_double(const std::string_view& _name,
                                                        double _v,
                                                        OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_value_to_object_dom_u64(const std::string_view& _name,
                                                     std::uint64_t _v,
                                                     OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_value_to_object_dom_i64(const std::string_view& _name,
                                                     std::int64_t _v,
                                                     OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_null_to_array_dom(OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_null_to_object_dom(const std::string_view& _name,
                                                OutputObjectType* _parent) const;
  RFL_COLD OutputVarType add_raw_to_array_dom(const std::string_view& _str,
                                              OutputArrayType* _parent) const;
  RFL_COLD OutputVarType add_raw_to_object_dom(const std::string_view& _name,
                                               const std::string_view& _str,
                                               OutputObjectType* _parent) const;

 private:
  internal::DirectJsonBuf* buf_ = nullptr;
  std::shared_ptr<yyjson_mut_doc> doc_;
};

}  // namespace json
}  // namespace rfl

#endif
