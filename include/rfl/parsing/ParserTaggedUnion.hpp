#ifndef RFL_PARSING_PARSER_TAGGED_UNION_HPP_
#define RFL_PARSING_PARSER_TAGGED_UNION_HPP_

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Literal.hpp"
#include "../Result.hpp"
#include "../TaggedUnion.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/default_tag.hpp"
#include "../internal/has_fields.hpp"
#include "../internal/make_tag.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/tag_t.hpp"
#include "../named_tuple_t.hpp"
#include "../visit.hpp"
#include "Parser_base.hpp"
#include "TaggedUnionWrapper.hpp"
#include "find_field_index.hpp"
#include "is_tagged_union_wrapper.hpp"
#include "schema/Type.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "tagged_union_wrapper_no_ptr.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

template <class T>
struct is_tagged_union : std::false_type {};

template <internal::StringLiteral _discriminator, class... AlternativeTypes>
struct is_tagged_union<TaggedUnion<_discriminator, AlternativeTypes...>>
    : std::true_type {};

template <class T>
constexpr bool is_tagged_union_v =
    is_tagged_union<std::remove_cvref_t<T>>::value;

template <class TagLiteral>
struct TagLiteralStrings;

template <>
struct TagLiteralStrings<Literal<>> {
  static constexpr std::size_t count_ = 0;
  static constexpr const std::string_view* data_ = nullptr;
};

template <internal::StringLiteral... _names>
struct TagLiteralStrings<Literal<_names...>> {
  static constexpr std::size_t count_ = sizeof...(_names);
  static constexpr std::array<std::string_view, count_> names_ = {
      _names.string_view()...};
  static constexpr const std::string_view* data_ = names_.data();
};

RFL_COLD inline Error make_tagged_union_unknown_tag_error(
    const std::string_view _discriminator_name,
    const std::string_view _disc_value, const bool _no_field_names,
    const std::string_view* _allowed_tags, const std::size_t _num_allowed) {
  std::string msg;
  msg.append("Could not parse tagged union, could not match ");
  msg.append(_discriminator_name);
  msg.append(" '");
  msg.append(_disc_value);
  msg.append("'. The following tags are allowed: ");
  for (std::size_t i = 0; i < _num_allowed; ++i) {
    if (i > 0) {
      msg.append(", ");
    }
    msg.append(_allowed_tags[i]);
  }
  const ErrorDetail::PathSegment seg =
      _no_field_names
          ? ErrorDetail::PathSegment(size_t{0})
          : ErrorDetail::PathSegment(std::string(_discriminator_name));
  return make_nested_error(seg, std::move(msg), ErrorKind::invalid_value);
}

RFL_COLD inline Error make_tagged_union_missing_discriminator_error(
    const std::string_view _discriminator_name, const bool _no_field_names,
    const ErrorKind _kind = ErrorKind::other) {
  std::string msg;
  msg.reserve(96 + _discriminator_name.size());
  msg.append("Could not parse tagged union: Could not find field '");
  msg.append(_discriminator_name);
  msg.append("' or type of field was not a string.");
  const ErrorDetail::PathSegment seg =
      _no_field_names
          ? ErrorDetail::PathSegment(size_t{0})
          : ErrorDetail::PathSegment(std::string(_discriminator_name));
  return make_nested_error(seg, std::move(msg), _kind);
}

RFL_COLD inline Error make_tagged_union_alternative_error(
    const std::string_view _discriminator_name,
    const std::string_view _disc_value, Error _e) {
  std::string prefix;
  prefix.reserve(56 + _discriminator_name.size() + _disc_value.size());
  prefix.append("Could not parse tagged union with discriminator ");
  prefix.append(_discriminator_name);
  prefix.append(" '");
  prefix.append(_disc_value);
  prefix.append("': ");
  return wrap_error(prefix, std::move(_e));
}

