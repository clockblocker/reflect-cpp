#ifndef RFL_PARSING_TABLESTRUCTPARSER_HPP_
#define RFL_PARSING_TABLESTRUCTPARSER_HPP_

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#ifdef REFLECTCPP_USE_CPP26_REFLECTION
#include <meta>
#endif

#include "../Result.hpp"
#include "../internal/DirectFieldNames.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/bind_to_tuple.hpp"
#include "../internal/cold.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/fail_fast_v.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/is_attribute.hpp"
#include "../internal/is_default_val_v.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_field.hpp"
#include "../internal/is_flatten_field.hpp"
#include "../internal/is_skip.hpp"
#include "../internal/no_extra_fields_v.hpp"
#include "../internal/ptr_cast.hpp"
#ifdef REFLECTCPP_USE_CPP26_REFLECTION
#include "../internal/cpp26/get_members.hpp"
#else
#include "../internal/cpp20/num_fields.hpp"
#endif
#include "FieldErrors.hpp"
#include "NamedTupleParser.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "ViewReader.hpp"
#include "ViewReaderWithDefault.hpp"
#include "call_destructors_where_necessary.hpp"
#include "find_field_index.hpp"
#include "schema/Type.hpp"
#include "schemaful/IsSchemafulReader.hpp"
#include "to_single_error_message.hpp"
#include "wrap_error.hpp"

namespace rfl {
struct AddNamespacedTagsToVariants;
struct AddTagsToVariants;
struct AllowRawPtrs;
struct CamelCaseToSnakeCase;
struct DefaultIfMissing;
struct DurationsAsCount;
struct EnumNamesOnly;
struct FailFast;
struct NoExtraFields;
struct NoOptionals;
struct SnakeCaseToCamelCase;
struct SnakeCaseToKebabCase;
struct SnakeCaseToPascalCase;
struct ToAllCaps;
struct UnderlyingEnums;
template <class... FieldTypes>
class NamedTuple;
template <class... Ps>
struct Processors;
template <internal::StringLiteral _description, class T>
struct Description;
template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;
template <internal::StringLiteral _name, class T>
struct Rename;
}  // namespace rfl

