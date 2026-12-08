#ifndef RFL_PARSING_NAMEDTUPLEPARSER_HPP_
#define RFL_PARSING_NAMEDTUPLEPARSER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Generic.hpp"
#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../internal/always_inline.hpp"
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
#include "ViewReader.hpp"
#include "ViewReaderWithDefault.hpp"
#include "ViewReaderWithDefaultAndStrippedFieldNames.hpp"
#include "ViewReaderWithStrippedFieldNames.hpp"
#include "call_destructors_where_necessary.hpp"
#include "cold_errors.hpp"
#include "is_empty.hpp"
#include "is_required.hpp"
#include "peel_transparent_wrappers.hpp"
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

template <class T>
struct is_std_optional_for_default : std::false_type {};

template <class T>
struct is_std_optional_for_default<std::optional<T>> : std::true_type {};

template <class T>
inline constexpr bool is_plain_integer_for_default_v =
    std::is_integral_v<T> && !std::is_same_v<T, bool> &&
    !std::is_same_v<T, char> && !std::is_same_v<T, wchar_t> &&
    !std::is_same_v<T, char8_t> && !std::is_same_v<T, char16_t> &&
    !std::is_same_v<T, char32_t>;

/// Fast-path conversion of a scalar or optional-scalar default value to
/// `rfl::Generic` for schema emission, matching `rfl::generic::Writer::to_generic`
/// semantics without instantiating `rfl::to_generic<ProcessorsType>` /
/// `rfl::generic::Writer`. Complex types fall back to `rfl::to_generic`.
template <class ProcessorsType, class U>
inline Generic to_default_generic(const U& _val) {
  using T = std::remove_cvref_t<U>;
  if constexpr (std::is_same_v<T, bool>) {
    return Generic(_val);
  } else if constexpr (is_plain_integer_for_default_v<T>) {
    return Generic(static_cast<std::int64_t>(_val));
  } else if constexpr (std::is_floating_point_v<T>) {
    return Generic(static_cast<double>(_val));
  } else if constexpr (std::is_same_v<T, std::string>) {
    return Generic(_val);
  } else if constexpr (is_std_optional_for_default<T>::value) {
    if (_val.has_value()) {
      return to_default_generic<ProcessorsType>(*_val);
    }
    return Generic();
  } else {
    return rfl::to_generic<ProcessorsType>(_val);
  }
}

/// Sets the default value of the DefaultVal node in `_schema`.
inline void set_schema_default_value(Generic _default, schema::Type* _schema) {
  schema::set_default_value(std::move(_default), _schema);
}

/// Free per-field serialization helper parameterized only by ValueType (never
/// the enclosing NamedTuple's FieldTypes... pack).
template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          bool _no_field_names, class ProcessorsType, class ValueType,
          class OutputObjectOrArrayType>
void write_named_tuple_field(const W& _w, const std::string_view _name,
                             const ValueType& _value,
                             OutputObjectOrArrayType* _ptr) {
  using ParentType = Parent<W>;
  const auto make_parent = [](const std::string_view _n,
                              OutputObjectOrArrayType* _p) {
    if constexpr (_no_field_names) {
      return typename ParentType::Array{_p};
    } else {
      return typename ParentType::Object{_n, _p};
    }
  };
  if constexpr (internal::is_extra_fields_v<ValueType>) {
    for (const auto& [k, v] : *_value) {
      const auto new_parent = make_parent(k, _ptr);
      Parser<R, W, std::remove_cvref_t<decltype(v)>, ProcessorsType>::write(
          _w, v, new_parent);
    }
  } else if constexpr (!_all_required && !_no_field_names &&
                       !is_required<ValueType, _ignore_empty_containers>()) {
    const auto new_parent = make_parent(_name, _ptr);
    if (!is_empty(_value)) {
      if constexpr (internal::is_attribute_v<ValueType>) {
        Parser<R, W, ValueType, ProcessorsType>::write(
            _w, _value, new_parent.as_attribute());
      } else {
        Parser<R, W, ValueType, ProcessorsType>::write(_w, _value, new_parent);
      }
    }
  } else {
    const auto new_parent = make_parent(_name, _ptr);
    if constexpr (internal::is_attribute_v<ValueType>) {
      Parser<R, W, ValueType, ProcessorsType>::write(_w, _value,
                                                     new_parent.as_attribute());
    } else {
      Parser<R, W, ValueType, ProcessorsType>::write(_w, _value, new_parent);
    }
  }
}

