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

#include "rfl/avro/to_schema.hpp"

#include <cstdint>
#include <limits>
#include <string_view>
#include <unordered_set>
#include <utility>

#include "rfl/avro/schema/Type.hpp"
#include "rfl/json.hpp"
#include "rfl/parsing/schemaful/tuple_to_object.hpp"

namespace rfl::avro {

namespace {

struct ActiveReferenceGuard {
  std::unordered_set<std::string_view>* set_;
  std::string_view name_;
  bool inserted_;

  ActiveReferenceGuard(std::unordered_set<std::string_view>* _set,
                       const std::string_view _name)
      : set_(_set), name_(_name), inserted_(_set->insert(_name).second) {}

  ~ActiveReferenceGuard() {
    if (inserted_) {
      set_->erase(name_);
    }
  }
};

void set_name_in_place(schema::Type* _type, const std::string& _name) {
  if (auto* rec = rfl::get_if<schema::Type::Record>(&_type->value)) {
    rec->name = _name;
  } else if (auto* en = rfl::get_if<schema::Type::Enum>(&_type->value)) {
    en->name = _name;
  }
}

}  // namespace

inline bool is_named_type(const parsing::schema::Type& _type) {
  return _type.variant_.visit([&](const auto& _v) -> bool {
    using T = std::remove_cvref_t<decltype(_v)>;
    if constexpr (std::is_same_v<T, parsing::schema::Type::Description> ||
                  std::is_same_v<T, parsing::schema::Type::Deprecated>) {
      return is_named_type(*_v.type_);
    } else {
      return std::is_same<T, parsing::schema::Type::Object>() ||
             std::is_same<T, parsing::schema::Type::Literal>();
    }
  });
}

schema::Type type_to_avro_schema_type(
    const parsing::schema::Type& _type,
    const std::map<std::string, parsing::schema::Type>& _definitions,
    std::set<std::string>* _already_known,
    std::unordered_set<std::string_view>* _in_progress, size_t* _num_unnamed) {
  auto handle_variant = [&](const auto& _t) -> schema::Type {
    using T = std::remove_cvref_t<decltype(_t)>;
    using Type = parsing::schema::Type;
    if constexpr (std::is_same<T, Type::Boolean>()) {
      return schema::Type{.value = schema::Type::Boolean{}};

    } else if constexpr (std::is_same<T, Type::Bytestring>() ||
                         std::is_same<T, Type::Vectorstring>()) {
      return schema::Type{.value = schema::Type::Bytes{}};

    } else if constexpr (std::is_same<T, Type::Int32>() ||
                         std::is_same<T, Type::Integer>()) {
      return schema::Type{.value = schema::Type::Int{}};

    } else if constexpr (std::is_same<T, Type::Int64>() ||
                         std::is_same<T, Type::UInt32>() ||
                         std::is_same<T, Type::UInt64>()) {
      return schema::Type{.value = schema::Type::Long{}};

    } else if constexpr (std::is_same<T, Type::BoundedInteger>()) {
      const bool fits_i32 =
          _t.minimum_ >= std::numeric_limits<std::int32_t>::min() &&
          _t.maximum_ <= static_cast<std::uint64_t>(
                             std::numeric_limits<std::int32_t>::max());
      return fits_i32 ? schema::Type{.value = schema::Type::Int{}}
                      : schema::Type{.value = schema::Type::Long{}};

    } else if constexpr (std::is_same<T, Type::Float>()) {
      return schema::Type{.value = schema::Type::Float{}};

    } else if constexpr (std::is_same<T, Type::Double>()) {
      return schema::Type{.value = schema::Type::Double{}};

    } else if constexpr (std::is_same<T, Type::String>()) {
      return schema::Type{.value = schema::Type::String{}};

    } else if constexpr (std::is_same<T, Type::AnyOf>()) {
      auto any_of = std::vector<schema::Type>();
      any_of.reserve(_t.types_.size());
      for (const auto& t : _t.types_) {
        any_of.emplace_back(type_to_avro_schema_type(
            t, _definitions, _already_known, _in_progress, _num_unnamed));
      }
      return schema::Type{.value = std::move(any_of)};

    } else if constexpr (std::is_same<T, Type::Deprecated>()) {
      return type_to_avro_schema_type(*_t.type_, _definitions, _already_known,
                                      _in_progress, _num_unnamed);

    } else if constexpr (std::is_same<T, Type::Description>()) {
      // TODO: Return descriptions
      return type_to_avro_schema_type(*_t.type_, _definitions, _already_known,
                                      _in_progress, _num_unnamed);

    } else if constexpr (std::is_same<T, Type::FixedSizeTypedArray>()) {
      return schema::Type{
          .value = schema::Type::Array{
              .items = Ref<schema::Type>::make(type_to_avro_schema_type(
                  *_t.type_, _definitions, _already_known, _in_progress,
                  _num_unnamed))}};

    } else if constexpr (std::is_same<T, Type::Literal>()) {
      return schema::Type{
          .value = schema::Type::Enum{.name = std::string("unnamed_") +
                                              std::to_string(++(*_num_unnamed)),
                                      .symbols = _t.values_}};

    } else if constexpr (std::is_same<T, Type::DescribedLiteral>()) {
      auto symbols = std::vector<std::string>();
      symbols.reserve(_t.values_.size());
      for (const auto& v : _t.values_) {
        symbols.push_back(v.value_);
      }
      return schema::Type{
          .value = schema::Type::Enum{.name = std::string("unnamed_") +
                                              std::to_string(++(*_num_unnamed)),
                                      .symbols = std::move(symbols)}};

    } else if constexpr (std::is_same<T, Type::Object>()) {
      auto record = schema::Type::Record{
          .name = std::string("unnamed_") + std::to_string(++(*_num_unnamed))};
      record.fields.reserve(_t.types_.size());
      for (const auto& [k, v] : _t.types_) {
        record.fields.push_back(schema::Type::RecordField{
            .name = k,
            .type = Ref<schema::Type>::make(type_to_avro_schema_type(
                v, _definitions, _already_known, _in_progress, _num_unnamed))});
      }
      return schema::Type{.value = std::move(record)};

    } else if constexpr (std::is_same<T, Type::DefaultVal>()) {
      return type_to_avro_schema_type(*_t.type_, _definitions, _already_known,
                                      _in_progress, _num_unnamed);

    } else if constexpr (std::is_same<T, Type::Optional>()) {
      return schema::Type{
          .value = std::vector<schema::Type>(
              {type_to_avro_schema_type(*_t.type_, _definitions, _already_known,
                                        _in_progress, _num_unnamed),
               schema::Type{schema::Type::Null{}}})};

    } else if constexpr (std::is_same<T, Type::Reference>()) {
      const auto it = _definitions.find(_t.name_);
      if (it != _definitions.end() && !is_named_type(it->second)) {
        const ActiveReferenceGuard guard(_in_progress, it->first);
        if (!guard.inserted_) {
          return schema::Type{
              .value = schema::Type::Reference{.type = _t.name_}};
        }
        return type_to_avro_schema_type(it->second, _definitions,
                                        _already_known, _in_progress,
                                        _num_unnamed);

      } else if (it == _definitions.end() ||
                 _already_known->find(_t.name_) != _already_known->end()) {
        return schema::Type{.value = schema::Type::Reference{.type = _t.name_}};

      } else {
        _already_known->insert(_t.name_);
        std::unordered_set<std::string_view> nested_in_progress;
        auto res = type_to_avro_schema_type(it->second, _definitions,
                                            _already_known, &nested_in_progress,
                                            _num_unnamed);
        set_name_in_place(&res, _t.name_);
        return res;
      }

    } else if constexpr (std::is_same<T, Type::StringMap>()) {
      return schema::Type{
          .value = schema::Type::Map{
              .values = Ref<schema::Type>::make(type_to_avro_schema_type(
                  *_t.value_type_, _definitions, _already_known, _in_progress,
                  _num_unnamed))}};

    } else if constexpr (std::is_same<T, Type::Tuple>()) {
      return type_to_avro_schema_type(
          Type{parsing::schemaful::tuple_to_object(_t)}, _definitions,
          _already_known, _in_progress, _num_unnamed);

    } else if constexpr (std::is_same<T, Type::TypedArray>()) {
      return schema::Type{
          .value = schema::Type::Array{
              .items = Ref<schema::Type>::make(type_to_avro_schema_type(
                  *_t.type_, _definitions, _already_known, _in_progress,
                  _num_unnamed))}};

    } else if constexpr (std::is_same<T, Type::Validated>()) {
      // Avro knows no validation.
      return type_to_avro_schema_type(*_t.type_, _definitions, _already_known,
                                      _in_progress, _num_unnamed);

    } else {
      static_assert(rfl::always_false_v<T>, "Not all cases were covered.");
    }
  };

  return rfl::visit(handle_variant, _type.variant_);
}

std::string to_json_representation(
    const parsing::schema::Definition& _internal_schema) {
  std::set<std::string> already_known;
  std::unordered_set<std::string_view> in_progress;
  size_t num_unnamed = 0;
  const auto avro_schema = type_to_avro_schema_type(
      _internal_schema.root_, _internal_schema.definitions_, &already_known,
      &in_progress, &num_unnamed);
  return rfl::json::write(avro_schema);
}

}  // namespace rfl::avro