/// Compile-time tag lookup table built directly from each alternative's
/// `internal::tag_t<_discriminator, AlternativeType>` (supporting both single-
/// and multi-value `rfl::Literal` tags) without `define_literal` O(K^2)
/// template peeling.
template <class... TagLiterals>
struct TaggedUnionTagLookup {
  struct TagGroup {
    const std::string_view* data;
    std::size_t size;
  };

  static constexpr std::size_t total_tags_ =
      (std::size_t{0} + ... + TagLiteralStrings<TagLiterals>::count_);

  static constexpr std::array<TagGroup, sizeof...(TagLiterals)> groups_ = {
      TagGroup{TagLiteralStrings<TagLiterals>::data_,
               TagLiteralStrings<TagLiterals>::count_}...};

  static constexpr std::array<FieldNameEntry, total_tags_>
  make_sorted_table() noexcept {
    std::array<FieldNameEntry, total_tags_> table{};
    std::size_t pos = 0;
    for (std::size_t alt = 0; alt < groups_.size(); ++alt) {
      for (std::size_t j = 0; j < groups_[alt].size; ++j) {
        table[pos++] =
            FieldNameEntry{groups_[alt].data[j], static_cast<int>(alt)};
      }
    }
    if constexpr (total_tags_ > 1) {
      sort_field_name_table(table);
    }
    return table;
  }

  static constexpr std::array<std::string_view, total_tags_>
  make_decl_names() noexcept {
    std::array<std::string_view, total_tags_> names{};
    std::size_t pos = 0;
    for (std::size_t alt = 0; alt < groups_.size(); ++alt) {
      for (std::size_t j = 0; j < groups_[alt].size; ++j) {
        names[pos++] = groups_[alt].data[j];
      }
    }
    return names;
  }

  static constexpr auto sorted_table_ = make_sorted_table();

  static constexpr bool has_duplicates() noexcept {
    for (std::size_t i = 1; i < total_tags_; ++i) {
      if (sorted_table_[i].name == sorted_table_[i - 1].name) {
        return true;
      }
    }
    return false;
  }

  static constexpr bool contains_tag(const std::string_view _disc_value) noexcept {
    for (const auto& entry : sorted_table_) {
      if (entry.name == _disc_value) {
        return true;
      }
    }
    return false;
  }

  static inline int find(const std::string_view _disc_value) noexcept {
    return find_in_field_name_table(sorted_table_, _disc_value);
  }

  static RFL_COLD Error make_unknown_tag_error(
      const std::string_view _discriminator_name,
      const std::string_view _disc_value, const bool _no_field_names) {
    if constexpr (total_tags_ == 0) {
      return make_tagged_union_unknown_tag_error(
          _discriminator_name, _disc_value, _no_field_names, nullptr, 0);
    } else {
      static constexpr auto decl_names = make_decl_names();
      return make_tagged_union_unknown_tag_error(
          _discriminator_name, _disc_value, _no_field_names, decl_names.data(),
          decl_names.size());
    }
  }
};

struct TaggedUnionDiscriminator {
  std::string value;
  bool defaulted = false;
};

/// Retrieves the discriminator string from a tagged union input object/array.
/// Parameterized only by `(R, _discriminator, _no_field_names, ProcessorsType)` —
/// never `AlternativeTypes...`.
template <class R, internal::StringLiteral _discriminator, bool _no_field_names,
          class ProcessorsType>
