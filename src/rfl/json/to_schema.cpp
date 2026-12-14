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

#include "rfl/json/internal/to_schema_impl.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "rfl/Generic.hpp"
#include "rfl/Variant.hpp"
#include "rfl/always_false.hpp"

namespace rfl::json {

namespace internal {

namespace {

yyjson_mut_val* make_str(yyjson_mut_doc* _doc, const std::string_view _val) {
  return yyjson_mut_strncpy(_doc, _val.empty() ? "" : _val.data(), _val.size());
}

std::string write_schema_doc_to_string(yyjson_mut_doc* _doc,
                                       const yyjson_write_flag _flag) {
  struct FreeDeleter {
    void operator()(char* _p) const noexcept { std::free(_p); }
  };
  yyjson_write_err err{};
  std::size_t len = 0;
  std::unique_ptr<char, FreeDeleter> json_buf(
      yyjson_mut_write_opts(_doc, _flag, nullptr, &len, &err));
  if (!json_buf) {
    throw std::runtime_error("An error occured while writing to JSON: " +
                             std::string(err.msg ? err.msg : "write error"));
  }
  return std::string(json_buf.get(), len);
}

yyjson_mut_val* generic_to_yyjson(yyjson_mut_doc* _doc, const Generic& _g) {
  return std::visit(
      [&](const auto& _v) -> yyjson_mut_val* {
        using T = std::remove_cvref_t<decltype(_v)>;
        if constexpr (std::is_same_v<T, std::nullopt_t>) {
          return yyjson_mut_null(_doc);
        } else if constexpr (std::is_same_v<T, bool>) {
          return yyjson_mut_bool(_doc, _v);
        } else if constexpr (std::is_same_v<T, int64_t>) {
          return yyjson_mut_sint(_doc, _v);
        } else if constexpr (std::is_same_v<T, double>) {
          return yyjson_mut_real(_doc, _v);
        } else if constexpr (std::is_same_v<T, std::string>) {
          return make_str(_doc, _v);
        } else if constexpr (std::is_same_v<T, Generic::Object>) {
          yyjson_mut_val* obj = yyjson_mut_obj(_doc);
          if (!obj) {
            throw std::runtime_error("Could not allocate JSON object.");
          }
          for (const auto& [k, val] : _v) {
            yyjson_mut_val* key = make_str(_doc, k);
            yyjson_mut_val* child = generic_to_yyjson(_doc, val);
            if (!yyjson_mut_obj_add(obj, key, child)) {
              throw std::runtime_error("Could not add field '" + k +
                                       "' to object.");
            }
          }
          return obj;
        } else if constexpr (std::is_same_v<T, Generic::Array>) {
          yyjson_mut_val* arr = yyjson_mut_arr(_doc);
          if (!arr) {
            throw std::runtime_error("Could not allocate JSON array.");
          }
          for (const auto& elem : _v) {
            if (!yyjson_mut_arr_add_val(arr, generic_to_yyjson(_doc, elem))) {
              throw std::runtime_error("Adding a value to an array failed.");
            }
          }
          return arr;
        } else {
          static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
        }
      },
      _g.variant());
}

struct Annotations {
  const std::string* description = nullptr;
  bool deprecated = false;
  const std::string* deprecation_message = nullptr;
  const rfl::Generic* default_value = nullptr;
};

struct SizeBounds {
  std::optional<size_t> min_size{};
  std::optional<size_t> max_size{};
};

struct EmitContext {
  bool no_required = false;
  bool unwrap_optionals = false;
  bool omit_empty_required = false;
};

const std::string* peel_root_reference(const parsing::schema::Type& _type,
                                       Annotations& _ann) {
  using Type = parsing::schema::Type;
  return _type.variant_.visit([&](const auto& _t) -> const std::string* {
    using T = std::remove_cvref_t<decltype(_t)>;
    if constexpr (std::is_same_v<T, Type::Reference>) {
      return &_t.name_;
    } else if constexpr (std::is_same_v<T, Type::DefaultVal>) {
      if (_ann.default_value == nullptr && _t.default_value_.has_value()) {
        _ann.default_value = &*_t.default_value_;
      }
      return peel_root_reference(*_t.type_, _ann);
    } else if constexpr (std::is_same_v<T, Type::Deprecated>) {
      if (_ann.description == nullptr) {
        _ann.description = &_t.description_;
      }
      _ann.deprecated = true;
      if (_ann.deprecation_message == nullptr) {
        _ann.deprecation_message = &_t.deprecation_message_;
      }
      return peel_root_reference(*_t.type_, _ann);
    } else if constexpr (std::is_same_v<T, Type::Description>) {
      if (_ann.description == nullptr) {
        _ann.description = &_t.description_;
      }
      return peel_root_reference(*_t.type_, _ann);
    } else {
      return nullptr;
    }
  });
}

bool type_references_name(const parsing::schema::Type& _type,
                          const std::string_view _name) {
  using Type = parsing::schema::Type;
  return _type.variant_.visit([&](const auto& _t) -> bool {
    using T = std::remove_cvref_t<decltype(_t)>;
    if constexpr (std::is_same_v<T, Type::Reference>) {
      return _t.name_ == _name;
    } else if constexpr (std::is_same_v<T, Type::AnyOf> ||
                         std::is_same_v<T, Type::Tuple>) {
      for (const auto& elem : _t.types_) {
        if (type_references_name(elem, _name)) {
          return true;
        }
      }
      return false;
    } else if constexpr (std::is_same_v<T, Type::DefaultVal> ||
                         std::is_same_v<T, Type::Deprecated> ||
                         std::is_same_v<T, Type::Description> ||
                         std::is_same_v<T, Type::FixedSizeTypedArray> ||
                         std::is_same_v<T, Type::Optional> ||
                         std::is_same_v<T, Type::TypedArray> ||
                         std::is_same_v<T, Type::Validated>) {
      return type_references_name(*_t.type_, _name);
    } else if constexpr (std::is_same_v<T, Type::StringMap>) {
      return type_references_name(*_t.value_type_, _name);
    } else if constexpr (std::is_same_v<T, Type::Object>) {
      for (const auto& [_, v] : _t.types_) {
        if (type_references_name(v, _name)) {
          return true;
        }
      }
      return _t.additional_properties_.visit([&](const auto& _a) -> bool {
        using A = std::remove_cvref_t<decltype(_a)>;
        if constexpr (std::is_same_v<A, std::shared_ptr<Type>>) {
          return _a && type_references_name(*_a, _name);
        } else {
          return false;
        }
      });
    } else {
      return false;
    }
  });
}

yyjson_mut_val* make_obj(yyjson_mut_doc* _doc) {
  yyjson_mut_val* obj = yyjson_mut_obj(_doc);
  if (!obj) {
    throw std::runtime_error("Could not allocate JSON object.");
  }
  return obj;
}

yyjson_mut_val* make_arr(yyjson_mut_doc* _doc) {
  yyjson_mut_val* arr = yyjson_mut_arr(_doc);
  if (!arr) {
    throw std::runtime_error("Could not allocate JSON array.");
  }
  return arr;
}

template <size_t N>
void add_field(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
               const char (&_key)[N], yyjson_mut_val* _val) {
  yyjson_mut_val* key = yyjson_mut_strn(_doc, _key, N - 1);
  if (!yyjson_mut_obj_add(_obj, key, _val)) {
    throw std::runtime_error("Could not add field '" +
                             std::string(_key, N - 1) + "' to object.");
  }
}

void add_dyn_field(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
                   const std::string_view _key, yyjson_mut_val* _val) {
  yyjson_mut_val* key = make_str(_doc, _key);
  if (!yyjson_mut_obj_add(_obj, key, _val)) {
    throw std::runtime_error("Could not add field '" + std::string(_key) +
                             "' to object.");
  }
}

template <size_t K, size_t V>
void add_lit_field(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
                   const char (&_key)[K], const char (&_val)[V]) {
  add_field(_doc, _obj, _key, yyjson_mut_strn(_doc, _val, V - 1));
}

template <size_t K>
void add_str_field(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
                   const char (&_key)[K], const std::string_view _val) {
  add_field(_doc, _obj, _key, make_str(_doc, _val));
}

void add_arr_val(yyjson_mut_val* _arr, yyjson_mut_val* _val) {
  if (!yyjson_mut_arr_add_val(_arr, _val)) {
    throw std::runtime_error("Adding a value to an array failed.");
  }
}

bool is_optional(const parsing::schema::Type& _t) {
  using Type = parsing::schema::Type;
  return _t.variant_.visit([](const auto& _v) -> bool {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, Type::Deprecated> ||
                  std::is_same_v<T, Type::Description> ||
                  std::is_same_v<T, Type::Validated>) {
      return is_optional(*_v.type_);
    } else {
      return std::is_same_v<T, Type::Optional> ||
             std::is_same_v<T, Type::DefaultVal>;
    }
  });
}

std::string_view numeric_type_to_string(const parsing::schema::Type& _type) {
  using Type = parsing::schema::Type;
  return _type.variant_.visit([]<class RawT>(const RawT&) -> std::string_view {
    using T = std::remove_cvref_t<RawT>;
    if constexpr (std::is_same_v<T, Type::Int32> ||
                  std::is_same_v<T, Type::Int64> ||
                  std::is_same_v<T, Type::UInt32> ||
                  std::is_same_v<T, Type::UInt64> ||
                  std::is_same_v<T, Type::Integer>) {
      return "integer";
    } else {
      return "number";
    }
  });
}

size_t variant_num_to_size(const rfl::Variant<double, int>& _val) {
  return _val.visit([](const auto _v) { return static_cast<size_t>(_v); });
}

yyjson_mut_val* make_num_limit(yyjson_mut_doc* _doc,
                               const rfl::Variant<double, int>& _limit) {
  return _limit.visit([&](const auto _v) -> yyjson_mut_val* {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, double>) {
      return yyjson_mut_real(_doc, _v);
    } else {
      return yyjson_mut_sint(_doc, static_cast<int64_t>(_v));
    }
  });
}

void emit_annotations(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
                      const Annotations& _ann) {
  if (_ann.description != nullptr) {
    add_str_field(_doc, _obj, "description", *_ann.description);
  }
  if (_ann.deprecated) {
    add_field(_doc, _obj, "deprecated", yyjson_mut_bool(_doc, true));
  }
  if (_ann.deprecation_message != nullptr) {
    add_str_field(_doc, _obj, "deprecationMessage", *_ann.deprecation_message);
  }
  if (_ann.default_value != nullptr) {
    add_field(_doc, _obj, "default",
              generic_to_yyjson(_doc, *_ann.default_value));
  }
}

bool supports_size_validation(const parsing::schema::Type& _type) {
  using Type = parsing::schema::Type;
  using ValidationType = parsing::schema::ValidationType;
  return _type.variant_.visit([](const auto& _t) -> bool {
    using T = std::remove_cvref_t<decltype(_t)>;
    if constexpr (std::is_same_v<T, Type::String> ||
                  std::is_same_v<T, Type::Vectorstring> ||
                  std::is_same_v<T, Type::TypedArray>) {
      return true;
    } else if constexpr (std::is_same_v<T, Type::DefaultVal> ||
                         std::is_same_v<T, Type::Deprecated> ||
                         std::is_same_v<T, Type::Description>) {
      return supports_size_validation(*_t.type_);
    } else if constexpr (std::is_same_v<T, Type::Validated>) {
      if (const auto* sz =
              rfl::get_if<ValidationType::Size>(&_t.validation_.variant_)) {
        const auto& lim = sz->size_limit_->variant_;
        if (!rfl::holds_alternative<ValidationType::AnyOf>(lim) &&
            !rfl::holds_alternative<ValidationType::AllOf>(lim)) {
          return supports_size_validation(*_t.type_);
        }
      }
      return false;
    } else {
      return false;
    }
  });
}

void emit_type_fields(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
                      const parsing::schema::Type& _type,
                      const EmitContext& _ctx, const Annotations& _ann,
                      const SizeBounds& _bounds);

yyjson_mut_val* emit_type_object(yyjson_mut_doc* _doc,
                                 const parsing::schema::Type& _type,
                                 const EmitContext& _ctx,
                                 const Annotations& _ann,
                                 const SizeBounds& _bounds) {
  yyjson_mut_val* obj = make_obj(_doc);
  emit_type_fields(_doc, obj, _type, _ctx, _ann, _bounds);
  return obj;
}

void emit_size_fields(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
                      const parsing::schema::Type& _type,
                      const parsing::schema::ValidationType& _size_limit,
                      const EmitContext& _ctx, const Annotations& _ann,
                      const SizeBounds& _bounds) {
  if (!supports_size_validation(_type)) {
    emit_type_fields(_doc, _obj, _type, _ctx, _ann, _bounds);
    return;
  }
  using ValidationType = parsing::schema::ValidationType;
  _size_limit.variant_.visit([&](const auto& _lim) {
    using V = std::remove_cvref_t<decltype(_lim)>;
    if constexpr (std::is_same_v<V, ValidationType::Minimum>) {
      SizeBounds next = _bounds;
      if (!next.min_size.has_value()) {
        next.min_size = variant_num_to_size(_lim.value_);
      }
      emit_type_fields(_doc, _obj, _type, _ctx, _ann, next);

    } else if constexpr (std::is_same_v<V, ValidationType::Maximum>) {
      SizeBounds next = _bounds;
      if (!next.max_size.has_value()) {
        next.max_size = variant_num_to_size(_lim.value_);
      }
      emit_type_fields(_doc, _obj, _type, _ctx, _ann, next);

    } else if constexpr (std::is_same_v<V, ValidationType::EqualTo>) {
      SizeBounds next = _bounds;
      const auto s = variant_num_to_size(_lim.value_);
      if (!next.min_size.has_value()) {
        next.min_size = s;
      }
      if (!next.max_size.has_value()) {
        next.max_size = s;
      }
      emit_type_fields(_doc, _obj, _type, _ctx, _ann, next);

    } else if constexpr (std::is_same_v<V, ValidationType::AnyOf>) {
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      for (const auto& limiter : _lim.types_) {
        yyjson_mut_val* item = make_obj(_doc);
        emit_size_fields(_doc, item, _type, limiter, _ctx, {}, {});
        add_arr_val(arr, item);
      }
      add_field(_doc, _obj, "anyOf", arr);

    } else if constexpr (std::is_same_v<V, ValidationType::AllOf>) {
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      for (const auto& limiter : _lim.types_) {
        yyjson_mut_val* item = make_obj(_doc);
        emit_size_fields(_doc, item, _type, limiter, _ctx, {}, {});
        add_arr_val(arr, item);
      }
      add_field(_doc, _obj, "allOf", arr);

    } else {
      emit_type_fields(_doc, _obj, _type, _ctx, _ann, _bounds);
    }
  });
}

void emit_validation_fields(
    yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const EmitContext& _ctx, const Annotations& _ann,
    const SizeBounds& _bounds);

yyjson_mut_val* emit_validation_object(
    yyjson_mut_doc* _doc, const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const EmitContext& _ctx, const Annotations& _ann,
    const SizeBounds& _bounds) {
  yyjson_mut_val* obj = make_obj(_doc);
  emit_validation_fields(_doc, obj, _type, _validation_type, _ctx, _ann,
                         _bounds);
  return obj;
}

void emit_validation_fields(
    yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const EmitContext& _ctx, const Annotations& _ann,
    const SizeBounds& _bounds) {
  using ValidationType = parsing::schema::ValidationType;
  _validation_type.variant_.visit([&](const auto& _v) {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, ValidationType::AllOf>) {
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      for (const auto& t : _v.types_) {
        add_arr_val(arr, emit_validation_object(_doc, _type, t, _ctx, {}, {}));
      }
      add_field(_doc, _obj, "allOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::AnyOf>) {
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      for (const auto& t : _v.types_) {
        add_arr_val(arr, emit_validation_object(_doc, _type, t, _ctx, {}, {}));
      }
      add_field(_doc, _obj, "anyOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::OneOf>) {
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      for (const auto& t : _v.types_) {
        add_arr_val(arr, emit_validation_object(_doc, _type, t, _ctx, {}, {}));
      }
      add_field(_doc, _obj, "oneOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::Regex>) {
      add_lit_field(_doc, _obj, "type", "string");
      emit_annotations(_doc, _obj, _ann);
      add_str_field(_doc, _obj, "pattern", _v.pattern_);

    } else if constexpr (std::is_same_v<T, ValidationType::Size>) {
      emit_size_fields(_doc, _obj, _type, *_v.size_limit_, _ctx, _ann, _bounds);

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMaximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_doc, _obj, _ann);
      add_field(_doc, _obj, "exclusiveMaximum",
                make_num_limit(_doc, _v.value_));
      add_field(_doc, _obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMinimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_doc, _obj, _ann);
      add_field(_doc, _obj, "exclusiveMinimum",
                make_num_limit(_doc, _v.value_));
      add_field(_doc, _obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));

    } else if constexpr (std::is_same_v<T, ValidationType::Maximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_doc, _obj, _ann);
      add_field(_doc, _obj, "maximum", make_num_limit(_doc, _v.value_));
      add_field(_doc, _obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));

    } else if constexpr (std::is_same_v<T, ValidationType::Minimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_doc, _obj, _ann);
      add_field(_doc, _obj, "minimum", make_num_limit(_doc, _v.value_));
      add_field(_doc, _obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));

    } else if constexpr (std::is_same_v<T, ValidationType::EqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      yyjson_mut_val* max_obj = make_obj(_doc);
      add_field(_doc, max_obj, "maximum", make_num_limit(_doc, _v.value_));
      add_field(_doc, max_obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));
      add_arr_val(arr, max_obj);
      yyjson_mut_val* min_obj = make_obj(_doc);
      add_field(_doc, min_obj, "minimum", make_num_limit(_doc, _v.value_));
      add_field(_doc, min_obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));
      add_arr_val(arr, min_obj);
      add_field(_doc, _obj, "allOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::NotEqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      yyjson_mut_val* max_obj = make_obj(_doc);
      add_field(_doc, max_obj, "exclusiveMaximum",
                make_num_limit(_doc, _v.value_));
      add_field(_doc, max_obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));
      add_arr_val(arr, max_obj);
      yyjson_mut_val* min_obj = make_obj(_doc);
      add_field(_doc, min_obj, "exclusiveMinimum",
                make_num_limit(_doc, _v.value_));
      add_field(_doc, min_obj, "type",
                yyjson_mut_strn(_doc, num_type.data(), num_type.size()));
      add_arr_val(arr, min_obj);
      add_field(_doc, _obj, "anyOf", arr);

    } else {
      static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
    }
  });
}

