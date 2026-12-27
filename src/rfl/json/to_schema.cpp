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
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "rfl/Generic.hpp"
#include "rfl/Variant.hpp"
#include "rfl/always_false.hpp"
#include "rfl/json/SchemaOptions.hpp"
#include "rfl/json/Writer.hpp"
#include "rfl/parsing/Parent.hpp"

namespace rfl::json {

namespace internal {

namespace {

using SchemaParent = parsing::Parent<Writer>;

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
  const Writer& w;
  const std::map<std::string, parsing::schema::Type>& definitions;
  const SchemaOptions& options;
  std::vector<std::string_view> visiting{};
  std::map<std::string_view, const parsing::schema::Type*> referenced_defs{};
  std::size_t inline_expansions = 0;
  bool record_refs = true;
  static constexpr std::size_t kMaxInlineExpansions = 1024;

  bool is_visiting(const std::string_view _name) const noexcept {
    for (const auto v : visiting) {
      if (v == _name) return true;
    }
    return false;
  }
};

void emit_type_keyword(const Writer& _w, Writer::OutputObjectType* _obj,
                       const std::string_view _type_str,
                       const bool _nullable_type) {
  if (_nullable_type) {
    auto arr = _w.add_array_to_object("type", 2, _obj);
    _w.add_value_to_array(_type_str, &arr);
    _w.add_value_to_array(std::string_view("null"), &arr);
    _w.end_array(&arr);
  } else {
    _w.add_value_to_object("type", _type_str, _obj);
  }
}

void add_num_limit_field(
    const Writer& _w, Writer::OutputObjectType* _obj,
    const std::string_view _key,
    const parsing::schema::ValidationType::BoundValue& _limit) {
  _limit.visit([&](const auto _v) {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, double>) {
      _w.add_value_to_object(_key, _v, _obj);
    } else if constexpr (std::is_same_v<T, std::uint64_t>) {
      _w.add_value_to_object(_key, _v, _obj);
    } else {
      _w.add_value_to_object(_key, static_cast<std::int64_t>(_v), _obj);
    }
  });
}

template <class ParentType>
void emit_generic(const Writer& _w, const Generic& _g,
                  const ParentType& _parent) {
  std::visit(
      [&](const auto& _v) {
        using T = std::remove_cvref_t<decltype(_v)>;
        if constexpr (std::is_same_v<T, std::nullopt_t>) {
          SchemaParent::add_null(_w, _parent);
        } else if constexpr (std::is_same_v<T, bool> ||
                             std::is_same_v<T, std::int64_t> ||
                             std::is_same_v<T, double>) {
          SchemaParent::add_value(_w, _v, _parent);
        } else if constexpr (std::is_same_v<T, std::string>) {
          SchemaParent::add_value(_w, std::string_view(_v), _parent);
        } else if constexpr (std::is_same_v<T, Generic::Object>) {
          auto obj = SchemaParent::add_object(_w, _v.size(), _parent);
          for (const auto& [k, val] : _v) {
            emit_generic(_w, val, SchemaParent::Object{k, &obj});
          }
          _w.end_object(&obj);
        } else if constexpr (std::is_same_v<T, Generic::Array>) {
          auto arr = SchemaParent::add_array(_w, _v.size(), _parent);
          for (const auto& elem : _v) {
            emit_generic(_w, elem, SchemaParent::Array{&arr});
          }
          _w.end_array(&arr);
        } else {
          static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
        }
      },
      _g.variant());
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

void emit_annotations(const Writer& _w, Writer::OutputObjectType* _obj,
                      const Annotations& _ann) {
  if (_ann.description != nullptr) {
    _w.add_value_to_object("description", std::string_view(*_ann.description),
                           _obj);
  }
  if (_ann.deprecated) {
    _w.add_value_to_object("deprecated", true, _obj);
  }
  if (_ann.deprecation_message != nullptr) {
    _w.add_value_to_object("deprecationMessage",
                           std::string_view(*_ann.deprecation_message), _obj);
  }
  if (_ann.default_value != nullptr) {
    emit_generic(_w, *_ann.default_value, SchemaParent::Object{"default", _obj});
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

/// Iteratively unwraps `ValidationType::AllOf` nodes containing at most one
/// active (non-noop) child. Returns `nullptr` when `_validation` is a no-op
/// (`AllOf{}` / `Size{AllOf{}}`), otherwise returns the innermost active
/// `ValidationType*` (which may still be an `AllOf` with >= 2 active children).
const parsing::schema::ValidationType* unwrap_single_active_all_of(
    const parsing::schema::ValidationType& _validation) {
  using ValidationType = parsing::schema::ValidationType;
  const ValidationType* cur = &_validation;
  while (true) {
    if (const auto* all =
            rfl::get_if<ValidationType::AllOf>(&cur->variant_)) {
      const ValidationType* only = nullptr;
      std::size_t active = 0;
      for (const auto& sub : all->types_) {
        if (!is_noop_validation(sub)) {
          only = &sub;
          ++active;
          if (active > 1U) {
            return cur;
          }
        }
      }
      if (active == 0U) {
        return nullptr;
      }
      cur = only;
    } else if (const auto* sz =
                   rfl::get_if<ValidationType::Size>(&cur->variant_)) {
      if (is_noop_validation(*sz->size_limit_)) {
        return nullptr;
      }
      return cur;
    } else {
      return cur;
    }
  }
}

std::vector<const parsing::schema::ValidationType*> collect_active_children(
    const parsing::schema::ValidationType::AllOf& _all) {
  std::vector<const parsing::schema::ValidationType*> active;
  active.reserve(_all.types_.size());
  for (const auto& child : _all.types_) {
    if (!is_noop_validation(child)) {
      active.push_back(&child);
    }
  }
  return active;
}

bool supports_size_validation(const parsing::schema::Type& _type) {
  using Type = parsing::schema::Type;
  using ValidationType = parsing::schema::ValidationType;
  const Type* cur = &_type;
  while (true) {
    const Type* next = nullptr;
    bool result = false;
    cur->variant_.visit([&](const auto& _t) {
      using T = std::remove_cvref_t<decltype(_t)>;
      if constexpr (std::is_same_v<T, Type::String> ||
                    std::is_same_v<T, Type::Vectorstring> ||
                    std::is_same_v<T, Type::TypedArray> ||
                    std::is_same_v<T, Type::StringMap>) {
        result = true;
      } else if constexpr (std::is_same_v<T, Type::DefaultVal> ||
                           std::is_same_v<T, Type::Deprecated> ||
                           std::is_same_v<T, Type::Description>) {
        next = _t.type_.get();
      } else if constexpr (std::is_same_v<T, Type::Validated>) {
        const ValidationType* active =
            unwrap_single_active_all_of(_t.validation_);
        if (active == nullptr) {
          next = _t.type_.get();
        } else if (const auto* sz = rfl::get_if<ValidationType::Size>(
                       &active->variant_)) {
          const ValidationType* lim =
              unwrap_single_active_all_of(*sz->size_limit_);
          if (lim == nullptr ||
              (!rfl::holds_alternative<ValidationType::AnyOf>(lim->variant_) &&
               !rfl::holds_alternative<ValidationType::AllOf>(lim->variant_))) {
            next = _t.type_.get();
          }
        }
      }
    });
    if (!next) {
      return result;
    }
    cur = next;
  }
}

/// Pure AST predicate determining whether `_type` emits a single simple
/// `"type": "<t>"` keyword without combinators (`anyOf`/`oneOf`/`allOf`),
/// `enum`, `const`, or non-inlined `$ref`, so `OptionalStyle::nullable_type_array`
/// can safely render `"type": ["<t>", "null"]` directly on the native Writer.
bool can_emit_nullable_type_array(EmitContext& _ctx,
                                  const parsing::schema::Type& _type,
                                  std::size_t _budget);

bool can_size_emit_nullable_type_array(
    EmitContext& _ctx, const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _size_limit, std::size_t _budget) {
  if (!supports_size_validation(_type)) {
    return can_emit_nullable_type_array(_ctx, _type, _budget);
  }
  using ValidationType = parsing::schema::ValidationType;
  const ValidationType* active = unwrap_single_active_all_of(_size_limit);
  if (active != nullptr &&
      (rfl::holds_alternative<ValidationType::AnyOf>(active->variant_) ||
       rfl::holds_alternative<ValidationType::AllOf>(active->variant_))) {
    return false;
  }
  return can_emit_nullable_type_array(_ctx, _type, _budget);
}

bool can_validation_emit_nullable_type_array(
    EmitContext& _ctx, const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation, std::size_t _budget) {
  using ValidationType = parsing::schema::ValidationType;
  const ValidationType* active = unwrap_single_active_all_of(_validation);
  if (active == nullptr) {
    return can_emit_nullable_type_array(_ctx, _type, _budget);
  }
  return active->variant_.visit([&](const auto& _v) -> bool {
    using V = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<V, ValidationType::AllOf> ||
                  std::is_same_v<V, ValidationType::AnyOf> ||
                  std::is_same_v<V, ValidationType::OneOf> ||
                  std::is_same_v<V, ValidationType::EqualTo> ||
                  std::is_same_v<V, ValidationType::NotEqualTo>) {
      return false;
    } else if constexpr (std::is_same_v<V, ValidationType::Size>) {
      return can_size_emit_nullable_type_array(_ctx, _type, *_v.size_limit_,
                                               _budget);
    } else {
      // Regex, Minimum, Maximum, ExclusiveMinimum, ExclusiveMaximum emit a
      // single scalar "type" keyword alongside the constraint.
      return true;
    }
  });
}

bool can_emit_nullable_type_array(EmitContext& _ctx,
                                  const parsing::schema::Type& _type,
                                  std::size_t _budget) {
  using Type = parsing::schema::Type;
  return _type.variant_.visit([&](const auto& _t) -> bool {
    using T = std::remove_cvref_t<decltype(_t)>;
    if constexpr (std::is_same_v<T, Type::Boolean> ||
                  std::is_same_v<T, Type::BoundedInteger> ||
                  std::is_same_v<T, Type::Int32> ||
                  std::is_same_v<T, Type::Int64> ||
                  std::is_same_v<T, Type::UInt32> ||
                  std::is_same_v<T, Type::UInt64> ||
                  std::is_same_v<T, Type::Integer> ||
                  std::is_same_v<T, Type::Float> ||
                  std::is_same_v<T, Type::Double> ||
                  std::is_same_v<T, Type::String> ||
                  std::is_same_v<T, Type::Vectorstring> ||
                  std::is_same_v<T, Type::Bytestring> ||
                  std::is_same_v<T, Type::FixedSizeTypedArray> ||
                  std::is_same_v<T, Type::Object> ||
                  std::is_same_v<T, Type::StringMap> ||
                  std::is_same_v<T, Type::Tuple> ||
                  std::is_same_v<T, Type::TypedArray>) {
      return true;
    } else if constexpr (std::is_same_v<T, Type::DefaultVal> ||
                         std::is_same_v<T, Type::Deprecated> ||
                         std::is_same_v<T, Type::Description> ||
                         std::is_same_v<T, Type::Optional>) {
      return can_emit_nullable_type_array(_ctx, *_t.type_, _budget);
    } else if constexpr (std::is_same_v<T, Type::Reference>) {
      if (_ctx.options.inline_defs == InlineDefs::all_acyclic &&
          !_ctx.is_visiting(_t.name_) &&
          _budget < EmitContext::kMaxInlineExpansions) {
        if (const auto it = _ctx.definitions.find(_t.name_);
            it != _ctx.definitions.end()) {
          _ctx.visiting.push_back(it->first);
          const bool ok =
              can_emit_nullable_type_array(_ctx, it->second, _budget + 1U);
          _ctx.visiting.pop_back();
          return ok;
        }
      }
      return false;
    } else if constexpr (std::is_same_v<T, Type::Validated>) {
      if (rfl::holds_alternative<Type::BoundedInteger>(_t.type_->variant_) &&
          !is_noop_validation(_t.validation_)) {
        return false;
      }
      return can_validation_emit_nullable_type_array(_ctx, *_t.type_,
                                                     _t.validation_, _budget);
    } else {
      // Type::Any, Type::AnyOf, Type::Literal, Type::DescribedLiteral
      return false;
    }
  });
}

void emit_type_fields(EmitContext& _ctx, Writer::OutputObjectType* _obj,
                      const parsing::schema::Type& _type,
                      const Annotations& _ann, const SizeBounds& _bounds,
                      const bool _is_root_pos,
                      const bool _nullable_type = false);

void emit_type_object_to_object(EmitContext& _ctx,
                                Writer::OutputObjectType* _parent,
                                const std::string_view _key,
                                const parsing::schema::Type& _type,
                                const Annotations& _ann,
                                const SizeBounds& _bounds,
                                const bool _is_root_pos) {
  auto obj = _ctx.w.add_object_to_object(_key, 0, _parent);
  emit_type_fields(_ctx, &obj, _type, _ann, _bounds, _is_root_pos, false);
  _ctx.w.end_object(&obj);
}

void emit_type_object_to_array(EmitContext& _ctx,
                               Writer::OutputArrayType* _parent,
                               const parsing::schema::Type& _type,
                               const Annotations& _ann,
                               const SizeBounds& _bounds) {
  auto obj = _ctx.w.add_object_to_array(0, _parent);
  emit_type_fields(_ctx, &obj, _type, _ann, _bounds, false, false);
  _ctx.w.end_object(&obj);
}

void emit_size_fields(EmitContext& _ctx, Writer::OutputObjectType* _obj,
                      const parsing::schema::Type& _type,
                      const parsing::schema::ValidationType& _size_limit,
                      const Annotations& _ann, const SizeBounds& _bounds,
                      const bool _is_root_pos, const bool _nullable_type) {
  if (!supports_size_validation(_type)) {
    emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos,
                     _nullable_type);
    return;
  }
  using ValidationType = parsing::schema::ValidationType;
  const ValidationType* active_lim = unwrap_single_active_all_of(_size_limit);
  if (active_lim == nullptr) {
    emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos,
                     _nullable_type);
    return;
  }
  active_lim->variant_.visit([&](const auto& _lim) {
    using V = std::remove_cvref_t<decltype(_lim)>;
    if constexpr (std::is_same_v<V, ValidationType::Minimum>) {
      SizeBounds next = _bounds;
      if (!next.min_size.has_value()) {
        next.min_size = variant_num_to_size(_lim.value_);
      }
      emit_type_fields(_ctx, _obj, _type, _ann, next, _is_root_pos,
                       _nullable_type);

    } else if constexpr (std::is_same_v<V, ValidationType::Maximum>) {
      SizeBounds next = _bounds;
      if (!next.max_size.has_value()) {
        next.max_size = variant_num_to_size(_lim.value_);
      }
      emit_type_fields(_ctx, _obj, _type, _ann, next, _is_root_pos,
                       _nullable_type);

    } else if constexpr (std::is_same_v<V, ValidationType::EqualTo>) {
      SizeBounds next = _bounds;
      const auto s = variant_num_to_size(_lim.value_);
      if (!next.min_size.has_value()) {
        next.min_size = s;
      }
      if (!next.max_size.has_value()) {
        next.max_size = s;
      }
      emit_type_fields(_ctx, _obj, _type, _ann, next, _is_root_pos,
                       _nullable_type);

    } else if constexpr (std::is_same_v<V, ValidationType::AnyOf>) {
      emit_annotations(_ctx.w, _obj, _ann);
      auto arr = _ctx.w.add_array_to_object("anyOf", _lim.types_.size(), _obj);
      for (const auto& limiter : _lim.types_) {
        auto item = _ctx.w.add_object_to_array(0, &arr);
        emit_size_fields(_ctx, &item, _type, limiter, {}, {}, false, false);
        _ctx.w.end_object(&item);
      }
      _ctx.w.end_array(&arr);

    } else if constexpr (std::is_same_v<V, ValidationType::AllOf>) {
      const auto active = collect_active_children(_lim);
      emit_annotations(_ctx.w, _obj, _ann);
      auto arr = _ctx.w.add_array_to_object("allOf", active.size(), _obj);
      for (const auto* limiter : active) {
        auto item = _ctx.w.add_object_to_array(0, &arr);
        emit_size_fields(_ctx, &item, _type, *limiter, {}, {}, false, false);
        _ctx.w.end_object(&item);
      }
      _ctx.w.end_array(&arr);

    } else {
      emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos,
                       _nullable_type);
    }
  });
}

