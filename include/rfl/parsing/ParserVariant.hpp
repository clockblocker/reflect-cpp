#ifndef RFL_PARSING_PARSER_VARIANT_HPP_
#define RFL_PARSING_PARSER_VARIANT_HPP_

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/all_fields.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/no_duplicate_field_names.hpp"
#include "../internal/variants_as_one_of_v.hpp"
#include "FieldVariantParser.hpp"
#include "FieldVariantReader.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "schema/Type.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "schemaful/VariantReader.hpp"
#include "to_single_error_message.hpp"
#include "variant_alternative_helpers.hpp"
#include "variant_probe_state.hpp"

namespace rfl::parsing {

template <class T>
struct is_variant : std::false_type {};

template <class... AlternativeTypes>
struct is_variant<std::variant<AlternativeTypes...>> : std::true_type {};

template <class T>
constexpr bool is_variant_v = is_variant<std::remove_cvref_t<T>>::value;

template <class VariantType, std::size_t _i, class AltType>
RFL_ALWAYS_INLINE bool emplace_std_variant_if_present(
    std::optional<VariantType>* _result,
    std::optional<AltType>&& _alt) noexcept {
  if (_alt) {
    _result->emplace(std::in_place_index<_i>, std::move(*_alt));
    return true;
  }
  return false;
}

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
        using VariantType = std::variant<AlternativeTypes...>;
        using V = schemaful::FieldVariantReader<R, W, VariantType,
                                                ProcessorsType,
                                                AlternativeTypes...>;
        auto u = _r.to_union(_var);
        if (!u) [[unlikely]] {
          return error(std::move(u).error());
        }
        return _r.template read_union<VariantType, V>(*u);

      } else {
        return read_std_field_variant<R, W, ProcessorsType,
                                      AlternativeTypes...>(_r, _var);
      }

    } else if constexpr (schemaful::IsSchemafulReader<R>) {
      using VariantType = std::variant<AlternativeTypes...>;
      using V = schemaful::VariantReader<R, W, VariantType, ProcessorsType,
                                         AlternativeTypes...>;
      auto u = _r.to_union(_var);
      if (!u) [[unlikely]] {
        return error(std::move(u).error());
      }
      return _r.template read_union<VariantType, V>(*u);

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      return read_tagged_variant<R, W, std::variant<AlternativeTypes...>,
                                 ProcessorsType, remove_namespaces,
                                 AlternativeTypes...>(_r, _var);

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
        std::visit(
            SchemafulFieldVariantWriter<R, W, ProcessorsType, P>{
                _w, _parent, static_cast<std::size_t>(_variant.index())},
            _variant);

      } else {
        static_assert(
            internal::no_duplicate_field_names<
                rfl::Tuple<AlternativeTypes...>>(),
            "Externally tagged variants cannot have duplicate field "
            "names.");
        std::visit(VariantFieldWriter<R, W, ProcessorsType, P>{_w, _parent},
                   _variant);
      }

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      std::visit(SchemafulVariantAlternativeWriter<R, W, ProcessorsType, P>{
                     _w, _parent, static_cast<std::size_t>(_variant.index())},
                 _variant);

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      static_assert(
          internal::has_no_duplicate_names<sizeof...(AlternativeTypes)>(
              std::array<std::string_view, sizeof...(AlternativeTypes)>{
                  {vaw::GetName<vaw::tag_t<AlternativeTypes,
                                           remove_namespaces>>::name_
                       .string_view()...}}),
          "Externally tagged variants cannot have duplicate field names.");
      std::visit(TaggedVariantAlternativeWriter<R, W, ProcessorsType, P,
                                                remove_namespaces>{_w, _parent},
                 _variant);

    } else {
      std::visit(VariantAlternativeWriter<R, W, ProcessorsType, P>{_w, _parent},
                 _variant);
    }
  }

  /**
   * @brief Generates a schema for the variant.
   *
   * @param _definitions The map of definitions to add the schema to.
   * @return The generated schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      std::vector<schema::Type> types;
      types.reserve(sizeof...(AlternativeTypes));
      (types.emplace_back(
           field_variant_alternative_to_schema<R, W, AlternativeTypes,
                                               ProcessorsType>(_definitions)),
       ...);
      return schema::Type{schema::Type::AnyOf{
          .types_ = std::move(types),
          .mutually_exclusive_ =
              internal::variants_as_one_of_v<ProcessorsType>}};

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      std::vector<schema::Type> types;
      types.reserve(sizeof...(AlternativeTypes));
      (types.emplace_back(
           tagged_variant_alternative_to_schema<R, W, AlternativeTypes,
                                                ProcessorsType,
                                                remove_namespaces>(
               _definitions)),
       ...);
      return schema::Type{schema::Type::AnyOf{
          .types_ = std::move(types),
          .mutually_exclusive_ =
              internal::variants_as_one_of_v<ProcessorsType>}};

    } else {
      std::vector<schema::Type> types;
      types.reserve(sizeof...(AlternativeTypes));
      (types.emplace_back(
           variant_alternative_to_schema<R, W, AlternativeTypes,
                                         ProcessorsType>(_definitions)),
       ...);
      return schema::Type{schema::Type::AnyOf{
          .types_ = std::move(types),
          .mutually_exclusive_ =
              internal::variants_as_one_of_v<ProcessorsType>}};
    }
  }

 private:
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
          matched = (emplace_std_variant_if_present<
                         std::variant<AlternativeTypes...>, _is>(
                         &result,
                         try_read_variant_alternative_fast<R, W,
                                                           AlternativeTypes,
                                                           ProcessorsType>(
                             _r, _var)) ||
                     ...);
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
    return diagnose_untagged_variant(_r, _var,
                                     std::index_sequence<_is...>());
  }

  template <std::size_t... _is>
  static RFL_COLD Result<std::variant<AlternativeTypes...>>
  diagnose_untagged_variant(const R& _r, const InputVarType& _var,
                            std::index_sequence<_is...>) noexcept {
    const VariantDiagnosticGuard diagnostic_guard;
    constexpr std::size_t max_stored = variant_error_limit + 1;
    constexpr std::size_t reserve_count =
        sizeof...(AlternativeTypes) < max_stored ? sizeof...(AlternativeTypes)
                                                 : max_stored;
    std::optional<std::variant<AlternativeTypes...>> result;
    std::vector<std::string> errors;
    const bool matched =
        (emplace_std_variant_if_present<std::variant<AlternativeTypes...>, _is>(
             &result,
             try_read_variant_alternative<R, W, AlternativeTypes,
                                          ProcessorsType>(
                 _r, _var, &errors, reserve_count, max_stored)) ||
         ...);
    if (matched && result) [[unlikely]] {
      return std::move(*result);
    }
    return error(to_single_error_message(
        std::move(errors),
        "Could not parse the variant. Each of the "
        "possible alternatives failed "
        "for the following reasons: ",
        variant_error_limit));
  }
};

}  // namespace rfl::parsing

#endif