void emit_type_fields(yyjson_mut_doc* _doc, yyjson_mut_val* _obj,
                      const parsing::schema::Type& _type,
                      const EmitContext& _ctx, const Annotations& _ann,
                      const SizeBounds& _bounds) {
  using Type = parsing::schema::Type;
  _type.variant_.visit([&](const auto& _t) {
    using T = std::remove_cvref_t<decltype(_t)>;
    if constexpr (std::is_same_v<T, Type::Boolean>) {
      emit_annotations(_doc, _obj, _ann);
      add_lit_field(_doc, _obj, "type", "boolean");

    } else if constexpr (std::is_same_v<T, Type::Int32> ||
                         std::is_same_v<T, Type::Int64> ||
                         std::is_same_v<T, Type::UInt32> ||
                         std::is_same_v<T, Type::UInt64> ||
                         std::is_same_v<T, Type::Integer>) {
      add_lit_field(_doc, _obj, "type", "integer");
      emit_annotations(_doc, _obj, _ann);

    } else if constexpr (std::is_same_v<T, Type::Float> ||
                         std::is_same_v<T, Type::Double>) {
      add_lit_field(_doc, _obj, "type", "number");
      emit_annotations(_doc, _obj, _ann);

    } else if constexpr (std::is_same_v<T, Type::String> ||
                         std::is_same_v<T, Type::Vectorstring>) {
      add_lit_field(_doc, _obj, "type", "string");
      emit_annotations(_doc, _obj, _ann);
      if (_bounds.min_size.has_value()) {
        add_field(_doc, _obj, "minLength",
                  yyjson_mut_uint(_doc,
                                  static_cast<uint64_t>(*_bounds.min_size)));
      }
      if (_bounds.max_size.has_value()) {
        add_field(_doc, _obj, "maxLength",
                  yyjson_mut_uint(_doc,
                                  static_cast<uint64_t>(*_bounds.max_size)));
      }

    } else if constexpr (std::is_same_v<T, Type::Bytestring>) {
      add_lit_field(_doc, _obj, "type", "string");
      emit_annotations(_doc, _obj, _ann);
      add_lit_field(_doc, _obj, "contentEncoding", "base64");

    } else if constexpr (std::is_same_v<T, Type::AnyOf>) {
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      for (const auto& t : _t.types_) {
        add_arr_val(arr, emit_type_object(_doc, t, _ctx, {}, {}));
      }
      add_field(_doc, _obj, "anyOf", arr);

    } else if constexpr (std::is_same_v<T, Type::DefaultVal>) {
      Annotations next = _ann;
      if (next.default_value == nullptr && _t.default_value_.has_value()) {
        next.default_value = &*_t.default_value_;
      }
      emit_type_fields(_doc, _obj, *_t.type_, _ctx, next, _bounds);

    } else if constexpr (std::is_same_v<T, Type::Deprecated>) {
      Annotations next = _ann;
      if (next.description == nullptr) {
        next.description = &_t.description_;
      }
      next.deprecated = true;
      if (next.deprecation_message == nullptr) {
        next.deprecation_message = &_t.deprecation_message_;
      }
      emit_type_fields(_doc, _obj, *_t.type_, _ctx, next, _bounds);

    } else if constexpr (std::is_same_v<T, Type::Description>) {
      Annotations next = _ann;
      if (next.description == nullptr) {
        next.description = &_t.description_;
      }
      emit_type_fields(_doc, _obj, *_t.type_, _ctx, next, _bounds);

    } else if constexpr (std::is_same_v<T, Type::FixedSizeTypedArray>) {
      add_lit_field(_doc, _obj, "type", "array");
      emit_annotations(_doc, _obj, _ann);
      add_field(_doc, _obj, "items",
                emit_type_object(_doc, *_t.type_, _ctx, {}, {}));
      add_field(_doc, _obj, "minItems",
                yyjson_mut_uint(_doc, static_cast<uint64_t>(_t.size_)));
      add_field(_doc, _obj, "maxItems",
                yyjson_mut_uint(_doc, static_cast<uint64_t>(_t.size_)));

    } else if constexpr (std::is_same_v<T, Type::Literal>) {
      add_lit_field(_doc, _obj, "type", "string");
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* vals = make_arr(_doc);
      for (const auto& s : _t.values_) {
        add_arr_val(vals, make_str(_doc, s));
      }
      add_field(_doc, _obj, "enum", vals);

    } else if constexpr (std::is_same_v<T, Type::DescribedLiteral>) {
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* arr = make_arr(_doc);
      for (const auto& val : _t.values_) {
        yyjson_mut_val* item = make_obj(_doc);
        if (!val.description_.empty()) {
          add_str_field(_doc, item, "description", val.description_);
        }
        add_str_field(_doc, item, "const", val.value_);
        add_arr_val(arr, item);
      }
      add_field(_doc, _obj, "oneOf", arr);

    } else if constexpr (std::is_same_v<T, Type::Object>) {
      add_lit_field(_doc, _obj, "type", "object");
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* props = make_obj(_doc);
      yyjson_mut_val* req = make_arr(_doc);
      for (const auto& [k, v] : _t.types_) {
        add_dyn_field(_doc, props, k, emit_type_object(_doc, v, _ctx, {}, {}));
        if (!is_optional(v) && !_ctx.no_required) {
          add_arr_val(req, make_str(_doc, k));
        }
      }
      add_field(_doc, _obj, "properties", props);
      if (!_ctx.omit_empty_required || yyjson_mut_arr_size(req) > 0) {
        add_field(_doc, _obj, "required", req);
      }
      _t.additional_properties_.visit([&](const auto& _a) {
        using A = std::remove_cvref_t<decltype(_a)>;
        if constexpr (std::is_same_v<A, bool>) {
          add_field(_doc, _obj, "additionalProperties",
                    yyjson_mut_bool(_doc, _a));
        } else {
          if (_a) {
            add_field(_doc, _obj, "additionalProperties",
                      emit_type_object(_doc, *_a, _ctx, {}, {}));
          }
        }
      });

    } else if constexpr (std::is_same_v<T, Type::Optional>) {
      if (_ctx.unwrap_optionals) {
        emit_type_fields(_doc, _obj, *_t.type_, _ctx, _ann, _bounds);
      } else {
        yyjson_mut_val* inner =
            emit_type_object(_doc, *_t.type_, _ctx, {}, {});
        emit_annotations(_doc, _obj, _ann);
        yyjson_mut_val* arr = make_arr(_doc);
        add_arr_val(arr, inner);
        yyjson_mut_val* null_obj = make_obj(_doc);
        add_lit_field(_doc, null_obj, "type", "null");
        add_arr_val(arr, null_obj);
        add_field(_doc, _obj, "anyOf", arr);
      }

    } else if constexpr (std::is_same_v<T, Type::Reference>) {
      const std::string ref_str = "#/$defs/" + _t.name_;
      add_str_field(_doc, _obj, "$ref", ref_str);
      emit_annotations(_doc, _obj, _ann);

    } else if constexpr (std::is_same_v<T, Type::StringMap>) {
      add_lit_field(_doc, _obj, "type", "object");
      emit_annotations(_doc, _obj, _ann);
      add_field(_doc, _obj, "additionalProperties",
                emit_type_object(_doc, *_t.value_type_, _ctx, {}, {}));

    } else if constexpr (std::is_same_v<T, Type::Tuple>) {
      add_lit_field(_doc, _obj, "type", "array");
      emit_annotations(_doc, _obj, _ann);
      yyjson_mut_val* items = make_arr(_doc);
      for (const auto& t : _t.types_) {
        add_arr_val(items, emit_type_object(_doc, t, _ctx, {}, {}));
      }
      add_field(_doc, _obj, "prefixItems", items);
      add_field(_doc, _obj, "items", yyjson_mut_bool(_doc, false));

    } else if constexpr (std::is_same_v<T, Type::TypedArray>) {
      add_lit_field(_doc, _obj, "type", "array");
      emit_annotations(_doc, _obj, _ann);
      add_field(_doc, _obj, "items",
                emit_type_object(_doc, *_t.type_, _ctx, {}, {}));
      if (_bounds.min_size.has_value()) {
        add_field(_doc, _obj, "minItems",
                  yyjson_mut_uint(_doc,
                                  static_cast<uint64_t>(*_bounds.min_size)));
      }
      if (_bounds.max_size.has_value()) {
        add_field(_doc, _obj, "maxItems",
                  yyjson_mut_uint(_doc,
                                  static_cast<uint64_t>(*_bounds.max_size)));
      }

    } else if constexpr (std::is_same_v<T, Type::Validated>) {
      emit_validation_fields(_doc, _obj, *_t.type_, _t.validation_, _ctx, _ann,
                             _bounds);

    } else {
      static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
    }
  });
}

}  // namespace

}  // namespace internal