/// Extracts a pointer to a view slot for schema default inspection.
/// Pointer slots (including `T*` and C-array pointers `T (*)[N]`) are returned
/// directly without dereferencing; non-pointer processor-added slots (such as
/// `rfl::AddStructName`'s `rfl::Literal<...>`) return `nullptr`.
template <class SlotT>
RFL_ALWAYS_INLINE auto extract_schema_field_ptr(const SlotT& _slot) noexcept {
  if constexpr (std::is_pointer_v<SlotT>) {
    return _slot;
  } else {
    return static_cast<const void*>(nullptr);
  }
}

/// Wraps an inner schema::Type in peeled outer-to-inner Description/Deprecated
/// metadata nodes without instantiating Parser::to_schema per literal string.
inline schema::Type wrap_schema_type(schema::Type _inner,
                                     const SchemaWrapperMeta* _metas,
                                     const std::size_t _count) {
  for (std::size_t k = _count; k > 0; --k) {
    const auto& m = _metas[k - 1];
    if (m.kind == SchemaWrapperKind::description) {
      _inner = schema::wrap_description(std::move(_inner), m.description);
    } else {
      _inner = schema::wrap_deprecated(std::move(_inner), m.deprecation_message,
                                       m.description);
    }
  }
  return _inner;
}

/// Core per-field schema helper parameterized only by the unwrapped type U and
/// its view-slot pointer type (never by Description/Deprecated/Rename/Short
/// string literals or the enclosing NamedTuple's FieldTypes... pack).
template <class R, class W, bool _no_field_names, class ProcessorsType, class U,
          class SchemaType, class FieldValPtrT>
void build_named_tuple_field_schema_core(
    std::map<std::string, schema::Type>* _definitions, SchemaType* _schema,
    const std::string_view _name, const FieldValPtrT _field_val,
    const SchemaWrapperMeta* _metas, const std::size_t _meta_count) noexcept {
  using PtrT = std::remove_cvref_t<FieldValPtrT>;
  if constexpr (!internal::is_skip_v<U> && !internal::is_extra_fields_v<U>) {
    auto s = Parser<R, W, U, ProcessorsType>::to_schema(_definitions);
    if constexpr (!std::is_same_v<PtrT, const void*> &&
                  !std::is_same_v<PtrT, void*> &&
                  !std::is_same_v<PtrT, std::nullptr_t> &&
                  internal::CanEmitDefault<U>) {
      if (_field_val != nullptr) {
        set_schema_default_value(
            to_default_generic<ProcessorsType>(
                internal::get_default_val(*_field_val).get()),
            &s);
      }
    } else {
      static_cast<void>(_field_val);
    }
    if (_meta_count > 0) {
      s = wrap_schema_type(std::move(s), _metas, _meta_count);
    }
    if constexpr (_no_field_names) {
      static_cast<void>(_name);
      _schema->types_.emplace_back(std::move(s));
    } else {
      _schema->types_.insert(_name, std::move(s));
    }
  } else {
    static_cast<void>(_definitions);
    static_cast<void>(_schema);
    static_cast<void>(_name);
    static_cast<void>(_field_val);
    static_cast<void>(_metas);
    static_cast<void>(_meta_count);
  }
}

/// Free per-field schema helper parameterized only by field type U and its
/// view-slot pointer type (never the enclosing NamedTuple's FieldTypes...
/// pack). Deduces `FieldValPtrT` independently of `U` so both raw C-array
/// pointers (`T (*)[N]` vs `rfl::internal::Array<T[N]>`) and non-pointer
/// processor-added slots (`const void*` / `nullptr`) work cleanly.
template <class R, class W, bool _no_field_names, class ProcessorsType, class U,
          class SchemaType, class FieldValPtrT>