namespace rfl::parsing {

// TODO(#7): Strip this temporary #ifdef sweep hook and lock
// kTableStructParserMinFields to the empirically chosen constexpr threshold
// before finalizing the Wave 2 PR branches.
#ifdef RFL_TABLE_PARSER_MIN_FIELDS
inline constexpr std::size_t kTableStructParserMinFields =
    static_cast<std::size_t>(RFL_TABLE_PARSER_MIN_FIELDS);
#else
inline constexpr std::size_t kTableStructParserMinFields = 0;
#endif

template <class T>
inline constexpr bool is_table_supported_processor_v =
    std::is_same_v<T, DefaultIfMissing> || std::is_same_v<T, NoExtraFields> ||
    std::is_same_v<T, NoOptionals> || std::is_same_v<T, FailFast> ||
    std::is_same_v<T, UnderlyingEnums> || std::is_same_v<T, EnumNamesOnly> ||
    std::is_same_v<T, AddTagsToVariants> ||
    std::is_same_v<T, AddNamespacedTagsToVariants> ||
    std::is_same_v<T, DurationsAsCount> || std::is_same_v<T, AllowRawPtrs> ||
    std::is_same_v<T, SnakeCaseToCamelCase> ||
    std::is_same_v<T, SnakeCaseToPascalCase> ||
    std::is_same_v<T, CamelCaseToSnakeCase> ||
    std::is_same_v<T, SnakeCaseToKebabCase> || std::is_same_v<T, ToAllCaps>;

template <class T>
struct is_table_supported_processor_pack
    : std::bool_constant<is_table_supported_processor_v<T>> {};

template <class... Ps>
struct is_table_supported_processor_pack<Processors<Ps...>>
    : std::bool_constant<
          (is_table_supported_processor_pack<Ps>::value && ...)> {};

template <class R>
concept ReaderSupportsUnsizedObjectReader =
    requires { typename R::UnsizedObjectReader; };

/// Requires explicit `use_table_struct_parser_ = true` on
/// `Parser<R, W, NamedTuple<>, ProcessorsType>` (not inherited from
/// `NamedTupleParser`) so custom `NamedTupleParser` subclasses are never
/// silently bypassed.
template <class R, class W, class ProcessorsType>
concept HasNamedTupleFormatPolicy =
    requires {
      {
        Parser<R, W, NamedTuple<>, ProcessorsType>::use_table_struct_parser_
      } -> std::convertible_to<bool>;
      {
        Parser<R, W, NamedTuple<>, ProcessorsType>::ignore_empty_containers_
      } -> std::convertible_to<bool>;
      {
        Parser<R, W, NamedTuple<>, ProcessorsType>::all_required_
      } -> std::convertible_to<bool>;
      {
        Parser<R, W, NamedTuple<>, ProcessorsType>::no_field_names_
      } -> std::convertible_to<bool>;
    } &&
    Parser<R, W, NamedTuple<>, ProcessorsType>::use_table_struct_parser_;

#ifdef REFLECTCPP_USE_CPP26_REFLECTION
template <class T>
consteval bool has_reference_member() {
  using Type = std::remove_cvref_t<T>;
  constexpr auto members =
      std::define_static_array(internal::cpp26::get_members<Type>());
  for (const auto m : members) {
    if (std::meta::is_reference(std::meta::type_of(m))) {
      return true;
    }
  }
  return false;
}
#else
struct NonRefAggProbe {
  NonRefAggProbe(std::size_t);
  template <class U>
  operator U() const;
  // Direct reference binding beats temporary materialization for `const U&`
  // data members, while non-reference `const U` / `U` members deduce a
  // non-const `U` and never match this deleted overload.
  template <class U>
    requires std::is_const_v<U>
  operator U&() const = delete;
};

template <class T, std::size_t... Is>
consteval bool aggregate_constructible_without_const_ref(
    std::index_sequence<Is...>) {
  return requires { T{NonRefAggProbe(Is)...}; };
}

template <class T>
consteval bool has_reference_member() {
  using Type = std::remove_cvref_t<T>;
  constexpr std::size_t n =
      internal::cpp20::CountFieldsHelper<Type>::count_max_args_in_agg_init();
  return !aggregate_constructible_without_const_ref<Type>(
      std::make_index_sequence<n>{});
}
#endif

template <class T>
consteval bool table_fields_are_supported();

template <class FieldT>
consteval bool table_single_field_supported() {
  using U = std::remove_cvref_t<FieldT>;
  // Non-pointer-stripping traits keep raw pointers to wrappers (AllowRawPtrs)
  // on the ordinary pointer path; rfl::Field / rfl::ExtraFields fall back to
  // NamedTupleParser.
  if constexpr (internal::is_field<U>::value ||
                internal::is_extra_fields<U>::value) {
    return false;
  } else if constexpr (internal::is_flatten_field<U>::value) {
    using Sub = std::remove_cvref_t<typename U::Type>;
    if constexpr (!std::is_pointer_v<Sub> && std::is_class_v<Sub> &&
                  std::is_aggregate_v<Sub> && !std::is_union_v<Sub>) {
      return table_fields_are_supported<Sub>();
    } else {
      return false;
    }
  } else {
    return true;
  }
}

struct TableFieldsSupportedVisitor {
  template <class... Fields>
  constexpr auto operator()(Fields&...) const noexcept
      -> std::bool_constant<
          (true && ... && table_single_field_supported<Fields>())> {
    return {};
  }
};

template <class T>
consteval bool table_fields_are_supported() {
  if constexpr (has_reference_member<T>()) {
    return false;
  } else {
    return decltype(internal::apply_to_fields(
        std::declval<T&>(), TableFieldsSupportedVisitor{}))::value;
  }
}

template <class... Fields>
struct TableFieldTypeList {};

template <class... As, class... Bs>
consteval TableFieldTypeList<As..., Bs...> operator+(
    TableFieldTypeList<As...>, TableFieldTypeList<Bs...>) noexcept {
  return {};
}

template <class T>
struct flattened_field_type_list;

template <class FieldT>
struct single_field_type_list {
  using type = TableFieldTypeList<FieldT>;
};
template <class Sub>
struct single_field_type_list<Flatten<Sub>> {
  using type =
      typename flattened_field_type_list<typename Flatten<Sub>::Type>::type;
};
template <class Sub>
struct single_field_type_list<const Flatten<Sub>> {
  using type = typename flattened_field_type_list<
      const typename Flatten<Sub>::Type>::type;
};

struct FlattenedFieldTypeListVisitor {
  template <class... Fields>
  constexpr auto operator()(Fields&...) const noexcept
      -> decltype((TableFieldTypeList<>{} + ... +
                   typename single_field_type_list<Fields>::type{})) {
    return {};
  }
};

template <class T>
struct flattened_field_type_list {
  using type = decltype(internal::apply_to_fields(
      std::declval<T&>(), FlattenedFieldTypeListVisitor{}));
};

template <class T>
using flattened_field_type_list_t = typename flattened_field_type_list<T>::type;

enum class SchemaWrapperKind : std::uint8_t {
  description,
  deprecated,
};

struct SchemaWrapperMeta {
  SchemaWrapperKind kind;
  std::string_view description;
  std::string_view deprecation_message;
};

struct FieldSchemaMetaRange {
  std::size_t offset;
  std::size_t count;
};

template <internal::StringLiteral _lit>
struct static_string_literal_view {
  static constexpr internal::StringLiteral value = _lit;
  static constexpr std::string_view view = value.string_view();
};

// Only peel a wrapper step when it preserves all field-level traits inspected
// by write, read_with_default, handle_missing, and to_schema (for example, do
// not peel Description<DefaultVal<T>>, Description<Skip<T>>,
// Description<Attribute<T>>, or Rename<Skip<T>>, where peeling would alter
// trait behavior relative to NamedTupleParser).
template <class Outer, class Inner>
inline constexpr bool can_peel_step_v =
    (internal::is_skip_v<Outer> == internal::is_skip_v<Inner>) &&
    (internal::is_extra_fields_v<Outer> ==
     internal::is_extra_fields_v<Inner>) &&
    (internal::is_default_val_v<Outer> == internal::is_default_val_v<Inner>) &&
    (internal::is_attribute_v<Outer> == internal::is_attribute_v<Inner>);

template <class T>
struct transparent_wrapper_step {
  static constexpr bool is_peelable = false;
  using next_type = T;
  static constexpr bool has_schema_meta = false;
};

template <internal::StringLiteral _desc, class Inner>
struct transparent_wrapper_step<Description<_desc, Inner>> {
  using Outer = Description<_desc, Inner>;
  using CleanInner = std::remove_cvref_t<Inner>;
  static constexpr bool is_peelable = can_peel_step_v<Outer, CleanInner>;
  using next_type = std::conditional_t<is_peelable, Inner, Outer>;
  static constexpr bool has_schema_meta = is_peelable;
  static constexpr SchemaWrapperMeta schema_meta{
      SchemaWrapperKind::description,
      static_string_literal_view<_desc>::view, std::string_view{}};
};

template <internal::StringLiteral _msg, internal::StringLiteral _desc,
          class Inner>
struct transparent_wrapper_step<Deprecated<_msg, _desc, Inner>> {
  using Outer = Deprecated<_msg, _desc, Inner>;
  using CleanInner = std::remove_cvref_t<Inner>;
  static constexpr bool is_peelable = can_peel_step_v<Outer, CleanInner>;
  using next_type = std::conditional_t<is_peelable, Inner, Outer>;
  static constexpr bool has_schema_meta = is_peelable;
  static constexpr SchemaWrapperMeta schema_meta{
      SchemaWrapperKind::deprecated,
      static_string_literal_view<_desc>::view,
      static_string_literal_view<_msg>::view};
};

template <internal::StringLiteral _name, class Inner>
struct transparent_wrapper_step<Rename<_name, Inner>> {
  using Outer = Rename<_name, Inner>;
  using CleanInner = std::remove_cvref_t<Inner>;
  static constexpr bool is_peelable = can_peel_step_v<Outer, CleanInner>;
  using next_type = std::conditional_t<is_peelable, Inner, Outer>;
  static constexpr bool has_schema_meta = false;
};

template <class FieldT, bool _step = transparent_wrapper_step<
                            std::remove_cv_t<FieldT>>::is_peelable>
struct peel_field_traits {
  using type = FieldT;
  static constexpr bool is_peeled = false;
  static constexpr std::size_t schema_meta_count = 0;
};

template <class FieldT>
struct peel_field_traits<FieldT, true> {
 private:
  using Step = transparent_wrapper_step<std::remove_cv_t<FieldT>>;
  using NextRaw = typename Step::next_type;
  using NextQualified =
      std::conditional_t<std::is_const_v<FieldT>, std::add_const_t<NextRaw>,
                         NextRaw>;
  using Next = peel_field_traits<NextQualified>;