void emit_validation_fields(
    EmitContext& _ctx, Writer::OutputObjectType* _obj,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds, const bool _is_root_pos,
    const bool _nullable_type);

void emit_validation_object_to_array(
    EmitContext& _ctx, Writer::OutputArrayType* _parent,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds) {
  auto obj = _ctx.w.add_object_to_array(0, _parent);
  emit_validation_fields(_ctx, &obj, _type, _validation_type, _ann, _bounds,
                         false, false);
  _ctx.w.end_object(&obj);
}

void emit_validation_fields(
    EmitContext& _ctx, Writer::OutputObjectType* _obj,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds, const bool _is_root_pos,
    const bool _nullable_type) {
  using ValidationType = parsing::schema::ValidationType;
  const ValidationType* active_val =
      unwrap_single_active_all_of(_validation_type);
  if (active_val == nullptr) {
    emit_type_fields(_ctx, _obj, _type, _ann, _bounds, _is_root_pos,
                     _nullable_type);
    return;
  }
  active_val->variant_.visit([&](const auto& _v) {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, ValidationType::AllOf>) {
      const auto active = collect_active_children(_v);
      emit_annotations(_ctx.w, _obj, _ann);
      auto arr = _ctx.w.add_array_to_object("allOf", active.size(), _obj);
      for (const auto* t : active) {
        emit_validation_object_to_array(_ctx, &arr, _type, *t, {}, {});
      }
      _ctx.w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::AnyOf>) {
      emit_annotations(_ctx.w, _obj, _ann);
      auto arr = _ctx.w.add_array_to_object("anyOf", _v.types_.size(), _obj);
      for (const auto& t : _v.types_) {
        emit_validation_object_to_array(_ctx, &arr, _type, t, {}, {});
      }
      _ctx.w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::OneOf>) {
      emit_annotations(_ctx.w, _obj, _ann);
      auto arr = _ctx.w.add_array_to_object("oneOf", _v.types_.size(), _obj);
      for (const auto& t : _v.types_) {
        emit_validation_object_to_array(_ctx, &arr, _type, t, {}, {});
      }
      _ctx.w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::Regex>) {
      emit_type_keyword(_ctx.w, _obj, "string", _nullable_type);
      emit_annotations(_ctx.w, _obj, _ann);
      _ctx.w.add_value_to_object("pattern", std::string_view(_v.pattern_),
                                 _obj);

    } else if constexpr (std::is_same_v<T, ValidationType::Size>) {
      emit_size_fields(_ctx, _obj, _type, *_v.size_limit_, _ann, _bounds,
                       _is_root_pos, _nullable_type);

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMaximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.w, _obj, _ann);
      add_num_limit_field(_ctx.w, _obj, "exclusiveMaximum", _v.value_);
      emit_type_keyword(_ctx.w, _obj, num_type, _nullable_type);

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMinimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.w, _obj, _ann);
      add_num_limit_field(_ctx.w, _obj, "exclusiveMinimum", _v.value_);
      emit_type_keyword(_ctx.w, _obj, num_type, _nullable_type);

    } else if constexpr (std::is_same_v<T, ValidationType::Maximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.w, _obj, _ann);
      add_num_limit_field(_ctx.w, _obj, "maximum", _v.value_);
      emit_type_keyword(_ctx.w, _obj, num_type, _nullable_type);

    } else if constexpr (std::is_same_v<T, ValidationType::Minimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.w, _obj, _ann);
      add_num_limit_field(_ctx.w, _obj, "minimum", _v.value_);
      emit_type_keyword(_ctx.w, _obj, num_type, _nullable_type);

    } else if constexpr (std::is_same_v<T, ValidationType::EqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.w, _obj, _ann);
      auto arr = _ctx.w.add_array_to_object("allOf", 2, _obj);
      {
        auto max_obj = _ctx.w.add_object_to_array(2, &arr);
        add_num_limit_field(_ctx.w, &max_obj, "maximum", _v.value_);
        _ctx.w.add_value_to_object("type", num_type, &max_obj);
        _ctx.w.end_object(&max_obj);
      }
      {
        auto min_obj = _ctx.w.add_object_to_array(2, &arr);
        add_num_limit_field(_ctx.w, &min_obj, "minimum", _v.value_);
        _ctx.w.add_value_to_object("type", num_type, &min_obj);
        _ctx.w.end_object(&min_obj);
      }
      _ctx.w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::NotEqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_ctx.w, _obj, _ann);
      auto arr = _ctx.w.add_array_to_object("anyOf", 2, _obj);
      {
        auto max_obj = _ctx.w.add_object_to_array(2, &arr);
        add_num_limit_field(_ctx.w, &max_obj, "exclusiveMaximum", _v.value_);
        _ctx.w.add_value_to_object("type", num_type, &max_obj);
        _ctx.w.end_object(&max_obj);
      }
      {
        auto min_obj = _ctx.w.add_object_to_array(2, &arr);
        add_num_limit_field(_ctx.w, &min_obj, "exclusiveMinimum", _v.value_);
        _ctx.w.add_value_to_object("type", num_type, &min_obj);
        _ctx.w.end_object(&min_obj);
      }
      _ctx.w.end_array(&arr);

    } else {
      static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
    }
  });
}

