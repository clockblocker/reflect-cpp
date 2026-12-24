#ifndef RFL_PARSING_NAMEDTUPLEPARSER_HPP_
#define RFL_PARSING_NAMEDTUPLEPARSER_HPP_

#include <array>
#include <cstddef>
#include <exception>
#include <map>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/has_reflection_method_v.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/is_attribute.hpp"
#include "../internal/is_default_val_v.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_skip.hpp"
#include "../internal/no_extra_fields_v.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/ptr_cast.hpp"
#include "../num_fields.hpp"
#include "../to_view.hpp"
#include "AreReaderAndWriter.hpp"
#include "FieldErrors.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "RecordSlots.hpp"
#include "ViewReader.hpp"
#include "call_destructors_where_necessary.hpp"
#include "cold_errors.hpp"
#include "is_empty.hpp"
#include "is_required.hpp"
#include "schema/Type.hpp"
#include "to_single_error_message.hpp"
#include "wrap_error.hpp"

namespace rfl {

/// forward declaration
template <class... Ps>
Generic to_generic(const auto& _t);

namespace internal {

/// Satisfied by a type that carries a nested `ReflectionType` and can be
/// unwrapped by decomposing it, like `rfl::Validator`.
template <class T>
concept IsReflectionTypeWrapper =
    // We use `std::is_aggregate_v` and `num_fields` rather than `requires`
    // because `requires`, well, requires an expression, but checking this via
    // syntax would require a statement `const auto& [_] = _t`, which is not
    // allowed in a `requires` clause.
    has_reflection_type_v<T> && !has_reflection_method_v<T> &&
    std::is_aggregate_v<T> && num_fields<T> == 1;

/// Satisfied when the generic writer can serialize `T`, i.e. when a schema
/// `default` can be produced for it. Every type is writable, except those that
/// can be constructed from `ReflectionType`, but not converted back to it.
template <class T>
concept CanWriteGeneric = !has_reflection_type_v<std::remove_cvref_t<T>> ||
                          has_reflection_method_v<std::remove_cvref_t<T>> ||
                          IsReflectionTypeWrapper<std::remove_cvref_t<T>>;

/// Satisfied when a schema `default` can be emitted for the field type `T`:
/// it must be a `DefaultVal` that satisfies `CanWriteGeneric`.
template <class T>
concept CanEmitDefault =
    is_default_val_v<T> && CanWriteGeneric<typename T::Type>;

}  // namespace internal
}  // namespace rfl

namespace rfl::parsing {

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          bool _no_field_names, class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
struct NamedTupleParser {
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using NamedTupleType = NamedTuple<FieldTypes...>;

  using OutputObjectOrArrayType =
      std::conditional_t<_no_field_names, typename W::OutputArrayType,
                         typename W::OutputObjectType>;

  using SchemaType = std::conditional_t<_no_field_names, schema::Type::Tuple,
                                        schema::Type::Object>;

  static constexpr size_t size_ = NamedTupleType::size();

  static_assert(NamedTupleType::pos_extra_fields() == -1 || !_no_field_names,
                "You cannot use the rfl::NoFieldNames processor if you are "
                "including rfl::ExtraFields.");

 public:
  /**
   * @brief Reads a named tuple from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed named tuple or an error.
   */
  static Result<NamedTuple<FieldTypes...>> read(
      const R& _r, const InputVarType& _var) noexcept {
    using Slots = RecordSlots<NamedTupleType, ProcessorsType, NamedTupleType>;
    return Slots::template read<R, W>(_r, _var,
                                      std::make_index_sequence<size_>{});
  }

  static auto read_view(const R& reader, const InputVarType& input,
                        NamedTupleType* view) {
    return read_view_fields<R, W, ProcessorsType, _all_required,
                            _ignore_empty_containers, _no_field_names,
                            Storage::raw>(reader, input, *view,
                                          std::make_index_sequence<size_>{});
  }

