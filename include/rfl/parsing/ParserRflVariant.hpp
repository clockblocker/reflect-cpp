#ifndef RFL_PARSING_PARSER_RFL_VARIANT_HPP_
#define RFL_PARSING_PARSER_RFL_VARIANT_HPP_

#include <map>
#include <type_traits>

#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/all_fields.hpp"
#include "../internal/cold.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/variants_as_one_of_v.hpp"
#include "../visit.hpp"
#include "FieldVariantParser.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "schema/Type_fwd.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/VariantReader.hpp"
#include "to_single_error_message.hpp"
#include "variant_probe_state.hpp"

namespace rfl::parsing {

template <class T>
struct is_rfl_variant : std::false_type {};

template <class... T>
struct is_rfl_variant<rfl::Variant<T...>> : std::true_type {};

template <class T>
constexpr bool is_rfl_variant_v = is_rfl_variant<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, class ProcessorsType>
class ParserRflVariant;

template <class R, class W, class... AlternativeTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, rfl::Variant<AlternativeTypes...>>
class ParserRflVariant<R, W, rfl::Variant<AlternativeTypes...>,
                       ProcessorsType> {
  using ParentType = Parent<W>;

 public:
  using InputVarType = typename R::InputVarType;

  /**
   * @brief Reads an rfl::Variant from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed rfl::Variant or an error.
   */
  static Result<rfl::Variant<AlternativeTypes...>> read(
      const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulReader<R>) {
        using WrappedType = rfl::Variant<NamedTuple<AlternativeTypes>...>;
        return Parser<R, W, WrappedType, ProcessorsType>::read(_r, _var)
            .transform(
                [](auto&& _variant) -> rfl::Variant<AlternativeTypes...> {
                  return std::move(_variant).visit([](auto&& _named_tuple) {
                    return rfl::Variant<AlternativeTypes...>(std::move(
                        std::move(_named_tuple).fields().template get<0>()));
                  });
                });

      } else {
        return FieldVariantParser<R, W, ProcessorsType,
                                  AlternativeTypes...>::read(_r, _var);
      }

    } else if constexpr (schemaful::IsSchemafulReader<R>) {
      using V = schemaful::VariantReader<R, W, Variant<AlternativeTypes...>,
                                         ProcessorsType, AlternativeTypes...>;
      return _r.to_union(_var).and_then([&](const auto& _u) {
        return _r.template read_union<Variant<AlternativeTypes...>, V>(_u);
      });

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<AlternativeTypes, remove_namespaces>...>;
      const auto from_field_variant =
          [](auto&& _field) -> rfl::Variant<AlternativeTypes...> {
        return std::move(_field.value());
      };
      return Parser<R, W, FieldVariantType, ProcessorsType>::read(_r, _var)
          .transform([&](FieldVariantType&& _f) {
            return _f.visit(from_field_variant);
          });

    } else {
      return read_untagged_variant(
          _r, _var, std::make_index_sequence<sizeof...(AlternativeTypes)>());
    }
  }

  /**
   * @brief Writes an rfl::Variant to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _variant The rfl::Variant to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w,
                    const rfl::Variant<AlternativeTypes...>& _variant,
                    const P& _parent) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulWriter<W>) {
        using WrappedType = rfl::Variant<
            NamedTuple<Field<AlternativeTypes::name_,
                             const typename AlternativeTypes::Type*>>...>;
        const auto to_wrapped = [](const auto& _variant) -> WrappedType {
          return _variant.visit([](const auto& _field) -> WrappedType {
            return make_named_tuple(internal::to_ptr_field(_field));
          });
        };
        Parser<R, W, WrappedType, ProcessorsType>::write(
            _w, to_wrapped(_variant), _parent);

      } else {
        FieldVariantParser<R, W, ProcessorsType, AlternativeTypes...>::write(
            _w, _variant, _parent);
      }

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      return rfl::visit(
          [&](const auto& _v) {
            using Type = std::remove_cvref_t<decltype(_v)>;
            auto u = ParentType::add_union(_w, _parent);
            using UnionType = typename ParentType::template Union<decltype(u)>;
            auto p = UnionType{.index_ = static_cast<size_t>(_variant.index()),
                               .union_ = &u};
            Parser<R, W, Type, ProcessorsType>::write(_w, _v, p);
          },
          _variant);

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType =
          rfl::Variant<VariantAlternativeWrapper<const AlternativeTypes*,
                                                 remove_namespaces>...>;
      const auto to_field_variant =
          []<class T>(const T& _t) -> FieldVariantType {
        return VariantAlternativeWrapper<const T*, remove_namespaces>(&_t);
      };
      Parser<R, W, FieldVariantType, ProcessorsType>::write(
          _w, _variant.visit(to_field_variant), _parent);

    } else {
      const auto handle = [&](const auto& _v) {
        using Type = std::remove_cvref_t<decltype(_v)>;
        Parser<R, W, Type, ProcessorsType>::write(_w, _v, _parent);
      };
      return rfl::visit(handle, _variant);
    }
  }

  /**
   * @brief Generates the schema for the rfl::Variant.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      return FieldVariantParser<R, W, ProcessorsType,
                                AlternativeTypes...>::to_schema(_definitions);

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<AlternativeTypes, remove_namespaces>...>;
      return Parser<R, W, FieldVariantType, ProcessorsType>::to_schema(
          _definitions);

    } else {
      return SchemaType{typename SchemaType::AnyOf{
          .types_ = std::vector<SchemaType>(
              {one_field_to_type<AlternativeTypes>(_definitions)...}),
          .mutually_exclusive_ =
              internal::variants_as_one_of_v<ProcessorsType>}};
    }
  }

 private:
  template <class AltType, class SchemaType = schema::Type>
  static SchemaType one_field_to_type(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) noexcept {
    return Parser<R, W, std::remove_cvref_t<AltType>,
                  ProcessorsType>::to_schema(_definitions);
  }

  static constexpr std::size_t kVariantErrorLimit = 32;

  template <std::size_t _i>
  static bool probe_one_alternative(
      const R& _r, const InputVarType& _var,
      std::optional<rfl::Variant<AlternativeTypes...>>* _result) noexcept {
    using AltType =
        std::remove_cvref_t<internal::nth_element_t<_i, AlternativeTypes...>>;
    auto res = Parser<R, W, AltType, ProcessorsType>::read(_r, _var);
    if (res) {
      _result->emplace(std::in_place_index<_i>, std::move(*res));
      return true;
    }
    return false;
  }

  template <std::size_t _i>
  static bool diagnose_one_alternative(
      const R& _r, const InputVarType& _var,
      std::optional<rfl::Variant<AlternativeTypes...>>* _result,
      std::vector<std::string>* _errors, const std::size_t _reserve_count,
      const std::size_t _max_stored) noexcept {
    using AltType =
        std::remove_cvref_t<internal::nth_element_t<_i, AlternativeTypes...>>;
    auto res = Parser<R, W, AltType, ProcessorsType>::read(_r, _var);
    if (res) {
      _result->emplace(std::in_place_index<_i>, std::move(*res));
      return true;
    }
    if (_errors->size() < _max_stored) {
      _errors->reserve(_reserve_count);
      _errors->emplace_back(std::move(res).error().what());
    }
    return false;
  }

  template <std::size_t... _is>
  static Result<rfl::Variant<AlternativeTypes...>> read_untagged_variant(
      const R& _r, const InputVarType& _var,
      std::index_sequence<_is...>) noexcept {
    if constexpr (sizeof...(AlternativeTypes) > 1) {
      if (!variant_probe_is_diagnosing()) [[likely]] {
        std::optional<rfl::Variant<AlternativeTypes...>> result;
        bool matched = false;
        {
          const VariantProbeGuard probe_guard;
          matched = (probe_one_alternative<_is>(_r, _var, &result) || ...);
        }
        if (matched && result) [[likely]] {
          return std::move(*result);
        }
        // When nested inside an outer variant probe, avoid diagnostic retries
        // (preventing O(2^D) blowup on nested failing variants).
        if (variant_probe_suppress_errors()) [[unlikely]] {
          return error(Error());
        }
      }
    }
    return diagnose_untagged_variant(_r, _var, std::index_sequence<_is...>());
  }

  template <std::size_t... _is>
  static RFL_COLD Result<rfl::Variant<AlternativeTypes...>>
  diagnose_untagged_variant(const R& _r, const InputVarType& _var,
                            std::index_sequence<_is...>) noexcept {
    const VariantDiagnosticGuard diagnostic_guard;
    constexpr std::size_t max_stored = kVariantErrorLimit + 1;
    constexpr std::size_t reserve_count =
        sizeof...(AlternativeTypes) < max_stored ? sizeof...(AlternativeTypes)
                                                 : max_stored;
    std::optional<rfl::Variant<AlternativeTypes...>> result;
    std::vector<std::string> errors;
    const bool matched =
        (diagnose_one_alternative<_is>(_r, _var, &result, &errors,
                                       reserve_count, max_stored) ||
         ...);
    if (matched && result) [[unlikely]] {
      return std::move(*result);
    }
    return error(
        to_single_error_message(std::move(errors),
                                "Could not parse the variant. Each of the "
                                "possible alternatives failed "
                                "for the following reasons: ",
                                kVariantErrorLimit));
  }
};

}  // namespace rfl::parsing

#endif