 public:
  using type = typename Next::type;
  static constexpr bool is_peeled = true;
  static constexpr std::size_t schema_meta_count =
      (Step::has_schema_meta ? std::size_t{1} : std::size_t{0}) +
      Next::schema_meta_count;
};

template <class FieldT>
using peeled_type_t = typename peel_field_traits<FieldT>::type;

template <class FieldT>
inline constexpr bool is_peeled_field_v = peel_field_traits<FieldT>::is_peeled;

template <class FieldT>
consteval void append_schema_wrapper_metas(SchemaWrapperMeta* _out,
                                           std::size_t& _pos) noexcept {
  using Step = transparent_wrapper_step<std::remove_cv_t<FieldT>>;
  if constexpr (Step::is_peelable) {
    if constexpr (Step::has_schema_meta) {
      _out[_pos++] = Step::schema_meta;
    }
    append_schema_wrapper_metas<typename Step::next_type>(_out, _pos);
  }
}

template <class FieldT>
RFL_ALWAYS_INLINE peeled_type_t<FieldT>* peel_mut_ptr(
    FieldT& _ref) noexcept {
  if constexpr (transparent_wrapper_step<
                    std::remove_cv_t<FieldT>>::is_peelable) {
    return peel_mut_ptr(_ref.value());
  } else {
    return std::addressof(_ref);
  }
}

template <class FieldT>
RFL_ALWAYS_INLINE const std::remove_cv_t<peeled_type_t<FieldT>>*
peel_const_ptr(const FieldT& _ref) noexcept {
  if constexpr (transparent_wrapper_step<
                    std::remove_cv_t<FieldT>>::is_peelable) {
    return peel_const_ptr(_ref.value());
  } else {
    return std::addressof(_ref);
  }
}

template <class FieldT, class U>
RFL_ALWAYS_INLINE std::remove_const_t<FieldT> wrap_peeled_value(U&& _val) {
  using NonConstField = std::remove_const_t<FieldT>;
  if constexpr (transparent_wrapper_step<NonConstField>::is_peelable) {
    return NonConstField(
        wrap_peeled_value<typename NonConstField::Type>(
            std::forward<U>(_val)));
  } else {
    return std::forward<U>(_val);
  }
}

template <class T>
inline void collect_flattened_ptrs_impl(T& _t, void** _out,
                                        std::size_t& _pos) noexcept;

struct CollectFlattenedPtrsVisitor {
  void** out;
  std::size_t& pos;

  template <class FieldT>
  void push(FieldT& _ref) const noexcept {
    using U = std::remove_cvref_t<FieldT>;
    if constexpr (internal::is_flatten_field<U>::value) {
      collect_flattened_ptrs_impl(_ref.value_, out, pos);
    } else {
      out[pos++] =
          const_cast<void*>(static_cast<const void*>(std::addressof(_ref)));
    }
  }

  template <class... Fields>
  void operator()(Fields&... _refs) const noexcept {
    (push(_refs), ...);
  }
};

template <class T>
inline void collect_flattened_ptrs_impl(T& _t, void** _out,
                                        std::size_t& _pos) noexcept {
  internal::apply_to_fields(_t, CollectFlattenedPtrsVisitor{_out, _pos});
}

template <class T>
inline void collect_flattened_ptrs(T& _t, void** _out) noexcept {
  std::size_t pos = 0;
  collect_flattened_ptrs_impl(_t, _out, pos);
}

template <class T>
inline void collect_flattened_peeled_mut_ptrs_impl(T& _t, void** _out,
                                                   std::size_t& _pos) noexcept;

struct CollectFlattenedPeeledMutPtrsVisitor {
  void** out;
  std::size_t& pos;

  template <class FieldT>
  void push(FieldT& _ref) const noexcept {
    using U = std::remove_cvref_t<FieldT>;
    if constexpr (internal::is_flatten_field<U>::value) {
      collect_flattened_peeled_mut_ptrs_impl(_ref.value_, out, pos);
    } else {
      out[pos++] =
          const_cast<void*>(static_cast<const void*>(peel_mut_ptr(_ref)));
    }
  }

  template <class... Fields>
  void operator()(Fields&... _refs) const noexcept {
    (push(_refs), ...);
  }
};

template <class T>
inline void collect_flattened_peeled_mut_ptrs_impl(
    T& _t, void** _out, std::size_t& _pos) noexcept {
  internal::apply_to_fields(_t,
                            CollectFlattenedPeeledMutPtrsVisitor{_out, _pos});
}

template <class T>
inline void collect_flattened_peeled_mut_ptrs(T& _t, void** _out) noexcept {
  std::size_t pos = 0;
  collect_flattened_peeled_mut_ptrs_impl(_t, _out, pos);
}

template <class T>
inline void collect_flattened_peeled_const_ptrs_impl(
    const T& _t, const void** _out, std::size_t& _pos) noexcept;

struct CollectFlattenedPeeledConstPtrsVisitor {
  const void** out;
  std::size_t& pos;

  template <class FieldT>
  void push(const FieldT& _ref) const noexcept {
    using U = std::remove_cvref_t<FieldT>;
    if constexpr (internal::is_flatten_field<U>::value) {
      collect_flattened_peeled_const_ptrs_impl(_ref.value_, out, pos);
    } else {
      out[pos++] = static_cast<const void*>(peel_const_ptr(_ref));
    }
  }