  template <class Owner = void>
  static auto read_view_with_default(const R& reader, const InputVarType& input,
                                     NamedTupleType* view) {
    return read_view_fields<R, W, ProcessorsType, _all_required,
                            _ignore_empty_containers, _no_field_names,
                            Storage::live, Owner>(reader, input, *view,
                                           std::make_index_sequence<size_>{});
  }

  /**
   * @brief Writes a named tuple to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _tup The named tuple to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const NamedTuple<FieldTypes...>& _tup,
                    const P& _parent) {
    if constexpr (_no_field_names) {
      auto arr = ParentType::add_array(_w, _tup.num_fields(), _parent);
      build_object(_w, _tup, &arr, std::make_integer_sequence<int, size_>());
      _w.end_array(&arr);
    } else {
      auto obj = ParentType::add_object(_w, _tup.num_fields(), _parent);
      build_object(_w, _tup, &obj, std::make_integer_sequence<int, size_>());
      _w.end_object(&obj);
    }
  }

  /**
   * @brief Generates the schema for the named tuple.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  template <typename Owner = void, typename View = void>
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions,
      View* _view = nullptr) noexcept {
    SchemaType schema;
    constexpr size_t num_schema_fields =
        (static_cast<size_t>(
             !internal::is_skip_v<
                 std::remove_cvref_t<typename FieldTypes::Type>> &&
             !internal::is_extra_fields_v<
                 std::remove_cvref_t<typename FieldTypes::Type>>) +
         ... + size_t{0});
    if constexpr (num_schema_fields > 0) {
      schema.types_.reserve(num_schema_fields);
    }
    build_schema<Owner>(_definitions, &schema, _view,
                        std::make_integer_sequence<int, size_>());
    return schema::Type{std::move(schema)};
  }

 private:
  template <int _i>
  static void add_field_to_object(const W& _w,
                                  const NamedTuple<FieldTypes...>& _tup,
                                  OutputObjectOrArrayType* _ptr) {
    using FieldType = internal::nth_element_t<_i, FieldTypes...>;
    using ValueType = std::remove_cvref_t<typename FieldType::Type>;
    const auto& value = rfl::get<_i>(_tup);
    if constexpr (internal::is_extra_fields_v<ValueType>) {
      const auto& entries = [&]() -> const auto& {
        if constexpr (std::is_pointer_v<ValueType>)
          return *value;
        else
          return value;
      }();
      for (const auto& [k, v] : entries) {
        if (((!internal::is_extra_fields_v<typename FieldTypes::Type> &&
              k == FieldTypes::name()) ||
             ...)) {
          throw std::runtime_error("Extra field collides with declared key '" +
                                   k + "'.");
        }
        Parser<R, W, std::remove_cvref_t<decltype(v)>, ProcessorsType>::write(
            _w, v, make_parent(k, _ptr));
      }
    } else {
      constexpr auto name = FieldType::name_.string_view();
      const auto parent = make_parent(name, _ptr);
      if constexpr (internal::is_attribute_v<ValueType>) {
        write_member(_w, value, parent.as_attribute());
      } else {
        write_member(_w, value, parent);
      }
    }
  }

  template <class V, class Parent>
  static void write_member(const W& writer, const V& value,
                           const Parent& parent) {
    using U = std::remove_cvref_t<V>;
    using Rules =
        wire::Rules<U, ProcessorsType, _all_required, _ignore_empty_containers>;
    // Keep positional placeholders. In a named field, evaluate each
    // representation once, and use that same value for omission and output.
    if constexpr (_no_field_names || _all_required) {
      Parser<R, W, U, ProcessorsType>::write(writer, value, parent);
    } else if constexpr (std::is_pointer_v<U>) {
      if (value)
        write_member(writer, *value, parent);
      else
        ParentType::add_null(writer, parent);
    } else if constexpr (Rules::skip_write) {
      return;
    } else if constexpr (internal::is_rename_v<U> || internal::is_short_v<U> ||
                         internal::is_positional_v<U>) {
      write_member(writer, value.value(), parent);
    } else if constexpr (internal::has_write_reflector<U> ||
                         !requires { typename Parser<R, W, U, ProcessorsType>::DefaultDispatch; }) {
      // An explicit parser owns the value. An external representation can
      // be null even when its enclosing member requires presence. Dispatch
      // exactly once and keep that null at the field's location.
      Parser<R, W, U, ProcessorsType>::write(writer, value, parent);
    } else if constexpr (Rules::omit_empty &&
                         internal::has_reflection_type_v<U> &&
                         !std::is_same_v<U, Generic> &&
                         !internal::is_skip_v<U>) {
      if constexpr (internal::has_reflection_method_v<U>)
        write_member(writer, value.reflection(), parent);
      else {
        const auto& [inner] = value;
        write_member(writer, inner, parent);
      }
    } else {
      if constexpr (Rules::omit_empty)
        if (is_empty(value)) return;
      Parser<R, W, U, ProcessorsType>::write(writer, value, parent);
    }
  }

  template <typename Owner, typename View, size_t _i>
  static void add_field_to_schema(
      std::map<std::string, schema::Type>* _definitions, SchemaType* _schema,
      View* _view) noexcept {
    using F = internal::nth_element_t<_i, FieldTypes...>;
    using U = std::remove_cvref_t<typename F::Type>;
    using Rules =
        wire::Rules<U, ProcessorsType, _all_required, _ignore_empty_containers>;
    constexpr bool skip = Rules::skip_read || wire::skip_input<Owner, F::name_>;
    if constexpr (!Rules::extra && (!skip || _no_field_names)) {
      // Add default value here
      auto s = Parser<R, W, U, ProcessorsType>::to_schema(_definitions);
      if constexpr (!std::is_same_v<View, void> &&
                    internal::CanEmitDefault<U>) {
        schema::set_default_value(
            rfl::to_generic<ProcessorsType>((*rfl::get<_i>(*_view)).get()), &s);
      }
      if constexpr (_no_field_names) {
        _schema->types_.emplace_back(std::move(s));
      } else {
        _schema->types_.insert(std::string(F::name()), std::move(s));
        if constexpr (Rules::required)
          _schema->required_.emplace_back(F::name());
      }
    }
  }

  template <int... _is>
  static void build_object(const W& _w, const NamedTuple<FieldTypes...>& _tup,
                           OutputObjectOrArrayType* _ptr,
                           std::integer_sequence<int, _is...>) {
    (add_field_to_object<_is>(_w, _tup, _ptr), ...);
  }

  template <typename Owner, typename View, int... _is>
  static void build_schema(std::map<std::string, schema::Type>* _definitions,
                           SchemaType* _schema, View* _view,
                           std::integer_sequence<int, _is...>) noexcept {
    (add_field_to_schema<Owner, View, _is>(_definitions, _schema, _view), ...);

    if constexpr (NamedTupleType::pos_extra_fields() != -1) {
      using F = internal::nth_element_t<NamedTupleType::pos_extra_fields(),
                                        FieldTypes...>;
      using ExtraFieldsType = std::remove_cvref_t<typename F::Type>;
      using U = std::remove_cvref_t<typename ExtraFieldsType::Type>;
      _schema->additional_properties_ = std::make_shared<schema::Type>(
          Parser<R, W, U, ProcessorsType>::to_schema(_definitions));
    } else if constexpr (internal::no_extra_fields_v<ProcessorsType> &&
                         !_no_field_names) {
      _schema->additional_properties_ = false;
    }
  }

  static auto make_parent(const std::string_view& _name,
                          OutputObjectOrArrayType* _ptr) {
    if constexpr (_no_field_names) {
      return typename ParentType::Array{_ptr};
    } else {
      return typename ParentType::Object{_name, _ptr};
    }
  }
};

}  // namespace rfl::parsing

#endif