inline Result<TaggedUnionDiscriminator> get_tagged_union_discriminator(
    const R& _r, const typename R::InputVarType& _var) noexcept {
  if constexpr (_no_field_names) {
    static_assert(!internal::has_default_tag_v<ProcessorsType, _discriminator>,
                  "rfl::DefaultTag cannot be used with rfl::NoFieldNames.");
    auto arr = _r.to_array(_var);
    if (!arr) [[unlikely]] {
      return error(std::move(arr).error());
    }
    auto field = _r.get_field_from_array(0, *arr);
    if (!field) [[unlikely]] {
      return error(make_tagged_union_missing_discriminator_error(
          _discriminator.string_view(), true, field.error().kind()));
    }
    auto disc = _r.template to_basic_type<std::string>(*field);
    if (!disc) [[unlikely]] {
      return error(make_tagged_union_missing_discriminator_error(
          _discriminator.string_view(), true, disc.error().kind()));
    }
    return TaggedUnionDiscriminator{.value = std::move(*disc),
                                    .defaulted = false};
  } else {
    auto obj = _r.to_object(_var);
    if (!obj) [[unlikely]] {
      return error(std::move(obj).error());
    }
    auto field = _r.get_field_from_object(_discriminator.str(), *obj);
    if (!field) [[unlikely]] {
      if constexpr (internal::has_default_tag_v<ProcessorsType,
                                                _discriminator>) {
        static_assert(
            internal::default_tag_count_v<ProcessorsType, _discriminator> <= 1,
            "Multiple rfl::DefaultTag processors for the same discriminator are "
            "not allowed.");
        return TaggedUnionDiscriminator{
            .value = internal::default_tag_literal_v<ProcessorsType,
                                                     _discriminator>
                         .str(),
            .defaulted = true};
      }
      return error(make_tagged_union_missing_discriminator_error(
          _discriminator.string_view(), false, field.error().kind()));
    }
    auto disc = _r.template to_basic_type<std::string>(*field);
    if (!disc) [[unlikely]] {
      return error(make_tagged_union_missing_discriminator_error(
          _discriminator.string_view(), false, disc.error().kind()));
    }
    return TaggedUnionDiscriminator{.value = std::move(*disc),
                                    .defaulted = false};
  }
}

/// Computes the wrapped (or unwrapped) representation type for one tagged union
/// alternative without requiring `T` to be copy-constructible.
template <internal::StringLiteral _discriminator, class T>
struct tagged_union_wrapped_type {
  static auto deduce() {
    if constexpr (named_tuple_t<T>::Names::template contains<
                      _discriminator>()) {
      return std::type_identity<T>{};
    } else {
      using TagType = std::remove_cvref_t<internal::tag_t<_discriminator, T>>;
      if constexpr (internal::has_fields<std::remove_cvref_t<T>>()) {
        return std::type_identity<
            TaggedUnionWrapperWithFields<T, TagType, _discriminator>>{};
      } else {
        return std::type_identity<
            TaggedUnionWrapperNoFields<T, TagType, _discriminator>>{};
      }
    }
  }

  using Type = typename decltype(deduce())::type;
};

/// Reads one tagged union alternative. Parameterized only by
/// `(R, W, _discriminator, AlternativeType, ProcessorsType)` — never the
/// enclosing `AlternativeTypes...` pack.
template <class R, class W, internal::StringLiteral _discriminator,
          class AlternativeType, class ProcessorsType>
inline std::optional<std::remove_cvref_t<AlternativeType>>
read_tagged_union_alternative(const R& _r, const std::string_view _disc_value,
                              const bool _defaulted,
                              const typename R::InputVarType& _var,
                              std::optional<Error>* _err) noexcept {
  using CleanAltType = std::remove_cvref_t<AlternativeType>;
  if constexpr (!internal::no_field_names_v<ProcessorsType> &&
                internal::has_default_tag_v<ProcessorsType, _discriminator> &&
                !named_tuple_t<CleanAltType>::Names::template contains<
                    _discriminator>()) {
    if (_defaulted) {
      auto res = Parser<R, W, CleanAltType, ProcessorsType>::read(_r, _var);
      if (!res) [[unlikely]] {
        _err->emplace(make_tagged_union_alternative_error(
            _discriminator.string_view(), _disc_value, std::move(res).error()));
        return std::nullopt;
      }
      return std::optional<CleanAltType>(std::in_place, std::move(*res));
    }
  } else {
    (void)_defaulted;
  }
  using WrappedType = tagged_union_wrapper_no_ptr_t<
      typename tagged_union_wrapped_type<_discriminator, CleanAltType>::Type>;
  auto res = Parser<R, W, WrappedType, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    _err->emplace(make_tagged_union_alternative_error(
        _discriminator.string_view(), _disc_value, std::move(res).error()));
    return std::nullopt;
  }
  if constexpr (is_tagged_union_wrapper_v<WrappedType>) {
    return std::optional<CleanAltType>(std::in_place,
                                       std::move((*res).fields()));
  } else {
    return std::optional<CleanAltType>(std::in_place, std::move(*res));
  }
}

