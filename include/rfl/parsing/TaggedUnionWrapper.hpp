#ifndef RFL_PARSING_TAGGEDUNIONWRAPPER_HPP_
#define RFL_PARSING_TAGGEDUNIONWRAPPER_HPP_

#include <type_traits>

#include "../Field.hpp"
#include "../Flatten.hpp"
#include "../Rename.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/cpp20/num_fields.hpp"

namespace rfl {
namespace parsing {

template <class T, class TagType, internal::StringLiteral _discriminator,
          bool _as_const_pointer = true>
struct TaggedUnionWrapperNoFields {
  static constexpr auto discriminator = _discriminator;
  using Type = std::remove_cvref_t<T>;
  using RflMetadataTarget = std::remove_cvref_t<T>;
  static constexpr std::size_t kRflMetadataFieldOffset = 1;
  using FlattenedType =
      std::conditional_t<_as_const_pointer, const Type*, Type>;
  rfl::Rename<_discriminator, TagType> tag;
  rfl::Flatten<FlattenedType> fields;
};

template <class T, class TagType, internal::StringLiteral _discriminator,
          bool _as_const_pointer = true>
struct TaggedUnionWrapperWithFields {
  static constexpr auto discriminator = _discriminator;
  using Type = T;
  using RflMetadataTarget = std::remove_cvref_t<T>;
  static constexpr std::size_t kRflMetadataFieldOffset = 1;
  using FlattenedType =
      std::conditional_t<_as_const_pointer, const Type*, Type>;
  rfl::Field<_discriminator, TagType> tag;
  rfl::Flatten<FlattenedType> fields;
};

}  // namespace parsing
}  // namespace rfl

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
namespace rfl::internal::cpp20 {

// Both wrappers have exactly two fields. Probing shorter aggregate initializers
// can make MSVC instantiate the flattened alternative's default constructor,
// even for recursive Box/Ref members whose pointee cannot be default-created.
template <class T, class Tag, StringLiteral _disc, bool _ptr>
constexpr std::size_t
    num_fields<parsing::TaggedUnionWrapperNoFields<T, Tag, _disc, _ptr>> = 2;

template <class T, class Tag, StringLiteral _disc, bool _ptr>
constexpr std::size_t
    num_fields<parsing::TaggedUnionWrapperWithFields<T, Tag, _disc, _ptr>> = 2;

}  // namespace rfl::internal::cpp20
#endif

#endif
