#ifndef RFL_JSON_WRITER_HPP_
#define RFL_JSON_WRITER_HPP_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>

#include "../Bytestring.hpp"
#include "../always_false.hpp"
#include "../common.hpp"
#include "../internal/base64.hpp"
#include "internal/JsonDom.hpp"

namespace rfl {
namespace json {

/// Writer class for serializing C++ objects to the native zero-dependency JSON
/// DOM representation (used by custom `Parser` specializations and exotic
/// non-direct schemas).
class RFL_API Writer {
 public:
  struct OutputArray {
    explicit OutputArray(internal::JsonDomNode* _val) noexcept : val_(_val) {}
    internal::JsonDomNode* val_;
  };

  struct OutputObject {
    explicit OutputObject(internal::JsonDomNode* _val) noexcept : val_(_val) {}
    internal::JsonDomNode* val_;
  };

  struct OutputVar {
    explicit OutputVar(internal::JsonDomNode* _val) noexcept : val_(_val) {}
    OutputVar(OutputArray _arr) noexcept : val_(_arr.val_) {}
    OutputVar(OutputObject _obj) noexcept : val_(_obj.val_) {}
    internal::JsonDomNode* val_;
  };

  using OutputArrayType = OutputArray;
  using OutputObjectType = OutputObject;
  using OutputVarType = OutputVar;

  Writer();

  ~Writer() = default;

  internal::JsonDomDoc* doc() const noexcept { return doc_.get(); }

  OutputArrayType array_as_root(const size_t) const;

  OutputObjectType object_as_root(const size_t) const;

  OutputVarType null_as_root() const;

  OutputVarType raw_as_root(const std::string_view& _str) const;

  template <class T>
  OutputVarType value_as_root(const T& _var) const {
    const auto val = from_basic_type(_var);
    doc_->root = val.val_;
    return val;
  }

  OutputArrayType add_array_to_array(const size_t,
                                     OutputArrayType* _parent) const;

  OutputArrayType add_array_to_object(const std::string_view& _name,
                                      const size_t,
                                      OutputObjectType* _parent) const;

  OutputObjectType add_object_to_array(const size_t,
                                       OutputArrayType* _parent) const;

  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const size_t,
                                        OutputObjectType* _parent) const;

  template <class T>
  OutputVarType add_value_to_array(const T& _var,
                                   OutputArrayType* _parent) const {
    const auto val = from_basic_type(_var);
    doc_->arr_push(_parent->val_, val.val_);
    return val;
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var,
                                    OutputObjectType* _parent) const {
    const auto val = from_basic_type(_var);
    doc_->obj_push(_parent->val_, _name, val.val_);
    return val;
  }

  OutputVarType add_null_to_array(OutputArrayType* _parent) const;

  OutputVarType add_null_to_object(const std::string_view& _name,
                                   OutputObjectType* _parent) const;

  OutputVarType add_raw_to_array(const std::string_view& _str,
                                 OutputArrayType* _parent) const;

  OutputVarType add_raw_to_object(const std::string_view& _name,
                                  const std::string_view& _str,
                                  OutputObjectType* _parent) const;

  void end_array(OutputArrayType*) const noexcept;

  void end_object(OutputObjectType*) const noexcept;

 private:
  template <class T>
  OutputVarType from_basic_type(const T& _var) const {
    if constexpr (std::is_same<std::remove_cvref_t<T>, std::string>()) {
      return OutputVarType(doc_->alloc_string(_var));

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, Bytestring>()) {
      return OutputVarType(
          doc_->alloc_string(rfl::internal::encode_base64(_var)));

    } else if constexpr (std::is_same<std::remove_cvref_t<T>, bool>()) {
      return OutputVarType(doc_->alloc_bool(_var));

    } else if constexpr (std::is_floating_point<std::remove_cvref_t<T>>()) {
      return OutputVarType(doc_->alloc_double(static_cast<double>(_var)));

    } else if constexpr (std::is_unsigned<std::remove_cvref_t<T>>()) {
      return OutputVarType(doc_->alloc_uint(static_cast<std::uint64_t>(_var)));

    } else if constexpr (std::is_integral<std::remove_cvref_t<T>>()) {
      return OutputVarType(doc_->alloc_int(static_cast<std::int64_t>(_var)));

    } else {
      static_assert(rfl::always_false_v<T>, "Unsupported type.");
    }
  }

 private:
  std::shared_ptr<internal::JsonDomDoc> doc_;
};

}  // namespace json
}  // namespace rfl

#endif