RFL_PEEL_ALWAYS_INLINE void build_named_tuple_field_schema(
    std::map<std::string, schema::Type>* _definitions, SchemaType* _schema,
    const std::string_view _name, const FieldValPtrT _field_val) noexcept {
  if constexpr (is_peeled_field_v<U>) {
    static_cast<void>(_field_val);
    using PeeledU = peeled_type_t<U>;
    if constexpr (peel_transparent_traits<U>::schema_meta_count > 0) {
      static constexpr auto kMetas = make_field_schema_metas<U>();
      build_named_tuple_field_schema_core<R, W, _no_field_names, ProcessorsType,
                                          PeeledU>(
          _definitions, _schema, _name, nullptr, kMetas.data(), kMetas.size());
    } else {
      build_named_tuple_field_schema_core<R, W, _no_field_names, ProcessorsType,
                                          PeeledU>(
          _definitions, _schema, _name, nullptr, nullptr, 0);
    }
  } else {
    build_named_tuple_field_schema_core<R, W, _no_field_names, ProcessorsType,
                                        U>(
        _definitions, _schema, _name, _field_val, nullptr, 0);
  }
}

/// Whether a missing rfl::DefaultVal field can be value-initialized. Only
/// an rfl::NamedTuple does this at runtime, and it cannot have const fields,
/// so const fields of structs need no instantiation.
template <class ValueType>
constexpr bool can_value_initialize_default_val() {
  using T = typename internal::default_val_t<ValueType>::Type;
  return !std::is_const_v<ValueType> && std::is_default_constructible_v<T> &&
         std::is_default_constructible_v<ValueType>;
}

/// Free per-field missing-field handler parameterized only by FieldSlotType
/// (never the enclosing NamedTuple's FieldTypes... pack).
/// Precondition: `_is_set_ptr` is non-null whenever `_defaults_constructed` is
/// false (the uninitialized-memory read path).
template <bool _ignore_empty_containers, bool _all_required,
          bool _defaults_constructed, class ProcessorsType, class FieldSlotType>
#if defined(_MSC_VER) && !defined(__clang__)
inline
#else
RFL_ALWAYS_INLINE
#endif
    void handle_missing_named_tuple_field_inline(
    const std::string_view _name, const bool _is_found,
    const FieldSlotType& _field_slot, bool* _is_set_ptr,
    FieldErrors<ProcessorsType>* _errors,
    const bool _value_initialize_default_vals) noexcept {
  using SlotT = std::remove_cvref_t<FieldSlotType>;
  using ValueType = std::remove_reference_t<std::remove_pointer_t<SlotT>>;
  constexpr bool is_default_val_field = internal::is_default_val_v<ValueType>;
  constexpr bool is_required_field =
      !is_default_val_field && !internal::is_extra_fields_v<ValueType> &&
      (_all_required || is_required<ValueType, _ignore_empty_containers>());

  // When the struct was default-constructed, missing optional or DefaultVal
  // fields already hold their default values, so nothing is needed.
  if constexpr (_defaults_constructed && !is_required_field) {
    return;
  } else {
    if (should_stop_on_field_error<ProcessorsType>(*_errors)) return;
    if (!_is_found) {
      if constexpr (std::is_pointer_v<SlotT> && !_defaults_constructed &&
                    is_default_val_field) {
        if constexpr (can_value_initialize_default_val<ValueType>()) {
          if (_value_initialize_default_vals) {
            // The value's constructor can throw, for instance a Validator
            // whose zero value is invalid.
            try {
              ::new (_field_slot) ValueType();
            } catch (const std::exception& e) {
              _errors->emplace_back(
                  make_field_default_ctor_error(_name, e.what()));
              return;
            } catch (...) {
              _errors->emplace_back(
                  make_field_default_ctor_error(_name, "unknown exception."));
              return;
            }
            *_is_set_ptr = true;
            return;
          }
        }
      }

      if constexpr (is_required_field ||
                    (is_default_val_field && !_defaults_constructed)) {
        _errors->emplace_back(make_field_not_found_error(_name));
        return;
      }

      if constexpr (std::is_pointer_v<SlotT> && !_defaults_constructed &&
                    !is_required_field && !is_default_val_field) {
        using NonConstT = std::remove_const_t<ValueType>;
        const auto ptr = const_cast<NonConstT*>(_field_slot);
        if constexpr (std::is_nothrow_default_constructible_v<NonConstT>) {
          ::new (ptr) NonConstT();
        } else {
          // The default value can throw, for instance a Validator whose
          // default value is invalid.
          try {
            ::new (ptr) NonConstT();
          } catch (const std::exception& e) {
            _errors->emplace_back(
                make_field_default_ctor_error(_name, e.what()));
            return;
          } catch (...) {
            _errors->emplace_back(
                make_field_default_ctor_error(_name, "unknown exception."));
            return;
          }
        }
        *_is_set_ptr = true;
      }
    }
  }
}