  template <class... Fields>
  void operator()(const Fields&... _refs) const noexcept {
    (push(_refs), ...);
  }
};

template <class T>
inline void collect_flattened_peeled_const_ptrs_impl(
    const T& _t, const void** _out, std::size_t& _pos) noexcept {
  internal::apply_to_fields(_t,
                            CollectFlattenedPeeledConstPtrsVisitor{_out, _pos});
}

template <class T>
inline void collect_flattened_peeled_const_ptrs(const T& _t,
                                                const void** _out) noexcept {
  std::size_t pos = 0;
  collect_flattened_peeled_const_ptrs_impl(_t, _out, pos);
}

template <class ProcessorsType>
RFL_COLD void record_uninit_field_error(const std::string_view _name,
                                        Error&& _error,
                                        FieldErrors<ProcessorsType>* _errors,
                                        const std::size_t _reserve) {
  _errors->reserve(_reserve);
  _errors->emplace_back(wrap_field_error(_name, std::move(_error)));
}

template <class ProcessorsType>
RFL_COLD void record_missing_required_field_error(
    const std::string_view _name,
    FieldErrors<ProcessorsType>* _errors) noexcept {
  _errors->emplace_back(make_nested_error(
      std::string(_name), "Field named '" + std::string(_name) + "' not found."));
}

template <class ProcessorsType>
RFL_COLD void record_missing_default_ctor_error(
    const std::string_view _name, const char* _what,
    FieldErrors<ProcessorsType>* _errors) noexcept {
  _errors->emplace_back(make_nested_error(
      std::string(_name),
      "Field named '" + std::string(_name) +
          "' not found, and its default value could not be constructed: " +
          _what));
}

/// Type-erased per-field thunks parameterized ONLY by individual field type.
template <class R, class W, class FieldT, class ProcessorsType>
void read_uninit_field_erased(const R& _r, const typename R::InputVarType& _var,
                              std::string_view _name, void* _ptr, bool& _is_set,
                              FieldErrors<ProcessorsType>* _err,
                              std::size_t _reserve) {
  if constexpr (is_peeled_field_v<FieldT>) {
    using PeeledU = std::remove_cvref_t<peeled_type_t<FieldT>>;
    auto res = Parser<R, W, PeeledU, ProcessorsType>::read(_r, _var);
    if (!res) [[unlikely]] {
      record_uninit_field_error<ProcessorsType>(_name, std::move(res).error(),
                                                _err, _reserve);
      return;
    }
    using NonConstField = std::remove_const_t<FieldT>;
    ::new (const_cast<NonConstField*>(static_cast<FieldT*>(_ptr)))
        NonConstField(wrap_peeled_value<typename NonConstField::Type>(
            std::move(*res)));
    _is_set = true;
  } else {
    auto* p = static_cast<FieldT*>(_ptr);
    assign_uninitialized_view_field<R, W, FieldT*, ProcessorsType>(
        _r, _var, _name, p, _is_set, _err, _reserve);
  }
}

template <class R, class W, class FieldT, class ProcessorsType>
void read_default_field_erased(const R& _r,
                               const typename R::InputVarType& _var,
                               std::string_view _name, void* _ptr,
                               FieldErrors<ProcessorsType>* _err) {
  auto* p = static_cast<FieldT*>(_ptr);
  assign_default_view_field<R, W, FieldT*, ProcessorsType>(_r, _var, _name, p,
                                                           _err);
}

template <class ProcessorsType>
void handle_missing_required_field_erased(
    const std::string_view _name, const bool _found, void*, bool*,
    FieldErrors<ProcessorsType>* _err, const bool) noexcept {
  if (!_found && !should_stop_on_field_error<ProcessorsType>(*_err)) {
    record_missing_required_field_error<ProcessorsType>(_name, _err);
  }
}

template <class ProcessorsType, class FieldT>
void handle_missing_optional_field_erased(
    const std::string_view _name, const bool _found, void* _ptr, bool* _set,
    FieldErrors<ProcessorsType>* _err, const bool) noexcept {
  if (_found || should_stop_on_field_error<ProcessorsType>(*_err)) {
    return;
  }
  using NonConstT = std::remove_const_t<FieldT>;
  auto* const ptr = const_cast<NonConstT*>(static_cast<FieldT*>(_ptr));
  if constexpr (std::is_nothrow_default_constructible_v<NonConstT>) {
    ::new (ptr) NonConstT();
  } else {
    try {
      ::new (ptr) NonConstT();
    } catch (std::exception& e) {
      record_missing_default_ctor_error<ProcessorsType>(_name, e.what(), _err);
      return;
    }
  }
  *_set = true;
}

template <class FieldT>
void destroy_field_erased(void* _ptr) noexcept {
  destroy_field_if_set(true, std::launder(static_cast<FieldT*>(_ptr)));
}

template <class R, class W, bool _ignore_empty, bool _all_req,
          class ProcessorsType, class FieldT>
void write_field_erased(const W& _w, std::string_view _name, const void* _ptr,
                        typename W::OutputObjectType* _out) {
  write_named_tuple_field<R, W, _ignore_empty, _all_req, false, ProcessorsType>(
      _w, _name, static_cast<const std::remove_cvref_t<FieldT>*>(_ptr), _out);
}

template <class R, class W, class ProcessorsType, class FieldT>
void build_schema_field_erased(std::map<std::string, schema::Type>* _defs,
                               schema::Type* _out, const void* _def_ptr) {
  using U = std::remove_cvref_t<FieldT>;
  auto s = Parser<R, W, U, ProcessorsType>::to_schema(_defs);
  if constexpr (internal::CanEmitDefault<U>) {
    if (_def_ptr != nullptr) {
      set_schema_default_value(
          to_default_generic<ProcessorsType>(
              internal::get_default_val(*static_cast<const U*>(_def_ptr))
                  .get()),
          &s);
    }
  }
  *_out = std::move(s);
}

inline schema::Type wrap_schema_type(schema::Type _inner,
                                     const SchemaWrapperMeta* _metas,
                                     const std::size_t _count) {
  for (std::size_t k = _count; k > 0; --k) {
    const auto& m = _metas[k - 1];
    if (m.kind == SchemaWrapperKind::description) {
      _inner = schema::Type{schema::Type::Description{
          .description_ = std::string(m.description),
          .type_ = Ref<schema::Type>::make(std::move(_inner))}};
    } else {
      _inner = schema::Type{schema::Type::Deprecated{
          .deprecation_message_ = std::string(m.deprecation_message),
          .description_ = std::string(m.description),
          .type_ = Ref<schema::Type>::make(std::move(_inner))}};
    }
  }
  return _inner;
}

using TableDestroyFn = void (*)(void*) noexcept;
struct TableEmptyStorage {};

inline constexpr std::uint64_t make_all_bits_mask(std::size_t _size) noexcept {
  return (_size >= 64) ? ~std::uint64_t{0} : ((std::uint64_t{1} << _size) - 1);
}

/// RAII scope guard destroying every placement-constructed field in `buf`.
template <bool _use_bitmask>
struct UninitFieldsGuard {
  const TableDestroyFn* destroy_fns;
  std::conditional_t<_use_bitmask, const std::uint64_t*, const bool*> set;
  void* const* field_ptrs;
  std::size_t size;

