#ifndef RFL_PARSING_PARSER_TAGGED_UNION_HPP_
#define RFL_PARSING_PARSER_TAGGED_UNION_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <exception>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../TaggedUnion.hpp"
#include "../always_false.hpp"
#include "../internal/default_tag.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/to_ptr_named_tuple.hpp"
#include "../named_tuple_t.hpp"
#include "../visit.hpp"
#include "../wire.hpp"
#include "Parser_base.hpp"
#include "TaggedUnionWrapper.hpp"
#include "cold_errors.hpp"
#include "is_tagged_union_wrapper.hpp"
#include "read_and_wrap.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "tagged_union_wrapper_no_ptr.hpp"

namespace rfl::parsing {

template <class T>
struct is_tagged_union : std::false_type {};

template <internal::StringLiteral _discriminator, class... AlternativeTypes>
struct is_tagged_union<TaggedUnion<_discriminator, AlternativeTypes...>>
    : std::true_type {};

template <class T>
constexpr bool is_tagged_union_v =
    is_tagged_union<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, class ProcessorsType>
struct ParserTaggedUnion;

template <class R, class W, internal::StringLiteral _discriminator,
          class... AlternativeTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W,
                              TaggedUnion<_discriminator, AlternativeTypes...>>
struct ParserTaggedUnion<R, W, TaggedUnion<_discriminator, AlternativeTypes...>,
                         ProcessorsType> {
  using ResultType = Result<TaggedUnion<_discriminator, AlternativeTypes...>>;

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
  static ResultType read(const R& _r, const InputVarType& _var) {
    if constexpr (schemaful::IsSchemafulReader<R>) {
      return read_and_wrap<TaggedUnion<_discriminator, AlternativeTypes...>,
                           Variant<AlternativeTypes...>, R, W, ProcessorsType>(
          _r, _var, "Unknown exception while constructing tagged union.");

    } else if constexpr (no_field_names_) {
      auto arr = _r.to_array(_var);
      if (!arr) [[unlikely]] {
        return error(std::move(arr).error());
      }
      return read_from_array(_r, *arr, _var);
    } else {
      auto obj = _r.to_object(_var);
      if (!obj) [[unlikely]] {
        return error(std::move(obj).error());
      }
      return read_from_object(_r, *obj, _var);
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
  static void write(
      const W& _w,
      const TaggedUnion<_discriminator, AlternativeTypes...>& _tagged_union,
      const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      Parser<R, W, Variant<AlternativeTypes...>, ProcessorsType>::write(
          _w, _tagged_union.variant(), _parent);
    } else {
      rfl::visit([&](const auto& _val) { write_wrapped(_w, _val, _parent); },
                 _tagged_union.variant());
    }
  }

 private:
  struct DiscriminatorView {
    std::string_view value;
    bool defaulted = false;
  };

  static constexpr bool kSupportsCursorScan =
      !no_field_names_ &&
      requires(InputObjectType& o, std::string_view& k, InputVarType& v) {
        { o.next(k, v) } -> std::convertible_to<bool>;
      };

  using UnionType = TaggedUnion<_discriminator, AlternativeTypes...>;
  using TagInfo = wire::TaggedUnionInfo<UnionType>;
  using ReadAltFn = ResultType (*)(const R&, DiscriminatorView,
                                   const InputVarType&);

  template <class Fn>
  static ResultType dispatch_disc_field(const R& _r, const InputVarType& _field,
                                        Fn&& _fn) {
    if constexpr (requires(const InputVarType& v, std::string_view& sv) {
                    v.try_clean_string_view(sv);
                  }) {
      std::string_view sv;
      if (_field.try_clean_string_view(sv)) [[likely]] {
        return std::forward<Fn>(_fn)(DiscriminatorView{sv, false});
      }
    }
    auto s = _r.template to_basic_type<std::string>(_field);
    if (!s) [[unlikely]] {
      return error(make_tagged_union_missing_discriminator_error(
          _discriminator.string_view(), no_field_names_));
    }
    return std::forward<Fn>(_fn)(DiscriminatorView{*s, false});
  }

  static ResultType read_from_array(const R& _r,
                                    const typename R::InputArrayType& _arr,
                                    const InputVarType& _var) {
    static_assert(!internal::has_default_tag_v<ProcessorsType, _discriminator>,
                  "rfl::DefaultTag cannot be used with rfl::NoFieldNames.");
    constexpr int disc_idx = []() consteval -> int {
      if constexpr (sizeof...(AlternativeTypes) > 0) {
        using FirstAlt =
            std::variant_alternative_t<0, std::variant<AlternativeTypes...>>;
        constexpr int first = alt_disc_idx<FirstAlt>();
        return first >= 0 ? first : 0;
      } else {
        return 0;
      }
    }();
    static_assert(
        ((alt_disc_idx<AlternativeTypes>() == disc_idx) && ...),
        "Under rfl::NoFieldNames, every TaggedUnion alternative must place "
        "the discriminator at the same positional index.");
    auto field = _r.get_field_from_array(disc_idx, _arr);
    if (!field) [[unlikely]] {
      return error(make_tagged_union_missing_discriminator_error(
          _discriminator.string_view(), true));
    }
    return dispatch_disc_field(
        _r, *field, [&](const DiscriminatorView _disc) -> ResultType {
          return find_matching_alternative(_r, _disc, _var);
        });
  }

  static ResultType handle_missing_discriminator(const R& _r,
                                                 const InputVarType& _var) {
    if constexpr (internal::has_default_tag_v<ProcessorsType, _discriminator>) {
      static_assert(
          internal::default_tag_count_v<ProcessorsType, _discriminator> <= 1,
          "Multiple rfl::DefaultTag processors for the same discriminator "
          "are not allowed.");
      const DiscriminatorView disc{
          .value = internal::default_tag_literal_v<ProcessorsType,
                                                   _discriminator>
                       .string_view(),
          .defaulted = true};
      return find_matching_alternative(_r, disc, _var);
    } else {
      return error(make_tagged_union_missing_discriminator_error(
          _discriminator.string_view(), false));
    }
  }

  static ResultType read_from_object(const R& _r, InputObjectType& _obj,
                                     const InputVarType& _var) {
    if constexpr (kSupportsCursorScan) {
      std::string_view key;
      InputVarType field;
      bool found = false;
      while (_obj.next(key, field)) {
        if (key == _discriminator.string_view()) {
          found = true;
          break;
        }
      }
      if (reader_has_syntax_error(_r)) [[unlikely]] {
        return error("Could not parse document.");
      }
      if (!found) {
        return handle_missing_discriminator(_r, _var);
      }
      return dispatch_disc_field(
          _r, field, [&](const DiscriminatorView _disc) -> ResultType {
            return find_matching_alternative(_r, _disc, _var);
          });
    } else {
      auto field = [&]() {
        if constexpr (requires {
                        _r.get_field_from_object(_discriminator.string_view(),
                                                 _obj);
                      }) {
          return _r.get_field_from_object(_discriminator.string_view(), _obj);
        } else {
          return _r.get_field_from_object(_discriminator.str(), _obj);
        }
      }();
      if (!field) {
        return handle_missing_discriminator(_r, _var);
      }
      return dispatch_disc_field(
          _r, *field, [&](const DiscriminatorView _disc) -> ResultType {
            return find_matching_alternative(_r, _disc, _var);
          });
    }
  }

  static ResultType find_matching_alternative(const R& _r,
                                              const DiscriminatorView _disc,
                                              const InputVarType& _var) {
    using PossibleTags = possible_tags_t<UnionType>;
    static_assert(!PossibleTags::has_duplicates(),
                  "Duplicate tags are not allowed inside tagged unions.");
    if constexpr (internal::has_default_tag_v<ProcessorsType, _discriminator>) {
      static_assert(!no_field_names_,
                    "rfl::DefaultTag cannot be used with rfl::NoFieldNames.");
      static_assert(
          internal::default_tag_count_v<ProcessorsType, _discriminator> <= 1,
          "Multiple rfl::DefaultTag processors for the same discriminator are "
          "not allowed.");
      static_assert(
          PossibleTags::template contains<internal::default_tag_literal_v<
              ProcessorsType, _discriminator>>(),
          "rfl::DefaultTag default value must match one of the TaggedUnion "
          "alternatives' tags.");
    }
    if constexpr (sizeof...(AlternativeTypes) > 0) {
      const std::size_t alt_idx = TagInfo::find_alternative(_disc.value);
      if (alt_idx < sizeof...(AlternativeTypes)) [[likely]] {
        static constexpr auto kReadAlts = []() consteval {
          return []<std::size_t... _is>(
                     std::index_sequence<_is...>) consteval {
            return std::array<ReadAltFn, sizeof...(AlternativeTypes)>{
                &read_alternative<_is>...};
          }(std::make_index_sequence<sizeof...(AlternativeTypes)>{});
        }();
        return kReadAlts[alt_idx](_r, _disc, _var);
      }
    }
    const auto names = PossibleTags::names();
    return error(make_tagged_union_unknown_tag_error(
        _discriminator.string_view(), _disc.value, no_field_names_, names));
  }

  template <std::size_t _i>
  static ResultType read_alternative(const R& _r, const DiscriminatorView _disc,
                                     const InputVarType& _var) {
    using AlternativeType = std::remove_cvref_t<
        std::variant_alternative_t<_i, std::variant<AlternativeTypes...>>>;

    const auto embellish_error = [&](Error _e) {
      return make_tagged_union_alternative_error(
          _discriminator.string_view(), _disc.value, std::move(_e));
    };

    using T = tagged_union_wrapper_no_ptr_t<decltype(
        wrap_if_necessary<AlternativeType>(std::declval<AlternativeType>()))>;

    auto parsed = [&]() -> Result<T> {
      if constexpr (!no_field_names_ &&
                    internal::has_default_tag_v<ProcessorsType,
                                                _discriminator>) {
        constexpr auto kDefTag =
            internal::default_tag_literal_v<ProcessorsType, _discriminator>;
        using AltTag =
            std::remove_cvref_t<internal::tag_t<_discriminator, AlternativeType>>;
        if constexpr (AltTag::template contains<kDefTag>()) {
          if (_disc.defaulted) {
            using DefaultedProcs =
                internal::add_defaulted_tag_field_t<ProcessorsType, T,
                                                    _discriminator, kDefTag>;
            return guarded_parser_read<Parser<R, W, T, DefaultedProcs>>(_r, _var);
          }
        }
      }
      return guarded_parser_read<Parser<R, W, T, ProcessorsType>>(_r, _var);
    }();
    if (!parsed) {
      return error(embellish_error(std::move(parsed).error()));
    }
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      if constexpr (is_tagged_union_wrapper_v<T>) {
        return ResultType(UnionType(std::move(parsed->fields())));
      } else {
        return ResultType(UnionType(std::move(*parsed)));
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return error(embellish_error(Error(e.what())));
    } catch (...) {
      return error(embellish_error(
          Error("Unknown exception while constructing tagged union.")));
    }
#endif
  }

  template <class Alt>
  static consteval int alt_disc_idx() noexcept {
    using EmptyProcNT = internal::processed_t<NamedTuple<>, ProcessorsType>;
    using RawDiscNT = NamedTuple<Field<_discriminator, std::string>>;
    using ProcDiscNT = internal::processed_t<RawDiscNT, ProcessorsType>;
    constexpr std::string_view kTransformedDisc = []() consteval {
      constexpr auto empty_names = EmptyProcNT::Names::kNames;
      constexpr auto disc_names = ProcDiscNT::Names::kNames;
      std::string_view found{};
      std::size_t count = 0;
      for (const auto n : disc_names) {
        bool in_empty = false;
        for (const auto e : empty_names) {
          if (n == e) {
            in_empty = true;
            break;
          }
        }
        if (!in_empty) {
          found = n;
          ++count;
        }
      }
      if (count == 1U) {
        return found;
      }
      return _discriminator.string_view();
    }();

    using U = std::remove_cvref_t<Alt>;
    using Wrapped = tagged_union_wrapper_no_ptr_t<decltype(
        wrap_if_necessary<U>(std::declval<U>()))>;
    using Processed = internal::processed_t<Wrapped, ProcessorsType>;
    constexpr auto names = Processed::Names::kNames;
    for (std::size_t idx = 0; idx < names.size(); ++idx) {
      if (names[idx] == _discriminator.string_view() ||
          names[idx] == kTransformedDisc) {
        return static_cast<int>(idx);
      }
    }
    return -1;
  }

  /// Writes a wrapped version of the original object, which contains the tag.
  template <class T, class P>
  static void write_wrapped(const W& _w, const T& _val, const P& _parent) {
    if constexpr (named_tuple_t<T>::Names::template contains<
                      _discriminator>()) {
      // The object already contains the tag, so it can be written as it is,
      // without the copy that wrap_if_necessary would make.
      Parser<R, W, T, ProcessorsType>::write(_w, _val, _parent);
    } else {
      const auto wrapped = wrap_if_necessary<T>(_val);
      using TargetWrapper = tagged_union_wrapper_no_ptr_t<decltype(wrapped)>;
      auto processed = ProcessorsType::template process<TargetWrapper>(
          internal::to_ptr_named_tuple(wrapped));
      using ProcessedType = std::remove_cvref_t<decltype(processed)>;
      using NTP = Parser<R, W, ProcessedType, ProcessorsType>;
      if constexpr (internal::metadata_has_field_skip_write_v<
                        internal::effective_meta_target_t<TargetWrapper>> &&
                    requires {
                      NTP::template write_for_owner<TargetWrapper>(
                          _w, processed, _parent);
                    }) {
        NTP::template write_for_owner<TargetWrapper>(_w, processed, _parent);
      } else {
        NTP::write(_w, processed, _parent);
      }
    }
  }

  /// Generates a wrapped version of the original object, which contains the
  /// tag, if the object doesn't already contain the wrap.
  template <class T>
  static auto wrap_if_necessary(const T& _val) {
    if constexpr (named_tuple_t<T>::Names::template contains<
                      _discriminator>()) {
      return _val;
    } else {
      const auto tag = internal::make_tag<_discriminator, T>(_val);
      using TagType = std::remove_cvref_t<decltype(tag)>;
      if constexpr (internal::has_fields<std::remove_cvref_t<T>>()) {
        using WrapperType =
            TaggedUnionWrapperWithFields<T, TagType, _discriminator>;
        return WrapperType{.tag = tag, .fields = &_val};
      } else {
        using WrapperType =
            TaggedUnionWrapperNoFields<T, TagType, _discriminator>;
        return WrapperType{.tag = tag, .fields = &_val};
      }
    }
  }
};

}  // namespace rfl::parsing

#endif
