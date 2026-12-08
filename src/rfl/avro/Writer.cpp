#include "rfl/avro/Writer.hpp"

#include <cstring>
#include <string>
#include <string_view>

#include "rfl/parsing/schemaful/IsSchemafulWriter.hpp"

namespace rfl::avro {

static_assert(parsing::schemaful::IsSchemafulWriter<Writer>,
              "This must be a schemaful writer.");

Writer::Writer(avro_value_t* _root) : root_(_root) {}

Writer::~Writer() = default;

Writer::OutputObjectType Writer::make_output_object(
    avro_value_t _val) noexcept {
  size_t size = 0;
  if (avro_value_get_size(&_val, &size) != 0) {
    size = 0;
  }
  return OutputObjectType{_val, 0, size};
}

int Writer::get_object_field_by_name(const std::string_view _name,
                                     OutputObjectType* _parent,
                                     avro_value_t* _out) {
  char stack_buf[256];
  if (_name.size() < sizeof(stack_buf)) {
    if (!_name.empty()) {
      std::memcpy(stack_buf, _name.data(), _name.size());
    }
    stack_buf[_name.size()] = '\0';
    return avro_value_get_by_name(&_parent->val_, stack_buf, _out, nullptr);
  }
  const std::string owned(_name);
  return avro_value_get_by_name(&_parent->val_, owned.c_str(), _out, nullptr);
}

int Writer::get_object_field(const std::string_view _name,
                             OutputObjectType* _parent,
                             avro_value_t* _out) {
  if (_parent->ix_ < _parent->size_) {
    const char* field_name = nullptr;
    if (avro_value_get_by_index(&_parent->val_, _parent->ix_, _out,
                                &field_name) == 0 &&
        field_name != nullptr && std::string_view(field_name) == _name) {
      ++_parent->ix_;
      return 0;
    }
  }
  return get_object_field_by_name(_name, _parent, _out);
}

int Writer::add_map_entry(const std::string_view _name, OutputMapType* _parent,
                          avro_value_t* _out) {
  char stack_buf[256];
  if (_name.size() < sizeof(stack_buf)) {
    if (!_name.empty()) {
      std::memcpy(stack_buf, _name.data(), _name.size());
    }
    stack_buf[_name.size()] = '\0';
    return avro_value_add(&_parent->val_, stack_buf, _out, nullptr, nullptr);
  }
  const std::string owned(_name);
  return avro_value_add(&_parent->val_, owned.c_str(), _out, nullptr, nullptr);
}

Writer::OutputArrayType Writer::array_as_root(const size_t) const {
  return OutputArrayType{*root_};
}

Writer::OutputMapType Writer::map_as_root(const size_t) const {
  return OutputMapType{*root_};
}

Writer::OutputObjectType Writer::object_as_root(const size_t) const {
  return make_output_object(*root_);
}

Writer::OutputVarType Writer::null_as_root() const {
  int result = avro_value_set_null(root_);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputVarType{*root_};
}

Writer::OutputUnionType Writer::union_as_root() const {
  return OutputUnionType{*root_};
}

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t /*_size*/, OutputArrayType* _parent) const {
  avro_value_t new_array;
  int result = avro_value_append(&_parent->val_, &new_array, nullptr);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputArrayType{new_array};
}

Writer::OutputArrayType Writer::add_array_to_map(const std::string_view& _name,
                                                 const size_t,
                                                 OutputMapType* _parent) const {
  avro_value_t new_array;
  int result = add_map_entry(_name, _parent, &new_array);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputArrayType{new_array};
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  avro_value_t new_array;
  int result = get_object_field(_name, _parent, &new_array);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputArrayType{new_array};
}

Writer::OutputArrayType Writer::add_array_to_union(
    const size_t _index, const size_t /*_size*/,
    OutputUnionType* _parent) const {
  if (_index > static_cast<size_t>(INT_MAX)) {
    throw std::runtime_error(std::string(__FUNCTION__) + " index error");
  }
  avro_value_t new_array;
  int result = avro_value_set_branch(&_parent->val_, static_cast<int>(_index),
                                     &new_array);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputArrayType{new_array};
}

Writer::OutputMapType Writer::add_map_to_array(const size_t /*_size*/,
                                               OutputArrayType* _parent) const {
  avro_value_t new_map;
  int result = avro_value_append(&_parent->val_, &new_map, nullptr);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputMapType{new_map};
}