  ~UninitFieldsGuard() noexcept {
    if constexpr (_use_bitmask) {
      for (std::uint64_t mask = *set; mask != 0; mask &= (mask - 1)) {
        const auto i = static_cast<std::size_t>(std::countr_zero(mask));
        if (destroy_fns[i]) {
          destroy_fns[i](field_ptrs[i]);
        }
      }
    } else {
      for (std::size_t i = 0; i < size; ++i) {
        if (set[i] && destroy_fns[i]) {
          destroy_fns[i](field_ptrs[i]);
        }
      }
    }
  }
};

template <class W, class P>
void write_table_common(
    const W& _w, const std::string_view* _names,
    void (*const* _write_fns)(const W&, std::string_view, const void*,
                              typename W::OutputObjectType*),
    const void* const* _field_ptrs, std::size_t _size, const P& _parent) {
  auto obj = Parent<W>::add_object(_w, _size, _parent);
  for (std::size_t i = 0; i < _size; ++i) {
    _write_fns[i](_w, _names[i], _field_ptrs[i], &obj);
  }
  _w.end_object(&obj);
}

template <class ProcessorsType>
schema::Type to_schema_table_common(
    std::map<std::string, schema::Type>* _defs, const std::string_view* _names,
    void (*const* _schema_fns)(std::map<std::string, schema::Type>*,
                               schema::Type*, const void*),
    const void* const* _def_ptrs, const FieldSchemaMetaRange* _meta_ranges,
    const SchemaWrapperMeta* _metas, std::size_t _size) {
  schema::Type::Object schema;
  for (std::size_t i = 0; i < _size; ++i) {
    if (_schema_fns[i] == nullptr) {
      continue;
    }
    schema::Type field_schema;
    _schema_fns[i](_defs, &field_schema, _def_ptrs ? _def_ptrs[i] : nullptr);
    if (_meta_ranges != nullptr && _meta_ranges[i].count > 0) {
      field_schema = wrap_schema_type(std::move(field_schema),
                                      _metas + _meta_ranges[i].offset,
                                      _meta_ranges[i].count);
    }
    schema.types_[std::string(_names[i])] = std::move(field_schema);
  }
  if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
    schema.additional_properties_ = false;
  }
  return schema::Type{schema};
}

template <class R, class W, class T, class ProcessorsType>
consteval bool can_use_table_struct_parser() {
  using Type = std::remove_cvref_t<T>;
  if constexpr (!HasNamedTupleFormatPolicy<R, W, ProcessorsType> ||
                !std::is_class_v<Type> || !std::is_aggregate_v<Type> ||
                std::is_union_v<Type> ||
                !is_table_supported_processor_pack<ProcessorsType>::value) {
    return false;
  } else if constexpr (Parser<R, W, NamedTuple<>,
                              ProcessorsType>::no_field_names_ ||
                       !table_fields_are_supported<Type>()) {
    return false;
  } else {
    constexpr std::size_t count =
        internal::direct_flattened_field_count_v<Type>;
    return count > 0 && count >= kTableStructParserMinFields;
  }
}

template <class R, class W, class T, class ProcessorsType>
inline constexpr bool can_use_table_struct_parser_v =
    can_use_table_struct_parser<R, W, T, ProcessorsType>();

// Consolidated non-`T`-parameterized descriptor-table view reader.
// `ViewType` is intentionally omitted here and on `SizedTableViewReader` to
// keep the reader independent of `rfl::NamedTuple` and `T`. External readers
// needing field metadata should query `field_names()` / `size()`, or
// specialize `Parser<R, W, NamedTuple<...>>` to opt out of `TableStructParser`.
template <class R, class W, class ProcessorsType, bool _with_default = false,
          bool _use_bitmask = true>
class TableViewReader {
 public:
  using InputVarType = typename R::InputVarType;
  using ReadFn = std::conditional_t<
      _with_default,
      void (*)(const R&, const InputVarType&, std::string_view, void*,
               FieldErrors<ProcessorsType>*),
      void (*)(const R&, const InputVarType&, std::string_view, void*, bool&,
               FieldErrors<ProcessorsType>*, std::size_t)>;
  using FoundPtr = std::conditional_t<_use_bitmask, std::uint64_t*, bool*>;
  using SetPtr = std::conditional_t<
      _with_default, TableEmptyStorage,
      std::conditional_t<_use_bitmask, std::uint64_t*, bool*>>;
  using FoundCountPtr =
      std::conditional_t<_use_bitmask, TableEmptyStorage, std::size_t*>;

  struct Desc {
    const std::string_view* names;
    const FieldNameEntry* lookup;
    const ReadFn* read_fns;
    std::size_t size;
  };

  TableViewReader(const R* _r, const Desc* _desc, void* const* _field_ptrs,
                  FoundPtr _found, SetPtr _set, FoundCountPtr _found_count,
                  FieldErrors<ProcessorsType>* _errors) noexcept
      : r_(_r), desc_(_desc), field_ptrs_(_field_ptrs), found_(_found),
        set_(_set), found_count_(_found_count), errors_(_errors),
        next_idx_(0) {}

