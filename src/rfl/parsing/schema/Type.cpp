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

#include "rfl/parsing/schema/Type.hpp"

#include <utility>

namespace rfl::parsing::schema {

/// Requires a lot of template instantiation, so we do not want this to be
/// inlined.

Type::Type() : variant_() {}

Type::Type(const VariantType& _variant) : variant_(_variant) {}

Type::~Type() = default;

void set_default_value(Generic _default, Type* _schema) {
  if (auto* def = rfl::get_if<Type::DefaultVal>(&_schema->variant_)) {
    def->default_value_ = std::move(_default);
  }
}

Type wrap_description(Type _inner, std::string _description) {
  return Type{Type::Description{.description_ = std::move(_description),
                                .type_ = Ref<Type>::make(std::move(_inner))}};
}

Type wrap_deprecated(Type _inner, std::string _deprecation_message,
                     std::string _description) {
  return Type{Type::Deprecated{
      .deprecation_message_ = std::move(_deprecation_message),
      .description_ = std::move(_description),
      .type_ = Ref<Type>::make(std::move(_inner))}};
}

}  // namespace rfl::parsing::schema
