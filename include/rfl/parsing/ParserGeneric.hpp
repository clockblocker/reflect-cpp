#ifndef RFL_PARSING_PARSER_GENERIC_HPP_
#define RFL_PARSING_PARSER_GENERIC_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "../Generic.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/no_duplicate_field_names.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "variant_alternative_helpers.hpp"

namespace rfl::parsing {

template <class R, class W, class ProcessorsType>
struct ParserGeneric {
  static_assert(
      std::is_same_v<Generic::VariantType,
                     std::variant<bool, int64_t, double, std::string,
                                  Generic::Object, Generic::Array,
                                  std::nullopt_t>>,
      "ParserGeneric assumes Generic::VariantType alternative order matches "
      "Generic::ReflectionType.");

  using ParentType = Parent<W>;

  /**
   * @brief Writes a Generic value directly by const reference without
   * deep-copying through Generic::reflection().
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
          .index_ = static_cast<size_t>(is_null ? 1 : 0), .union_ = &opt_u};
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
                    .index_ = static_cast<size_t>(_var.variant().index()),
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
      static_assert(
          internal::has_no_duplicate_names<6>(std::array<std::string_view, 6>{
              {vaw::GetName<vaw::tag_t<bool, remove_namespaces>>::name_
                   .string_view(),
               vaw::GetName<vaw::tag_t<int64_t, remove_namespaces>>::name_
                   .string_view(),
               vaw::GetName<vaw::tag_t<double, remove_namespaces>>::name_
                   .string_view(),
               vaw::GetName<vaw::tag_t<std::string, remove_namespaces>>::name_
                   .string_view(),
               vaw::GetName<
                   vaw::tag_t<Generic::Object, remove_namespaces>>::name_
                   .string_view(),
               vaw::GetName<
                   vaw::tag_t<Generic::Array, remove_namespaces>>::name_
                   .string_view()}}),
          "Externally tagged variants cannot have duplicate field names.");
      std::visit(
          [&](const auto& _v) {
            using Type = std::remove_cvref_t<decltype(_v)>;
            if constexpr (std::is_same_v<Type, std::nullopt_t>) {
              ParentType::add_null(_w, _parent);
            } else {
              TaggedVariantAlternativeWriter<R, W, ProcessorsType, P,
                                             remove_namespaces>{_w, _parent}(
                  _v);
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
