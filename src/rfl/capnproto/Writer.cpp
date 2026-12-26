#include "rfl/capnproto/Writer.hpp"

#include <stdexcept>

#include "rfl/parsing/schemaful/IsSchemafulWriter.hpp"

namespace rfl::capnproto {

static_assert(parsing::schemaful::IsSchemafulWriter<Writer>,
              "This must be a schemaful writer.");

inline unsigned int SafeSizeToUInt(size_t sizeValue) {
  if (sizeValue >
      static_cast<size_t>((std::numeric_limits<unsigned int>::max)())) {
    throw std::overflow_error(
        "size_t value is too big to fit into an unsigned int.");
  }
  return static_cast<unsigned int>(sizeValue);
}

inline Writer::OutputMapType make_output_map(
    capnp::DynamicStruct::Builder _map_struct, const size_t _size) {
  auto entries = _map_struct.init("entries", SafeSizeToUInt(_size))
                     .as<capnp::DynamicList>();
  const auto entry_schema = entries.getSchema().getStructElementType();
  return Writer::OutputMapType{
      .val_ = _map_struct,
      .entries_ = entries,
      .key_field_ = entry_schema.getFieldByName("key"),
      .value_field_ = entry_schema.getFieldByName("value"),
      .ix_ = 0};
}

Writer::Writer(capnp::DynamicStruct::Builder* _root) : root_(_root){};

Writer::~Writer() = default;

Writer::OutputObjectType Writer::object_as_root(const size_t /*_size*/) const {
  return OutputObjectType{root_->as<capnp::DynamicStruct>()};
}

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t _size, OutputArrayType* _parent) const {
  return OutputArrayType{
      _parent->val_.init(SafeSizeToUInt(_parent->ix_++), SafeSizeToUInt(_size))
          .as<capnp::DynamicList>()};
}

Writer::OutputArrayType Writer::add_array_to_map(const std::string_view& _name,
                                                 const size_t _size,
                                                 OutputMapType* _parent) const {
  auto entry = next_map_entry(_name, _parent);
  return OutputArrayType{
      entry.init(_parent->value_field_, SafeSizeToUInt(_size))
          .as<capnp::DynamicList>()};
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t _size,
    OutputObjectType* _parent) const {
  return OutputArrayType{
      _parent->val_.init(to_kj_string_ptr(_name), SafeSizeToUInt(_size))
          .as<capnp::DynamicList>()};
}

Writer::OutputArrayType Writer::add_array_to_union(
    const size_t _index, const size_t _size, OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[SafeSizeToUInt(_index)];
  return OutputArrayType{_parent->val_.init(field, SafeSizeToUInt(_size))
                             .template as<capnp::DynamicList>()};
}

Writer::OutputMapType Writer::add_map_to_array(const size_t _size,
                                               OutputArrayType* _parent) const {
  auto new_map = add_object_to_array(1, _parent);
  return make_output_map(new_map.val_, _size);
}

Writer::OutputMapType Writer::add_map_to_map(const std::string_view& _name,
                                             const size_t _size,
                                             OutputMapType* _parent) const {
  auto entry = next_map_entry(_name, _parent);
  return make_output_map(
      entry.get(_parent->value_field_).as<capnp::DynamicStruct>(), _size);
}

Writer::OutputMapType Writer::add_map_to_object(
    const std::string_view& _name, const size_t _size,
    OutputObjectType* _parent) const {
  auto new_map = add_object_to_object(_name, 1, _parent);
  return make_output_map(new_map.val_, _size);
}

Writer::OutputMapType Writer::add_map_to_union(const size_t _index,
                                               const size_t _size,
                                               OutputUnionType* _parent) const {
  auto new_map = add_object_to_union(_index, 1, _parent);
  return make_output_map(new_map.val_, _size);
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t /*_size*/, OutputArrayType* _parent) const {
  return OutputObjectType{
      _parent->val_[SafeSizeToUInt(_parent->ix_++)].as<capnp::DynamicStruct>()};
}

Writer::OutputObjectType Writer::add_object_to_map(
    const std::string_view& _name, const size_t /*_size*/,
    OutputMapType* _parent) const {
  auto entry = next_map_entry(_name, _parent);
  return OutputObjectType{
      entry.get(_parent->value_field_).as<capnp::DynamicStruct>()};
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t /*_size*/,
    OutputObjectType* _parent) const {
  return OutputObjectType{
      _parent->val_.get(to_kj_string_ptr(_name)).as<capnp::DynamicStruct>()};
}

Writer::OutputObjectType Writer::add_object_to_union(
    const size_t _index, const size_t /*_size*/,
    OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[SafeSizeToUInt(_index)];
  return OutputObjectType{
      _parent->val_.init(field).template as<capnp::DynamicStruct>()};
}

Writer::OutputUnionType Writer::add_union_to_array(
    OutputArrayType* _parent) const {
  return OutputUnionType{
      _parent->val_[SafeSizeToUInt(_parent->ix_++)].as<capnp::DynamicStruct>()};
}

Writer::OutputUnionType Writer::add_union_to_map(const std::string_view& _name,
                                                 OutputMapType* _parent) const {
  auto entry = next_map_entry(_name, _parent);
  return OutputUnionType{
      entry.get(_parent->value_field_).as<capnp::DynamicStruct>()};
}

Writer::OutputUnionType Writer::add_union_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  return OutputUnionType{
      _parent->val_.get(to_kj_string_ptr(_name)).as<capnp::DynamicStruct>()};
}

Writer::OutputUnionType Writer::add_union_to_union(
    const size_t _index, OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[SafeSizeToUInt(_index)];
  return OutputUnionType{
      _parent->val_.init(field).template as<capnp::DynamicStruct>()};
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  _parent->val_.set(SafeSizeToUInt(_parent->ix_++), capnp::VOID);
  return OutputVarType{};
}

Writer::OutputVarType Writer::add_null_to_map(const std::string_view& _name,
                                              OutputMapType* _parent) const {
  auto entry = next_map_entry(_name, _parent);
  entry.set(_parent->value_field_, capnp::VOID);
  return OutputVarType{};
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  _parent->val_.set(to_kj_string_ptr(_name), capnp::VOID);
  return OutputVarType{};
}

Writer::OutputVarType Writer::add_null_to_union(
    const size_t _index, OutputUnionType* _parent) const {
  const auto field =
      _parent->val_.getSchema().getFields()[SafeSizeToUInt(_index)];
  _parent->val_.set(field, capnp::VOID);
  return OutputVarType{};
}

}  // namespace rfl::capnproto
