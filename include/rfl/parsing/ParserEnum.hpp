#ifndef RFL_PARSING_PARSER_ENUM_HPP_
#define RFL_PARSING_PARSER_ENUM_HPP_

#include <map>
#include <type_traits>

#include "../Result.hpp"
#include "../config.hpp"
#include "../enums.hpp"
#include "../internal/enum_name_transform_v.hpp"
#include "../internal/enum_names_only_v.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/enums/is_flag_enum.hpp"
#include "../internal/enums/is_scoped_enum.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/underlying_enums_v.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "call_destructors_where_necessary.hpp"
#include "make_type_name.hpp"
#include "schema/Type_fwd.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "schemaful/IsSchemafulWriter.hpp"

namespace rfl::parsing {

/// Default case - anything that cannot be explicitly matched.
template <class R, class W, class T, class ProcessorsType>
struct ParserEnum {
 public:
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  /**
   * @brief Reads an enum from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed enum or an error.
   */
  static Result<T> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::has_read_reflector<T>) {
      const auto wrap_in_t = [](auto&& _named_tuple) -> Result<T> {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          using NT = decltype(_named_tuple);
          return Reflector<T>::to(std::forward<NT>(_named_tuple));
#if RFL_HAS_EXCEPTIONS
        } catch (std::exception& e) {
          return error(e.what());
        }
#endif
      };
      return Parser<R, W, typename Reflector<T>::ReflType,
                    ProcessorsType>::read(_r, _var)
          .and_then(wrap_in_t);

    } else if constexpr (internal::underlying_enums_v<ProcessorsType> ||
                         schemaful::IsSchemafulReader<R>) {
      static_assert(internal::enums::is_scoped_enum<T>,
                    "The enum must be a scoped enum in order to retrieve "
                    "the underlying value.");
      return _r.template to_basic_type<std::underlying_type_t<T>>(_var)
          .transform([](const auto _val) { return static_cast<T>(_val); });
    } else {
      constexpr auto transform =
          internal::enum_name_transform_v<ProcessorsType>;
      constexpr bool enum_names_only =
          internal::enum_names_only_v<ProcessorsType>;
      return _r.template to_basic_type<std::string>(_var).and_then(
          &internal::string_to_enum_with_transform_noexcept<
              T, enum_names_only, transform>);
    }
  }

  /**
   * @brief Writes an enum to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _var The enum value to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const T& _var, const P& _parent) {
    if constexpr (internal::has_write_reflector<T>) {
      Parser<R, W, typename Reflector<T>::ReflType, ProcessorsType>::write(
          _w, Reflector<T>::from(_var), _parent);
    } else if constexpr (internal::underlying_enums_v<ProcessorsType> ||
                         schemaful::IsSchemafulWriter<W>) {
      const auto val = static_cast<std::underlying_type_t<T>>(_var);
      ParentType::add_value(_w, val, _parent);
    } else {
      constexpr auto transform =
          internal::enum_name_transform_v<ProcessorsType>;
      const auto str =
          internal::enum_to_string_with_transform<T, transform>(_var);
      ParentType::add_value(_w, str, _parent);
    }
  }

  /**
   * @brief Generates the schema for the enum.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    using U = std::remove_cvref_t<T>;
    if constexpr (internal::has_read_reflector<U> ||
                  internal::has_write_reflector<U>) {
      return make_reference<U>(_definitions);
    } else if constexpr (internal::has_schema_name_v<U>) {
      const auto name = internal::get_schema_name<U>();
      if (!name.empty()) {
        const auto key = definition_key<U>(name);
        if (_definitions->find(key) == _definitions->end()) {
          (*_definitions)[key] = make_enum<U>(_definitions);
        }
        return SchemaType{typename SchemaType::Reference{name}};
      }
      return make_enum<U>(_definitions);
    } else {
      return make_enum<U>(_definitions);
    }
  }

 private:
  template <class U, class SchemaType = schema::Type>
  static SchemaType make_enum(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    using Type = SchemaType;
    if constexpr (internal::underlying_enums_v<ProcessorsType> ||
                  schemaful::IsSchemafulReader<R>) {
      return Type{typename Type::Integer{}};
    } else if constexpr (internal::enums::is_flag_enum<U>) {
      return Type{typename Type::String{}};
    } else if constexpr (config::enum_descriptions<U>::has_descriptions) {
      // Generate DescribedLiteral for enums with descriptions
      auto described = typename Type::DescribedLiteral{};
      if constexpr (internal::has_custom_enum_names_v<U, ProcessorsType>) {
        constexpr auto transform =
            internal::enum_name_transform_v<ProcessorsType>;
        for (const auto& [wire, value] :
             internal::get_cached_unique_enum_wire_names_with_transform<
                 U, transform>()) {
          auto desc = config::enum_descriptions<U>::get(value);
          described.values_.push_back(
              typename Type::DescribedLiteral::ValueWithDescription{
                  .value_ = wire, .description_ = std::string(desc)});
        }
      } else {
        constexpr auto enumerators = get_enumerator_array<U>();
        for (const auto& [name, value] : enumerators) {
          auto desc = config::enum_descriptions<U>::get(value);
          described.values_.push_back(
              typename Type::DescribedLiteral::ValueWithDescription{
                  .value_ = std::string(name),
                  .description_ = std::string(desc)});
        }
      }
      return Type{std::move(described)};
    } else if constexpr (internal::has_custom_enum_names_v<U, ProcessorsType>) {
      constexpr auto transform =
          internal::enum_name_transform_v<ProcessorsType>;
      const auto& entries =
          internal::get_cached_unique_enum_wire_names_with_transform<
              U, transform>();
      std::vector<std::string> vals;
      vals.reserve(entries.size());
      for (const auto& entry : entries) {
        vals.push_back(entry.first);
      }
      return Type{typename Type::Literal{.values_ = std::move(vals)}};
    } else {
      return Parser<
          R, W,
          typename decltype(internal::enums::get_enum_names<U>())::Literal,
          ProcessorsType>::to_schema(_definitions);
    }
  }

  template <class U, class SchemaType = schema::Type>
  static SchemaType make_reference(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    using Type = SchemaType;
    const auto name = make_type_name<U, ProcessorsType>();
    const auto& key = definition_key<U, ProcessorsType>(name);

    if (_definitions->find(key) == _definitions->end()) {
      (*_definitions)[key] = Type{typename Type::Integer{}};
      (*_definitions)[key] = Parser<R, W, typename Reflector<U>::ReflType,
                                     ProcessorsType>::to_schema(_definitions);
    }
    return Type{typename Type::Reference{name}};
  }
};

}  // namespace rfl::parsing

#endif
