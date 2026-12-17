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

Type::Type(VariantType&& _variant) noexcept : variant_(std::move(_variant)) {}

Type::Type(Any _v) noexcept : variant_(_v) {}
Type::Type(Boolean _v) noexcept : variant_(_v) {}
Type::Type(Bytestring _v) noexcept : variant_(_v) {}
Type::Type(Vectorstring _v) noexcept : variant_(_v) {}
Type::Type(Int32 _v) noexcept : variant_(_v) {}
Type::Type(Int64 _v) noexcept : variant_(_v) {}
Type::Type(UInt32 _v) noexcept : variant_(_v) {}
Type::Type(UInt64 _v) noexcept : variant_(_v) {}
Type::Type(Integer _v) noexcept : variant_(_v) {}
Type::Type(BoundedInteger _v) noexcept : variant_(_v) {}
Type::Type(Float _v) noexcept : variant_(_v) {}
Type::Type(Double _v) noexcept : variant_(_v) {}
Type::Type(String _v) noexcept : variant_(_v) {}
Type::Type(AnyOf _v) : variant_(std::move(_v)) {}
Type::Type(DefaultVal _v) : variant_(std::move(_v)) {}
Type::Type(Deprecated _v) : variant_(std::move(_v)) {}
Type::Type(Description _v) : variant_(std::move(_v)) {}
Type::Type(DescribedLiteral _v) : variant_(std::move(_v)) {}
Type::Type(FixedSizeTypedArray _v) : variant_(std::move(_v)) {}
Type::Type(Literal _v) : variant_(std::move(_v)) {}
Type::Type(Object _v) : variant_(std::move(_v)) {}
Type::Type(Omittable _v) : variant_(std::move(_v)) {}
Type::Type(Optional _v) : variant_(std::move(_v)) {}
Type::Type(Present _v) : variant_(std::move(_v)) {}
Type::Type(Reference _v) : variant_(std::move(_v)) {}
Type::Type(StringMap _v) : variant_(std::move(_v)) {}
Type::Type(Tuple _v) : variant_(std::move(_v)) {}
Type::Type(TypedArray _v) : variant_(std::move(_v)) {}
Type::Type(Validated _v) : variant_(std::move(_v)) {}

Type::Type(const Type& _other) = default;

Type::Type(Type&& _other) noexcept = default;

Type::~Type() = default;

Type& Type::operator=(const Type& _other) = default;

Type& Type::operator=(Type&& _other) noexcept = default;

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
                     std::optional<std::string> _description) {
  return Type{Type::Deprecated{
      .deprecation_message_ = std::move(_deprecation_message),
      .description_ = std::move(_description),
      .type_ = Ref<Type>::make(std::move(_inner))}};
}

Type wrap_default_val(Type _inner, std::optional<Generic> _default_value) {
  return Type{Type::DefaultVal{.type_ = Ref<Type>::make(std::move(_inner)),
                               .default_value_ = std::move(_default_value)}};
}

}  // namespace rfl::parsing::schema