template <bool _ignore_empty_containers, bool _all_required,
          bool _defaults_constructed, class ProcessorsType, class FieldSlotType>
inline void handle_missing_named_tuple_field(
    const std::string_view _name, const bool _is_found,
    const FieldSlotType& _field_slot, bool* _is_set_ptr,
    FieldErrors<ProcessorsType>* _errors,
    const bool _value_initialize_default_vals) noexcept {
  handle_missing_named_tuple_field_inline<_ignore_empty_containers,
                                          _all_required, _defaults_constructed,
                                          ProcessorsType>(
      _name, _is_found, _field_slot, _is_set_ptr, _errors,
      _value_initialize_default_vals);
}

template <class R, class W, bool _ignore_empty_containers, bool _all_required,
          bool _no_field_names, class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<R, W, NamedTuple<FieldTypes...>>
struct NamedTupleParser {
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using NamedTupleType = NamedTuple<FieldTypes...>;

  using ViewReaderType = std::conditional_t<
      _no_field_names,
      ViewReaderWithStrippedFieldNames<R, W, NamedTupleType, ProcessorsType>,
      ViewReader<R, W, NamedTupleType, ProcessorsType>>;

  using ViewReaderWithDefaultType = std::conditional_t<
      _no_field_names,
      ViewReaderWithDefaultAndStrippedFieldNames<R, W, NamedTupleType,
                                                 ProcessorsType>,
      ViewReaderWithDefault<R, W, NamedTupleType, ProcessorsType>>;

  using InputObjectOrArrayType =
      std::conditional_t<_no_field_names, typename R::InputArrayType,
                         typename R::InputObjectType>;
  using OutputObjectOrArrayType =
      std::conditional_t<_no_field_names, typename W::OutputArrayType,
                         typename W::OutputObjectType>;

  using SchemaType = std::conditional_t<_no_field_names, schema::Type::Tuple,
                                        schema::Type::Object>;

