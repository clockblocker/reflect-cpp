#ifndef RFL_PARSING_NAMEDTUPLEPARSER_HPP_
#define RFL_PARSING_NAMEDTUPLEPARSER_HPP_

#include <array>
#include <cstddef>
#include <exception>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Generic.hpp"
#include "../Metadata.hpp"
#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/doc_hooks_fwd.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/has_reflection_method_v.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/is_attribute.hpp"
#include "../internal/is_default_val_v.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_skip.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_extra_fields_v.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/ptr_cast.hpp"
#include "../num_fields.hpp"
#include "../to_view.hpp"
#include "AreReaderAndWriter.hpp"
#include "FieldErrors.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "ViewReader.hpp"
#include "ViewReaderWithDefault.hpp"
#include "ViewReaderWithDefaultAndStrippedFieldNames.hpp"
#include "ViewReaderWithStrippedFieldNames.hpp"
#include "call_destructors_where_necessary.hpp"
#include "cold_errors.hpp"
#include "is_empty.hpp"
#include "is_required.hpp"
#include "schema/Type_fwd.hpp"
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
concept CanWriteGeneric =
    !has_reflection_type_v<std::remove_cvref_t<T>> ||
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

/// Applies out-of-band `rfl::FieldDoc` (description / deprecation) to a field
/// schema node without embedding long StringLiteral NTTPs in field types.
template <class SchemaType = schema::Type>
inline void apply_field_doc(SchemaType* _schema, const FieldDoc& _doc) {
  if (!_doc.deprecation_message.empty()) {
    *_schema = wrap_deprecated(
        std::move(*_schema), std::string(_doc.deprecation_message),
        _doc.description.empty()
            ? std::nullopt
            : std::optional<std::string>(_doc.description));
  } else if (!_doc.description.empty()) {
    *_schema = wrap_description(std::move(*_schema),
                                std::string(_doc.description));
  }
}

/// Applies out-of-band `rfl::FieldMeta` (description / deprecation) to a field
/// schema node without embedding long StringLiteral NTTPs in field types.
template <class SchemaType = schema::Type>
inline void apply_field_metadata(SchemaType* _schema,
                                 const FieldMeta& _meta) {
  apply_field_doc(_schema,
                  FieldDoc{.name = _meta.name,
                           .description = _meta.description,
                           .deprecation_message = _meta.deprecation_message});
}

template <class FieldErrorsType>
RFL_COLD inline void record_missing_required_field(
    FieldErrorsType* _errors, const std::string_view _name) noexcept {
  if (_errors->should_stop()) return;
  if (variant_probe_suppress_errors()) [[unlikely]] {
    _errors->mark_suppressed_failure();
    return;
  }
  _errors->emplace_back(make_field_not_found_error(_name));
}

template <class FieldErrorsType>
RFL_COLD inline void record_missing_default_ctor_error(
    FieldErrorsType* _errors, const std::string_view _name,
    const char* _what) noexcept {
  if (_errors->should_stop()) return;
  if (variant_probe_suppress_errors()) [[unlikely]] {
    _errors->mark_suppressed_failure();
    return;
  }
  _errors->emplace_back(make_field_default_ctor_error(_name, _what));
}

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          bool _no_field_names, class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
struct NamedTupleParser {
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using NamedTupleType = NamedTuple<FieldTypes...>;

  template <class MetaTraits = void>
  using ViewReaderType = std::conditional_t<
      _no_field_names,
      ViewReaderWithStrippedFieldNames<R, W, NamedTupleType, ProcessorsType,
                                       MetaTraits>,
      ViewReader<R, W, NamedTupleType, ProcessorsType, MetaTraits>>;

  template <class MetaTraits = void>
  using ViewReaderWithDefaultType = std::conditional_t<
      _no_field_names,
      ViewReaderWithDefaultAndStrippedFieldNames<R, W, NamedTupleType,
                                                 ProcessorsType, MetaTraits>,
      ViewReaderWithDefault<R, W, NamedTupleType, ProcessorsType, MetaTraits>>;

