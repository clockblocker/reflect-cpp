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

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "decimal_pattern.hpp"
#include "rfl/Generic.hpp"
#include "rfl/Variant.hpp"
#include "rfl/always_false.hpp"
#include "rfl/json/SchemaOptions.hpp"
#include "rfl/json/internal/JsonDom.hpp"
#include "rfl/json/internal/stream_io.hpp"
#include "rfl/json/internal/to_schema_impl.hpp"

namespace rfl::json {

namespace internal {

namespace {

JsonDomNode* generic_to_dom(JsonDomDoc& _doc, const Generic& _g) {
  return std::visit(
      [&](const auto& _v) -> JsonDomNode* {
        using T = std::remove_cvref_t<decltype(_v)>;
        if constexpr (std::is_same_v<T, std::nullopt_t>) {
          return _doc.alloc_null();
        } else if constexpr (std::is_same_v<T, bool>) {
          return _doc.alloc_bool(_v);
        } else if constexpr (std::is_same_v<T, std::int64_t>) {
          return _doc.alloc_int(_v);
        } else if constexpr (std::is_same_v<T, double>) {
          return _doc.alloc_double(_v);
        } else if constexpr (std::is_same_v<T, std::string>) {
          return _doc.alloc_string(_v);
        } else if constexpr (std::is_same_v<T, Generic::Object>) {
          JsonDomNode* obj = _doc.alloc_object();
          for (const auto& [k, val] : _v) {
            _doc.obj_push(obj, k, generic_to_dom(_doc, val));
          }
          return obj;
        } else if constexpr (std::is_same_v<T, Generic::Array>) {
          JsonDomNode* arr = _doc.alloc_array();
          for (const auto& elem : _v) {
            _doc.arr_push(arr, generic_to_dom(_doc, elem));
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

bool has_annotations(const Annotations& _ann) noexcept {
  return _ann.description != nullptr || _ann.deprecated ||
         _ann.deprecation_message != nullptr || _ann.default_value != nullptr;
}

struct SizeBounds {
  std::optional<std::size_t> min_size{};
  std::optional<std::size_t> max_size{};
};

struct EmitContext {
  JsonDomDoc& doc;
  const std::map<std::string, parsing::schema::Type>& definitions;
  const SchemaOptions& options;
  bool no_required = false;
  std::vector<std::string_view> visiting{};
  std::set<std::string_view> referenced_defs{};
  std::size_t inline_expansions = 0;
  static constexpr std::size_t kMaxInlineExpansions = 1024;

  bool is_visiting(const std::string_view _name) const noexcept {
    for (const auto v : visiting) {
      if (v == _name) return true;
    }
    return false;
  }
};

void add_field(JsonDomDoc& _doc, JsonDomNode* _obj, const std::string_view _key,
               JsonDomNode* _val) {
  _doc.obj_push(_obj, _key, _val);
}

void add_str_field(JsonDomDoc& _doc, JsonDomNode* _obj,
                   const std::string_view _key, const std::string_view _val) {
  add_field(_doc, _obj, _key, _doc.alloc_string(_val));
}

bool is_optional(const parsing::schema::Type& _t) {
  using Type = parsing::schema::Type;
  return _t.variant_.visit([](const auto& _v) -> bool {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, Type::Present>) {
      return false;
    } else if constexpr (std::is_same_v<T, Type::Deprecated> ||
                         std::is_same_v<T, Type::Description> ||
                         std::is_same_v<T, Type::Validated>) {
      return is_optional(*_v.type_);
    } else {
      return std::is_same_v<T, Type::Optional> ||
             std::is_same_v<T, Type::Omittable> ||
             std::is_same_v<T, Type::DefaultVal>;
    }
  });
}

bool is_default_val(const parsing::schema::Type& _t) {
  using Type = parsing::schema::Type;
  return _t.variant_.visit([](const auto& _v) -> bool {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, Type::Deprecated> ||
                  std::is_same_v<T, Type::Description> ||
                  std::is_same_v<T, Type::Validated>) {
      return is_default_val(*_v.type_);
    } else {
      return std::is_same_v<T, Type::DefaultVal>;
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
                  std::is_same_v<T, Type::Integer> ||
                  std::is_same_v<T, Type::BoundedInteger>) {
      return "integer";
    } else {
      return "number";
    }
  });
}

std::size_t variant_num_to_size(
    const parsing::schema::ValidationType::BoundValue& _val) {
  return _val.visit([](const auto _v) { return static_cast<std::size_t>(_v); });
}

JsonDomNode* make_num_limit(
    JsonDomDoc& _doc,
    const parsing::schema::ValidationType::BoundValue& _limit) {
  return _limit.visit([&](const auto _v) -> JsonDomNode* {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, double>) {
      return _doc.alloc_double(_v);
    } else if constexpr (std::is_same_v<T, std::uint64_t>) {
      return _doc.alloc_uint(_v);
    } else {
      return _doc.alloc_int(_v);
    }
  });
}

void emit_annotations(JsonDomDoc& _doc, JsonDomNode* _obj,
                      const Annotations& _ann) {
  if (_ann.description != nullptr) {
    add_str_field(_doc, _obj, "description", *_ann.description);
  }
  if (_ann.deprecated) {
    add_field(_doc, _obj, "deprecated", _doc.alloc_bool(true));
  }
  if (_ann.deprecation_message != nullptr) {
    add_str_field(_doc, _obj, "deprecationMessage", *_ann.deprecation_message);
  }
  if (_ann.default_value != nullptr) {
    add_field(_doc, _obj, "default", generic_to_dom(_doc, *_ann.default_value));
  }
}

bool can_emit_nullable_type_array(const JsonDomNode* _inner) noexcept {
  if (!_inner || !_inner->is_obj()) return false;
  bool has_valid_type = false;
  for (const auto* kv = _inner->obj_head(); kv; kv = kv->next) {
    const auto k = kv->key_sv();
    if (k == "type") {
      if (kv->val && kv->val->is_str()) {
        has_valid_type = true;
      } else if (kv->val && kv->val->is_arr() && kv->val->arr_size() > 0U) {
        bool all_strings = true;
        for (const auto* it = kv->val->arr_head(); it; it = it->next) {
          if (!it->val || !it->val->is_str()) {
            all_strings = false;
            break;
          }
        }
        has_valid_type = all_strings;
      } else {
        return false;
      }
    } else if (k == "enum" || k == "const" || k == "$ref" || k == "anyOf" ||
               k == "oneOf" || k == "allOf" || k == "not") {
      return false;
    }
  }
  return has_valid_type;
}

void emit_nullable_type_array(JsonDomDoc& _doc, JsonDomNode* _obj,
                              const JsonDomNode* _inner,
                              const Annotations& _ann) {
  bool ann_emitted = false;
  for (const auto* kv = _inner->obj_head(); kv; kv = kv->next) {
    const auto k = kv->key_sv();
    if (k == "type") {
      if (kv->val->is_str()) {
        if (kv->val->as_str() == "null") {
          add_field(_doc, _obj, "type", kv->val);
        } else {
          JsonDomNode* arr = _doc.alloc_array();
          _doc.arr_push(arr, kv->val);
          _doc.arr_push(arr, _doc.alloc_string("null"));
          add_field(_doc, _obj, "type", arr);
        }
      } else {
        JsonDomNode* arr = _doc.alloc_array();
        bool has_null = false;
        for (const auto* it = kv->val->arr_head(); it; it = it->next) {
          if (it->val->as_str() == "null") has_null = true;
          _doc.arr_push(arr, it->val);
        }
        if (!has_null) {
          _doc.arr_push(arr, _doc.alloc_string("null"));
        }
        add_field(_doc, _obj, "type", arr);
      }
      if (!ann_emitted) {
        emit_annotations(_doc, _obj, _ann);
        ann_emitted = true;
      }
      continue;
    }
    if ((k == "description" && _ann.description != nullptr) ||
        (k == "deprecated" && _ann.deprecated) ||
        (k == "deprecationMessage" && _ann.deprecation_message != nullptr) ||
        (k == "default" && _ann.default_value != nullptr)) {
      continue;
    }
    add_field(_doc, _obj, k, kv->val);
  }
  if (!ann_emitted) {
    emit_annotations(_doc, _obj, _ann);
  }
}

bool is_noop_validation(const parsing::schema::ValidationType& _validation) {
  using ValidationType = parsing::schema::ValidationType;
  if (const auto* all =
          rfl::get_if<ValidationType::AllOf>(&_validation.variant_)) {
    for (const auto& child : all->types_) {
      if (!is_noop_validation(child)) {
        return false;
      }
    }
    return true;
  }
  if (const auto* sz =
          rfl::get_if<ValidationType::Size>(&_validation.variant_)) {
    return is_noop_validation(*sz->size_limit_);
  }
  return false;
}

bool supports_size_validation(const parsing::schema::Type& _type) {
  using Type = parsing::schema::Type;
  using ValidationType = parsing::schema::ValidationType;
  return _type.variant_.visit([](const auto& _t) -> bool {
    using T = std::remove_cvref_t<decltype(_t)>;
    if constexpr (std::is_same_v<T, Type::String> ||
                  std::is_same_v<T, Type::Vectorstring> ||
                  std::is_same_v<T, Type::TypedArray> ||
                  std::is_same_v<T, Type::StringMap>) {
      return true;
    } else if constexpr (std::is_same_v<T, Type::DefaultVal> ||
                         std::is_same_v<T, Type::Omittable> ||
                         std::is_same_v<T, Type::Present> ||
                         std::is_same_v<T, Type::Deprecated> ||
                         std::is_same_v<T, Type::Description>) {
      return supports_size_validation(*_t.type_);
    } else if constexpr (std::is_same_v<T, Type::Validated>) {
      if (is_noop_validation(_t.validation_)) {
        return supports_size_validation(*_t.type_);
      }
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

void emit_type_fields(EmitContext& _ctx, JsonDomNode* _obj,
                      const parsing::schema::Type& _type,
                      const Annotations& _ann, const SizeBounds& _bounds,
                      const bool _is_root_pos);

JsonDomNode* emit_type_object(EmitContext& _ctx,
                              const parsing::schema::Type& _type,
                              const Annotations& _ann,
                              const SizeBounds& _bounds,
                              const bool _is_root_pos) {
  JsonDomNode* obj = _ctx.doc.alloc_object();
  emit_type_fields(_ctx, obj, _type, _ann, _bounds, _is_root_pos);
  return obj;
}

void emit_size_fields(EmitContext& _ctx, JsonDomNode* _obj,
                      const parsing::schema::Type& _type,
                      const parsing::schema::ValidationType& _size_limit,
                      const Annotations& _ann, const SizeBounds& _bounds,
                      const bool _is_root_pos) {
  if (!supports_size_validation(_type)) {
    emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos);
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
      emit_type_fields(_ctx, _obj, _type, _ann, next, _is_root_pos);

    } else if constexpr (std::is_same_v<V, ValidationType::Maximum>) {
      SizeBounds next = _bounds;
      if (!next.max_size.has_value()) {
        next.max_size = variant_num_to_size(_lim.value_);
      }
      emit_type_fields(_ctx, _obj, _type, _ann, next, _is_root_pos);

    } else if constexpr (std::is_same_v<V, ValidationType::EqualTo>) {
      SizeBounds next = _bounds;
      const auto s = variant_num_to_size(_lim.value_);
      if (!next.min_size.has_value()) {
        next.min_size = s;
      }
      if (!next.max_size.has_value()) {
        next.max_size = s;
      }
      emit_type_fields(_ctx, _obj, _type, _ann, next, _is_root_pos);

    } else if constexpr (std::is_same_v<V, ValidationType::AnyOf>) {
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      for (const auto& limiter : _lim.types_) {
        JsonDomNode* item = _ctx.doc.alloc_object();
        emit_size_fields(_ctx, item, _type, limiter, {}, {}, false);
        _ctx.doc.arr_push(arr, item);
      }
      add_field(_ctx.doc, _obj, "anyOf", arr);

    } else if constexpr (std::is_same_v<V, ValidationType::AllOf>) {
      std::vector<const ValidationType*> active;
      active.reserve(_lim.types_.size());
      for (const auto& limiter : _lim.types_) {
        if (!is_noop_validation(limiter)) {
          active.push_back(&limiter);
        }
      }
      if (active.empty()) {
        emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos);
        return;
      }
      if (active.size() == 1U) {
        emit_size_fields(_ctx, _obj, _type, *active[0], _ann, _bounds,
                         _is_root_pos);
        return;
      }
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      for (const auto* limiter : active) {
        JsonDomNode* item = _ctx.doc.alloc_object();
        emit_size_fields(_ctx, item, _type, *limiter, {}, {}, false);
        _ctx.doc.arr_push(arr, item);
      }
      add_field(_ctx.doc, _obj, "allOf", arr);

    } else {
      emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos);
    }
  });
}

template <class Rule = std::nullptr_t>
bool emit_decimal(EmitContext& ctx, JsonDomNode* obj,
                  const parsing::schema::Type& type, const Annotations& ann,
                  const Rule& rule = nullptr) {
  using Type = parsing::schema::Type;
  const auto* i = rfl::get_if<Type::Int64>(&type.variant_);
  const auto* u = rfl::get_if<Type::UInt64>(&type.variant_);
  if (!(i && i->as_string_) && !(u && u->as_string_)) return false;
  add_str_field(ctx.doc, obj, "type", "string");
  emit_annotations(ctx.doc, obj, ann);
  add_str_field(ctx.doc, obj, "format", i ? "int64" : "uint64");
  add_str_field(ctx.doc, obj, "pattern",
                i ? decimal_pattern<std::int64_t>(rule)
                  : decimal_pattern<std::uint64_t>(rule));
  return true;
}

void emit_validation_fields(
    EmitContext& _ctx, JsonDomNode* _obj, const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds,
    const bool _is_root_pos);

JsonDomNode* emit_validation_object(
    EmitContext& _ctx, const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds,
    const bool _is_root_pos) {
  JsonDomNode* obj = _ctx.doc.alloc_object();
  emit_validation_fields(_ctx, obj, _type, _validation_type, _ann, _bounds,
                         _is_root_pos);
  return obj;
}

void emit_validation_fields(
    EmitContext& _ctx, JsonDomNode* _obj, const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds,
    const bool _is_root_pos) {
  using ValidationType = parsing::schema::ValidationType;
  _validation_type.variant_.visit([&](const auto& _v) {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (requires { _v.value_; }) {
      if (emit_decimal(_ctx, _obj, _type, _ann, _v)) return;
    }
    if constexpr (std::is_same_v<T, ValidationType::AllOf>) {
      std::vector<const ValidationType*> active;
      active.reserve(_v.types_.size());
      for (const auto& t : _v.types_) {
        if (!is_noop_validation(t)) {
          active.push_back(&t);
        }
      }
      if (active.empty()) {
        emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos);
        return;
      }
      if (active.size() == 1U) {
        emit_validation_fields(_ctx, _obj, _type, *active[0], _ann, _bounds,
                               _is_root_pos);
        return;
      }
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      for (const auto* t : active) {
        _ctx.doc.arr_push(
            arr, emit_validation_object(_ctx, _type, *t, {}, {}, false));
      }
      add_field(_ctx.doc, _obj, "allOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::AnyOf>) {
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      for (const auto& t : _v.types_) {
        _ctx.doc.arr_push(
            arr, emit_validation_object(_ctx, _type, t, {}, {}, false));
      }
      add_field(_ctx.doc, _obj, "anyOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::OneOf>) {
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      for (const auto& t : _v.types_) {
        _ctx.doc.arr_push(
            arr, emit_validation_object(_ctx, _type, t, {}, {}, false));
      }
      add_field(_ctx.doc, _obj, "oneOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::Regex>) {
      add_str_field(_ctx.doc, _obj, "type", "string");
      emit_annotations(_ctx.doc, _obj, _ann);
      add_str_field(_ctx.doc, _obj, "pattern", _v.pattern_);

    } else if constexpr (std::is_same_v<T, ValidationType::Size>) {
      emit_size_fields(_ctx, _obj, _type, *_v.size_limit_, _ann, _bounds,
                       _is_root_pos);

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMaximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "exclusiveMaximum",
                make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, _obj, "type", num_type);

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMinimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "exclusiveMinimum",
                make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, _obj, "type", num_type);

    } else if constexpr (std::is_same_v<T, ValidationType::Maximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "maximum", make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, _obj, "type", num_type);

    } else if constexpr (std::is_same_v<T, ValidationType::Minimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "minimum", make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, _obj, "type", num_type);

    } else if constexpr (std::is_same_v<T, ValidationType::EqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      JsonDomNode* max_obj = _ctx.doc.alloc_object();
      add_field(_ctx.doc, max_obj, "maximum",
                make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, max_obj, "type", num_type);
      _ctx.doc.arr_push(arr, max_obj);
      JsonDomNode* min_obj = _ctx.doc.alloc_object();
      add_field(_ctx.doc, min_obj, "minimum",
                make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, min_obj, "type", num_type);
      _ctx.doc.arr_push(arr, min_obj);
      add_field(_ctx.doc, _obj, "allOf", arr);

    } else if constexpr (std::is_same_v<T, ValidationType::NotEqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      JsonDomNode* max_obj = _ctx.doc.alloc_object();
      add_field(_ctx.doc, max_obj, "exclusiveMaximum",
                make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, max_obj, "type", num_type);
      _ctx.doc.arr_push(arr, max_obj);
      JsonDomNode* min_obj = _ctx.doc.alloc_object();
      add_field(_ctx.doc, min_obj, "exclusiveMinimum",
                make_num_limit(_ctx.doc, _v.value_));
      add_str_field(_ctx.doc, min_obj, "type", num_type);
      _ctx.doc.arr_push(arr, min_obj);
      add_field(_ctx.doc, _obj, "anyOf", arr);

    } else {
      static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
    }
  });
}

void emit_type_fields(EmitContext& _ctx, JsonDomNode* _obj,
                      const parsing::schema::Type& _type,
                      const Annotations& _ann, const SizeBounds& _bounds,
                      const bool _is_root_pos) {
  using Type = parsing::schema::Type;
  _type.variant_.visit([&](const auto& _t) {
    using T = std::remove_cvref_t<decltype(_t)>;
    if constexpr (std::is_same_v<T, Type::Any>) {
      emit_annotations(_ctx.doc, _obj, _ann);

    } else if constexpr (std::is_same_v<T, Type::Boolean>) {
      emit_annotations(_ctx.doc, _obj, _ann);
      add_str_field(_ctx.doc, _obj, "type", "boolean");

    } else if constexpr (std::is_same_v<T, Type::BoundedInteger>) {
      add_str_field(_ctx.doc, _obj, "type", "integer");
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "minimum", _ctx.doc.alloc_int(_t.minimum_));
      add_field(_ctx.doc, _obj, "maximum", _ctx.doc.alloc_uint(_t.maximum_));

    } else if constexpr (std::is_same_v<T, Type::Int32> ||
                         std::is_same_v<T, Type::Int64> ||
                         std::is_same_v<T, Type::UInt32> ||
                         std::is_same_v<T, Type::UInt64> ||
                         std::is_same_v<T, Type::Integer>) {
      if constexpr (std::is_same_v<T, Type::Int64> ||
                    std::is_same_v<T, Type::UInt64>) {
        if (emit_decimal(_ctx, _obj, _type, _ann)) return;
      }
      add_str_field(_ctx.doc, _obj, "type", "integer");
      emit_annotations(_ctx.doc, _obj, _ann);

    } else if constexpr (std::is_same_v<T, Type::Float> ||
                         std::is_same_v<T, Type::Double>) {
      add_str_field(_ctx.doc, _obj, "type", "number");
      emit_annotations(_ctx.doc, _obj, _ann);

    } else if constexpr (std::is_same_v<T, Type::String> ||
                         std::is_same_v<T, Type::Vectorstring>) {
      add_str_field(_ctx.doc, _obj, "type", "string");
      emit_annotations(_ctx.doc, _obj, _ann);
      if (_bounds.min_size.has_value()) {
        add_field(
            _ctx.doc, _obj, "minLength",
            _ctx.doc.alloc_uint(static_cast<std::uint64_t>(*_bounds.min_size)));
      }
      if (_bounds.max_size.has_value()) {
        add_field(
            _ctx.doc, _obj, "maxLength",
            _ctx.doc.alloc_uint(static_cast<std::uint64_t>(*_bounds.max_size)));
      }

    } else if constexpr (std::is_same_v<T, Type::Bytestring>) {
      add_str_field(_ctx.doc, _obj, "type", "string");
      emit_annotations(_ctx.doc, _obj, _ann);
      add_str_field(_ctx.doc, _obj, "contentEncoding", "base64");

    } else if constexpr (std::is_same_v<T, Type::AnyOf>) {
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      for (const auto& t : _t.types_) {
        _ctx.doc.arr_push(arr, emit_type_object(_ctx, t, {}, {}, false));
      }
      if (_t.mutually_exclusive_) {
        add_field(_ctx.doc, _obj, "oneOf", arr);
      } else {
        add_field(_ctx.doc, _obj, "anyOf", arr);
      }

    } else if constexpr (std::is_same_v<T, Type::DefaultVal>) {
      Annotations next = _ann;
      if (next.default_value == nullptr && _t.default_value_.has_value()) {
        next.default_value = &*_t.default_value_;
      }
      emit_type_fields(_ctx, _obj, *_t.type_, next, _bounds, _is_root_pos);

    } else if constexpr (std::is_same_v<T, Type::Deprecated>) {
      Annotations next = _ann;
      if (next.description == nullptr && _t.description_.has_value()) {
        next.description = &*_t.description_;
      }
      next.deprecated = true;
      if (next.deprecation_message == nullptr) {
        next.deprecation_message = &_t.deprecation_message_;
      }
      emit_type_fields(_ctx, _obj, *_t.type_, next, _bounds, _is_root_pos);

    } else if constexpr (std::is_same_v<T, Type::Description>) {
      Annotations next = _ann;
      if (next.description == nullptr) {
        next.description = &_t.description_;
      }
      emit_type_fields(_ctx, _obj, *_t.type_, next, _bounds, _is_root_pos);

    } else if constexpr (std::is_same_v<T, Type::FixedSizeTypedArray>) {
      add_str_field(_ctx.doc, _obj, "type", "array");
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "items",
                emit_type_object(_ctx, *_t.type_, {}, {}, false));
      add_field(_ctx.doc, _obj, "minItems",
                _ctx.doc.alloc_uint(static_cast<std::uint64_t>(_t.size_)));
      add_field(_ctx.doc, _obj, "maxItems",
                _ctx.doc.alloc_uint(static_cast<std::uint64_t>(_t.size_)));

    } else if constexpr (std::is_same_v<T, Type::Literal>) {
      add_str_field(_ctx.doc, _obj, "type", "string");
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* vals = _ctx.doc.alloc_array();
      for (const auto& s : _t.values_) {
        _ctx.doc.arr_push(vals, _ctx.doc.alloc_string(s));
      }
      add_field(_ctx.doc, _obj, "enum", vals);

    } else if constexpr (std::is_same_v<T, Type::DescribedLiteral>) {
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      for (const auto& val : _t.values_) {
        JsonDomNode* item = _ctx.doc.alloc_object();
        if (!val.description_.empty()) {
          add_str_field(_ctx.doc, item, "description", val.description_);
        }
        add_str_field(_ctx.doc, item, "const", val.value_);
        _ctx.doc.arr_push(arr, item);
      }
      add_field(_ctx.doc, _obj, "oneOf", arr);

    } else if constexpr (std::is_same_v<T, Type::Object>) {
      add_str_field(_ctx.doc, _obj, "type", "object");
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* props = _ctx.doc.alloc_object();
      JsonDomNode* req = _ctx.doc.alloc_array();
      for (const auto& [k, v] : _t.types_) {
        add_field(_ctx.doc, props, k, emit_type_object(_ctx, v, {}, {}, false));
        const bool is_req =
            _ctx.options.all_properties_required ||
            (!_ctx.no_required &&
             (_t.all_required_ ? !is_default_val(v) : !is_optional(v)));
        if (is_req) {
          _ctx.doc.arr_push(req, _ctx.doc.alloc_string(k));
        }
      }
      add_field(_ctx.doc, _obj, "properties", props);
      if (req->arr_size() > 0U || !_ctx.options.omit_empty_required) {
        add_field(_ctx.doc, _obj, "required", req);
      }
      if (_ctx.options.force_additional_properties_false) {
        add_field(_ctx.doc, _obj, "additionalProperties",
                  _ctx.doc.alloc_bool(false));
      } else {
        _t.additional_properties_.visit([&](const auto& _a) {
          using A = std::remove_cvref_t<decltype(_a)>;
          if constexpr (std::is_same_v<A, bool>) {
            add_field(_ctx.doc, _obj, "additionalProperties",
                      _ctx.doc.alloc_bool(_a));
          } else {
            if (_a) {
              add_field(_ctx.doc, _obj, "additionalProperties",
                        emit_type_object(_ctx, *_a, {}, {}, false));
            }
          }
        });
      }

    } else if constexpr (std::is_same_v<T, Type::Omittable> ||
                         std::is_same_v<T, Type::Present>) {
      emit_type_fields(_ctx, _obj, *_t.type_, _ann, _bounds, _is_root_pos);

    } else if constexpr (std::is_same_v<T, Type::Optional>) {
      if (_ctx.options.optional_style == OptionalStyle::unwrapped) {
        emit_type_fields(_ctx, _obj, *_t.type_, _ann, _bounds, _is_root_pos);
        return;
      }

      JsonDomNode* inner = emit_type_object(_ctx, *_t.type_, {}, _bounds, false);

      if (_ctx.options.optional_style == OptionalStyle::nullable_type_array &&
          can_emit_nullable_type_array(inner)) {
        emit_nullable_type_array(_ctx.doc, _obj, inner, _ann);
        return;
      }

      if (inner->obj_size() == 1U && inner->obj_head()->key_sv() == "anyOf" &&
          inner->obj_head()->val->is_arr()) {
        JsonDomNode* any_of_arr = inner->obj_head()->val;
        bool has_null = false;
        for (const auto* it = any_of_arr->arr_head(); it; it = it->next) {
          const JsonDomNode* branch = it->val;
          if (branch && branch->is_obj()) {
            for (const auto* kv = branch->obj_head(); kv; kv = kv->next) {
              if (kv->key_sv() == "type" && kv->val && kv->val->is_str() &&
                  kv->val->as_str() == "null") {
                has_null = true;
                break;
              }
            }
            if (has_null) break;
          }
        }
        if (!has_null) {
          JsonDomNode* null_obj = _ctx.doc.alloc_object();
          add_str_field(_ctx.doc, null_obj, "type", "null");
          _ctx.doc.arr_push(any_of_arr, null_obj);
        }
        emit_annotations(_ctx.doc, _obj, _ann);
        add_field(_ctx.doc, _obj, "anyOf", any_of_arr);
        return;
      }
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* arr = _ctx.doc.alloc_array();
      _ctx.doc.arr_push(arr, inner);
      JsonDomNode* null_obj = _ctx.doc.alloc_object();
      add_str_field(_ctx.doc, null_obj, "type", "null");
      _ctx.doc.arr_push(arr, null_obj);
      add_field(_ctx.doc, _obj, "anyOf", arr);

    } else if constexpr (std::is_same_v<T, Type::Reference>) {
      const bool want_inline =
          (_ctx.options.inline_defs == InlineDefs::all_acyclic) ||
          (_ctx.options.inline_defs == InlineDefs::root && _is_root_pos);
      if (want_inline && !_ctx.is_visiting(_t.name_) &&
          _ctx.inline_expansions < EmitContext::kMaxInlineExpansions) {
        if (const auto it = _ctx.definitions.find(_t.name_);
            it != _ctx.definitions.end()) {
          ++_ctx.inline_expansions;
          _ctx.visiting.push_back(it->first);
          emit_type_fields(_ctx, _obj, it->second, _ann, _bounds, false);
          _ctx.visiting.pop_back();
          return;
        }
      }
      if (const auto it = _ctx.definitions.find(_t.name_);
          it != _ctx.definitions.end()) {
        _ctx.referenced_defs.insert(it->first);
      }
      const std::string ref_str = "#/$defs/" + _t.name_;
      if (_ctx.options.no_ref_siblings && has_annotations(_ann)) {
        emit_annotations(_ctx.doc, _obj, _ann);
        JsonDomNode* arr = _ctx.doc.alloc_array();
        JsonDomNode* ref_obj = _ctx.doc.alloc_object();
        add_str_field(_ctx.doc, ref_obj, "$ref", ref_str);
        _ctx.doc.arr_push(arr, ref_obj);
        add_field(_ctx.doc, _obj, "anyOf", arr);
      } else {
        add_str_field(_ctx.doc, _obj, "$ref", ref_str);
        emit_annotations(_ctx.doc, _obj, _ann);
      }

    } else if constexpr (std::is_same_v<T, Type::StringMap>) {
      add_str_field(_ctx.doc, _obj, "type", "object");
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "additionalProperties",
                emit_type_object(_ctx, *_t.value_type_, {}, {}, false));
      if (_bounds.min_size.has_value()) {
        add_field(
            _ctx.doc, _obj, "minProperties",
            _ctx.doc.alloc_uint(static_cast<std::uint64_t>(*_bounds.min_size)));
      }
      if (_bounds.max_size.has_value()) {
        add_field(
            _ctx.doc, _obj, "maxProperties",
            _ctx.doc.alloc_uint(static_cast<std::uint64_t>(*_bounds.max_size)));
      }

    } else if constexpr (std::is_same_v<T, Type::Tuple>) {
      add_str_field(_ctx.doc, _obj, "type", "array");
      emit_annotations(_ctx.doc, _obj, _ann);
      JsonDomNode* items = _ctx.doc.alloc_array();
      for (const auto& t : _t.types_) {
        _ctx.doc.arr_push(items, emit_type_object(_ctx, t, {}, {}, false));
      }
      add_field(_ctx.doc, _obj, "prefixItems", items);
      add_field(_ctx.doc, _obj, "items", _ctx.doc.alloc_bool(false));

    } else if constexpr (std::is_same_v<T, Type::TypedArray>) {
      add_str_field(_ctx.doc, _obj, "type", "array");
      emit_annotations(_ctx.doc, _obj, _ann);
      add_field(_ctx.doc, _obj, "items",
                emit_type_object(_ctx, *_t.type_, {}, {}, false));
      if (_bounds.min_size.has_value()) {
        add_field(
            _ctx.doc, _obj, "minItems",
            _ctx.doc.alloc_uint(static_cast<std::uint64_t>(*_bounds.min_size)));
      }
      if (_bounds.max_size.has_value()) {
        add_field(
            _ctx.doc, _obj, "maxItems",
            _ctx.doc.alloc_uint(static_cast<std::uint64_t>(*_bounds.max_size)));
      }

    } else if constexpr (std::is_same_v<T, Type::Validated>) {
      if (rfl::holds_alternative<Type::BoundedInteger>(_t.type_->variant_) &&
          !is_noop_validation(_t.validation_)) {
        emit_annotations(_ctx.doc, _obj, _ann);
        JsonDomNode* arr = _ctx.doc.alloc_array();
        _ctx.doc.arr_push(arr,
                          emit_type_object(_ctx, *_t.type_, {}, {}, false));
        _ctx.doc.arr_push(
            arr, emit_validation_object(_ctx, *_t.type_, _t.validation_, {}, {},
                                        false));
        add_field(_ctx.doc, _obj, "allOf", arr);
      } else {
        emit_validation_fields(_ctx, _obj, *_t.type_, _t.validation_, _ann,
                               _bounds, _is_root_pos);
      }

    } else {
      static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
    }
  });
}

}  // namespace

}  // namespace internal

