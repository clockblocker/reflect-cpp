#ifndef RFL_PARSING_PARSER_RFL_VARIANT_HPP_
#define RFL_PARSING_PARSER_RFL_VARIANT_HPP_

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/all_fields.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/no_duplicate_field_names.hpp"
#include "../internal/variants_as_one_of_v.hpp"
#include "../visit.hpp"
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
        using VariantType = rfl::Variant<AlternativeTypes...>;
        using V = schemaful::FieldVariantReader<R, W, VariantType,
                                                ProcessorsType,
                                                AlternativeTypes...>;
        auto u = _r.to_union(_var);
        if (!u) [[unlikely]] {
          return error(std::move(u).error());
        }
        return _r.template read_union<VariantType, V>(*u);

      } else {
        return FieldVariantParser<R, W, ProcessorsType,
                                  AlternativeTypes...>::read(_r, _var);
      }

    } else if constexpr (schemaful::IsSchemafulReader<R>) {
      using VariantType = Variant<AlternativeTypes...>;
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
      return read_tagged_variant<R, W, rfl::Variant<AlternativeTypes...>,
                                 ProcessorsType, remove_namespaces,
                                 AlternativeTypes...>(_r, _var);

    } else {
      return read_untagged_variant(
          _r, _var,
          std::make_integer_sequence<
              int, static_cast<int>(sizeof...(AlternativeTypes))>());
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
        rfl::visit(
            SchemafulFieldVariantWriter<R, W, ProcessorsType, P>{
                _w, _parent, static_cast<std::size_t>(_variant.index())},
            _variant);

      } else {
        FieldVariantParser<R, W, ProcessorsType, AlternativeTypes...>::write(
            _w, _variant, _parent);
      }

    } else if constexpr (schemaful::IsSchemafulWriter<W>) {
      rfl::visit(SchemafulVariantAlternativeWriter<R, W, ProcessorsType, P>{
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
      rfl::visit(TaggedVariantAlternativeWriter<R, W, ProcessorsType, P,
                                                remove_namespaces>{_w, _parent},
                 _variant);

    } else {
      rfl::visit(VariantAlternativeWriter<R, W, ProcessorsType, P>{_w, _parent},
                 _variant);
    }
  }

  /**
   * @brief Generates the schema for the rfl::Variant.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    if constexpr (internal::all_fields_v<AlternativeTypes...>) {
      return FieldVariantParser<R, W, ProcessorsType,
                                AlternativeTypes...>::to_schema(_definitions);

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
  template <int... _is>
  static Result<rfl::Variant<AlternativeTypes...>> read_untagged_variant(
      const R& _r, const InputVarType& _var,
      std::integer_sequence<int, _is...>) noexcept {
    using VariantType = rfl::Variant<AlternativeTypes...>;
    if constexpr (sizeof...(AlternativeTypes) > 1) {
      if (!variant_probe_is_diagnosing()) [[likely]] {
        internal::variant::UninitializedVariant<VariantType> holder;
        unsigned char* const storage =
            internal::variant::Access::prepare(&holder.value);
        bool matched = false;
        {
          const VariantProbeGuard probe_guard;
          matched = ((holder.constructed = internal::variant::Access::commit(
                          &holder.value, _is,
                          construct_variant_from_optional(
                              storage,
                              try_read_variant_alternative_fast<
                                  R, W, AlternativeTypes, ProcessorsType>(
                                  _r, _var)))) ||
                     ...);
        }
        if (matched && holder.constructed) [[likely]] {
          return std::move(holder.value);
        }
        // When nested inside an outer variant probe, avoid diagnostic retries
        // (preventing O(2^D) blowup on nested failing variants).
        if (variant_probe_suppress_errors()) [[unlikely]] {
          return error(Error());
        }
      }
    }
    return diagnose_untagged_variant(_r, _var,
                                     std::integer_sequence<int, _is...>());
  }

  template <int... _is>
  static RFL_COLD Result<rfl::Variant<AlternativeTypes...>>
  diagnose_untagged_variant(const R& _r, const InputVarType& _var,
                            std::integer_sequence<int, _is...>) noexcept {
    using VariantType = rfl::Variant<AlternativeTypes...>;
    const VariantDiagnosticGuard diagnostic_guard;
    constexpr std::size_t max_stored = variant_error_limit + 1;
    constexpr std::size_t reserve_count =
        sizeof...(AlternativeTypes) < max_stored ? sizeof...(AlternativeTypes)
                                                 : max_stored;
    internal::variant::UninitializedVariant<VariantType> holder;
    unsigned char* const storage =
        internal::variant::Access::prepare(&holder.value);
    std::vector<std::string> errors;
    const bool matched =
        ((holder.constructed = internal::variant::Access::commit(
              &holder.value, _is,
              construct_variant_from_optional(
                  storage,
                  try_read_variant_alternative<R, W, AlternativeTypes,
                                               ProcessorsType>(
                      _r, _var, &errors, reserve_count, max_stored)))) ||
         ...);
    if (matched && holder.constructed) [[unlikely]] {
      return std::move(holder.value);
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
