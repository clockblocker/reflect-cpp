#ifndef RFL_PARSING_PARSER_GENERIC_HPP_
#define RFL_PARSING_PARSER_GENERIC_HPP_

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

#include "../Generic.hpp"
#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/add_tags_to_variants_v.hpp"
#include "../internal/cold.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/fail_fast_v.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "FieldErrors.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "ReadOwnership.hpp"
#include "VariantAlternativeWrapper.hpp"
#include "detail/DuplicateKeySet.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"
#include "to_single_error_message.hpp"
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

  template <class T>
  static consteval bool is_default_parser() noexcept {
    using Prs = Parser<R, W, T, ProcessorsType>;
    if constexpr (requires { typename Prs::DefaultDispatch; }) {
      return std::is_same_v<typename Prs::DefaultDispatch, Prs>;
    } else {
      return false;
    }
  }

  static consteval bool has_bounded_reserve_hints() noexcept {
    if constexpr (requires { R::PullSource::has_bounded_container_sizes; }) {
      return static_cast<bool>(R::PullSource::has_bounded_container_sizes);
    } else {
      return false;
    }
  }

  static consteval bool can_direct_read() noexcept {
    using InnerVariant =
        std::variant<bool, int64_t, double, std::string, Generic::Object,
                     Generic::Array>;
    if constexpr (schemaful::IsSchemafulReader<R> ||
                  internal::add_tags_to_variants_v<ProcessorsType> ||
                  internal::add_namespaced_tags_to_variants_v<ProcessorsType> ||
                  !is_default_parser<bool>() ||
                  !is_default_parser<std::int64_t>() ||
                  !is_default_parser<double>() ||
                  !is_default_parser<std::string>() ||
                  !is_default_parser<Generic::Object>() ||
                  !is_default_parser<Generic::Array>() ||
                  !is_default_parser<InnerVariant>() ||
                  !is_default_parser<Generic::ReflectionType>()) {
      return false;
    } else {
      return requires(const R& r, const InputVarType& v, bool& b,
                      std::int64_t& i64, double& d, std::string& s,
                      std::optional<Error>& err) {
        typename R::PullSource;
        { r.token_kind_mask(v) } -> std::convertible_to<std::uint8_t>;
        {
          r.template read_basic_into<bool>(v, b, err)
        } -> std::same_as<bool>;
        {
          r.template read_basic_into<std::int64_t>(v, i64, err)
        } -> std::same_as<bool>;
        {
          r.template read_basic_into<double>(v, d, err)
        } -> std::same_as<bool>;
        {
          r.template read_basic_into<std::string>(v, s, err)
        } -> std::same_as<bool>;
      };
    }
  }

  /**
   * @brief Reads a Generic value directly by token kind on PullReader formats
   * (bypassing UntaggedVariantReader, ReflectionType, and out-of-line
   * Generic::from_reflection_type), preserving exact overflow, MaxDepth,
   * NoDuplicateKeys, FailFast, and AddTagsToVariants semantics.
   */
  static Result<Generic> read(const R& _r, const InputVarType& _var) {
    if constexpr (can_direct_read()) {
      Generic out(std::nullopt_t{std::nullopt});
      std::optional<Error> err;
      if (read_into_direct(_r, _var, out.variant(), err)) [[likely]] {
        return out;
      }
      return error(std::move(*err));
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
      using FieldVariantType = rfl::Variant<
          VariantAlternativeWrapper<const bool*, remove_namespaces>,
          VariantAlternativeWrapper<const int64_t*, remove_namespaces>,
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

 private:
  // `read_via_reflection` is instantiated ONLY when `!can_direct_read()`
  // (non-PullReader formats, schemaful readers, or AddTagsToVariants), so
  // `json::read<Generic>` never instantiates `UntaggedVariantReader` /
  // `MapParser` / `VectorParser`.
  RFL_COLD static Result<Generic> read_via_reflection(
      const R& _r, const InputVarType& _var) {
    const auto wrap_in_t = [](auto&& _refl) -> Result<Generic> {
      return Generic(std::forward<decltype(_refl)>(_refl));
    };
    using Repr = Parser<R, W, Generic::ReflectionType, ProcessorsType>;
    return read_representation<Repr, ProcessorsType>(_r, _var, wrap_in_t);
  }

  RFL_COLD static bool read_unscanned_into(const R& _r,
                                           const InputVarType& _var,
                                           Generic::VariantType& _out,
                                           std::optional<Error>& _err) {
    if (_r.is_empty(_var)) {
      if (_out.index() != 6U) {
        _out.template emplace<std::nullopt_t>(std::nullopt);
      }
      return true;
    }
    bool b = false;
    if (_r.template read_basic_into<bool>(_var, b, _err)) {
      _out.template emplace<bool>(b);
      return true;
    }
    _err.reset();
    std::int64_t iv = 0;
    if (_r.template read_basic_into<std::int64_t>(_var, iv, _err)) {
      _out.template emplace<std::int64_t>(iv);
      return true;
    }
    _err.reset();
    double dv = 0.0;
    if (_r.template read_basic_into<double>(_var, dv, _err)) {
      _out.template emplace<double>(dv);
      return true;
    }
    _err.reset();
    {
      auto& s = _out.template emplace<std::string>();
      if (_r.template read_basic_into<std::string>(_var, s, _err)) {
        return true;
      }
      _out.template emplace<std::nullopt_t>(std::nullopt);
    }
    _err.reset();
    if (_r.to_object(_var)) {
      return read_object_into(_r, _var, _out, _err);
    }
    if (_r.to_array(_var)) {
      return read_array_into(_r, _var, _out, _err);
    }
    _err.emplace("Could not parse Generic value.");
    return false;
  }

  template <class Container, class Cursor>
  static bool reserve_container(Container& _c, const Cursor& _cursor,
                                std::optional<Error>& _err) noexcept {
    constexpr std::size_t kMaxUntrustedReserve = 65536U;
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      const std::size_t n = static_cast<std::size_t>(_cursor.size());
      if (n == 0U) {
        return true;
      }
      if (n > _c.max_size()) [[unlikely]] {
        _err.emplace("Requested container reserve size exceeds max_size.");
        return false;
      }
      const std::size_t cap =
          has_bounded_reserve_hints()
              ? n
              : (n > kMaxUntrustedReserve ? kMaxUntrustedReserve : n);
      _c.reserve(cap);
      return true;
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      _err.emplace(e.what());
      return false;
    } catch (...) {
      _err.emplace(
          "Unknown exception while reserving Generic container capacity.");
      return false;
    }
#endif
  }

  static bool read_array_into(const R& _r, const InputVarType& _var,
                              Generic::VariantType& _out,
                              std::optional<Error>& _err) {
    auto read_items = [&]() -> bool {
      typename R::InputArrayType cursor(_var);
      auto& arr = _out.template emplace<Generic::Array>();
      if constexpr (requires { cursor.size(); }) {
        bool do_reserve = true;
        if constexpr (requires { cursor.has_exact_size(); }) {
          do_reserve = cursor.has_exact_size();
        }
        if (do_reserve && !reserve_container(arr, cursor, _err)) [[unlikely]] {
          return false;
        }
      }
      InputVarType item;
      std::size_t idx = 0U;
      while (cursor.next(item)) {
        auto& elem = arr.emplace_back(std::nullopt_t{std::nullopt});
        std::optional<Error> item_err;
        if (!read_into_direct(_r, item, elem.variant(), item_err)) [[unlikely]] {
          _err.emplace(wrap_error("", idx, std::move(*item_err)));
          return false;
        }
        ++idx;
      }
      if (reader_has_syntax_error(_r)) [[unlikely]] {
        _err.emplace("Could not parse document.");
        return false;
      }
      return true;
    };
    if constexpr (internal::max_depth_v<ProcessorsType> > 0U) {
      const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
          depth_guard;
      if (depth_guard.exceeded()) [[unlikely]] {
        _err.emplace(depth_guard.make_error());
        return false;
      }
      return read_items();
    } else {
      return read_items();
    }
  }

  static bool read_object_into(const R& _r, const InputVarType& _var,
                               Generic::VariantType& _out,
                               std::optional<Error>& _err) {
    auto read_fields = [&]() -> bool {
      typename R::InputObjectType cursor(_var);
      auto& obj = _out.template emplace<Generic::Object>();
      if constexpr (requires { cursor.size(); }) {
        bool do_reserve = true;
        if constexpr (requires { cursor.has_exact_size(); }) {
          do_reserve = cursor.has_exact_size();
        }
        if (do_reserve && !reserve_container(obj, cursor, _err)) [[unlikely]] {
          return false;
        }
      }
      FieldErrors<ProcessorsType> errors;
      InputVarType item;
      std::string_view key;
      if constexpr (internal::no_duplicate_keys_v<ProcessorsType>) {
        detail::DuplicateKeySet seen_keys;
        while (cursor.next(key, item)) {
          if (!seen_keys.insert(key)) [[unlikely]] {
            std::string key_copy(key);
            errors.emplace_back(make_nested_error(
                key_copy, "Duplicate key '" + key_copy + "'."));
            if (should_stop_on_field_error<ProcessorsType>(errors))
                [[unlikely]] {
              break;
            }
            continue;
          }
          obj.emplace(std::string(key), Generic(std::nullopt_t{std::nullopt}));
          std::optional<Error> item_err;
          if (!read_into_direct(_r, item, (obj.end() - 1)->second.variant(),
                                item_err)) [[unlikely]] {
            errors.emplace_back(wrap_field_error(key, std::move(*item_err)));
            if (should_stop_on_field_error<ProcessorsType>(errors))
                [[unlikely]] {
              break;
            }
          }
        }
      } else {
        while (cursor.next(key, item)) {
          obj.emplace(std::string(key), Generic(std::nullopt_t{std::nullopt}));
          std::optional<Error> item_err;
          if (!read_into_direct(_r, item, (obj.end() - 1)->second.variant(),
                                item_err)) [[unlikely]] {
            errors.emplace_back(wrap_field_error(key, std::move(*item_err)));
            if (should_stop_on_field_error<ProcessorsType>(errors))
                [[unlikely]] {
              break;
            }
          }
        }
      }
      if (reader_has_syntax_error(_r)) [[unlikely]] {
        _err.emplace("Could not parse document.");
        return false;
      }
      if constexpr (internal::fail_fast_v<ProcessorsType>) {
        if (auto err = std::move(errors).error()) [[unlikely]] {
          _err.emplace(std::move(*err));
          return false;
        }
      } else {
        if (errors.size() != 0U) [[unlikely]] {
          _err.emplace(to_single_error(std::move(errors)));
          return false;
        }
      }
      return true;
    };
    if constexpr (internal::max_depth_v<ProcessorsType> > 0U) {
      const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
          depth_guard;
      if (depth_guard.exceeded()) [[unlikely]] {
        _err.emplace(depth_guard.make_error());
        return false;
      }
      return read_fields();
    } else {
      return read_fields();
    }
  }

  static bool read_into_direct(const R& _r, const InputVarType& _var,
                               Generic::VariantType& _out,
                               std::optional<Error>& _err) {
    const std::uint8_t mask = static_cast<std::uint8_t>(_r.token_kind_mask(_var));
    switch (mask) {
      case 1U << 0: {  // Null
        if (!_r.is_empty(_var)) [[unlikely]] {
          _err.emplace("Could not parse null value.");
          return false;
        }
        if (_out.index() != 6U) {
          _out.template emplace<std::nullopt_t>(std::nullopt);
        }
        return true;
      }
      case 1U << 1: {  // Bool
        bool b = false;
        if (_r.template read_basic_into<bool>(_var, b, _err)) [[likely]] {
          _out.template emplace<bool>(b);
          return true;
        }
        return false;
      }
      case 1U << 2: {  // Int (falls back to double on int64 overflow)
        std::int64_t iv = 0;
        if (_r.template read_basic_into<std::int64_t>(_var, iv, _err))
            [[likely]] {
          _out.template emplace<std::int64_t>(iv);
          return true;
        }
        _err.reset();
        double dv = 0.0;
        if (_r.template read_basic_into<double>(_var, dv, _err)) {
          _out.template emplace<double>(dv);
          return true;
        }
        return false;
      }
      case 1U << 3: {  // Float
        double dv = 0.0;
        if (_r.template read_basic_into<double>(_var, dv, _err)) [[likely]] {
          _out.template emplace<double>(dv);
          return true;
        }
        return false;
      }
      case 1U << 4: {  // String
        auto& s = _out.template emplace<std::string>();
        if (_r.template read_basic_into<std::string>(_var, s, _err)) [[likely]] {
          return true;
        }
        return false;
      }
      case 1U << 5: {  // Array
        return read_array_into(_r, _var, _out, _err);
      }
      case 1U << 6: {  // Object
        return read_object_into(_r, _var, _out, _err);
      }
      default: {
        return read_unscanned_into(_r, _var, _out, _err);
      }
    }
  }
};

}  // namespace rfl::parsing

#endif
