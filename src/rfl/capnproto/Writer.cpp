#include "rfl/capnproto/Writer.hpp"

#include <cstring>
#include <string_view>
#include <utility>

#include "rfl/parsing/schemaful/IsSchemafulWriter.hpp"

namespace rfl::capnproto {

static_assert(parsing::schemaful::IsSchemafulWriter<Writer>,
              "This must be a schemaful writer.");

Writer::Writer(capnp::DynamicStruct::Builder* _root) : root_(_root) {}

Writer::~Writer() = default;

Writer::OutputObjectType Writer::make_output_object(
    capnp::DynamicStruct::Builder _val) {
  const auto fields = _val.getSchema().getFields();
  return OutputObjectType{std::move(_val), fields, 0};
}

Writer::OutputMapType Writer::make_output_map(
    capnp::DynamicStruct::Builder _val, const size_t _size) {
  const auto map_schema = _val.getSchema();
  const auto map_fields = map_schema.getFields();
  const auto entries_field =
      (map_fields.size() > 0 &&
       std::string_view(map_fields[0].getProto().getName().cStr(),
                        map_fields[0].getProto().getName().size()) == "entries")
          ? map_fields[0]
          : map_schema.getFieldByName("entries");
  auto entries = _val.init(entries_field, safe_size_to_uint(_size))
                     .as<capnp::DynamicList>();
  const auto entry_schema = entries.getSchema().getElementType().asStruct();
  const auto entry_fields = entry_schema.getFields();
  const auto key_field =
      (entry_fields.size() > 0 &&
       std::string_view(entry_fields[0].getProto().getName().cStr(),
                        entry_fields[0].getProto().getName().size()) == "key")
          ? entry_fields[0]
          : entry_schema.getFieldByName("key");
  const auto value_field =
      (entry_fields.size() > 1 &&
       std::string_view(entry_fields[1].getProto().getName().cStr(),
                        entry_fields[1].getProto().getName().size()) == "value")
          ? entry_fields[1]
          : entry_schema.getFieldByName("value");
  return OutputMapType{std::move(entries), key_field, value_field, 0};
}

capnp::DynamicStruct::Builder Writer::init_map_entry(
    const std::string_view& _name, OutputMapType* _parent) {
  auto entry = _parent->entries_[safe_size_to_uint(_parent->ix_++)]
                   .as<capnp::DynamicStruct>();
  auto key = entry.init(_parent->key_field_, safe_size_to_uint(_name.size()))
                 .as<capnp::Text>();
  if (!_name.empty()) {
    std::memcpy(key.begin(), _name.data(), _name.size());
  }
  return entry;
}

Writer::OutputObjectType Writer::object_as_root(const size_t) const {
  return make_output_object(root_->as<capnp::DynamicStruct>());
}

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t _size, OutputArrayType* _parent) const {
  return OutputArrayType{
      _parent->val_
          .init(safe_size_to_uint(_parent->ix_++), safe_size_to_uint(_size))
          .as<capnp::DynamicList>()};
}

Writer::OutputArrayType Writer::add_array_to_map(const std::string_view& _name,
                                                 const size_t _size,
                                                 OutputMapType* _parent) const {
  auto entry = init_map_entry(_name, _parent);
  return OutputArrayType{
      entry.init(_parent->value_field_, safe_size_to_uint(_size))
          .as<capnp::DynamicList>()};
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t _size,
    OutputObjectType* _parent) const {
  const auto field = next_field(_parent, _name);
  return OutputArrayType{
      _parent->val_.init(field, safe_size_to_uint(_size))
          .as<capnp::DynamicList>()};
}

Writer::OutputArrayType Writer::add_array_to_union(
    const size_t _index, const size_t _size, OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[safe_size_to_uint(_index)];
  return OutputArrayType{_parent->val_.init(field, safe_size_to_uint(_size))
                             .template as<capnp::DynamicList>()};
}

Writer::OutputMapType Writer::add_map_to_array(const size_t _size,
                                               OutputArrayType* _parent) const {
  return make_output_map(_parent->val_[safe_size_to_uint(_parent->ix_++)]
                             .as<capnp::DynamicStruct>(),
                         _size);
}

Writer::OutputMapType Writer::add_map_to_map(const std::string_view& _name,
                                             const size_t _size,
                                             OutputMapType* _parent) const {
  auto entry = init_map_entry(_name, _parent);
  return make_output_map(
      entry.get(_parent->value_field_).as<capnp::DynamicStruct>(), _size);
}

Writer::OutputMapType Writer::add_map_to_object(
    const std::string_view& _name, const size_t _size,
    OutputObjectType* _parent) const {
  const auto field = next_field(_parent, _name);
  return make_output_map(_parent->val_.get(field).as<capnp::DynamicStruct>(),
                         _size);
}

Writer::OutputMapType Writer::add_map_to_union(const size_t _index,
                                               const size_t _size,
                                               OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[safe_size_to_uint(_index)];
  return make_output_map(
      _parent->val_.init(field).template as<capnp::DynamicStruct>(), _size);
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t, OutputArrayType* _parent) const {
  return make_output_object(_parent->val_[safe_size_to_uint(_parent->ix_++)]
                                .as<capnp::DynamicStruct>());
}

Writer::OutputObjectType Writer::add_object_to_map(
    const std::string_view& _name, const size_t, OutputMapType* _parent) const {
  auto entry = init_map_entry(_name, _parent);
  return make_output_object(
      entry.get(_parent->value_field_).as<capnp::DynamicStruct>());
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  const auto field = next_field(_parent, _name);
  return make_output_object(
      _parent->val_.get(field).as<capnp::DynamicStruct>());
}

Writer::OutputObjectType Writer::add_object_to_union(
    const size_t _index, const size_t, OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[safe_size_to_uint(_index)];
  return make_output_object(
      _parent->val_.init(field).template as<capnp::DynamicStruct>());
}

Writer::OutputUnionType Writer::add_union_to_array(
    OutputArrayType* _parent) const {
  return OutputUnionType{
      _parent->val_[safe_size_to_uint(_parent->ix_++)]
          .as<capnp::DynamicStruct>()};
}

Writer::OutputUnionType Writer::add_union_to_map(const std::string_view& _name,
                                                 OutputMapType* _parent) const {
  auto entry = init_map_entry(_name, _parent);
  return OutputUnionType{
      entry.get(_parent->value_field_).as<capnp::DynamicStruct>()};
}

Writer::OutputUnionType Writer::add_union_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  const auto field = next_field(_parent, _name);
  return OutputUnionType{_parent->val_.get(field).as<capnp::DynamicStruct>()};
}

Writer::OutputUnionType Writer::add_union_to_union(
    const size_t _index, OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[safe_size_to_uint(_index)];
  return OutputUnionType{
      _parent->val_.init(field).template as<capnp::DynamicStruct>()};
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  _parent->val_.set(safe_size_to_uint(_parent->ix_++), capnp::VOID);
  return OutputVarType{};
}

Writer::OutputVarType Writer::add_null_to_map(const std::string_view& _name,
                                              OutputMapType* _parent) const {
  auto entry = init_map_entry(_name, _parent);
  entry.set(_parent->value_field_, capnp::VOID);
  return OutputVarType{};
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  const auto field = next_field(_parent, _name);
  _parent->val_.set(field, capnp::VOID);
  return OutputVarType{};
}

Writer::OutputVarType Writer::add_null_to_union(
    const size_t _index, OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[safe_size_to_uint(_index)];
  _parent->val_.set(field, capnp::VOID);
  return OutputVarType{};
}

}  // namespace rfl::capnproto