Writer::OutputMapType Writer::add_map_to_map(const std::string_view& _name,
                                             const size_t,
                                             OutputMapType* _parent) const {
  avro_value_t new_map;
  int result = add_map_entry(_name, _parent, &new_map);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputMapType{new_map};
}

Writer::OutputMapType Writer::add_map_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  avro_value_t new_map;
  int result = get_object_field(_name, _parent, &new_map);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputMapType{new_map};
}

Writer::OutputMapType Writer::add_map_to_union(const size_t _index,
                                               const size_t /*_size*/,
                                               OutputUnionType* _parent) const {
  if (_index > static_cast<size_t>(INT_MAX)) {
    throw std::runtime_error(std::string(__FUNCTION__) + " index error");
  }
  avro_value_t new_map;
  int result =
      avro_value_set_branch(&_parent->val_, static_cast<int>(_index), &new_map);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputMapType{new_map};
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t, OutputArrayType* _parent) const {
  avro_value_t new_object;
  int result = avro_value_append(&_parent->val_, &new_object, nullptr);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return make_output_object(new_object);
}

Writer::OutputObjectType Writer::add_object_to_map(
    const std::string_view& _name, const size_t,
    OutputMapType* _parent) const {
  avro_value_t new_object;
  int result = add_map_entry(_name, _parent, &new_object);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return make_output_object(new_object);
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t,
    OutputObjectType* _parent) const {
  avro_value_t new_object;
  int result = get_object_field(_name, _parent, &new_object);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return make_output_object(new_object);
}

Writer::OutputObjectType Writer::add_object_to_union(
    const size_t _index, const size_t,
    OutputUnionType* _parent) const {
  if (_index > static_cast<size_t>(INT_MAX)) {
    throw std::runtime_error(std::string(__FUNCTION__) + " index error");
  }
  avro_value_t new_object;
  int result = avro_value_set_branch(&_parent->val_, static_cast<int>(_index),
                                     &new_object);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return make_output_object(new_object);
}

Writer::OutputUnionType Writer::add_union_to_array(
    OutputArrayType* _parent) const {
  avro_value_t new_union;
  int result = avro_value_append(&_parent->val_, &new_union, nullptr);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputUnionType{new_union};
}

Writer::OutputUnionType Writer::add_union_to_map(const std::string_view& _name,
                                                 OutputMapType* _parent) const {
  avro_value_t new_union;
  int result = add_map_entry(_name, _parent, &new_union);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputUnionType{new_union};
}

Writer::OutputUnionType Writer::add_union_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  avro_value_t new_union;
  int result = get_object_field(_name, _parent, &new_union);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputUnionType{new_union};
}

Writer::OutputUnionType Writer::add_union_to_union(
    const size_t _index, OutputUnionType* _parent) const {
  if (_index > static_cast<size_t>(INT_MAX)) {
    throw std::runtime_error(std::string(__FUNCTION__) + " index error");
  }
  avro_value_t new_union;
  int result = avro_value_set_branch(&_parent->val_, static_cast<int>(_index),
                                     &new_union);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputUnionType{new_union};
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  avro_value_t new_null;
  int result = avro_value_append(&_parent->val_, &new_null, nullptr);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  result = avro_value_set_null(&new_null);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputVarType{new_null};
}

Writer::OutputVarType Writer::add_null_to_map(const std::string_view& _name,
                                              OutputMapType* _parent) const {
  avro_value_t new_null;
  int result = add_map_entry(_name, _parent, &new_null);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  result = avro_value_set_null(&new_null);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputVarType{new_null};
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  avro_value_t new_null;
  int result = get_object_field(_name, _parent, &new_null);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  result = avro_value_set_null(&new_null);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputVarType{new_null};
}

Writer::OutputVarType Writer::add_null_to_union(
    const size_t _index, OutputUnionType* _parent) const {
  if (_index > static_cast<size_t>(INT_MAX)) {
    throw std::runtime_error(std::string(__FUNCTION__) + " index error");
  }
  avro_value_t new_null;
  int result = avro_value_set_branch(&_parent->val_, static_cast<int>(_index),
                                     &new_null);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  result = avro_value_set_null(&new_null);
  if (result != 0) {
    throw std::runtime_error(std::string(__FUNCTION__) + " error(" +
                             std::to_string(result) + "): " + avro_strerror());
  }
  return OutputVarType{new_null};
}

}  // namespace rfl::avro