  static constexpr std::size_t size_ = NamedTupleType::size();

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
      if constexpr (size_ <= 4) {
        return read_object_or_array_small(_r, *arr, _view,
                                          _value_initialize_default_vals);
      } else {
        return read_object_or_array(_r, *arr, _view,
                                    _value_initialize_default_vals);
      }
    } else {
      auto obj = _r.to_object(_var);
      if (!obj) [[unlikely]] {
        auto set = std::array<bool, NamedTupleType::size()>{};
        return std::make_pair(set, obj.error());
      }
      if constexpr (size_ <= 4) {
        return read_object_or_array_small(_r, *obj, _view,
                                          _value_initialize_default_vals);
      } else {
        return read_object_or_array(_r, *obj, _view,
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
  static std::optional<Error> read_view_with_default(
      const R& _r, const InputVarType& _var,
      NamedTuple<FieldTypes...>* _view) noexcept {
    if constexpr (_no_field_names) {
      auto arr = _r.to_array(_var);
      if (!arr) [[unlikely]] {
        return arr.error();
      }
      return read_object_or_array_with_default(_r, *arr, _view);
    } else {
      auto obj = _r.to_object(_var);
      if (!obj) [[unlikely]] {
        return obj.error();
      }
      return read_object_or_array_with_default(_r, *obj, _view);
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
  template <class P>
  static void write(const W& _w, const NamedTuple<FieldTypes...>& _tup,
                    const P& _parent) {
    if constexpr (_no_field_names) {
      auto arr = ParentType::add_array(_w, _tup.num_fields(), _parent);
      if constexpr (size_ > 0) {
        build_object(_w, _tup, &arr, std::make_integer_sequence<int, size_>());
      }
      _w.end_array(&arr);
    } else {
      auto obj = ParentType::add_object(_w, _tup.num_fields(), _parent);
      if constexpr (size_ > 0) {
        build_object(_w, _tup, &obj, std::make_integer_sequence<int, size_>());
      }
      _w.end_object(&obj);
    }
  }

  /**
   * @brief Generates the schema for the named tuple.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  template <typename View = void>
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions,
      View* _view = nullptr) noexcept {
    SchemaType schema;
    constexpr std::size_t num_schema_fields =
        (static_cast<std::size_t>(
             !internal::is_skip_v<
                 std::remove_cvref_t<typename FieldTypes::Type>> &&
             !internal::is_extra_fields_v<
                 std::remove_cvref_t<typename FieldTypes::Type>>) +
         ... + std::size_t{0});
    if constexpr (num_schema_fields > 0) {
      schema.types_.reserve(num_schema_fields);
    }
    build_schema(_definitions, &schema, _view);
    return schema::Type{std::move(schema)};
  }

 private:
  template <int... _is>
  static void build_object(const W& _w, const NamedTuple<FieldTypes...>& _tup,
                           OutputObjectOrArrayType* _ptr,
                           std::integer_sequence<int, _is...>) {
    if constexpr (sizeof...(_is) > 0) {
      using Values = typename NamedTupleType::Values;
      const auto* const data =
          internal::tuple::StorageAccess<Values>::data(_tup.values());
      constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
      (write_named_tuple_field<R, W, _ignore_empty_containers, _all_required,
                               _no_field_names, ProcessorsType>(
           _w, FieldTypes::name_.string_view(),
           peel_write_value(
               internal::tuple::element_at<typename FieldTypes::Type>(
                   data, pos[static_cast<std::size_t>(_is)])),
           _ptr),
       ...);
    } else {
      static_cast<void>(_w);
      static_cast<void>(_tup);
      static_cast<void>(_ptr);
    }
  }

  template <class... ViewFieldTypes, int... _is>
  static void build_schema_from_view(
      std::map<std::string, schema::Type>* _definitions, SchemaType* _schema,
      const NamedTuple<ViewFieldTypes...>* _view,
      std::integer_sequence<int, _is...>) noexcept {
    using ViewValues = typename NamedTuple<ViewFieldTypes...>::Values;
    const unsigned char* const data =
        _view ? internal::tuple::StorageAccess<ViewValues>::data(
                    _view->values())
              : nullptr;
    constexpr auto& pos =
        internal::tuple::StorageAccess<ViewValues>::positions;
    (build_named_tuple_field_schema<
         R, W, _no_field_names, ProcessorsType,
         std::remove_cvref_t<typename FieldTypes::Type>>(
         _definitions, _schema, FieldTypes::name(),
         data ? extract_schema_field_ptr(
                    internal::tuple::element_at<
                        typename std::remove_cvref_t<ViewFieldTypes>::Type>(
                        data, pos[static_cast<std::size_t>(_is)]))
              : nullptr),
     ...);
  }

  template <typename View>
  static void build_schema(std::map<std::string, schema::Type>* _definitions,
                           SchemaType* _schema, View* _view) noexcept {
    if constexpr (size_ > 0) {
      if constexpr (!std::is_same_v<View, void>) {
        build_schema_from_view(_definitions, _schema, _view,
                               std::make_integer_sequence<int, size_>());
      } else {
        (build_named_tuple_field_schema<
             R, W, _no_field_names, ProcessorsType,
             std::remove_cvref_t<typename FieldTypes::Type>>(
             _definitions, _schema, FieldTypes::name(), nullptr),
         ...);
      }
    } else {
      static_cast<void>(_definitions);
      static_cast<void>(_schema);
      static_cast<void>(_view);
    }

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

  /// Generates error messages for when fields are missing.
  template <bool _defaults_constructed, int... _is>
  static RFL_ALWAYS_INLINE void handle_missing_fields_small(
      const std::array<bool, size_>& _found, const NamedTupleType& _view,
      std::array<bool, size_>* _set, FieldErrors<ProcessorsType>* _errors,
      const bool _value_initialize_default_vals,
      std::integer_sequence<int, _is...>) noexcept {
    if constexpr (sizeof...(_is) > 0) {
      using Values = typename NamedTupleType::Values;
      const auto* const data =
          internal::tuple::StorageAccess<Values>::data(_view.values());
      constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
      (handle_missing_named_tuple_field_inline<
           _ignore_empty_containers, _all_required, _defaults_constructed,
           ProcessorsType>(
           FieldTypes::name(), _found[static_cast<std::size_t>(_is)],
           internal::tuple::element_at<typename FieldTypes::Type>(
               data, pos[static_cast<std::size_t>(_is)]),
           _set ? &(*_set)[static_cast<std::size_t>(_is)] : nullptr, _errors,
           _value_initialize_default_vals),
       ...);
    } else {
      static_cast<void>(_found);
      static_cast<void>(_view);
      static_cast<void>(_set);
      static_cast<void>(_errors);
      static_cast<void>(_value_initialize_default_vals);
    }
  }

  template <bool _defaults_constructed, int... _is>
  static void handle_missing_fields(
      const std::array<bool, size_>& _found, const NamedTupleType& _view,
      std::array<bool, size_>* _set, FieldErrors<ProcessorsType>* _errors,
      const bool _value_initialize_default_vals,
      std::integer_sequence<int, _is...>) noexcept {
    if constexpr (sizeof...(_is) > 0) {
      using Values = typename NamedTupleType::Values;
      const auto* const data =
          internal::tuple::StorageAccess<Values>::data(_view.values());
      constexpr auto& pos = internal::tuple::StorageAccess<Values>::positions;
      (handle_missing_named_tuple_field<_ignore_empty_containers, _all_required,
                                         _defaults_constructed, ProcessorsType>(
           FieldTypes::name(), _found[static_cast<std::size_t>(_is)],
           internal::tuple::element_at<typename FieldTypes::Type>(
               data, pos[static_cast<std::size_t>(_is)]),
           _set ? &(*_set)[static_cast<std::size_t>(_is)] : nullptr, _errors,
           _value_initialize_default_vals),
       ...);
    } else {
      static_cast<void>(_found);
      static_cast<void>(_view);
      static_cast<void>(_set);
      static_cast<void>(_errors);
      static_cast<void>(_value_initialize_default_vals);
    }
  }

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
    const auto reader = ViewReaderType(&_r, _view, &found, &set, &errors);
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
    if constexpr (size_ > 0) {
      if (!should_stop_on_field_error<ProcessorsType>(errors)) {
        if constexpr (size_ <= 4) {
          handle_missing_fields_small</*_defaults_constructed=*/false>(
              found, *_view, &set, &errors, _value_initialize_default_vals,
              std::make_integer_sequence<int, size_>());
        } else {
          handle_missing_fields</*_defaults_constructed=*/false>(
              found, *_view, &set, &errors, _value_initialize_default_vals,
              std::make_integer_sequence<int, size_>());
        }
      }
    } else {
      static_cast<void>(_value_initialize_default_vals);
    }
    if constexpr (internal::fail_fast_v<ProcessorsType>) {
      return std::make_pair(set, std::move(errors).error());
    } else {
      if (errors.size() != 0) [[unlikely]] {
        return std::make_pair(set, to_single_error(std::move(errors)));
      }
      return std::make_pair(set, std::optional<Error>());
    }
  }

  static std::pair<std::array<bool, NamedTupleType::size()>,
                   std::optional<Error>>
  read_object_or_array(const R& _r, const InputObjectOrArrayType& _obj_or_arr,
                       NamedTupleType* _view,
                       const bool _value_initialize_default_vals) noexcept {
    return read_object_or_array_small(_r, _obj_or_arr, _view,
                                      _value_initialize_default_vals);
  }

  static std::optional<Error> read_object_or_array_with_default(
      const R& _r, const InputObjectOrArrayType& _obj_or_arr,
      NamedTupleType* _view) noexcept {
    FieldErrors<ProcessorsType> errors;
    const auto reader = ViewReaderWithDefaultType(&_r, _view, &errors);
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
    if constexpr (size_ > 0 && internal::has_default_val_v<NamedTupleType> &&
                  !internal::default_if_missing_v<ProcessorsType>) {
      if (!should_stop_on_field_error<ProcessorsType>(errors)) {
        if constexpr (size_ <= 4) {
          handle_missing_fields_small</*_defaults_constructed=*/true>(
              reader.found(), *_view, nullptr, &errors,
              /*_value_initialize_default_vals=*/false,
              std::make_integer_sequence<int, size_>());
        } else {
          handle_missing_fields</*_defaults_constructed=*/true>(
              reader.found(), *_view, nullptr, &errors,
              /*_value_initialize_default_vals=*/false,
              std::make_integer_sequence<int, size_>());
        }
      }
    }
    if constexpr (internal::fail_fast_v<ProcessorsType>) {
      return std::move(errors).error();
    } else {
      if (errors.size() != 0) [[unlikely]] {
        return to_single_error(std::move(errors));
      }
      return std::nullopt;
    }
  }
};

}  // namespace rfl::parsing

#endif