  ~TableViewReader() = default;

  std::span<const std::string_view> field_names() const noexcept {
    return {desc_->names, desc_->size};
  }

  RFL_ALWAYS_INLINE void read(const std::string_view& _name,
                              const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
    const int idx = lookup_index(_name);
    const bool assigned =
        idx >= 0 && assign_if_unseen(static_cast<std::size_t>(idx), _var);
    if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
      if (!assigned) {
        std::stringstream stream;
        if constexpr (_with_default) {
          stream << "Value named '" << std::string(_name)
                 << "' not used. Remove the rfl::NoExtraFields processor or "
                    "add rfl::ExtraFields to avoid this error message.";
        } else {
          stream << "Value named '" << _name << "' not used.";
        }
        errors_->emplace_back(
            make_nested_error(std::string(_name), stream.str()));
      }
    }
  }

  void read(int _index, const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
    const bool assigned =
        _index >= 0 && static_cast<std::size_t>(_index) < desc_->size &&
        assign_if_unseen(static_cast<std::size_t>(_index), _var);
    if constexpr (internal::no_extra_fields_v<ProcessorsType>) {
      if (!assigned) {
        std::stringstream stream;
        stream << "Value named '" << _index << "' not used.";
        errors_->emplace_back(
            make_nested_error(static_cast<std::size_t>(_index), stream.str()));
      }
    }
  }

  template <int i>
  void read(std::integral_constant<int, i>, const InputVarType& _var) const {
    read(i, _var);
  }

 private:
  RFL_ALWAYS_INLINE int lookup_index(std::string_view _name) const noexcept {
    if (next_idx_ < desc_->size && desc_->names[next_idx_] == _name)
        [[likely]] {
      return static_cast<int>(next_idx_++);
    }
    const int found_idx = find_in_table(desc_->lookup, desc_->size, _name);
    if (found_idx >= 0) next_idx_ = static_cast<std::size_t>(found_idx) + 1;
    return found_idx;
  }

  RFL_ALWAYS_INLINE bool assign_if_unseen(std::size_t _u,
                                          const InputVarType& _var) const {
    if constexpr (_use_bitmask) {
      const std::uint64_t bit = std::uint64_t{1} << _u;
      if ((*found_ & bit) != 0) return false;
      *found_ |= bit;
    } else {
      if (found_[_u]) return false;
      found_[_u] = true;
      ++(*found_count_);
    }
    void* const field_ptr = field_ptrs_[_u];
    if constexpr (_with_default) {
      desc_->read_fns[_u](*r_, _var, desc_->names[_u], field_ptr, errors_);
    } else if constexpr (_use_bitmask) {
      bool is_set = false;
      desc_->read_fns[_u](*r_, _var, desc_->names[_u], field_ptr, is_set,
                          errors_, desc_->size);
      if (is_set) [[likely]] *set_ |= (std::uint64_t{1} << _u);
    } else {
      desc_->read_fns[_u](*r_, _var, desc_->names[_u], field_ptr, set_[_u],
                          errors_, desc_->size);
    }
    return true;
  }

 protected:
  const R* r_;
  const Desc* desc_;
  void* const* field_ptrs_;
  FoundPtr found_;
  [[no_unique_address]] SetPtr set_;
  [[no_unique_address]] FoundCountPtr found_count_;
  FieldErrors<ProcessorsType>* errors_;
  mutable std::size_t next_idx_;
};

/// Thin static-size adapter for readers requiring compile-time `size()`.
/// `ViewType` is intentionally omitted; use `field_names()` / `size()` instead.
template <class R, class W, class ProcessorsType, std::size_t _size,
          bool _with_default = false, bool _use_bitmask = true>
class SizedTableViewReader
    : public TableViewReader<R, W, ProcessorsType, _with_default,
                             _use_bitmask> {
 public:
  using TableViewReader<R, W, ProcessorsType, _with_default,
                        _use_bitmask>::TableViewReader;
  static constexpr std::size_t size() noexcept { return _size; }
};

template <class R, class W, class ProcessorsType, bool _with_default,
          bool _use_bitmask, class ReaderObj>
std::optional<Error> read_table_common(
    const R& _r, const typename R::InputVarType& _var,
    const typename TableViewReader<R, W, ProcessorsType, _with_default,
                                   _use_bitmask>::Desc& _desc,
    void (*const* _missing_fns)(std::string_view, bool, void*, bool*,
                                FieldErrors<ProcessorsType>*, bool) noexcept,
    void* const* _field_ptrs,
    typename TableViewReader<R, W, ProcessorsType, _with_default,
                             _use_bitmask>::FoundPtr _found,
    typename TableViewReader<R, W, ProcessorsType, _with_default,
                             _use_bitmask>::SetPtr _set) {
  FieldErrors<ProcessorsType> errors;
  auto obj = _r.to_object(_var);
  if (!obj) [[unlikely]] return obj.error();

  std::conditional_t<_use_bitmask, TableEmptyStorage, std::size_t>
      found_count{};
  const auto reader = [&] {
    if constexpr (_use_bitmask) {
      return ReaderObj(&_r, &_desc, _field_ptrs, _found, _set,
                       TableEmptyStorage{}, &errors);
    } else {
      return ReaderObj(&_r, &_desc, _field_ptrs, _found, _set, &found_count,
                       &errors);
    }
  }();
  if (auto err = _r.read_object(reader, *obj)) [[unlikely]] return err;

  if (_missing_fns != nullptr &&
      !should_stop_on_field_error<ProcessorsType>(errors)) {
    const auto handle_one = [&](std::size_t i) {
      if (_missing_fns[i] == nullptr) return;
      void* const fptr = _field_ptrs[i];
      if constexpr (_with_default) {
        _missing_fns[i](_desc.names[i], false, fptr, nullptr, &errors, false);
      } else if constexpr (_use_bitmask) {
        bool is_set = false;
        _missing_fns[i](_desc.names[i], false, fptr, &is_set, &errors, false);
        if (is_set) *_set |= (std::uint64_t{1} << i);
      } else {
        _missing_fns[i](_desc.names[i], false, fptr, &_set[i], &errors, false);
      }
    };
    if constexpr (_use_bitmask) {
      for (std::uint64_t missing = make_all_bits_mask(_desc.size) & ~(*_found);
           missing != 0 && !should_stop_on_field_error<ProcessorsType>(errors);
           missing &= (missing - 1)) {
        handle_one(static_cast<std::size_t>(std::countr_zero(missing)));
      }
    } else if (found_count < _desc.size) {
      for (std::size_t i = 0;
           i < _desc.size &&
           !should_stop_on_field_error<ProcessorsType>(errors);
           ++i) {
        if (!_found[i]) handle_one(i);
      }
    }
  }

  if constexpr (internal::fail_fast_v<ProcessorsType>) {
    return std::move(errors).error();
  } else {
    return errors.size() != 0
               ? std::optional<Error>(to_single_error(std::move(errors)))
               : std::nullopt;
  }
}

