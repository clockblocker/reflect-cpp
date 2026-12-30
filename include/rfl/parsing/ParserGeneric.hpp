#ifndef RFL_PARSING_PARSER_GENERIC_HPP_
#define RFL_PARSING_PARSER_GENERIC_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>

#include "../Generic.hpp"
#include "../Variant.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "schemaful/IsSchemafulWriter.hpp"

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
struct ParserGeneric {
  static_assert(
      std::is_same_v<Generic::VariantType,
                     std::variant<bool, std::int64_t, double, std::string,
                                  Generic::Object, Generic::Array,
                                  std::nullopt_t>>,
      "ParserGeneric assumes Generic::VariantType alternative order matches "
      "Generic::ReflectionType.");
  static_assert(
      std::is_same_v<Generic::ReflectionType,
                     std::optional<std::variant<bool, std::int64_t, double,
                                                std::string, Generic::Object,
                                                Generic::Array>>>,
      "ParserGeneric assumes Generic::ReflectionType wraps the same six "
      "non-null alternatives in the same order as Generic::VariantType.");

  using ParentType = Parent<W>;

  /**
   * @brief Writes a Generic value directly by const reference without
   * deep-copying through Generic::reflection().
   *
   * Mirrors the write paths of ParserOptional.hpp (index 0 = value, 1 = null)
   * and ParserVariant.hpp (union discriminators and VariantAlternativeWrapper
   * tag emission) directly on Generic::variant(). Keep in sync if either
   * parser's write wire format changes; the schemaful branch serves custom
   * schemaful writers (e.g., cereal).
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _var The Generic value to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const Generic& _var, const P& _parent) {
    if constexpr (schemaful::IsSchemafulWriter<W>) {
      auto opt_u = ParentType::add_union(_w, _parent);
      using OptUnionType = typename ParentType::template Union<decltype(opt_u)>;
      const bool is_null = _var.is_null();
      auto opt_p = OptUnionType{
          .index_ = static_cast<std::size_t>(is_null ? 1 : 0), .union_ = &opt_u};
      if (is_null) {
        ParentType::add_null(_w, opt_p);
      } else {
        std::visit(
            [&](const auto& _v) {
              using Type = std::remove_cvref_t<decltype(_v)>;
              if constexpr (!std::is_same_v<Type, std::nullopt_t>) {
                auto var_u = ParentType::add_union(_w, opt_p);
                using VarUnionType =
                    typename ParentType::template Union<decltype(var_u)>;
                auto var_p = VarUnionType{
                    .index_ = static_cast<std::size_t>(_var.variant().index()),
                    .union_ = &var_u};
                Parser<R, W, Type, ProcessorsType>::write(_w, _v, var_p);
              }
            },
            _var.variant());
      }
    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      constexpr bool remove_namespaces =
          internal::add_tags_to_variants_v<ProcessorsType>;
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<const bool*, remove_namespaces>,
          VariantAlternativeWrapper<const std::int64_t*, remove_namespaces>,
          VariantAlternativeWrapper<const double*, remove_namespaces>,
          VariantAlternativeWrapper<const std::string*, remove_namespaces>,
          VariantAlternativeWrapper<const Generic::Object*, remove_namespaces>,
          VariantAlternativeWrapper<const Generic::Array*, remove_namespaces>>;
      std::visit(
          [&](const auto& _v) {
            using Type = std::remove_cvref_t<decltype(_v)>;
            if constexpr (std::is_same_v<Type, std::nullopt_t>) {
              ParentType::add_null(_w, _parent);
            } else {
              const auto wrapped = FieldVariantType(
                  VariantAlternativeWrapper<const Type*, remove_namespaces>(
                      &_v));
              Parser<R, W, FieldVariantType, ProcessorsType>::write(
                  _w, wrapped, _parent);
            }
          },
          _var.variant());
    } else {
      std::visit(
          [&](const auto& _v) {
            using Type = std::remove_cvref_t<decltype(_v)>;
            if constexpr (std::is_same_v<Type, std::nullopt_t>) {
              ParentType::add_null(_w, _parent);
            } else {
              Parser<R, W, Type, ProcessorsType>::write(_w, _v, _parent);
            }
          },
          _var.variant());
    }
  }
};

}  // namespace rfl::parsing

#endif