/// Emits the `anyOf` branches for `Type::Optional` directly into `_arr`,
/// flattening bare single-key `{"anyOf":[...]}` inner schemas and avoiding
/// duplicate `{"type":"null"}` entries for nested `Type::Optional` without
/// building any intermediate JSON DOM.
/// Returns `true` iff `{"type":"null"}` was already emitted into `_arr`.
bool emit_optional_anyof_branches(EmitContext& _ctx,
                                  Writer::OutputArrayType* _arr,
                                  const parsing::schema::Type& _inner,
                                  const SizeBounds& _bounds) {
  using Type = parsing::schema::Type;
  using ValidationType = parsing::schema::ValidationType;

  const Type* cur = &_inner;
  while (true) {
    const Type* next = nullptr;
    bool handled = false;
    bool has_null = false;

    cur->variant_.visit([&](const auto& _t) {
      using T = std::remove_cvref_t<decltype(_t)>;
      if constexpr (std::is_same_v<T, Type::DefaultVal>) {
        if (!_t.default_value_.has_value()) {
          next = _t.type_.get();
        }
      } else if constexpr (std::is_same_v<T, Type::Optional>) {
        if (!emit_optional_anyof_branches(_ctx, _arr, *_t.type_, _bounds)) {
          auto null_obj = _ctx.w.add_object_to_array(1, _arr);
          _ctx.w.add_value_to_object("type", std::string_view("null"),
                                     &null_obj);
          _ctx.w.end_object(&null_obj);
        }
        handled = true;
        has_null = true;
      } else if constexpr (std::is_same_v<T, Type::AnyOf>) {
        if (!_t.mutually_exclusive_) {
          for (const auto& branch : _t.types_) {
            emit_type_object_to_array(_ctx, _arr, branch, {}, {});
          }
          handled = true;
          has_null = false;
        }
      } else if constexpr (std::is_same_v<T, Type::Reference>) {
        if (_ctx.options.inline_defs == InlineDefs::all_acyclic &&
            !_ctx.is_visiting(_t.name_) &&
            _ctx.inline_expansions < EmitContext::kMaxInlineExpansions) {
          if (const auto it = _ctx.definitions.find(_t.name_);
              it != _ctx.definitions.end()) {
            ++_ctx.inline_expansions;
            _ctx.visiting.push_back(it->first);
            has_null = emit_optional_anyof_branches(_ctx, _arr, it->second,
                                                    _bounds);
            _ctx.visiting.pop_back();
            handled = true;
          }
        }
      } else if constexpr (std::is_same_v<T, Type::Validated>) {
        const ValidationType* active_val =
            unwrap_single_active_all_of(_t.validation_);
        if (active_val == nullptr) {
          next = _t.type_.get();
        } else if (!rfl::holds_alternative<Type::BoundedInteger>(
                       _t.type_->variant_)) {
          active_val->variant_.visit([&](const auto& _v) {
            using V = std::remove_cvref_t<decltype(_v)>;
            if constexpr (std::is_same_v<V, ValidationType::AnyOf>) {
              for (const auto& sub : _v.types_) {
                emit_validation_object_to_array(_ctx, _arr, *_t.type_, sub, {},
                                                {});
              }
              handled = true;
              has_null = false;
            } else if constexpr (std::is_same_v<V,
                                                ValidationType::NotEqualTo>) {
              const auto num_type = numeric_type_to_string(*_t.type_);
              {
                auto max_obj = _ctx.w.add_object_to_array(2, _arr);
                add_num_limit_field(_ctx.w, &max_obj, "exclusiveMaximum",
                                    _v.value_);
                _ctx.w.add_value_to_object("type", num_type, &max_obj);
                _ctx.w.end_object(&max_obj);
              }
              {
                auto min_obj = _ctx.w.add_object_to_array(2, _arr);
                add_num_limit_field(_ctx.w, &min_obj, "exclusiveMinimum",
                                    _v.value_);
                _ctx.w.add_value_to_object("type", num_type, &min_obj);
                _ctx.w.end_object(&min_obj);
              }
              handled = true;
              has_null = false;
            } else if constexpr (std::is_same_v<V, ValidationType::Size>) {
              if (!supports_size_validation(*_t.type_)) {
                next = _t.type_.get();
              } else if (const ValidationType* active_lim =
                             unwrap_single_active_all_of(*_v.size_limit_);
                         active_lim == nullptr) {
                next = _t.type_.get();
              } else if (const auto* sz_any =
                             rfl::get_if<ValidationType::AnyOf>(
                                 &active_lim->variant_)) {
                for (const auto& limiter : sz_any->types_) {
                  auto item = _ctx.w.add_object_to_array(0, _arr);
                  emit_size_fields(_ctx, &item, *_t.type_, limiter, {}, {},
                                   false, false);
                  _ctx.w.end_object(&item);
                }
                handled = true;
                has_null = false;
              }
            }
          });
        }
      }
    });

    if (handled) {
      return has_null;
    }
    if (!next) {
      emit_type_object_to_array(_ctx, _arr, _inner, {}, _bounds);
      return false;
    }
    cur = next;
  }
}

