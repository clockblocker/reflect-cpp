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
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "rfl/Generic.hpp"
#include "rfl/Variant.hpp"
#include "rfl/always_false.hpp"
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

struct SizeBounds {
  std::optional<size_t> min_size{};
  std::optional<size_t> max_size{};
};

void add_num_limit_field(const Writer& _w, Writer::OutputObjectType* _obj,
                         const std::string_view _key,
                         const rfl::Variant<double, int>& _limit) {
  _limit.visit([&](const auto _v) {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, double>) {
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

size_t variant_num_to_size(const rfl::Variant<double, int>& _val) {
  return _val.visit([](const auto _v) { return static_cast<size_t>(_v); });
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
                    std::is_same_v<T, Type::TypedArray>) {
        result = true;
      } else if constexpr (std::is_same_v<T, Type::DefaultVal> ||
                           std::is_same_v<T, Type::Deprecated> ||
                           std::is_same_v<T, Type::Description>) {
        next = _t.type_.get();
      } else if constexpr (std::is_same_v<T, Type::Validated>) {
        if (const auto* sz =
                rfl::get_if<ValidationType::Size>(&_t.validation_.variant_)) {
          const auto& lim = sz->size_limit_->variant_;
          if (!rfl::holds_alternative<ValidationType::AnyOf>(lim) &&
              !rfl::holds_alternative<ValidationType::AllOf>(lim)) {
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

void emit_type_fields(const Writer& _w, Writer::OutputObjectType* _obj,
                      const parsing::schema::Type& _type,
                      const Annotations& _ann, const SizeBounds& _bounds);

void emit_type_object_to_object(const Writer& _w,
                                Writer::OutputObjectType* _parent,
                                const std::string_view _key,
                                const parsing::schema::Type& _type,
                                const Annotations& _ann,
                                const SizeBounds& _bounds) {
  auto obj = _w.add_object_to_object(_key, 0, _parent);
  emit_type_fields(_w, &obj, _type, _ann, _bounds);
  _w.end_object(&obj);
}

void emit_type_object_to_array(const Writer& _w,
                               Writer::OutputArrayType* _parent,
                               const parsing::schema::Type& _type,
                               const Annotations& _ann,
                               const SizeBounds& _bounds) {
  auto obj = _w.add_object_to_array(0, _parent);
  emit_type_fields(_w, &obj, _type, _ann, _bounds);
  _w.end_object(&obj);
}

void emit_size_fields(const Writer& _w, Writer::OutputObjectType* _obj,
                      const parsing::schema::Type& _type,
                      const parsing::schema::ValidationType& _size_limit,
                      const Annotations& _ann, const SizeBounds& _bounds) {
  if (!supports_size_validation(_type)) {
    emit_type_fields(_w, _obj, _type, _ann, _bounds);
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
      emit_type_fields(_w, _obj, _type, _ann, next);

    } else if constexpr (std::is_same_v<V, ValidationType::Maximum>) {
      SizeBounds next = _bounds;
      if (!next.max_size.has_value()) {
        next.max_size = variant_num_to_size(_lim.value_);
      }
      emit_type_fields(_w, _obj, _type, _ann, next);

    } else if constexpr (std::is_same_v<V, ValidationType::EqualTo>) {
      SizeBounds next = _bounds;
      const auto s = variant_num_to_size(_lim.value_);
      if (!next.min_size.has_value()) {
        next.min_size = s;
      }
      if (!next.max_size.has_value()) {
        next.max_size = s;
      }
      emit_type_fields(_w, _obj, _type, _ann, next);

    } else if constexpr (std::is_same_v<V, ValidationType::AnyOf>) {
      emit_annotations(_w, _obj, _ann);
      auto arr = _w.add_array_to_object("anyOf", _lim.types_.size(), _obj);
      for (const auto& limiter : _lim.types_) {
        auto item = _w.add_object_to_array(0, &arr);
        emit_size_fields(_w, &item, _type, limiter, {}, {});
        _w.end_object(&item);
      }
      _w.end_array(&arr);

    } else if constexpr (std::is_same_v<V, ValidationType::AllOf>) {
      emit_annotations(_w, _obj, _ann);
      auto arr = _w.add_array_to_object("allOf", _lim.types_.size(), _obj);
      for (const auto& limiter : _lim.types_) {
        auto item = _w.add_object_to_array(0, &arr);
        emit_size_fields(_w, &item, _type, limiter, {}, {});
        _w.end_object(&item);
      }
      _w.end_array(&arr);

    } else {
      emit_type_fields(_w, _obj, _type, _ann, _bounds);
    }
  });
}

void emit_validation_fields(
    const Writer& _w, Writer::OutputObjectType* _obj,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds);

void emit_validation_object_to_array(
    const Writer& _w, Writer::OutputArrayType* _parent,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds) {
  auto obj = _w.add_object_to_array(0, _parent);
  emit_validation_fields(_w, &obj, _type, _validation_type, _ann, _bounds);
  _w.end_object(&obj);
}

void emit_validation_fields(
    const Writer& _w, Writer::OutputObjectType* _obj,
    const parsing::schema::Type& _type,
    const parsing::schema::ValidationType& _validation_type,
    const Annotations& _ann, const SizeBounds& _bounds) {
  using ValidationType = parsing::schema::ValidationType;
  _validation_type.variant_.visit([&](const auto& _v) {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, ValidationType::AllOf>) {
      emit_annotations(_w, _obj, _ann);
      auto arr = _w.add_array_to_object("allOf", _v.types_.size(), _obj);
      for (const auto& t : _v.types_) {
        emit_validation_object_to_array(_w, &arr, _type, t, {}, {});
      }
      _w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::AnyOf>) {
      emit_annotations(_w, _obj, _ann);
      auto arr = _w.add_array_to_object("anyOf", _v.types_.size(), _obj);
      for (const auto& t : _v.types_) {
        emit_validation_object_to_array(_w, &arr, _type, t, {}, {});
      }
      _w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::OneOf>) {
      emit_annotations(_w, _obj, _ann);
      auto arr = _w.add_array_to_object("oneOf", _v.types_.size(), _obj);
      for (const auto& t : _v.types_) {
        emit_validation_object_to_array(_w, &arr, _type, t, {}, {});
      }
      _w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::Regex>) {
      _w.add_value_to_object("type", std::string_view("string"), _obj);
      emit_annotations(_w, _obj, _ann);
      _w.add_value_to_object("pattern", std::string_view(_v.pattern_), _obj);

    } else if constexpr (std::is_same_v<T, ValidationType::Size>) {
      emit_size_fields(_w, _obj, _type, *_v.size_limit_, _ann, _bounds);

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMaximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_w, _obj, _ann);
      add_num_limit_field(_w, _obj, "exclusiveMaximum", _v.value_);
      _w.add_value_to_object("type", num_type, _obj);

    } else if constexpr (std::is_same_v<T, ValidationType::ExclusiveMinimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_w, _obj, _ann);
      add_num_limit_field(_w, _obj, "exclusiveMinimum", _v.value_);
      _w.add_value_to_object("type", num_type, _obj);

    } else if constexpr (std::is_same_v<T, ValidationType::Maximum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_w, _obj, _ann);
      add_num_limit_field(_w, _obj, "maximum", _v.value_);
      _w.add_value_to_object("type", num_type, _obj);

    } else if constexpr (std::is_same_v<T, ValidationType::Minimum>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_w, _obj, _ann);
      add_num_limit_field(_w, _obj, "minimum", _v.value_);
      _w.add_value_to_object("type", num_type, _obj);

    } else if constexpr (std::is_same_v<T, ValidationType::EqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_w, _obj, _ann);
      auto arr = _w.add_array_to_object("allOf", 2, _obj);
      {
        auto max_obj = _w.add_object_to_array(2, &arr);
        add_num_limit_field(_w, &max_obj, "maximum", _v.value_);
        _w.add_value_to_object("type", num_type, &max_obj);
        _w.end_object(&max_obj);
      }
      {
        auto min_obj = _w.add_object_to_array(2, &arr);
        add_num_limit_field(_w, &min_obj, "minimum", _v.value_);
        _w.add_value_to_object("type", num_type, &min_obj);
        _w.end_object(&min_obj);
      }
      _w.end_array(&arr);

    } else if constexpr (std::is_same_v<T, ValidationType::NotEqualTo>) {
      const auto num_type = numeric_type_to_string(_type);
      emit_annotations(_w, _obj, _ann);
      auto arr = _w.add_array_to_object("anyOf", 2, _obj);
      {
        auto max_obj = _w.add_object_to_array(2, &arr);
        add_num_limit_field(_w, &max_obj, "exclusiveMaximum", _v.value_);
        _w.add_value_to_object("type", num_type, &max_obj);
        _w.end_object(&max_obj);
      }
      {
        auto min_obj = _w.add_object_to_array(2, &arr);
        add_num_limit_field(_w, &min_obj, "exclusiveMinimum", _v.value_);
        _w.add_value_to_object("type", num_type, &min_obj);
        _w.end_object(&min_obj);
      }
      _w.end_array(&arr);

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
bool emit_optional_anyof_branches(const Writer& _w,
                                  Writer::OutputArrayType* _arr,
                                  const parsing::schema::Type& _inner) {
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
        if (!emit_optional_anyof_branches(_w, _arr, *_t.type_)) {
          auto null_obj = _w.add_object_to_array(1, _arr);
          _w.add_value_to_object("type", std::string_view("null"), &null_obj);
          _w.end_object(&null_obj);
        }
        handled = true;
        has_null = true;
      } else if constexpr (std::is_same_v<T, Type::AnyOf>) {
        if (!_t.mutually_exclusive_) {
          for (const auto& branch : _t.types_) {
            emit_type_object_to_array(_w, _arr, branch, {}, {});
          }
          handled = true;
          has_null = false;
        }
      } else if constexpr (std::is_same_v<T, Type::Validated>) {
        if (!rfl::holds_alternative<Type::BoundedInteger>(_t.type_->variant_)) {
          _t.validation_.variant_.visit([&](const auto& _v) {
            using V = std::remove_cvref_t<decltype(_v)>;
            if constexpr (std::is_same_v<V, ValidationType::AnyOf>) {
              for (const auto& sub : _v.types_) {
                emit_validation_object_to_array(_w, _arr, *_t.type_, sub, {},
                                                {});
              }
              handled = true;
              has_null = false;
            } else if constexpr (std::is_same_v<V,
                                                ValidationType::NotEqualTo>) {
              const auto num_type = numeric_type_to_string(*_t.type_);
              {
                auto max_obj = _w.add_object_to_array(2, _arr);
                add_num_limit_field(_w, &max_obj, "exclusiveMaximum",
                                    _v.value_);
                _w.add_value_to_object("type", num_type, &max_obj);
                _w.end_object(&max_obj);
              }
              {
                auto min_obj = _w.add_object_to_array(2, _arr);
                add_num_limit_field(_w, &min_obj, "exclusiveMinimum",
                                    _v.value_);
                _w.add_value_to_object("type", num_type, &min_obj);
                _w.end_object(&min_obj);
              }
              handled = true;
              has_null = false;
            } else if constexpr (std::is_same_v<V, ValidationType::Size>) {
              if (!supports_size_validation(*_t.type_)) {
                next = _t.type_.get();
              } else if (const auto* sz_any =
                             rfl::get_if<ValidationType::AnyOf>(
                                 &_v.size_limit_->variant_)) {
                for (const auto& limiter : sz_any->types_) {
                  auto item = _w.add_object_to_array(0, _arr);
                  emit_size_fields(_w, &item, *_t.type_, limiter, {}, {});
                  _w.end_object(&item);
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
      emit_type_object_to_array(_w, _arr, _inner, {}, {});
      return false;
    }
    cur = next;
  }
}

void emit_type_fields(const Writer& _w, Writer::OutputObjectType* _obj,
                      const parsing::schema::Type& _type,
                      const Annotations& _ann, const SizeBounds& _bounds) {
  using Type = parsing::schema::Type;
  Annotations ann = _ann;
  const Type* cur = &_type;
  while (true) {
    const Type* next = nullptr;
    cur->variant_.visit([&](const auto& _t) {
      using T = std::remove_cvref_t<decltype(_t)>;
      if constexpr (std::is_same_v<T, Type::Boolean>) {
        emit_annotations(_w, _obj, ann);
        _w.add_value_to_object("type", std::string_view("boolean"), _obj);

      } else if constexpr (std::is_same_v<T, Type::BoundedInteger>) {
        _w.add_value_to_object("type", std::string_view("integer"), _obj);
        emit_annotations(_w, _obj, ann);
        _w.add_value_to_object("minimum", static_cast<std::int64_t>(_t.minimum_),
                               _obj);
        _w.add_value_to_object(
            "maximum", static_cast<std::uint64_t>(_t.maximum_), _obj);

      } else if constexpr (std::is_same_v<T, Type::Int32> ||
                           std::is_same_v<T, Type::Int64> ||
                           std::is_same_v<T, Type::UInt32> ||
                           std::is_same_v<T, Type::UInt64> ||
                           std::is_same_v<T, Type::Integer>) {
        _w.add_value_to_object("type", std::string_view("integer"), _obj);
        emit_annotations(_w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::Float> ||
                           std::is_same_v<T, Type::Double>) {
        _w.add_value_to_object("type", std::string_view("number"), _obj);
        emit_annotations(_w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::String> ||
                           std::is_same_v<T, Type::Vectorstring>) {
        _w.add_value_to_object("type", std::string_view("string"), _obj);
        emit_annotations(_w, _obj, ann);
        if (_bounds.min_size.has_value()) {
          _w.add_value_to_object("minLength",
                                 static_cast<std::uint64_t>(*_bounds.min_size),
                                 _obj);
        }
        if (_bounds.max_size.has_value()) {
          _w.add_value_to_object("maxLength",
                                 static_cast<std::uint64_t>(*_bounds.max_size),
                                 _obj);
        }

      } else if constexpr (std::is_same_v<T, Type::Bytestring>) {
        _w.add_value_to_object("type", std::string_view("string"), _obj);
        emit_annotations(_w, _obj, ann);
        _w.add_value_to_object("contentEncoding", std::string_view("base64"),
                               _obj);

      } else if constexpr (std::is_same_v<T, Type::Null>) {
        _w.add_value_to_object("type", std::string_view("null"), _obj);
        emit_annotations(_w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::AnyOf>) {
        emit_annotations(_w, _obj, ann);
        auto arr = _w.add_array_to_object(
            _t.mutually_exclusive_ ? std::string_view("oneOf")
                                   : std::string_view("anyOf"),
            _t.types_.size(), _obj);
        for (const auto& t : _t.types_) {
          emit_type_object_to_array(_w, &arr, t, {}, {});
        }
        _w.end_array(&arr);

      } else if constexpr (std::is_same_v<T, Type::DefaultVal>) {
        if (ann.default_value == nullptr && _t.default_value_.has_value()) {
          ann.default_value = &*_t.default_value_;
        }
        next = _t.type_.get();

      } else if constexpr (std::is_same_v<T, Type::Deprecated>) {
        if (ann.description == nullptr) {
          ann.description = &_t.description_;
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
        _w.add_value_to_object("type", std::string_view("array"), _obj);
        emit_annotations(_w, _obj, ann);
        emit_type_object_to_object(_w, _obj, "items", *_t.type_, {}, {});
        _w.add_value_to_object("minItems", static_cast<std::uint64_t>(_t.size_),
                               _obj);
        _w.add_value_to_object("maxItems", static_cast<std::uint64_t>(_t.size_),
                               _obj);

      } else if constexpr (std::is_same_v<T, Type::Literal>) {
        _w.add_value_to_object("type", std::string_view("string"), _obj);
        emit_annotations(_w, _obj, ann);
        auto vals = _w.add_array_to_object("enum", _t.values_.size(), _obj);
        for (const auto& s : _t.values_) {
          _w.add_value_to_array(std::string_view(s), &vals);
        }
        _w.end_array(&vals);

      } else if constexpr (std::is_same_v<T, Type::DescribedLiteral>) {
        emit_annotations(_w, _obj, ann);
        auto arr = _w.add_array_to_object("oneOf", _t.values_.size(), _obj);
        for (const auto& val : _t.values_) {
          auto item = _w.add_object_to_array(0, &arr);
          if (!val.description_.empty()) {
            _w.add_value_to_object("description",
                                   std::string_view(val.description_), &item);
          }
          _w.add_value_to_object("const", std::string_view(val.value_), &item);
          _w.end_object(&item);
        }
        _w.end_array(&arr);

      } else if constexpr (std::is_same_v<T, Type::Object>) {
        _w.add_value_to_object("type", std::string_view("object"), _obj);
        emit_annotations(_w, _obj, ann);
        {
          auto props =
              _w.add_object_to_object("properties", _t.types_.size(), _obj);
          for (const auto& [k, v] : _t.types_) {
            emit_type_object_to_object(_w, &props, k, v, {}, {});
          }
          _w.end_object(&props);
        }
        {
          auto req =
              _w.add_array_to_object("required", _t.required_.size(), _obj);
          for (const auto& k : _t.required_) {
            _w.add_value_to_array(std::string_view(k), &req);
          }
          _w.end_array(&req);
        }
        _t.additional_properties_.visit([&](const auto& _a) {
          using A = std::remove_cvref_t<decltype(_a)>;
          if constexpr (std::is_same_v<A, bool>) {
            _w.add_value_to_object("additionalProperties", _a, _obj);
          } else {
            if (_a) {
              emit_type_object_to_object(_w, _obj, "additionalProperties", *_a,
                                         {}, {});
            }
          }
        });

      } else if constexpr (std::is_same_v<T, Type::Optional>) {
        emit_annotations(_w, _obj, ann);
        auto arr = _w.add_array_to_object("anyOf", 2, _obj);
        if (!emit_optional_anyof_branches(_w, &arr, *_t.type_)) {
          auto null_obj = _w.add_object_to_array(1, &arr);
          _w.add_value_to_object("type", std::string_view("null"), &null_obj);
          _w.end_object(&null_obj);
        }
        _w.end_array(&arr);

      } else if constexpr (std::is_same_v<T, Type::Reference>) {
        const std::string ref_str = "#/$defs/" + _t.name_;
        _w.add_value_to_object("$ref", std::string_view(ref_str), _obj);
        emit_annotations(_w, _obj, ann);

      } else if constexpr (std::is_same_v<T, Type::StringMap>) {
        _w.add_value_to_object("type", std::string_view("object"), _obj);
        emit_annotations(_w, _obj, ann);
        emit_type_object_to_object(_w, _obj, "additionalProperties",
                                   *_t.value_type_, {}, {});

      } else if constexpr (std::is_same_v<T, Type::Tuple>) {
        _w.add_value_to_object("type", std::string_view("array"), _obj);
        emit_annotations(_w, _obj, ann);
        auto items =
            _w.add_array_to_object("prefixItems", _t.types_.size(), _obj);
        for (const auto& t : _t.types_) {
          emit_type_object_to_array(_w, &items, t, {}, {});
        }
        _w.end_array(&items);
        _w.add_value_to_object("items", false, _obj);

      } else if constexpr (std::is_same_v<T, Type::TypedArray>) {
        _w.add_value_to_object("type", std::string_view("array"), _obj);
        emit_annotations(_w, _obj, ann);
        emit_type_object_to_object(_w, _obj, "items", *_t.type_, {}, {});
        if (_bounds.min_size.has_value()) {
          _w.add_value_to_object("minItems",
                                 static_cast<std::uint64_t>(*_bounds.min_size),
                                 _obj);
        }
        if (_bounds.max_size.has_value()) {
          _w.add_value_to_object("maxItems",
                                 static_cast<std::uint64_t>(*_bounds.max_size),
                                 _obj);
        }

      } else if constexpr (std::is_same_v<T, Type::Validated>) {
        if (rfl::holds_alternative<Type::BoundedInteger>(_t.type_->variant_)) {
          emit_annotations(_w, _obj, ann);
          auto arr = _w.add_array_to_object("allOf", 2, _obj);
          emit_type_object_to_array(_w, &arr, *_t.type_, {}, {});
          emit_validation_object_to_array(_w, &arr, *_t.type_, _t.validation_,
                                          {}, {});
          _w.end_array(&arr);
        } else {
          emit_validation_fields(_w, _obj, *_t.type_, _t.validation_, ann,
                                 _bounds);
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

}  // namespace

}  // namespace internal

std::string to_schema_internal_schema(
    const parsing::schema::Definition& internal_schema, const WriteFlags _flag,
    const std::string& comment) {
  Writer w(_flag);
  auto root_obj = w.object_as_root(0);

  w.add_value_to_object(
      "$schema",
      std::string_view("https://json-schema.org/draft/2020-12/schema"),
      &root_obj);
  if (!comment.empty()) {
    w.add_value_to_object("$comment", std::string_view(comment), &root_obj);
  }

  internal::emit_type_fields(w, &root_obj, internal_schema.root_, {}, {});

  {
    auto defs = w.add_object_to_object(
        "$defs", internal_schema.definitions_.size(), &root_obj);
    for (const auto& [k, v] : internal_schema.definitions_) {
      internal::emit_type_object_to_object(w, &defs, k, v, {}, {});
    }
    w.end_object(&defs);
  }

  w.end_object(&root_obj);
  return std::move(w).finish();
}

}  // namespace rfl::json
