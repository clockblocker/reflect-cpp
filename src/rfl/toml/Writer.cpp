#include "rfl/toml/Writer.hpp"

namespace rfl::toml {

Writer::Writer(::toml::table* _root) : root_(_root) {}

Writer::~Writer() = default;

Writer::OutputObjectType Writer::object_as_root(const size_t /*_size*/) const {
  return OutputObjectType{root_};
}

Writer::OutputVarType Writer::null_as_root() const { return OutputVarType{}; }

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t _size, OutputArrayType* _parent) const {
  auto& arr = _parent->val_->emplace_back<::toml::array>();
  if (_size > 0) {
    arr.reserve(_size);
  }
  return OutputArrayType{&arr};
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t _size,
    OutputObjectType* _parent) const {
  const auto it = _parent->val_->emplace(_name, ::toml::array()).first;
  auto* const arr = it->second.as_array();
  if (arr != nullptr && _size > 0) {
    arr->reserve(_size);
  }
  return OutputArrayType{arr};
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t /*_size*/, OutputArrayType* _parent) const {
  auto& tbl = _parent->val_->emplace_back<::toml::table>();
  return OutputObjectType{&tbl};
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t /*_size*/,
    OutputObjectType* _parent) const {
  const auto it = _parent->val_->emplace(_name, ::toml::table()).first;
  return OutputObjectType{it->second.as_table()};
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const {
  _parent->val_->push_back(std::string(""));
  return OutputVarType{};
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const {
  _parent->val_->emplace(_name, ::toml::value(std::string("")));
  return OutputVarType{};
}

void Writer::end_array(OutputArrayType* /*_arr*/) const {}

void Writer::end_object(OutputObjectType* /*_obj*/) const {}

}  // namespace rfl::toml