/// Type-erased descriptor-table aggregate parser bypassing `rfl::NamedTuple`,
/// `rfl::Tuple`, and per-struct `ViewReader` / `NamedTupleParser` templates.
template <class R, class W, class T, class ProcessorsType>
struct TableStructParser {
  using InputVarType = typename R::InputVarType;
  using Names = internal::DirectFieldNames<
      T, internal::direct_case_pipeline_t<ProcessorsType>>;
  using FieldList = flattened_field_type_list_t<T>;

  static constexpr std::size_t size_ = Names::size_;
  static constexpr bool use_bitmask_ = (size_ <= 64);
  using FormatNTParser = Parser<R, W, NamedTuple<>, ProcessorsType>;
  static constexpr bool ignore_empty_ = FormatNTParser::ignore_empty_containers_;
  static constexpr bool all_required_ = FormatNTParser::all_required_;

  template <bool _with_default>
  using ViewReaderFor =
      TableViewReader<R, W, ProcessorsType, _with_default, use_bitmask_>;
  template <bool _with_default>
  using ReaderFor = std::conditional_t<
      ReaderSupportsUnsizedObjectReader<R>, ViewReaderFor<_with_default>,
      SizedTableViewReader<R, W, ProcessorsType, size_, _with_default,
                           use_bitmask_>>;

  using MissingFn = void (*)(std::string_view, bool, void*, bool*,
                             FieldErrors<ProcessorsType>*, bool) noexcept;
  using WriteFn = void (*)(const W&, std::string_view, const void*,
                           typename W::OutputObjectType*);
  using SchemaFn = void (*)(std::map<std::string, schema::Type>*,
                            schema::Type*, const void*);
  using DestroyFn = TableDestroyFn;
  using FlagsT =
      std::conditional_t<use_bitmask_, std::uint64_t, std::array<bool, size_>>;

 private:
  static constexpr void check_schemaful_processors() noexcept {
    static_assert(!internal::no_extra_fields_v<ProcessorsType> ||
                      !schemaful::IsSchemafulReader<R>,
                  "Passing rfl::NoExtraFields to a schemaful format does not "
                  "make sense, because schemaful formats cannot have extra "
                  "fields.");
  }

  template <class... Fields>
  static consteval std::array<typename ViewReaderFor<false>::ReadFn,
                              sizeof...(Fields)>
  make_read_uninit_table(TableFieldTypeList<Fields...>) noexcept {
    return {&read_uninit_field_erased<R, W, Fields, ProcessorsType>...};
  }

  template <class... Fields>
  static consteval std::array<typename ViewReaderFor<true>::ReadFn,
                              sizeof...(Fields)>
  make_read_default_table(TableFieldTypeList<Fields...>) noexcept {
    return {&read_default_field_erased<R, W, peeled_type_t<Fields>,
                                       ProcessorsType>...};
  }

  template <bool _defaults, class FieldT>
  static consteval MissingFn make_single_missing_fn() noexcept {
    using ValueType = std::remove_reference_t<FieldT>;
    constexpr bool is_default_val_field = internal::is_default_val_v<ValueType>;
    constexpr bool is_required_field =
        !is_default_val_field && !internal::is_extra_fields_v<ValueType> &&
        (all_required_ || is_required<ValueType, ignore_empty_>());
    if constexpr (_defaults && !is_required_field) {
      return nullptr;
    } else if constexpr (is_required_field ||
                         (is_default_val_field && !_defaults)) {
      return &handle_missing_required_field_erased<ProcessorsType>;
    } else {
      return &handle_missing_optional_field_erased<ProcessorsType, FieldT>;
    }
  }

  template <bool _defaults, class... Fields>
  static consteval std::array<MissingFn, sizeof...(Fields)> make_missing_table(
      TableFieldTypeList<Fields...>) noexcept {
    return {make_single_missing_fn<_defaults, Fields>()...};
  }

  template <class... Fields>
  static consteval std::array<DestroyFn, sizeof...(Fields)> make_destroy_table(
      TableFieldTypeList<Fields...>) noexcept {
    return {(std::is_trivially_destructible_v<std::remove_all_extents_t<Fields>>
                 ? static_cast<DestroyFn>(nullptr)
                 : &destroy_field_erased<Fields>)...};
  }

  template <class... Fields>
  static consteval std::array<WriteFn, sizeof...(Fields)> make_write_table(
      TableFieldTypeList<Fields...>) noexcept {
    return {&write_field_erased<R, W, ignore_empty_, all_required_,
                                ProcessorsType,
                                std::remove_cvref_t<peeled_type_t<Fields>>>...};
  }

  template <class FieldT>
  static consteval SchemaFn make_single_schema_fn() noexcept {
    using PeeledU = std::remove_cvref_t<peeled_type_t<FieldT>>;
    if constexpr (internal::is_skip_v<PeeledU> ||
                  internal::is_extra_fields_v<PeeledU>) {
      return nullptr;
    } else {
      return &build_schema_field_erased<R, W, ProcessorsType, PeeledU>;
    }
  }

  template <class... Fields>
  static consteval std::array<SchemaFn, sizeof...(Fields)> make_schema_table(
      TableFieldTypeList<Fields...>) noexcept {
    return {make_single_schema_fn<Fields>()...};
  }