template <class TaggedUnionType, class AltType>
RFL_ALWAYS_INLINE void assign_tagged_union_if_present(
    std::optional<TaggedUnionType>* _out,
    std::optional<AltType>&& _val) noexcept {
  if (_val) [[likely]] {
    _out->emplace(std::move(*_val));
  }
}

/// Namespace-scope visitor for writing one tagged union alternative,
/// parameterized only by `(R, W, _discriminator, ProcessorsType, P)` and the
/// active alternative `T` — never `AlternativeTypes...`.
template <class R, class W, internal::StringLiteral _discriminator,
          class ProcessorsType, class P>
struct TaggedUnionWriter {
  const W& w_;
  const P& parent_;

  template <class T>
  void operator()(const T& _val) const {
    if constexpr (named_tuple_t<T>::Names::template contains<
                      _discriminator>()) {
      // The object already contains the tag, so it can be written as it is,
      // without the copy that wrapping would make.
      Parser<R, W, T, ProcessorsType>::write(w_, _val, parent_);
    } else {
      const auto tag = internal::make_tag<_discriminator, T>(_val);
      using TagType = std::remove_cvref_t<decltype(tag)>;
      if constexpr (internal::has_fields<std::remove_cvref_t<T>>()) {
        using WrapperType =
            TaggedUnionWrapperWithFields<T, TagType, _discriminator>;
        const auto wrapped = WrapperType{.tag = tag, .fields = &_val};
        Parser<R, W, WrapperType, ProcessorsType>::write(w_, wrapped, parent_);
      } else {
        using WrapperType =
            TaggedUnionWrapperNoFields<T, TagType, _discriminator>;
        const auto wrapped = WrapperType{.tag = tag, .fields = &_val};
        Parser<R, W, WrapperType, ProcessorsType>::write(w_, wrapped, parent_);
      }
    }
  }
};

/// Namespace-scope schema builder for one tagged union alternative,
/// parameterized only by `(R, W, _discriminator, AlternativeType, ProcessorsType)`.
template <class R, class W, internal::StringLiteral _discriminator,
          class AlternativeType, class ProcessorsType>
inline schema::Type tagged_union_alternative_to_schema(
    std::map<std::string, schema::Type>* _definitions) noexcept {
  using WrappedType =
      typename tagged_union_wrapped_type<_discriminator, AlternativeType>::Type;
  return Parser<R, W, WrappedType, ProcessorsType>::to_schema(_definitions);
}

template <class R, class W, class T, class ProcessorsType>
struct ParserTaggedUnion;

template <class R, class W, internal::StringLiteral _discriminator,
          class... AlternativeTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W,
                              TaggedUnion<_discriminator, AlternativeTypes...>>
