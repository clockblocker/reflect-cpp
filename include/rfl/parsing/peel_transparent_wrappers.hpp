#ifndef RFL_PARSING_PEELTRANSPARENTWRAPPERS_HPP_
#define RFL_PARSING_PEELTRANSPARENTWRAPPERS_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Ref.hpp"
#include "../Result.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/is_attribute.hpp"
#include "../internal/is_default_val_v.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_skip.hpp"
#include "FieldErrors.hpp"
#include "NamedTupleParser.hpp"
#include "Parser_base.hpp"
#include "is_required.hpp"
#include "schema/Type.hpp"
#include "wrap_error.hpp"

namespace rfl {
template <internal::StringLiteral _description, class T>
struct Description;
template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;
}  // namespace rfl

namespace rfl::parsing {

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
// not peel raw-pointer, reference, or const inner types, nor
// Description<DefaultVal<T>>, Description<Skip<T>>, Description<Attribute<T>>,
// or Rename<Skip<T>>, where peeling would alter trait or constness behavior
// relative to NamedTupleParser).
template <class Outer, class Inner>
inline constexpr bool can_peel_step_v =
    !std::is_reference_v<Inner> && !std::is_const_v<Inner> &&
    !std::is_pointer_v<std::remove_cvref_t<Inner>> &&
    (internal::is_skip_v<Outer> ==
     internal::is_skip_v<std::remove_cvref_t<Inner>>) &&
    (internal::is_extra_fields_v<Outer> ==
     internal::is_extra_fields_v<std::remove_cvref_t<Inner>>) &&
    (internal::is_default_val_v<Outer> ==
     internal::is_default_val_v<std::remove_cvref_t<Inner>>) &&
    (internal::is_attribute_v<Outer> ==
     internal::is_attribute_v<std::remove_cvref_t<Inner>>);

template <class T>
struct transparent_wrapper_step {
  static constexpr bool is_peelable = false;
  using next_type = T;
  static constexpr bool has_schema_meta = false;
};

template <internal::StringLiteral _desc, class Inner>
struct transparent_wrapper_step<Description<_desc, Inner>> {
  using Outer = Description<_desc, Inner>;
  static constexpr bool is_peelable = can_peel_step_v<Outer, Inner>;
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
  static constexpr bool is_peelable = can_peel_step_v<Outer, Inner>;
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
  static constexpr bool is_peelable = can_peel_step_v<Outer, Inner>;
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

// On read_with_default(), never peel a const-qualified outer wrapper so
// move_assign_field destroys/reconstructs the entire const wrapper member
// identically to NamedTupleParser instead of mutating an inner subobject.
template <class FieldT>
using read_default_field_t =
    std::conditional_t<std::is_const_v<FieldT>, FieldT, peeled_type_t<FieldT>>;

template <class FieldT>
  requires(peel_field_traits<FieldT>::schema_meta_count == 0)
consteval void append_schema_wrapper_metas(SchemaWrapperMeta*,
                                           std::size_t&) noexcept {}

template <class FieldT>
  requires(peel_field_traits<FieldT>::schema_meta_count > 0)
consteval void append_schema_wrapper_metas(SchemaWrapperMeta* _out,
                                           std::size_t& _pos) noexcept {
  using Step = transparent_wrapper_step<std::remove_cv_t<FieldT>>;
  if constexpr (Step::is_peelable) {
    if constexpr (Step::has_schema_meta) {
      _out[_pos++] = Step::schema_meta;
    }
    if constexpr (peel_field_traits<
                      typename Step::next_type>::schema_meta_count > 0) {
      append_schema_wrapper_metas<typename Step::next_type>(_out, _pos);
    }
  }
}

template <template <class...> class List, class... Fields>
consteval std::size_t total_schema_wrapper_meta_count(
    List<Fields...>) noexcept {
  return (std::size_t{0} + ... + peel_field_traits<Fields>::schema_meta_count);
}

template <template <class...> class List, class... Fields>
consteval std::array<FieldSchemaMetaRange, sizeof...(Fields)>
make_schema_meta_ranges(List<Fields...>) noexcept {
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

template <std::size_t _total, template <class...> class List, class... Fields>
consteval std::array<SchemaWrapperMeta, _total> make_schema_metas(
    List<Fields...>) noexcept {
  std::array<SchemaWrapperMeta, _total> metas{};
  std::size_t pos = 0;
  (append_schema_wrapper_metas<Fields>(metas.data(), pos), ...);
  return metas;
}

template <class FieldT>
RFL_ALWAYS_INLINE read_default_field_t<FieldT>* peel_mut_ptr(
    FieldT& _ref) noexcept {
  if constexpr (!std::is_const_v<FieldT> &&
                transparent_wrapper_step<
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

template <class R, class W, class FieldT, class ProcessorsType>
RFL_ALWAYS_INLINE void read_peeled_uninit_field(
    const R& _r, const typename R::InputVarType& _var, std::string_view _name,
    void* _ptr, bool& _is_set, FieldErrors<ProcessorsType>* _err,
    std::size_t _reserve) {
  using PeeledU = std::remove_cvref_t<peeled_type_t<FieldT>>;
  auto res = Parser<R, W, PeeledU, ProcessorsType>::read(_r, _var);
  if (!res) [[unlikely]] {
    record_uninit_field_error<ProcessorsType>(_name, std::move(res).error(),
                                              _err, _reserve);
    return;
  }
  using NonConstField = std::remove_const_t<FieldT>;
  ::new (static_cast<NonConstField*>(_ptr)) NonConstField(
      wrap_peeled_value<typename NonConstField::Type>(std::move(*res)));
  _is_set = true;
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
  auto* const ptr = static_cast<NonConstT*>(_ptr);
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

template <bool _ignore_empty, bool _all_required, bool _defaults,
          class ProcessorsType, class FieldT>
consteval auto make_peeled_missing_fn() noexcept -> void (*)(
    std::string_view, bool, void*, bool*, FieldErrors<ProcessorsType>*,
    bool) noexcept {
  using ValueType = std::remove_reference_t<FieldT>;
  constexpr bool is_default_val_field = internal::is_default_val_v<ValueType>;
  constexpr bool is_required_field =
      !is_default_val_field && !internal::is_extra_fields_v<ValueType> &&
      (_all_required || is_required<ValueType, _ignore_empty>());
  if constexpr (_defaults && !is_required_field) {
    return nullptr;
  } else if constexpr (is_required_field ||
                       (is_default_val_field && !_defaults)) {
    return &handle_missing_required_field_erased<ProcessorsType>;
  } else {
    return &handle_missing_optional_field_erased<ProcessorsType, FieldT>;
  }
}

template <class R, class W, class ProcessorsType, class FieldT>
void build_peeled_schema_field_erased(
    std::map<std::string, schema::Type>* _defs, schema::Type* _out,
    const void* _def_ptr) {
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

template <class R, class W, class ProcessorsType, class FieldT>
consteval auto make_peeled_schema_fn() noexcept -> void (*)(
    std::map<std::string, schema::Type>*, schema::Type*, const void*) {
  using PeeledU = std::remove_cvref_t<peeled_type_t<FieldT>>;
  if constexpr (internal::is_skip_v<PeeledU> ||
                internal::is_extra_fields_v<PeeledU>) {
    return nullptr;
  } else {
    return &build_peeled_schema_field_erased<R, W, ProcessorsType, PeeledU>;
  }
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

}  // namespace rfl::parsing

#endif