  template <class... Fields>
  static consteval std::size_t total_schema_wrapper_meta_count(
      TableFieldTypeList<Fields...>) noexcept {
    return (std::size_t{0} + ... +
            peel_field_traits<Fields>::schema_meta_count);
  }

  template <class... Fields>
  static consteval std::array<FieldSchemaMetaRange, sizeof...(Fields)>
  make_schema_meta_ranges(TableFieldTypeList<Fields...>) noexcept {
    constexpr std::array<std::size_t, sizeof...(Fields)> counts = {
        peel_field_traits<Fields>::schema_meta_count...};
    std::array<FieldSchemaMetaRange, sizeof...(Fields)> ranges{};
    std::size_t offset = 0;
    for (std::size_t i = 0; i < sizeof...(Fields); ++i) {
      ranges[i] = FieldSchemaMetaRange{offset, counts[i]};
      offset += counts[i];
    }
    return ranges;
  }

  template <std::size_t _total, class... Fields>
  static consteval std::array<SchemaWrapperMeta, _total> make_schema_metas(
      TableFieldTypeList<Fields...>) noexcept {
    std::array<SchemaWrapperMeta, _total> metas{};
    std::size_t pos = 0;
    (append_schema_wrapper_metas<Fields>(metas.data(), pos), ...);
    return metas;
  }

  template <class... Fields>
  static consteval bool has_non_trivial_dtor(
      TableFieldTypeList<Fields...>) noexcept {
    return (false || ... ||
            !std::is_trivially_destructible_v<
                std::remove_all_extents_t<Fields>>);
  }

  static auto flags_ptr(FlagsT& _f) noexcept {
    if constexpr (use_bitmask_) return &_f;
    else return _f.data();
  }

 public:
  static Result<T> read(const R& _r, const InputVarType& _var) {
    check_schemaful_processors();
    static constexpr auto read_fns = make_read_uninit_table(FieldList{});
    static constexpr auto missing_fns = make_missing_table<false>(FieldList{});
    static constexpr typename ViewReaderFor<false>::Desc desc{
        Names::names_.data(), Names::lookup_.data(), read_fns.data(), size_};

    alignas(T) unsigned char buf[sizeof(T)];
    auto* ptr = internal::ptr_cast<T*>(&buf);
    std::array<void*, size_> field_ptrs{};
    collect_flattened_ptrs(*ptr, field_ptrs.data());
    FlagsT found{}, set{};

    const auto guard = [&] {
      if constexpr (has_non_trivial_dtor(FieldList{})) {
        static constexpr auto destroy_fns = make_destroy_table(FieldList{});
        return UninitFieldsGuard<use_bitmask_>{
            destroy_fns.data(), flags_ptr(set), field_ptrs.data(), size_};
      } else {
        return TableEmptyStorage{};
      }
    }();
    (void)guard;

    auto err = read_table_common<R, W, ProcessorsType, false, use_bitmask_,
                                 ReaderFor<false>>(
        _r, _var, desc, missing_fns.data(), field_ptrs.data(), flags_ptr(found),
        flags_ptr(set));
    if (err) [[unlikely]] return error(std::move(*err));
    return Result<T>(std::move(*ptr));
  }

  static std::optional<Error> read_with_default(const R& _r,
                                                const InputVarType& _var,
                                                T* _target) noexcept {
    check_schemaful_processors();
    static constexpr auto read_fns = make_read_default_table(FieldList{});
    static constexpr typename ViewReaderFor<true>::Desc desc{
        Names::names_.data(), Names::lookup_.data(), read_fns.data(), size_};

    try {
      std::array<void*, size_> field_ptrs{};
      collect_flattened_peeled_mut_ptrs(*_target, field_ptrs.data());
      FlagsT found{};
      const MissingFn* const missing_ptr = []() -> const MissingFn* {
        if constexpr (internal::has_default_val_v<T> &&
                      !internal::default_if_missing_v<ProcessorsType>) {
          static constexpr auto missing_fns =
              make_missing_table<true>(FieldList{});
          return missing_fns.data();
        } else {
          return nullptr;
        }
      }();
      return read_table_common<R, W, ProcessorsType, true, use_bitmask_,
                               ReaderFor<true>>(
          _r, _var, desc, missing_ptr, field_ptrs.data(), flags_ptr(found),
          TableEmptyStorage{});
    } catch (const std::exception& _e) {
      return Error(_e.what());
    } catch (...) {
      return Error("Unknown exception while reading struct with defaults.");
    }
  }

  template <class P>
  static void write(const W& _w, const T& _var, const P& _parent) {
    static constexpr auto write_fns = make_write_table(FieldList{});
    std::array<const void*, size_> field_ptrs{};
    collect_flattened_peeled_const_ptrs(_var, field_ptrs.data());
    write_table_common(_w, Names::names_.data(), write_fns.data(),
                       field_ptrs.data(), size_, _parent);
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions,
      const T* _defaults = nullptr) {
    static constexpr auto schema_fns = make_schema_table(FieldList{});
    constexpr std::size_t kMetaCount =
        total_schema_wrapper_meta_count(FieldList{});
    const FieldSchemaMetaRange* meta_ranges_ptr = nullptr;
    const SchemaWrapperMeta* metas_ptr = nullptr;
    if constexpr (kMetaCount > 0) {
      static constexpr auto meta_ranges = make_schema_meta_ranges(FieldList{});
      static constexpr auto metas = make_schema_metas<kMetaCount>(FieldList{});
      meta_ranges_ptr = meta_ranges.data();
      metas_ptr = metas.data();
    }
    if (_defaults == nullptr) {
      return to_schema_table_common<ProcessorsType>(
          _definitions, Names::names_.data(), schema_fns.data(), nullptr,
          meta_ranges_ptr, metas_ptr, size_);
    }
    std::array<const void*, size_> def_ptrs{};
    collect_flattened_peeled_const_ptrs(*_defaults, def_ptrs.data());
    return to_schema_table_common<ProcessorsType>(
        _definitions, Names::names_.data(), schema_fns.data(), def_ptrs.data(),
        meta_ranges_ptr, metas_ptr, size_);
  }
};

}  // namespace rfl::parsing

#endif
