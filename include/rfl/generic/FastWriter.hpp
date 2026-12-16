#ifndef RFL_GENERIC_FASTWRITER_HPP_
#define RFL_GENERIC_FASTWRITER_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Generic.hpp"
#include "../always_false.hpp"
#include "Writer.hpp"

namespace rfl::internal::generic {

/// Internal zero-overhead Writer for `rfl::generic::write` / `rfl::to_generic`.
/// Unlike public `rfl::generic::Writer`, `OutputVarType` is an empty tag struct
/// (avoiding per-field 40-byte `Generic` return/copy/destroy overhead) and all
/// container operations construct directly in-place before reserving.
struct FastWriter {
  struct OutputArray {
    Generic::Array* val_;
  };

  struct OutputObject {
    Generic::Object* val_;
  };

  struct OutputVar {};

  using OutputArrayType = OutputArray;
  using OutputObjectType = OutputObject;
  using OutputVarType = OutputVar;
  using rfl_generic_fast_writer_tag_ = void;
  using FallbackWriterType = rfl::generic::Writer;

  FastWriter() = default;
  ~FastWriter() = default;

  OutputArrayType array_as_root(const std::size_t _size) const {
    auto& arr = root_.variant().emplace<Generic::Array>();
    if (_size > 0) {
      arr.reserve(_size);
    }
    return OutputArrayType{&arr};
  }

  OutputObjectType object_as_root(const std::size_t _size) const {
    auto& obj = root_.variant().emplace<Generic::Object>();
    if (_size > 0) {
      obj.reserve(_size);
    }
    return OutputObjectType{&obj};
  }

  OutputVarType null_as_root() const noexcept {
    root_.variant().emplace<std::nullopt_t>(std::nullopt);
    return {};
  }

  template <class T>
  OutputVarType value_as_root(T&& _var) const {
    emplace_value(root_, std::forward<T>(_var));
    return {};
  }

  OutputArrayType add_array_to_array(const std::size_t _size,
                                     OutputArrayType* _parent) const {
    auto& slot = _parent->val_->emplace_back(Generic::Array{});
    auto* arr = get_if<Generic::Array>(&slot.variant());
    if (_size > 0) {
      arr->reserve(_size);
    }
    return OutputArrayType{arr};
  }

  OutputArrayType add_array_to_object(const std::string_view& _name,
                                      const std::size_t _size,
                                      OutputObjectType* _parent) const {
    _parent->val_->insert(_name, Generic(Generic::Array{}));
    auto* arr = get_if<Generic::Array>(&_parent->val_->back_value().variant());
    if (_size > 0) {
      arr->reserve(_size);
    }
    return OutputArrayType{arr};
  }

  OutputObjectType add_object_to_array(const std::size_t _size,
                                       OutputArrayType* _parent) const {
    auto& slot = _parent->val_->emplace_back(Generic::Object{});
    auto* obj = get_if<Generic::Object>(&slot.variant());
    if (_size > 0) {
      obj->reserve(_size);
    }
    return OutputObjectType{obj};
  }

  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const std::size_t _size,
                                        OutputObjectType* _parent) const {
    _parent->val_->insert(_name, Generic(Generic::Object{}));
    auto* obj = get_if<Generic::Object>(&_parent->val_->back_value().variant());
    if (_size > 0) {
      obj->reserve(_size);
    }
    return OutputObjectType{obj};
  }

  template <class T>
  OutputVarType add_value_to_array(T&& _var, OutputArrayType* _parent) const {
    auto& slot = _parent->val_->emplace_back();
    emplace_value(slot, std::forward<T>(_var));
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name, T&& _var,
                                    OutputObjectType* _parent) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, Generic>) {
      _parent->val_->insert(_name, std::forward<T>(_var));
    } else if constexpr (std::is_same_v<U, std::string>) {
      if constexpr (std::is_lvalue_reference_v<T>) {
        _parent->val_->insert(_name, Generic(std::string(_var)));
      } else {
        _parent->val_->insert(_name, Generic(std::move(_var)));
      }
    } else if constexpr (std::is_same_v<U, bool>) {
      _parent->val_->insert(_name, Generic(static_cast<bool>(_var)));
    } else if constexpr (std::is_floating_point_v<U>) {
      _parent->val_->insert(_name, Generic(static_cast<double>(_var)));
    } else if constexpr (std::is_integral_v<U>) {
      _parent->val_->insert(_name, Generic(static_cast<std::int64_t>(_var)));
    } else {
      static_assert(always_false_v<T>, "Unsupported type");
    }
    return {};
  }

  OutputVarType add_null_to_array(OutputArrayType* _parent) const {
    _parent->val_->emplace_back();
    return {};
  }

  OutputVarType add_null_to_object(const std::string_view& _name,
                                   OutputObjectType* _parent) const {
    _parent->val_->insert(_name, Generic{});
    return {};
  }

  void end_array(OutputArrayType*) const noexcept {}
  void end_object(OutputObjectType*) const noexcept {}

  Generic& root() noexcept { return root_; }

 private:
  template <class T>
  static void emplace_value(Generic& _dst, T&& _var) {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, Generic>) {
      _dst = std::forward<T>(_var);
    } else if constexpr (std::is_same_v<U, std::string>) {
      _dst.variant().emplace<std::string>(std::forward<T>(_var));
    } else if constexpr (std::is_same_v<U, bool>) {
      _dst.variant().emplace<bool>(_var);
    } else if constexpr (std::is_floating_point_v<U>) {
      _dst.variant().emplace<double>(static_cast<double>(_var));
    } else if constexpr (std::is_integral_v<U>) {
      _dst.variant().emplace<std::int64_t>(static_cast<std::int64_t>(_var));
    } else {
      static_assert(always_false_v<T>, "Unsupported type");
    }
  }

  mutable Generic root_;
};

}  // namespace rfl::internal::generic

#endif