void emit_type_fields(EmitContext& _ctx, Writer::OutputObjectType* _obj,
                      const parsing::schema::Type& _type,
                      const Annotations& _ann, const SizeBounds& _bounds,
                      const bool _is_root_pos, const bool _nullable_type) {
  using Type = parsing::schema::Type;
  Annotations ann = _ann;
  bool is_root_pos = _is_root_pos;
  bool nullable_type = _nullable_type;
  const Type* cur = &_type;
  while (true) {
    const Type* next = nullptr;
    cur->variant_.visit([&](const auto& _t) {
      using T = std::remove_cvref_t<decltype(_t)>;
      if constexpr (std::is_same_v<T, Type::Any>) {
        emit_annotations(_ctx.w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::Boolean>) {
        emit_annotations(_ctx.w, _obj, ann);
        emit_type_keyword(_ctx.w, _obj, "boolean", nullable_type);

      } else if constexpr (std::is_same_v<T, Type::BoundedInteger>) {
        emit_type_keyword(_ctx.w, _obj, "integer", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        _ctx.w.add_value_to_object("minimum",
                                   static_cast<std::int64_t>(_t.minimum_),
                                   _obj);
        _ctx.w.add_value_to_object("maximum",
                                   static_cast<std::uint64_t>(_t.maximum_),
                                   _obj);

      } else if constexpr (std::is_same_v<T, Type::Int32> ||
                           std::is_same_v<T, Type::Int64> ||
                           std::is_same_v<T, Type::UInt32> ||
                           std::is_same_v<T, Type::UInt64> ||
                           std::is_same_v<T, Type::Integer>) {
        emit_type_keyword(_ctx.w, _obj, "integer", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::Float> ||
                           std::is_same_v<T, Type::Double>) {
        emit_type_keyword(_ctx.w, _obj, "number", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::String> ||
                           std::is_same_v<T, Type::Vectorstring>) {
        emit_type_keyword(_ctx.w, _obj, "string", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        if (_bounds.min_size.has_value()) {
          _ctx.w.add_value_to_object(
              "minLength", static_cast<std::uint64_t>(*_bounds.min_size), _obj);
        }
        if (_bounds.max_size.has_value()) {
          _ctx.w.add_value_to_object(
              "maxLength", static_cast<std::uint64_t>(*_bounds.max_size), _obj);
        }

      } else if constexpr (std::is_same_v<T, Type::Bytestring>) {
        emit_type_keyword(_ctx.w, _obj, "string", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        _ctx.w.add_value_to_object("contentEncoding",
                                   std::string_view("base64"), _obj);

      } else if constexpr (std::is_same_v<T, Type::Null>) {
        _ctx.w.add_value_to_object("type", std::string_view("null"), _obj);
        emit_annotations(_ctx.w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::AnyOf>) {
        emit_annotations(_ctx.w, _obj, ann);
        auto arr = _ctx.w.add_array_to_object(
            _t.mutually_exclusive_ ? std::string_view("oneOf")
                                   : std::string_view("anyOf"),
            _t.types_.size(), _obj);
        for (const auto& t : _t.types_) {
          emit_type_object_to_array(_ctx, &arr, t, {}, {});
        }
        _ctx.w.end_array(&arr);

      } else if constexpr (std::is_same_v<T, Type::DefaultVal>) {
        if (ann.default_value == nullptr && _t.default_value_.has_value()) {
          ann.default_value = &*_t.default_value_;
        }
        next = _t.type_.get();

      } else if constexpr (std::is_same_v<T, Type::Deprecated>) {
        if (ann.description == nullptr && _t.description_.has_value()) {
          ann.description = &*_t.description_;
        }
        ann.deprecated = true;
        if (ann.deprecation_message == nullptr) {
          ann.deprecation_message = &_t.deprecation_message_;
        }
        next = _t.type_.get();

      } else if constexpr (std::is_same_v<T, Type::Description>) {
        if (ann.description == nullptr) {
          ann.description = &_t.description_;
        }
        next = _t.type_.get();

      } else if constexpr (std::is_same_v<T, Type::FixedSizeTypedArray>) {
        emit_type_keyword(_ctx.w, _obj, "array", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        emit_type_object_to_object(_ctx, _obj, "items", *_t.type_, {}, {},
                                   false);
        _ctx.w.add_value_to_object("minItems",
                                   static_cast<std::uint64_t>(_t.size_), _obj);
        _ctx.w.add_value_to_object("maxItems",
                                   static_cast<std::uint64_t>(_t.size_), _obj);

      } else if constexpr (std::is_same_v<T, Type::Literal>) {
        emit_type_keyword(_ctx.w, _obj, "string", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        auto vals =
            _ctx.w.add_array_to_object("enum", _t.values_.size(), _obj);
        for (const auto& s : _t.values_) {
          _ctx.w.add_value_to_array(std::string_view(s), &vals);
        }
        _ctx.w.end_array(&vals);

      } else if constexpr (std::is_same_v<T, Type::DescribedLiteral>) {
        emit_annotations(_ctx.w, _obj, ann);
        auto arr =
            _ctx.w.add_array_to_object("oneOf", _t.values_.size(), _obj);
        for (const auto& val : _t.values_) {
          auto item = _ctx.w.add_object_to_array(0, &arr);
          if (!val.description_.empty()) {
            _ctx.w.add_value_to_object(
                "description", std::string_view(val.description_), &item);
          }
          _ctx.w.add_value_to_object("const", std::string_view(val.value_),
                                     &item);
          _ctx.w.end_object(&item);
        }
        _ctx.w.end_array(&arr);

      } else if constexpr (std::is_same_v<T, Type::Object>) {
        emit_type_keyword(_ctx.w, _obj, "object", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        {
          auto props =
              _ctx.w.add_object_to_object("properties", _t.types_.size(), _obj);
          for (const auto& [k, v] : _t.types_) {
            emit_type_object_to_object(_ctx, &props, k, v, {}, {}, false);
          }
          _ctx.w.end_object(&props);
        }
        if (_ctx.options.all_properties_required) {
          if (_t.types_.size() > 0U || !_ctx.options.omit_empty_required) {
            auto req =
                _ctx.w.add_array_to_object("required", _t.types_.size(), _obj);
            for (const auto& [k, _] : _t.types_) {
              _ctx.w.add_value_to_array(std::string_view(k), &req);
            }
            _ctx.w.end_array(&req);
          }
        } else if (!_t.required_.empty() || !_ctx.options.omit_empty_required) {
          auto req =
              _ctx.w.add_array_to_object("required", _t.required_.size(), _obj);
          for (const auto& k : _t.required_) {
            _ctx.w.add_value_to_array(std::string_view(k), &req);
          }
          _ctx.w.end_array(&req);
        }
        if (_ctx.options.force_additional_properties_false) {
          _ctx.w.add_value_to_object("additionalProperties", false, _obj);
        } else {
          _t.additional_properties_.visit([&](const auto& _a) {
            using A = std::remove_cvref_t<decltype(_a)>;
            if constexpr (std::is_same_v<A, bool>) {
              _ctx.w.add_value_to_object("additionalProperties", _a, _obj);
            } else {
              if (_a) {
                emit_type_object_to_object(_ctx, _obj, "additionalProperties",
                                           *_a, {}, {}, false);
              }
            }
          });
        }

      } else if constexpr (std::is_same_v<T, Type::Optional>) {
        if (_ctx.options.optional_style == OptionalStyle::unwrapped) {
          next = _t.type_.get();
        } else if (_ctx.options.optional_style ==
                       OptionalStyle::nullable_type_array &&
                   (nullable_type ||
                    can_emit_nullable_type_array(_ctx, *_t.type_,
                                                 _ctx.inline_expansions))) {
          nullable_type = true;
          is_root_pos = false;
          next = _t.type_.get();
        } else {
          emit_annotations(_ctx.w, _obj, ann);
          auto arr = _ctx.w.add_array_to_object("anyOf", 2, _obj);
          if (!emit_optional_anyof_branches(_ctx, &arr, *_t.type_, _bounds)) {
            auto null_obj = _ctx.w.add_object_to_array(1, &arr);
            _ctx.w.add_value_to_object("type", std::string_view("null"),
                                       &null_obj);
            _ctx.w.end_object(&null_obj);
          }
          _ctx.w.end_array(&arr);
        }

      } else if constexpr (std::is_same_v<T, Type::Reference>) {
        const bool want_inline =
            (_ctx.options.inline_defs == InlineDefs::all_acyclic) ||
            (_ctx.options.inline_defs == InlineDefs::root && is_root_pos);
        if (want_inline && !_ctx.is_visiting(_t.name_) &&
            _ctx.inline_expansions < EmitContext::kMaxInlineExpansions) {
          if (const auto it = _ctx.definitions.find(_t.name_);
              it != _ctx.definitions.end()) {
            ++_ctx.inline_expansions;
            _ctx.visiting.push_back(it->first);
            emit_type_fields(_ctx, _obj, it->second, ann, _bounds, false,
                             nullable_type);
            _ctx.visiting.pop_back();
            return;
          }
        }
        if (_ctx.record_refs) {
          if (const auto it = _ctx.definitions.find(_t.name_);
              it != _ctx.definitions.end()) {
            _ctx.referenced_defs.emplace(it->first, &it->second);
          }
        }
        const std::string ref_str = "#/$defs/" + _t.name_;
        if (_ctx.options.no_ref_siblings && has_annotations(ann)) {
          emit_annotations(_ctx.w, _obj, ann);
          auto arr = _ctx.w.add_array_to_object("anyOf", 1, _obj);
          auto ref_obj = _ctx.w.add_object_to_array(1, &arr);
          _ctx.w.add_value_to_object("$ref", std::string_view(ref_str),
                                     &ref_obj);
          _ctx.w.end_object(&ref_obj);
          _ctx.w.end_array(&arr);
        } else {
          _ctx.w.add_value_to_object("$ref", std::string_view(ref_str), _obj);
          emit_annotations(_ctx.w, _obj, ann);
        }

      } else if constexpr (std::is_same_v<T, Type::StringMap>) {
        emit_type_keyword(_ctx.w, _obj, "object", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        emit_type_object_to_object(_ctx, _obj, "additionalProperties",
                                   *_t.value_type_, {}, {}, false);
        if (_bounds.min_size.has_value()) {
          _ctx.w.add_value_to_object(
              "minProperties", static_cast<std::uint64_t>(*_bounds.min_size),
              _obj);
        }
        if (_bounds.max_size.has_value()) {
          _ctx.w.add_value_to_object(
              "maxProperties", static_cast<std::uint64_t>(*_bounds.max_size),
              _obj);
        }

      } else if constexpr (std::is_same_v<T, Type::Tuple>) {
        emit_type_keyword(_ctx.w, _obj, "array", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        auto items =
            _ctx.w.add_array_to_object("prefixItems", _t.types_.size(), _obj);
        for (const auto& t : _t.types_) {
          emit_type_object_to_array(_ctx, &items, t, {}, {});
        }
        _ctx.w.end_array(&items);
        _ctx.w.add_value_to_object("items", false, _obj);

      } else if constexpr (std::is_same_v<T, Type::TypedArray>) {
        emit_type_keyword(_ctx.w, _obj, "array", nullable_type);
        emit_annotations(_ctx.w, _obj, ann);
        emit_type_object_to_object(_ctx, _obj, "items", *_t.type_, {}, {},
                                   false);
        if (_bounds.min_size.has_value()) {
          _ctx.w.add_value_to_object(
              "minItems", static_cast<std::uint64_t>(*_bounds.min_size), _obj);
        }
        if (_bounds.max_size.has_value()) {
          _ctx.w.add_value_to_object(
              "maxItems", static_cast<std::uint64_t>(*_bounds.max_size), _obj);
        }

      } else if constexpr (std::is_same_v<T, Type::Validated>) {
        if (rfl::holds_alternative<Type::BoundedInteger>(_t.type_->variant_) &&
            !is_noop_validation(_t.validation_)) {
          emit_annotations(_ctx.w, _obj, ann);
          auto arr = _ctx.w.add_array_to_object("allOf", 2, _obj);
          emit_type_object_to_array(_ctx, &arr, *_t.type_, {}, {});
          emit_validation_object_to_array(_ctx, &arr, *_t.type_, _t.validation_,
                                          {}, {});
          _ctx.w.end_array(&arr);
        } else {
          emit_validation_fields(_ctx, _obj, *_t.type_, _t.validation_, ann,
                                 _bounds, is_root_pos, nullable_type);
        }

      } else {
        static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
      }
    });
    if (!next) {
      return;
    }
    cur = next;
  }
}

using DefEntry = std::pair<std::string_view, const parsing::schema::Type*>;
using DefMap = std::map<std::string_view, const parsing::schema::Type*>;

}  // namespace

}  // namespace internal

std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema,
    const SchemaOptions& _options) {
  Writer w(_options.write_flags);
  auto root_obj = w.object_as_root(0);

  if (!_options.omit_schema_keyword) {
    w.add_value_to_object(
        "$schema",
        std::string_view("https://json-schema.org/draft/2020-12/schema"),
        &root_obj);
  }
  if (!_options.comment.empty()) {
    w.add_value_to_object("$comment", std::string_view(_options.comment),
                          &root_obj);
  }

  internal::EmitContext ctx{
      .w = w,
      .definitions = internal_schema.definitions_,
      .options = _options,
      .record_refs = (_options.inline_defs != InlineDefs::none),
  };

  internal::emit_type_fields(ctx, &root_obj, internal_schema.root_, {}, {},
                             /*_is_root_pos=*/true, /*_nullable_type=*/false);

  if (_options.inline_defs == InlineDefs::none) {
    if (!internal_schema.definitions_.empty() || !_options.omit_empty_defs) {
      auto defs = w.add_object_to_object(
          "$defs", internal_schema.definitions_.size(), &root_obj);
      for (const auto& [k, v] : internal_schema.definitions_) {
        internal::emit_type_object_to_object(ctx, &defs, k, v, {}, {}, false);
      }
      w.end_object(&defs);
    }
  } else {
    // `InlineDefs::root` and `InlineDefs::all_acyclic`: FIFO wave worklist
    // driven by the single exhaustive `emit_type_fields` traversal, preserving
    // exact wave-by-wave lexicographical discovery order and
    // `ctx.inline_expansions` budget accounting (SIMP-93(5)) without
    // re-scanning previously rendered defs or allocating `std::string` lookup
    // keys. Render each def compactly (retaining only non-finite float policy)
    // so `w.add_raw_json_to_object` formats/escapes at most once.
    const WriteFlags compact_def_flags(
        _options.write_flags.raw() &
        (WriteFlags(allow_inf_and_nan).raw() | inf_and_nan_as_null.raw()));
    std::map<std::string_view, std::string> rendered_defs;
    std::vector<internal::DefEntry> wave;
    wave.reserve(ctx.referenced_defs.size());
    for (const auto& entry : ctx.referenced_defs) {
      wave.push_back(entry);
    }
    ctx.referenced_defs.clear();

    internal::DefMap next_wave;
    while (!wave.empty()) {
      next_wave.clear();
      for (const auto& [name, type_ptr] : wave) {
        if (rendered_defs.find(name) != rendered_defs.end()) continue;
        Writer def_w(compact_def_flags);
        internal::EmitContext def_ctx{
            .w = def_w,
            .definitions = internal_schema.definitions_,
            .options = _options,
            .visiting = {name},
            .referenced_defs = {},
            .inline_expansions = ctx.inline_expansions,
            .record_refs = true,
        };
        auto def_obj = def_w.object_as_root(0);
        internal::emit_type_fields(def_ctx, &def_obj, *type_ptr, {}, {},
                                   /*_is_root_pos=*/false,
                                   /*_nullable_type=*/false);
        def_w.end_object(&def_obj);
        ctx.inline_expansions = def_ctx.inline_expansions;
        for (const auto& [nested_name, nested_ptr] : def_ctx.referenced_defs) {
          if (rendered_defs.find(nested_name) == rendered_defs.end()) {
            next_wave.emplace(nested_name, nested_ptr);
          }
        }
        rendered_defs.emplace(name, std::move(def_w).finish());
      }
      wave.clear();
      wave.reserve(next_wave.size());
      for (const auto& [name, type_ptr] : next_wave) {
        if (rendered_defs.find(name) == rendered_defs.end()) {
          wave.emplace_back(name, type_ptr);
        }
      }
    }
    if (!rendered_defs.empty() || !_options.omit_empty_defs) {
      auto defs =
          w.add_object_to_object("$defs", rendered_defs.size(), &root_obj);
      for (const auto& [k, raw] : rendered_defs) {
        w.add_raw_json_to_object(k, raw, &defs);
      }
      w.end_object(&defs);
    }
  }

  w.end_object(&root_obj);
  return std::move(w).finish();
}

std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema, const WriteFlags _flag,
    const std::string& comment) {
  SchemaOptions options;
  options.write_flags = _flag;
  options.comment = comment;
  return to_schema_internal_schema(internal_schema, options);
}

}  // namespace rfl::json
