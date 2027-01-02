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

#include "rfl/generic/Writer.hpp"

#include <cstddef>
#include <new>

namespace rfl::generic {

namespace {

template <class Container>
Container* init_container(Generic& _slot, const std::size_t _size) {
  auto& value = _slot.variant().emplace<Container>();
  // Size is a best-effort hint: never let an oversized hint terminate a
  // noexcept writer call when the actual payload would fit. Actual element
  // insertion (emplace_back/insert) retains existing writer noexcept semantics.
  if (_size > 0 && _size <= value.max_size()) {
    try {
      value.reserve(_size);
    } catch (const std::bad_alloc&) {
      // Fall back to on-demand growth if preallocation fails.
    }
  }
  return &value;
}

}  // namespace

Writer::OutputArrayType Writer::array_as_root(
    const size_t _size) const noexcept {
  return OutputArray{init_container<Generic::Array>(root_, _size)};
}

Writer::OutputObjectType Writer::object_as_root(
    const size_t _size) const noexcept {
  return OutputObject{init_container<Generic::Object>(root_, _size)};
}

Writer::OutputVarType Writer::null_as_root() const noexcept {
  root_ = Generic::Null;
  return root_;
}

Writer::OutputArrayType Writer::add_array_to_array(
    const size_t _size, OutputArrayType* _parent) const noexcept {
  auto& slot = _parent->val_->emplace_back();
  return OutputArrayType{init_container<Generic::Array>(slot, _size)};
}

Writer::OutputArrayType Writer::add_array_to_object(
    const std::string_view& _name, const size_t _size,
    OutputObjectType* _parent) const noexcept {
  _parent->val_->insert(_name, Generic{});
  auto& slot = _parent->val_->rbegin()->second;
  return OutputArrayType{init_container<Generic::Array>(slot, _size)};
}

Writer::OutputObjectType Writer::add_object_to_array(
    const size_t _size, OutputArrayType* _parent) const noexcept {
  auto& slot = _parent->val_->emplace_back();
  return OutputObjectType{init_container<Generic::Object>(slot, _size)};
}

Writer::OutputObjectType Writer::add_object_to_object(
    const std::string_view& _name, const size_t _size,
    OutputObjectType* _parent) const noexcept {
  _parent->val_->insert(_name, Generic{});
  auto& slot = _parent->val_->rbegin()->second;
  return OutputObjectType{init_container<Generic::Object>(slot, _size)};
}

Writer::OutputVarType Writer::add_null_to_array(
    OutputArrayType* _parent) const noexcept {
  _parent->val_->push_back(Generic(Generic::Null));
  return Generic::Null;
}

Writer::OutputVarType Writer::add_null_to_object(
    const std::string_view& _name, OutputObjectType* _parent) const noexcept {
  _parent->val_->insert(_name, Generic(Generic::Null));
  return Generic::Null;
}

}  // namespace rfl::generic
