#ifndef RFL_PARSING_PARSER_VARIANT_HPP_
#define RFL_PARSING_PARSER_VARIANT_HPP_

#include <map>
#include <optional>
#include <type_traits>
#include <variant>

#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/all_fields.hpp"
#include "../internal/cold.hpp"
#include "../internal/to_ptr_field.hpp"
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
struct is_variant : std::false_type {};

template <class... AlternativeTypes>
struct is_variant<std::variant<AlternativeTypes...>> : std::true_type {};

template <class T>
constexpr bool is_variant_v = is_variant<std::remove_cvref_t<T>>::value;

template <class R, class W, class T, class ProcessorsType>
class ParserVariant;

/**
 * @brief Partial specialization of ParserVariant for std::variant.
 *
 * This class handles the parsing and serialization of std::variant types,
 * dispatching to the appropriate parser logic based on the reader/writer
 * capabilities and the presence of schema-related processors.
 */
template <class R, class W, class... AlternativeTypes, class ProcessorsType>
  requires AreReaderAndWriter<R, W, std::variant<AlternativeTypes...>>
class ParserVariant<R, W, std::variant<AlternativeTypes...>, ProcessorsType> {
  template <class T>
  using ptr_field_t =
      decltype(internal::to_ptr_field(std::declval<const T&>()));

  using ParentType = Parent<W>;

 public:
  using InputVarType = typename R::InputVarType;

  /**
   * @brief Reads a variant from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed variant or an error.
   */
  static Result<std::variant<AlternativeTypes...>> read(
      const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulReader<R>) {
        using WrappedType = rfl::Variant<NamedTuple<AlternativeTypes>...>;
        return Parser<R, W, WrappedType, ProcessorsType>::read(_r, _var)
            .transform(
                [](auto&& _variant) -> std::variant<AlternativeTypes...> {
                  return std::move(_variant).visit([](auto&& _named_tuple) {
                    return std::variant<AlternativeTypes...>(std::move(
                        std::move(_named_tuple).fields().template get<0>()));
                  });
                });

      } else {
        const auto wrap = [](auto&& _v) {
          return std::variant<AlternativeTypes...>(std::move(_v));
        };
        const auto to_std_variant = [&](auto&& _v) {
          return rfl::visit(wrap, std::move(_v));
        };
        return FieldVariantParser<R, W, ProcessorsType,
                                  AlternativeTypes...>::read(_r, _var)
            .transform(to_std_variant);
      }

    } else if constexpr (schemaful::IsSchemafulReader<R>) {
      using V =
          schemaful::VariantReader<R, W, std::variant<AlternativeTypes...>,
                                   ProcessorsType, AlternativeTypes...>;
      return _r.to_union(_var).and_then([&](const auto& _u) {
        return _r.template read_union<std::variant<AlternativeTypes...>, V>(_u);
      });

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<AlternativeTypes, remove_namespaces>...>;
      const auto from_field_variant =
          [](auto&& _field) -> std::variant<AlternativeTypes...> {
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
   * @brief Writes a variant to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _variant The variant to write.
   * @param _parent The parent object to write into.
   */
  template <class P>
  static void write(const W& _w,
                    const std::variant<AlternativeTypes...>& _variant,
                    const P& _parent) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      if constexpr (schemaful::IsSchemafulWriter<W>) {
        using WrappedType = rfl::Variant<
            NamedTuple<Field<AlternativeTypes::name_,
                             const typename AlternativeTypes::Type*>>...>;
        const auto to_wrapped = [](const auto& _variant) -> WrappedType {
          return std::visit(
              [](const auto& _field) -> WrappedType {
                return make_named_tuple(internal::to_ptr_field(_field));
              },
              _variant);
        };
        Parser<R, W, WrappedType, ProcessorsType>::write(
            _w, to_wrapped(_variant), _parent);

      } else {
        const auto wrap = [](const auto& _v) {
          return rfl::Variant<ptr_field_t<AlternativeTypes>...>(
              internal::to_ptr_field(_v));
        };
        const auto to_rfl_variant = [&](const auto& _v) {
          return std::visit(wrap, _v);
        };
        FieldVariantParser<
            R, W, ProcessorsType,
            ptr_field_t<AlternativeTypes>...>::write(_w,
                                                     to_rfl_variant(_variant),
                                                     _parent);
      }

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      return std::visit(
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
          _w, std::visit(to_field_variant, _variant), _parent);

    } else {
      const auto handle = [&](const auto& _v) {
        using Type = std::remove_cvref_t<decltype(_v)>;
        Parser<R, W, Type, ProcessorsType>::write(_w, _v, _parent);
      };
      return std::visit(handle, _variant);
    }
  }

  /**
   * @brief Generates a schema for the variant.
   *
   * @param _definitions The map of definitions to add the schema to.
   * @return The generated schema type.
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

  /**
   * @brief Reads a single alternative from the input.
   *
   * @tparam _i The index of the alternative.
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @param _result The result pointer to store the parsed alternative.
   * @param _errors The vector of errors to add parsing errors to.
   */
  static constexpr std::size_t kVariantErrorLimit = 32;

  template <std::size_t _i>
  static bool probe_one_alternative(
      const R& _r, const InputVarType& _var,
      std::optional<std::variant<AlternativeTypes...>>* _result) noexcept {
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
      std::optional<std::variant<AlternativeTypes...>>* _result,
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
  static Result<std::variant<AlternativeTypes...>> read_untagged_variant(
      const R& _r, const InputVarType& _var,
      std::index_sequence<_is...>) noexcept {
    if constexpr (sizeof...(AlternativeTypes) > 1) {
      if (!variant_probe_is_diagnosing()) [[likely]] {
        std::optional<std::variant<AlternativeTypes...>> result;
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
  static RFL_COLD Result<std::variant<AlternativeTypes...>>
  diagnose_untagged_variant(const R& _r, const InputVarType& _var,
                            std::index_sequence<_is...>) noexcept {
    const VariantDiagnosticGuard diagnostic_guard;
    constexpr std::size_t max_stored = kVariantErrorLimit + 1;
    constexpr std::size_t reserve_count =
        sizeof...(AlternativeTypes) < max_stored ? sizeof...(AlternativeTypes)
                                                 : max_stored;
    std::optional<std::variant<AlternativeTypes...>> result;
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
