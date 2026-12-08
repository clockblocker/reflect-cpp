#ifndef RFL_PARSING_PARSER_GENERIC_HPP_
#define RFL_PARSING_PARSER_GENERIC_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Generic.hpp"
#include "../Result.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/no_duplicate_field_names.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "to_single_error_message.hpp"
#include "variant_alternative_helpers.hpp"
#include "wrap_error.hpp"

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

  using InputVarType = typename R::InputVarType;
  using ParentType = Parent<W>;

 private:
  static RFL_COLD Result<Generic> read_via_reflection(
      const R& _r, const InputVarType& _var) noexcept {
    auto res =
        Parser<R, W, Generic::ReflectionType, ProcessorsType>::read(_r, _var);
    if (!res) [[unlikely]] {
      return error(std::move(res).error());
    }
    return Generic(std::move(*res));
  }

  struct DirectArrayElemVisitor {
    const R* r_;
    const InputVarType* var_;
    Generic::Array* arr_;

    RFL_ALWAYS_INLINE std::optional<Error> on_null() const noexcept {
      arr_->emplace_back(std::nullopt_t{std::nullopt});
      return std::nullopt;
    }

    RFL_ALWAYS_INLINE std::optional<Error> on_bool(
        const bool _v) const noexcept {
      arr_->emplace_back(_v);
      return std::nullopt;
    }

    RFL_ALWAYS_INLINE std::optional<Error> on_int64(
        const int64_t _v) const noexcept {
      arr_->emplace_back(_v);
      return std::nullopt;
    }

    RFL_ALWAYS_INLINE std::optional<Error> on_double(
        const double _v) const noexcept {
      arr_->emplace_back(_v);
      return std::nullopt;
    }

    RFL_ALWAYS_INLINE std::optional<Error> on_string(
        const std::string_view _sv) const noexcept {
      arr_->emplace_back(std::string(_sv));
      return std::nullopt;
    }

    std::optional<Error> on_array(const typename R::InputArrayType& _arr,
                                  const std::size_t _size) const noexcept {
      const std::size_t idx = arr_->size();
      arr_->emplace_back(Generic::Array{});
      auto err = fill_array(
          *r_, _arr, _size, &std::get<Generic::Array>(arr_->back().get()));
      if (err) [[unlikely]] {
        return wrap_error("", idx, std::move(*err));
      }
      return std::nullopt;
    }

    std::optional<Error> on_object(const typename R::InputObjectType& _obj,
                                   const std::size_t _size) const noexcept {
      const std::size_t idx = arr_->size();
      arr_->emplace_back(Generic::Object{});
      auto err = fill_object(
          *r_, _obj, _size, &std::get<Generic::Object>(arr_->back().get()));
      if (err) [[unlikely]] {
        return wrap_error("", idx, std::move(*err));
      }
      return std::nullopt;
    }

    RFL_COLD std::optional<Error> on_unsupported() const noexcept {
      auto res = read_via_reflection(*r_, *var_);
      if (!res) [[unlikely]] {
        return wrap_error("", arr_->size(), std::move(res).error());
      }
      arr_->emplace_back(std::move(*res));
      return std::nullopt;
    }
  };

  struct DirectArrayReader {
    const R* r_;
    Generic::Array* arr_;

    RFL_ALWAYS_INLINE std::optional<Error> read(
        const InputVarType& _elem) const noexcept {
      return r_->visit_generic_value(
          _elem, DirectArrayElemVisitor{r_, &_elem, arr_});
    }
  };

  struct DirectObjectElemVisitor {
    const R* r_;
    const InputVarType* var_;
    const std::string_view name_;
    Generic::Object* obj_;
    std::vector<Error>* errors_;

    RFL_ALWAYS_INLINE void on_null() const noexcept {
      obj_->insert(std::pair<std::string, std::nullopt_t>{std::string(name_),
                                                          std::nullopt});
    }

    RFL_ALWAYS_INLINE void on_bool(const bool _v) const noexcept {
      obj_->insert(std::pair<std::string, bool>{std::string(name_), _v});
    }

    RFL_ALWAYS_INLINE void on_int64(const int64_t _v) const noexcept {
      obj_->insert(std::pair<std::string, int64_t>{std::string(name_), _v});
    }

    RFL_ALWAYS_INLINE void on_double(const double _v) const noexcept {
      obj_->insert(std::pair<std::string, double>{std::string(name_), _v});
    }

    RFL_ALWAYS_INLINE void on_string(
        const std::string_view _sv) const noexcept {
      obj_->insert(std::pair<std::string, std::string>{std::string(name_),
                                                       std::string(_sv)});
    }

    void on_array(const typename R::InputArrayType& _arr,
                  const std::size_t _size) const noexcept {
      obj_->insert(std::pair<std::string, Generic::Array>{std::string(name_),
                                                          Generic::Array{}});
      auto err = fill_array(
          *r_, _arr, _size,
          &std::get<Generic::Array>((obj_->end() - 1)->second.get()));
      if (err) [[unlikely]] {
        errors_->emplace_back(wrap_field_error(name_, std::move(*err)));
      }
    }

    void on_object(const typename R::InputObjectType& _obj,
                   const std::size_t _size) const noexcept {
      obj_->insert(std::pair<std::string, Generic::Object>{std::string(name_),
                                                           Generic::Object{}});
      auto err = fill_object(
          *r_, _obj, _size,
          &std::get<Generic::Object>((obj_->end() - 1)->second.get()));
      if (err) [[unlikely]] {
        errors_->emplace_back(wrap_field_error(name_, std::move(*err)));
      }
    }

    RFL_COLD void on_unsupported() const noexcept {
      auto res = read_via_reflection(*r_, *var_);
      if (!res) [[unlikely]] {
        errors_->emplace_back(wrap_field_error(name_, std::move(res).error()));
        return;
      }
      obj_->insert(std::string(name_), std::move(*res));
    }
  };

  struct DirectObjectReader {
    const R* r_;
    Generic::Object* obj_;
    std::vector<Error>* errors_;

    RFL_ALWAYS_INLINE void read(const std::string_view& _name,
                                const InputVarType& _val) const noexcept {
      r_->visit_generic_value(
          _val, DirectObjectElemVisitor{r_, &_val, _name, obj_, errors_});
    }
  };

  static std::optional<Error> fill_array(
      const R& _r, const typename R::InputArrayType& _arr,
      const std::size_t _size, Generic::Array* _out) noexcept {
    // Guard reserve against corrupted wire size claims (matching VectorReader).
    if (_size > 0) {
      try {
        _out->reserve(_size);
      } catch (const std::exception& e) {
        return Error(e.what());
      }
    }
    const DirectArrayReader reader{&_r, _out};
    return _r.read_array(reader, _arr);
  }

  static std::optional<Error> fill_object(
      const R& _r, const typename R::InputObjectType& _obj,
      const std::size_t _size, Generic::Object* _out) noexcept {
    // Guard reserve against corrupted wire size claims (matching VectorReader).
    if (_size > 0) {
      try {
        _out->reserve(_size);
      } catch (const std::exception& e) {
        return Error(e.what());
      }
    }
    std::vector<Error> errors;
    const DirectObjectReader reader{&_r, _out, &errors};
    auto err = _r.read_object(reader, _obj);
    if (err) [[unlikely]] {
      return err;
    }
    if (!errors.empty()) [[unlikely]] {
      return to_single_error(std::move(errors));
    }
    return std::nullopt;
  }

  struct DirectGenericVisitor {
    const R& r_;
    const InputVarType& var_;

    Result<Generic> on_null() const noexcept {
      return Generic(std::nullopt_t{std::nullopt});
    }

    Result<Generic> on_bool(const bool _v) const noexcept {
      return Generic(_v);
    }

    Result<Generic> on_int64(const int64_t _v) const noexcept {
      return Generic(_v);
    }

    Result<Generic> on_double(const double _v) const noexcept {
      return Generic(_v);
    }

    Result<Generic> on_string(const std::string_view _sv) const noexcept {
      return Generic(std::string(_sv));
    }

    Result<Generic> on_array(const typename R::InputArrayType& _arr,
                             const std::size_t _size) const noexcept {
      Generic::Array out;
      if (auto err = fill_array(r_, _arr, _size, &out)) [[unlikely]] {
        return error(std::move(*err));
      }
      return Generic(std::move(out));
    }

    Result<Generic> on_object(const typename R::InputObjectType& _obj,
                              const std::size_t _size) const noexcept {
      Generic::Object out;
      if (auto err = fill_object(r_, _obj, _size, &out)) [[unlikely]] {
        return error(std::move(*err));
      }
      return Generic(std::move(out));
    }

    RFL_COLD Result<Generic> on_unsupported() const noexcept {
      return read_via_reflection(r_, var_);
    }
  };

 public:
  /**
   * @brief Reads a Generic value directly when the reader exposes a typed
   * generic dispatch (`read_generic` or `visit_generic_value`), bypassing
   * Generic::ReflectionType's optional-variant probing and eager error
   * allocations.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed Generic value or an error.
   */
  static Result<Generic> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (schemaful::IsSchemafulReader<R>) {
      return read_via_reflection(_r, _var);

    } else if constexpr (internal::add_tags_to_variants_v<ProcessorsType> ||
                         internal::add_namespaced_tags_to_variants_v<
                             ProcessorsType>) {
      if (_r.is_empty(_var)) {
        return Generic(std::nullopt_t{std::nullopt});
      }
      return read_via_reflection(_r, _var);

    } else if constexpr (requires {
                           {
                             _r.read_generic(_var)
                           } -> std::same_as<Result<Generic>>;
                         }) {
      return _r.read_generic(_var);

    } else if constexpr (requires(const DirectGenericVisitor& v) {
                           {
                             _r.visit_generic_value(_var, v)
                           } -> std::same_as<Result<Generic>>;
                         }) {
      return _r.visit_generic_value(_var, DirectGenericVisitor{_r, _var});

    } else {
      return read_via_reflection(_r, _var);
    }
  }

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