std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema,
    const SchemaOptions& _options, const bool _no_required) {
  internal::JsonDomDoc doc;
  internal::JsonDomNode* root_obj = doc.alloc_object();
  doc.root = root_obj;

  if (!_options.omit_schema_keyword) {
    internal::add_str_field(doc, root_obj, "$schema",
                            "https://json-schema.org/draft/2020-12/schema");
  }
  if (!_options.comment.empty()) {
    internal::add_str_field(doc, root_obj, "$comment", _options.comment);
  }

  internal::EmitContext ctx{
      .doc = doc,
      .definitions = internal_schema.definitions_,
      .options = _options,
      .no_required = _no_required,
  };

  internal::emit_type_fields(ctx, root_obj, internal_schema.root_, {}, {},
                             /*is_root_pos=*/true);

  if (_options.inline_defs == InlineDefs::none) {
    internal::JsonDomNode* defs = doc.alloc_object();
    for (const auto& [k, v] : internal_schema.definitions_) {
      internal::add_field(
          doc, defs, k,
          internal::emit_type_object(ctx, v, {}, {}, /*is_root_pos=*/false));
    }
    if (defs->obj_size() > 0U || !_options.omit_empty_defs) {
      internal::add_field(doc, root_obj, "$defs", defs);
    }
  } else {
    std::map<std::string_view, internal::JsonDomNode*> emitted_defs;
    for (;;) {
      std::vector<std::string_view> pending;
      for (const auto name : ctx.referenced_defs) {
        if (emitted_defs.find(name) == emitted_defs.end()) {
          pending.push_back(name);
        }
      }
      if (pending.empty()) break;
      for (const auto name : pending) {
        const auto it = internal_schema.definitions_.find(std::string(name));
        if (it == internal_schema.definitions_.end()) {
          emitted_defs.emplace(name, nullptr);
          continue;
        }
        ctx.visiting.push_back(it->first);
        internal::JsonDomNode* def_node = internal::emit_type_object(
            ctx, it->second, {}, {}, /*is_root_pos=*/false);
        ctx.visiting.pop_back();
        emitted_defs.emplace(it->first, def_node);
      }
    }
    internal::JsonDomNode* defs = doc.alloc_object();
    for (const auto& [k, node] : emitted_defs) {
      if (node != nullptr) {
        internal::add_field(doc, defs, k, node);
      }
    }
    if (defs->obj_size() > 0U || !_options.omit_empty_defs) {
      internal::add_field(doc, root_obj, "$defs", defs);
    }
  }

  return internal::write_doc_to_string(&doc, _options.write_flags);
}

std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema, const WriteFlag _flag,
    const bool _no_required, const std::string& comment) {
  SchemaOptions options;
  options.write_flags = _flag;
  options.comment = comment;
  return to_schema_internal_schema(internal_schema, options, _no_required);
}

}  // namespace rfl::json