  using InputObjectOrArrayType =
      std::conditional_t<_no_field_names, typename R::InputArrayType,
                         typename R::InputObjectType>;
  using OutputObjectOrArrayType =
      std::conditional_t<_no_field_names, typename W::OutputArrayType,
                         typename W::OutputObjectType>;

  template <class TSchema = schema::Type>
  using SchemaContainerType =
      std::conditional_t<_no_field_names, typename TSchema::Tuple,
                         typename TSchema::Object>;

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
    alignas(NamedTuple<FieldTypes...>) unsigned char
        buf[sizeof(NamedTuple<FieldTypes...>)];
    auto ptr = internal::ptr_cast<NamedTuple<FieldTypes...>*>(&buf);
    auto view = rfl::to_view(*ptr);
    using ViewType = std::remove_cvref_t<decltype(view)>;
    // A NamedTuple has no in-class initializers, so a missing bare
    // rfl::DefaultVal field is value-initialized, which is what DefaultVal<T>
    // means without an initializer.
    auto [set, err] = Parser<R, W, ViewType, ProcessorsType>::read_view(
        _r, _var, &view, /*_value_initialize_default_vals=*/true);
    if (err) [[unlikely]] {
      call_destructors_where_necessary(set, &view);
      return error(std::move(*err));
    }
    auto res = Result<NamedTuple<FieldTypes...>>(std::move(*ptr));
    call_destructors_where_necessary(set, &view);
    return res;
  }

  /**
   * @brief Reads the data into a view assuming no default values.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @param _view The view to read into.
   * @param _value_initialize_default_vals Whether a missing rfl::DefaultVal
   *         field is value-initialized. Otherwise it is required, because
   *         the default value in the struct's in-class initializer is not
   *         available.
   * @return A pair containing a boolean array indicating which fields were
   *         found and an optional error.
   */
  template <class MetaTraits = void>
  static RFL_ALWAYS_INLINE
      std::pair<std::array<bool, NamedTupleType::size()>, std::optional<Error>>
      read_view(const R& _r, const InputVarType& _var,
                NamedTuple<FieldTypes...>* _view,
                const bool _value_initialize_default_vals = false) noexcept {
    if constexpr (_no_field_names) {
      auto arr = _r.to_array(_var);
      if (!arr) [[unlikely]] {
        auto set = std::array<bool, NamedTupleType::size()>{};
        return std::make_pair(set, arr.error());
      }
      if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
        const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
            depth_guard;
        if (depth_guard.exceeded()) [[unlikely]] {
          auto set = std::array<bool, NamedTupleType::size()>{};
          return std::make_pair(set, depth_guard.make_error());
        }
        return read_object_or_array<MetaTraits>(_r, *arr, _view,
                                                _value_initialize_default_vals);
      } else if constexpr (size_ <= 4) {
        return read_object_or_array_small<MetaTraits>(
            _r, *arr, _view, _value_initialize_default_vals);
      } else {
        return read_object_or_array<MetaTraits>(_r, *arr, _view,
                                                _value_initialize_default_vals);
      }
    } else {
      auto obj = _r.to_object(_var);
      if (!obj) [[unlikely]] {
        auto set = std::array<bool, NamedTupleType::size()>{};
        return std::make_pair(set, obj.error());
      }
      if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
        const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
            depth_guard;
        if (depth_guard.exceeded()) [[unlikely]] {
          auto set = std::array<bool, NamedTupleType::size()>{};
          return std::make_pair(set, depth_guard.make_error());
        }
        return read_object_or_array<MetaTraits>(_r, *obj, _view,
                                                _value_initialize_default_vals);
      } else if constexpr (size_ <= 4) {
        return read_object_or_array_small<MetaTraits>(
            _r, *obj, _view, _value_initialize_default_vals);
      } else {
        return read_object_or_array<MetaTraits>(_r, *obj, _view,
                                                _value_initialize_default_vals);
      }
    }
  }

  /**
   * @brief Reads the data into a view assuming default values.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @param _view The view to read into.
   * @return An optional error.
   */
  template <class MetaTraits = void>
  static std::optional<Error> read_view_with_default(
      const R& _r, const InputVarType& _var,
      NamedTuple<FieldTypes...>* _view) noexcept {
    if constexpr (_no_field_names) {
      auto arr = _r.to_array(_var);
      if (!arr) [[unlikely]] {
        return arr.error();
      }
      if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
        const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
            depth_guard;
        if (depth_guard.exceeded()) [[unlikely]] {
          return depth_guard.make_error();
        }
        return read_object_or_array_with_default<MetaTraits>(_r, *arr, _view);
      } else {
        return read_object_or_array_with_default<MetaTraits>(_r, *arr, _view);
      }
    } else {
      auto obj = _r.to_object(_var);
      if (!obj) [[unlikely]] {
        return obj.error();
      }
      if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
        const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
            depth_guard;
        if (depth_guard.exceeded()) [[unlikely]] {
          return depth_guard.make_error();
        }
        return read_object_or_array_with_default<MetaTraits>(_r, *obj, _view);
      } else {
        return read_object_or_array_with_default<MetaTraits>(_r, *obj, _view);
      }
    }
  }

  /**
   * @brief Writes a named tuple to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _tup The named tuple to write.
   * @param _parent The parent object.
   */
  template <class P, class MetaTraits = void>
  static void write(const W& _w, const NamedTuple<FieldTypes...>& _tup,
                    const P& _parent) {
    constexpr size_t num_written_fields = []<size_t... _is>(
                                              std::index_sequence<_is...>) {
      return (static_cast<size_t>(
                  !internal::meta_field_skip_write_v<MetaTraits, _is>) +
              ... + size_t{0});
    }(std::make_index_sequence<size_>{});
    if constexpr (_no_field_names) {
      auto arr = ParentType::add_array(_w, num_written_fields, _parent);
      build_object<MetaTraits>(_w, _tup, &arr,
                               std::make_integer_sequence<int, size_>());
      _w.end_array(&arr);
    } else {
      auto obj = ParentType::add_object(_w, num_written_fields, _parent);
      build_object<MetaTraits>(_w, _tup, &obj,
                               std::make_integer_sequence<int, size_>());
      _w.end_object(&obj);
    }
  }

  /**
   * @brief Generates the schema for the named tuple.
   *
   * @param _definitions The map of definitions to add to.
   * @param _view Optional view into a default-constructed instance.
   * @param _field_meta Optional out-of-band field metadata (`rfl::Metadata<U>`).
   * @param _raw_names Optional pre-processor field names for metadata lookup.
   * @return The schema type.
   */
  template <typename View = void, class MetaTraits = void,
            class FlattenOwner = void, std::size_t _flatten_offset = 0,
            class SchemaType = schema::Type>
  static SchemaType to_schema_with_docs(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions, View* _view,
      const internal::FieldDocLookup& _doc_lookup,
      const std::span<const std::string_view> _raw_names = {}) noexcept {
    SchemaContainerType<SchemaType> schema;
    if constexpr (!_no_field_names) {
      schema.all_required_ =
          _all_required && !internal::default_if_missing_v<ProcessorsType> &&
          !internal::meta_struct_default_if_missing_v<MetaTraits>;
    }
    constexpr size_t num_schema_fields = []<size_t... _is>(
                                             std::index_sequence<_is...>) {
      return (static_cast<size_t>(
                  !internal::is_skip_v<std::remove_cvref_t<
                      typename internal::nth_element_t<_is, FieldTypes...>::
                          Type>> &&
                  !internal::is_extra_fields_v<std::remove_cvref_t<
                      typename internal::nth_element_t<_is, FieldTypes...>::
                          Type>> &&
                  !internal::meta_field_skip_write_v<MetaTraits, _is>) +
              ... + size_t{0});
    }(std::make_index_sequence<size_>{});
    if constexpr (num_schema_fields > 0) {
      schema.types_.reserve(num_schema_fields);
    }
    build_schema<View, MetaTraits, FlattenOwner, _flatten_offset>(
        _definitions, &schema, _view, _doc_lookup, _raw_names,
        std::make_integer_sequence<int, size_>());
    return SchemaType{std::move(schema)};
  }

  template <typename View = void, class MetaTraits = void,
            class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions, View* _view = nullptr,
      const std::span<const FieldMeta> _field_meta = {},
      const std::span<const std::string_view> _raw_names = {}) noexcept {
    return to_schema_with_docs<View, MetaTraits, void, 0>(
        _definitions, _view,
        internal::FieldDocLookup{.legacy_meta = _field_meta,
                                 .use_legacy_prose = true},
        _raw_names);
  }

 private:
  template <int _i, class MetaTraits = void>
  static void add_field_to_object(const W& _w,
                                  const NamedTuple<FieldTypes...>& _tup,
                                  OutputObjectOrArrayType* _ptr) {
    if constexpr (internal::meta_field_skip_write_v<MetaTraits, _i>) {
      return;
    } else {
      using FieldType = internal::nth_element_t<_i, FieldTypes...>;
      using ValueType = std::remove_cvref_t<typename FieldType::Type>;
      const auto value = rfl::get<_i>(_tup);
      if constexpr (internal::is_extra_fields_v<ValueType>) {
        for (const auto& [k, v] : *value) {
          const auto new_parent = make_parent(k, _ptr);
          Parser<R, W, std::remove_cvref_t<decltype(v)>, ProcessorsType>::write(
              _w, v, new_parent);
        }
      } else if constexpr (!_all_required && !_no_field_names &&
                           !is_required<ValueType,
                                        _ignore_empty_containers>()) {
        constexpr auto name = FieldType::name_.string_view();
        const auto new_parent = make_parent(name, _ptr);
        if (!is_empty(value)) {
          if constexpr (internal::is_attribute_v<ValueType>) {
            Parser<R, W, ValueType, ProcessorsType>::write(
                _w, value, new_parent.as_attribute());
          } else {
            Parser<R, W, ValueType, ProcessorsType>::write(_w, value,
                                                           new_parent);
          }
        }
      } else {
        constexpr auto name = FieldType::name_.string_view();
        const auto new_parent = make_parent(name, _ptr);
        if constexpr (internal::is_attribute_v<ValueType>) {
          Parser<R, W, ValueType, ProcessorsType>::write(
              _w, value, new_parent.as_attribute());
        } else {
          Parser<R, W, ValueType, ProcessorsType>::write(_w, value, new_parent);
        }
      }
    }
  }

  template <typename View, size_t _i, class MetaTraits = void,
            class FlattenOwner = void, std::size_t _flatten_offset = 0,
            class SchemaType = schema::Type>
  static void add_field_to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions,
      SchemaContainerType<SchemaType>* _schema, View* _view,
      const internal::FieldDocLookup& _doc_lookup,
      const std::span<const std::string_view> _raw_names) noexcept {
    using F = internal::nth_element_t<_i, FieldTypes...>;
    using U = std::remove_cvref_t<typename F::Type>;
    if constexpr (!internal::is_skip_v<U> && !internal::is_extra_fields_v<U> &&
                  !internal::meta_field_skip_write_v<MetaTraits, _i>) {
      // Add default value here
      auto s = Parser<R, W, U, ProcessorsType>::to_schema(_definitions);
      constexpr bool is_meta_default =
          internal::meta_field_default_if_missing_v<MetaTraits, _i>;
      constexpr bool is_meta_skip_read =
          internal::meta_field_skip_read_v<MetaTraits, _i>;
      if constexpr (!std::is_same_v<View, void> && internal::CanEmitDefault<U>) {
        if (_view != nullptr) {
          set_default_value(
              rfl::to_generic<ProcessorsType>((*rfl::get<_i>(*_view)).get()),
              &s);
        }
      } else if constexpr ((is_meta_default || is_meta_skip_read) &&
                           !internal::is_default_val_v<U>) {
        std::optional<Generic> def_val;
        if constexpr (!std::is_same_v<View, void> &&
                      internal::CanWriteGeneric<U>) {
          using SlotT = std::remove_cvref_t<decltype(rfl::get<_i>(*_view))>;
          if constexpr (std::is_pointer_v<SlotT>) {
            if (_view != nullptr && rfl::get<_i>(*_view) != nullptr) {
              const auto& val = *rfl::get<_i>(*_view);
              if constexpr (is_required<U, false>()) {
                def_val = rfl::to_generic<ProcessorsType>(val);
              } else if (!is_empty(val)) {
                def_val = rfl::to_generic<ProcessorsType>(val);
              }
            }
          }
        } else if constexpr (std::is_default_constructible_v<U> &&
                             internal::CanWriteGeneric<U> &&
                             is_required<U, false>()) {
          def_val = rfl::to_generic<ProcessorsType>(U{});
        }
        if constexpr (is_required<U, false>() || _all_required) {
          s = wrap_default_val(std::move(s), std::move(def_val));
        } else if (def_val.has_value()) {
          s = wrap_default_val(std::move(s), std::move(def_val));
        }
      }
      constexpr bool kHasFlattenFallback =
          !std::is_void_v<FlattenOwner> && _i >= _flatten_offset;
      if (_doc_lookup.has_any_docs() || kHasFlattenFallback) {
        using DocHooks = internal::DocSchemaHooks<
            internal::explicit_doc_policy_t<ProcessorsType>>;
        const auto raw_name =
            _i < _raw_names.size() ? _raw_names[_i] : std::string_view{};
        auto doc =
            DocHooks::resolve_from_lookup(_doc_lookup, F::name(), raw_name);
        if constexpr (kHasFlattenFallback) {
          if (!doc.has_value() || doc->description.empty() ||
              doc->deprecation_message.empty()) {
            const auto sub_doc = DocHooks::template resolve_flattened_doc<
                FlattenOwner, _i - _flatten_offset>(F::name(), raw_name);
            doc = DocHooks::merge_fallback(doc, sub_doc);
          }
        }
        if (doc.has_value() &&
            (!doc->description.empty() || !doc->deprecation_message.empty())) {
          apply_field_doc(&s, *doc);
        }
      }
      if constexpr (_no_field_names) {
        _schema->types_.emplace_back(std::move(s));
      } else {
        _schema->types_.insert(std::string(F::name()), std::move(s));
      }
    }
  }

  template <class MetaTraits, int... _is>
  static void build_object(const W& _w, const NamedTuple<FieldTypes...>& _tup,
                           OutputObjectOrArrayType* _ptr,
                           std::integer_sequence<int, _is...>) {
    (add_field_to_object<_is, MetaTraits>(_w, _tup, _ptr), ...);
  }

  template <typename View, class MetaTraits, class FlattenOwner,
            std::size_t _flatten_offset, class SchemaType = schema::Type,
            int... _is>
  static void build_schema(std::map<std::string, std::type_identity_t<SchemaType>>* _definitions,
                           SchemaContainerType<SchemaType>* _schema,
                           View* _view,
                           const internal::FieldDocLookup& _doc_lookup,
                           const std::span<const std::string_view> _raw_names,
                           std::integer_sequence<int, _is...>) noexcept {
    static_cast<void>(_definitions);
    static_cast<void>(_schema);
    static_cast<void>(_view);
    static_cast<void>(_doc_lookup);
    static_cast<void>(_raw_names);
    (add_field_to_schema<View, _is, MetaTraits, FlattenOwner, _flatten_offset>(
         _definitions, _schema, _view, _doc_lookup, _raw_names),
     ...);

    if constexpr (NamedTupleType::pos_extra_fields() != -1) {
      using F = internal::nth_element_t<NamedTupleType::pos_extra_fields(),
                                        FieldTypes...>;
      using ExtraFieldsType = std::remove_cvref_t<typename F::Type>;
      using U = std::remove_cvref_t<typename ExtraFieldsType::Type>;
      _schema->additional_properties_ = std::make_shared<SchemaType>(
          Parser<R, W, U, ProcessorsType>::to_schema(_definitions));
    } else if constexpr (internal::no_extra_fields_v<ProcessorsType> &&
                         !_no_field_names) {
      _schema->additional_properties_ = false;
    }
  }

  static RFL_ALWAYS_INLINE bool all_fields_found(
      const std::array<bool, size_>& _found) noexcept {
    for (std::size_t i = 0; i < size_; ++i) {
      if (!_found[i]) {
        return false;
      }
    }
    return true;
  }

  /// Generates error messages for when fields are missing.
  template <int _i, class MetaTraits = void>
  static RFL_ALWAYS_INLINE void handle_one_missing_field(
      const std::array<bool, size_>& _found, const NamedTupleType& _view,
      std::array<bool, size_>* _set, FieldErrors<ProcessorsType>* _errors,
      const bool _value_initialize_default_vals) noexcept {
    using FieldType = internal::nth_element_t<_i, FieldTypes...>;
    using ValueType = std::remove_reference_t<
        std::remove_pointer_t<typename FieldType::Type>>;
    constexpr bool is_default_val_field =
        internal::is_default_val_v<ValueType>;
    constexpr bool is_meta_default_or_skip =
        internal::meta_field_default_if_missing_v<MetaTraits, _i> ||
        internal::meta_field_skip_read_v<MetaTraits, _i>;
    constexpr bool is_required_field =
        !is_default_val_field && !is_meta_default_or_skip &&
        !internal::is_extra_fields_v<ValueType> &&
        (_all_required || is_required<ValueType, _ignore_empty_containers>());

    if constexpr (is_required_field) {
      if (!std::get<_i>(_found)) [[unlikely]] {
        record_missing_required_field(
            _errors, internal::nth_element_t<_i, FieldTypes...>::name());
      }
      return;
    }

    if (!std::get<_i>(_found)) {
      if (should_stop_on_field_error<ProcessorsType>(*_errors)) return;

      // Without _set, the struct was default-constructed before it was read,
      // so the field already holds its default value. With _set, the fields
      // are constructed in raw memory. An rfl::NamedTuple has no in-class
      // initializers, so a missing bare rfl::DefaultVal field is
      // value-initialized there. Otherwise the field's default value is not
      // available, so the field is required.
      const bool defaults_constructed = _set == nullptr;

      if constexpr (is_default_val_field) {
        if constexpr (can_value_initialize_default_val<ValueType>()) {
          if (_value_initialize_default_vals && !defaults_constructed) {
            // The value's constructor can throw, for instance a Validator
            // whose zero value is invalid.
            if constexpr (std::is_nothrow_default_constructible_v<ValueType>) {
              ::new (rfl::get<_i>(_view)) ValueType();
            } else {
#if RFL_HAS_EXCEPTIONS
              try {
#endif
                ::new (rfl::get<_i>(_view)) ValueType();
#if RFL_HAS_EXCEPTIONS
              } catch (const std::exception& e) {
                record_missing_default_ctor_error(
                    _errors,
                    internal::nth_element_t<_i, FieldTypes...>::name(),
                    e.what());
                return;
              } catch (...) {
                record_missing_default_ctor_error(
                    _errors,
                    internal::nth_element_t<_i, FieldTypes...>::name(),
                    "unknown exception.");
                return;
              }
#endif
            }
            std::get<_i>(*_set) = true;
            return;
          }
        }
        if (!defaults_constructed) {
          record_missing_required_field(
              _errors, internal::nth_element_t<_i, FieldTypes...>::name());
        }
        return;
      }

      if constexpr (!is_required_field && !is_default_val_field) {
        if (defaults_constructed) {
          return;
        }
        using NonConstT = std::remove_const_t<ValueType>;
        if constexpr (std::is_default_constructible_v<NonConstT>) {
          const auto ptr = const_cast<NonConstT*>(rfl::get<_i>(_view));
          if constexpr (std::is_nothrow_default_constructible_v<NonConstT>) {
            ::new (ptr) NonConstT();
          } else {
            // The default value can throw, for instance a Validator whose
            // default value is invalid.
#if RFL_HAS_EXCEPTIONS
            try {
#endif
              ::new (ptr) NonConstT();
#if RFL_HAS_EXCEPTIONS
            } catch (const std::exception& e) {
              record_missing_default_ctor_error(
                  _errors, internal::nth_element_t<_i, FieldTypes...>::name(),
                  e.what());
              return;
            } catch (...) {
              record_missing_default_ctor_error(
                  _errors, internal::nth_element_t<_i, FieldTypes...>::name(),
                  "unknown exception.");
              return;
            }
#endif
          }
          std::get<_i>(*_set) = true;
        } else {
          static_assert(
              !is_meta_default_or_skip,
              "rfl::Metadata<T> marks a field as default_if_missing or "
              "skip_read, so either T or that field must be "
              "default-constructible.");
        }
      }
    }
  }

  /// Whether a missing rfl::DefaultVal field can be value-initialized. Only
  /// an rfl::NamedTuple does this at runtime, and it cannot have const fields,
  /// so const fields of structs need no instantiation.
  template <class ValueType>
  static constexpr bool can_value_initialize_default_val() {
    using T = typename internal::default_val_t<ValueType>::Type;
    return !std::is_const_v<ValueType> && std::is_default_constructible_v<T> &&
           std::is_default_constructible_v<ValueType>;
  }

  /// Generates error messages for when fields are missing.
  template <class MetaTraits, int... _is>
  static RFL_ALWAYS_INLINE void handle_missing_fields_small(
      const std::array<bool, size_>& _found, const NamedTupleType& _view,
      std::array<bool, size_>* _set, FieldErrors<ProcessorsType>* _errors,
      const bool _value_initialize_default_vals,
      std::integer_sequence<int, _is...>) noexcept {
    (handle_one_missing_field<_is, MetaTraits>(_found, _view, _set, _errors,
                                               _value_initialize_default_vals),
     ...);
  }

  template <class MetaTraits, int... _is>
  static void handle_missing_fields(
      const std::array<bool, size_>& _found, const NamedTupleType& _view,
      std::array<bool, size_>* _set, FieldErrors<ProcessorsType>* _errors,
      const bool _value_initialize_default_vals,
      std::integer_sequence<int, _is...>) noexcept {
    (handle_one_missing_field<_is, MetaTraits>(_found, _view, _set, _errors,
                                               _value_initialize_default_vals),
     ...);
  }

  static auto make_parent(const std::string_view& _name,
                          OutputObjectOrArrayType* _ptr) {
    if constexpr (_no_field_names) {
      return typename ParentType::Array{_ptr};
    } else {
      return typename ParentType::Object{_name, _ptr};
    }
  }

  template <class MetaTraits = void>
  static RFL_ALWAYS_INLINE
      std::pair<std::array<bool, NamedTupleType::size()>, std::optional<Error>>
      read_object_or_array_small(
          const R& _r, const InputObjectOrArrayType& _obj_or_arr,
          NamedTupleType* _view,
          const bool _value_initialize_default_vals) noexcept {
    auto found = std::array<bool, NamedTupleType::size()>();
    found.fill(false);
    auto set = std::array<bool, NamedTupleType::size()>();
    set.fill(false);
    FieldErrors<ProcessorsType> errors;
    const auto reader =
        ViewReaderType<MetaTraits>(&_r, _view, &found, &set, &errors);
    if constexpr (_no_field_names) {
      auto err = _r.read_array(reader, _obj_or_arr);
      if (err) [[unlikely]] {
        return std::make_pair(set, std::move(err));
      }
    } else {
      auto err = _r.read_object(reader, _obj_or_arr);
      if (err) [[unlikely]] {
        return std::make_pair(set, std::move(err));
      }
    }
    if (!should_stop_on_field_error<ProcessorsType>(errors)) {
      if constexpr (size_ <= 4) {
        handle_missing_fields_small<MetaTraits>(
            found, *_view, &set, &errors, _value_initialize_default_vals,
            std::make_integer_sequence<int, size_>());
      } else if (!all_fields_found(found)) {
        handle_missing_fields<MetaTraits>(
            found, *_view, &set, &errors, _value_initialize_default_vals,
            std::make_integer_sequence<int, size_>());
      }
    }
    if constexpr (internal::fail_fast_v<ProcessorsType>) {
      return std::make_pair(set, std::move(errors).error());
    } else {
      return std::make_pair(set, std::move(errors).to_optional_error());
    }
  }

  template <class MetaTraits = void>
  static std::pair<std::array<bool, NamedTupleType::size()>,
                   std::optional<Error>>
  read_object_or_array(const R& _r, const InputObjectOrArrayType& _obj_or_arr,
                       NamedTupleType* _view,
                       const bool _value_initialize_default_vals) noexcept {
    return read_object_or_array_small<MetaTraits>(
        _r, _obj_or_arr, _view, _value_initialize_default_vals);
  }

  template <class MetaTraits = void>
  static std::optional<Error> read_object_or_array_with_default(
      const R& _r, const InputObjectOrArrayType& _obj_or_arr,
      NamedTupleType* _view) noexcept {
    FieldErrors<ProcessorsType> errors;
    const auto reader =
        ViewReaderWithDefaultType<MetaTraits>(&_r, _view, &errors);
    if constexpr (_no_field_names) {
      auto err = _r.read_array(reader, _obj_or_arr);
      if (err) [[unlikely]] {
        return err;
      }
    } else {
      auto err = _r.read_object(reader, _obj_or_arr);
      if (err) [[unlikely]] {
        return err;
      }
    }
    if constexpr ((internal::has_default_val_v<NamedTupleType> ||
                   internal::meta_any_field_default_or_skip_read_v<
                       MetaTraits>) &&
                  !internal::default_if_missing_v<ProcessorsType> &&
                  !internal::meta_struct_default_if_missing_v<MetaTraits>) {
      if (!should_stop_on_field_error<ProcessorsType>(errors)) {
        if constexpr (size_ <= 4) {
          handle_missing_fields_small<MetaTraits>(
              reader.found(), *_view, nullptr, &errors,
              /*_value_initialize_default_vals=*/false,
              std::make_integer_sequence<int, size_>());
        } else if (!all_fields_found(reader.found())) {
          handle_missing_fields<MetaTraits>(
              reader.found(), *_view, nullptr, &errors,
              /*_value_initialize_default_vals=*/false,
              std::make_integer_sequence<int, size_>());
        }
      }
    }
    if constexpr (internal::fail_fast_v<ProcessorsType>) {
      return std::move(errors).error();
    } else {
      return std::move(errors).to_optional_error();
    }
  }
};

}  // namespace rfl::parsing

#endif
