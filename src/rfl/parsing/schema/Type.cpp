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

Type::Type(Boolean _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Bytestring _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Vectorstring _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Int32 _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Int64 _v) noexcept : variant_(std::move(_v)) {}
Type::Type(UInt32 _v) noexcept : variant_(std::move(_v)) {}
Type::Type(UInt64 _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Integer _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Float _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Double _v) noexcept : variant_(std::move(_v)) {}
Type::Type(String _v) noexcept : variant_(std::move(_v)) {}
Type::Type(AnyOf _v) noexcept : variant_(std::move(_v)) {}
Type::Type(DefaultVal _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Deprecated _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Description _v) noexcept : variant_(std::move(_v)) {}
Type::Type(DescribedLiteral _v) noexcept : variant_(std::move(_v)) {}
Type::Type(FixedSizeTypedArray _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Literal _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Object _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Optional _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Reference _v) noexcept : variant_(std::move(_v)) {}
Type::Type(StringMap _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Tuple _v) noexcept : variant_(std::move(_v)) {}
Type::Type(TypedArray _v) noexcept : variant_(std::move(_v)) {}
Type::Type(Validated _v) noexcept : variant_(std::move(_v)) {}

Type::Type(const Type& _other) = default;

Type::Type(Type&& _other) noexcept = default;

Type::~Type() = default;

Type& Type::operator=(const Type& _other) = default;

Type& Type::operator=(Type&& _other) noexcept {
  if (this != &_other) {
    // Stage into a local before replacing variant_ so move-assigning a child
    // owned inside *this cannot destroy the source first.
    auto tmp = std::move(_other.variant_);
    variant_ = std::move(tmp);
  }
  return *this;
}

}  // namespace rfl::parsing::schema