struct ParserTaggedUnion<R, W, TaggedUnion<_discriminator, AlternativeTypes...>,
                         ProcessorsType> {
  using TaggedUnionType = TaggedUnion<_discriminator, AlternativeTypes...>;
  using ResultType = Result<TaggedUnionType>;

 public:
  using InputObjectType = typename R::InputObjectType;
  using InputVarType = typename R::InputVarType;

  constexpr static bool no_field_names_ =
      internal::no_field_names_v<ProcessorsType>;

  using InputObjectOrArrayType =
      std::conditional_t<no_field_names_, typename R::InputArrayType,
                         typename R::InputObjectType>;

  /**
   * @brief Reads a tagged union from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed tagged union or an error.
   */
  static ResultType read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (schemaful::IsSchemafulReader<R>) {
      auto res =
          Parser<R, W, Variant<AlternativeTypes...>, ProcessorsType>::read(
              _r, _var);
      if (!res) [[unlikely]] {
        return error(std::move(res).error());
      }
      return TaggedUnionType(std::move(*res));

    } else {
      auto disc = get_tagged_union_discriminator<
          R, _discriminator, no_field_names_, ProcessorsType>(_r, _var);
      if (!disc) [[unlikely]] {
        return error(std::move(disc).error());
      }
      return find_matching_alternative(
          _r, *disc, _var,
          std::make_integer_sequence<int, sizeof...(AlternativeTypes)>());
    }
  }

  /**
   * @brief Writes a tagged union to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _tagged_union The tagged union to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const TaggedUnionType& _tagged_union,
                    const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      Parser<R, W, Variant<AlternativeTypes...>, ProcessorsType>::write(
          _w, _tagged_union.variant(), _parent);
    } else {
      rfl::visit(
          TaggedUnionWriter<R, W, _discriminator, ProcessorsType, P>{_w,
                                                                     _parent},
          _tagged_union.variant());
    }
  }

  /**
   * @brief Generates the schema for the tagged union.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) noexcept {
    if constexpr (schemaful::IsSchemafulReader<R> &&
                  schemaful::IsSchemafulWriter<W>) {
      return Parser<R, W, Variant<AlternativeTypes...>,
                    ProcessorsType>::to_schema(_definitions);
    } else {
      // The tags are unique, so a value can match at most one alternative.
      std::vector<schema::Type> types;
      types.reserve(sizeof...(AlternativeTypes));
      (types.emplace_back(
           tagged_union_alternative_to_schema<R, W, _discriminator,
                                              AlternativeTypes, ProcessorsType>(
               _definitions)),
       ...);
      return schema::Type{schema::Type::AnyOf{.types_ = std::move(types),
                                              .mutually_exclusive_ = true}};
    }
  }

 private:
  template <int... _is>
  static ResultType find_matching_alternative(
      const R& _r, const TaggedUnionDiscriminator& _disc,
      const InputVarType& _var,
      std::integer_sequence<int, _is...>) noexcept {
    using TagLookup = TaggedUnionTagLookup<std::remove_cvref_t<
        internal::tag_t<_discriminator, AlternativeTypes>>...>;
    static_assert(!TagLookup::has_duplicates(),
                  "Duplicate tags are not allowed inside tagged unions.");
    if constexpr (internal::has_default_tag_v<ProcessorsType, _discriminator>) {
      static_assert(!no_field_names_,
                    "rfl::DefaultTag cannot be used with rfl::NoFieldNames.");
      static_assert(
          internal::default_tag_count_v<ProcessorsType, _discriminator> <= 1,
          "Multiple rfl::DefaultTag processors for the same discriminator are "
          "not allowed.");
      static_assert(
          TagLookup::contains_tag(
              internal::default_tag_literal_v<ProcessorsType, _discriminator>
                  .string_view()),
          "rfl::DefaultTag default value must match one of the TaggedUnion "
          "alternatives' tags.");
    }
    const int idx = TagLookup::find(_disc.value);
    std::optional<TaggedUnionType> val;
    std::optional<Error> err;
    if (idx >= 0) [[likely]] {
      static_cast<void>(
          ((idx == _is
                ? (assign_tagged_union_if_present(
                       &val,
                       read_tagged_union_alternative<
                           R, W, _discriminator,
                           std::remove_cvref_t<AlternativeTypes>,
                           ProcessorsType>(_r, _disc.value, _disc.defaulted,
                                           _var, &err)),
                   true)
                : false) ||
           ...));
    }
    if (val) [[likely]] {
      return std::move(*val);
    }
    if (err) [[unlikely]] {
      return error(std::move(*err));
    }
    return error(TagLookup::make_unknown_tag_error(_discriminator.string_view(),
                                                   _disc.value,
                                                   no_field_names_));
  }
};

}  // namespace rfl::parsing

#endif