std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema, const bool _no_required,
    const SchemaOptions& _options) {
  std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc(
      yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
  if (!doc) {
    throw std::runtime_error("Could not allocate yyjson mutable document.");
  }
  yyjson_mut_val* root_obj = internal::make_obj(doc.get());
  yyjson_mut_doc_set_root(doc.get(), root_obj);

  if (!_options.omit_schema_keyword) {
    internal::add_lit_field(doc.get(), root_obj, "$schema",
                            "https://json-schema.org/draft/2020-12/schema");
  }
  if (!_options.comment.empty()) {
    internal::add_str_field(doc.get(), root_obj, "$comment", _options.comment);
  }

  const internal::EmitContext ctx{
      .no_required = _no_required,
      .unwrap_optionals = _options.unwrap_optionals,
      .omit_empty_required = _options.omit_empty_required,
  };

  const std::string* inlined_root_name = nullptr;
  bool keep_inlined_root_def = false;
  if (_options.inline_root) {
    internal::Annotations root_ann{};
    if (const auto* ref_name =
            internal::peel_root_reference(internal_schema.root_, root_ann)) {
      if (const auto it = internal_schema.definitions_.find(*ref_name);
          it != internal_schema.definitions_.end()) {
        inlined_root_name = ref_name;
        for (const auto& [_, def_type] : internal_schema.definitions_) {
          if (internal::type_references_name(def_type, *ref_name)) {
            keep_inlined_root_def = true;
            break;
          }
        }
        internal::emit_type_fields(doc.get(), root_obj, it->second, ctx,
                                   root_ann, {});
      }
    }
  }

  if (inlined_root_name == nullptr) {
    internal::emit_type_fields(doc.get(), root_obj, internal_schema.root_, ctx,
                               {}, {});
  }

  yyjson_mut_val* defs = internal::make_obj(doc.get());
  for (const auto& [k, v] : internal_schema.definitions_) {
    if (inlined_root_name != nullptr && !keep_inlined_root_def &&
        k == *inlined_root_name) {
      continue;
    }
    internal::add_dyn_field(
        doc.get(), defs, k,
        internal::emit_type_object(doc.get(), v, ctx, {}, {}));
  }
  if (!_options.omit_empty_defs || yyjson_mut_obj_size(defs) > 0) {
    internal::add_field(doc.get(), root_obj, "$defs", defs);
  }

  return internal::write_schema_doc_to_string(doc.get(), _options.flag);
}

std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema,
    const yyjson_write_flag _flag, const bool _no_required,
    const std::string& comment) {
  return to_schema_internal_schema(
      internal_schema, _no_required,
      SchemaOptions{.flag = _flag, .comment = comment});
}

}  // namespace rfl::json
