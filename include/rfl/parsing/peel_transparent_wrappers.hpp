#ifndef RFL_PARSING_PEELTRANSPARENTWRAPPERS_HPP_
#define RFL_PARSING_PEELTRANSPARENTWRAPPERS_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_attribute.hpp"
#include "../internal/is_default_val_v.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_skip.hpp"

// On MSVC /W4 /WX, __forceinline on non-trivial wrapper thunks triggers C4714
// at instantiation sites; keep RFL_ALWAYS_INLINE on GCC/Clang so wrapper-typed
// symbols are never emitted out of line.
#if defined(_MSC_VER) && !defined(__clang__)
#define RFL_PEEL_ALWAYS_INLINE inline
#else
#define RFL_PEEL_ALWAYS_INLINE RFL_ALWAYS_INLINE
#endif

namespace rfl {
template <internal::StringLiteral _description, class T>
struct Description;
template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;
template <internal::StringLiteral _name, class T>
struct Short;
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

template <internal::StringLiteral _lit>
struct static_string_literal_view {
  static constexpr internal::StringLiteral value = _lit;
  static constexpr std::string_view view = value.string_view();
};

/// Only peel a transparent metadata wrapper step when peeling preserves every
/// field-level trait, constness, pointer/array, DefaultVal, and Reflector
/// contract inspected by ViewReader, ViewReaderWithDefault, and
/// NamedTupleParser.
template <class Outer, class Inner>
inline constexpr bool can_peel_wrapper_step_v =
    !std::is_reference_v<Inner> && !std::is_const_v<Inner> &&
    !std::is_volatile_v<Inner> &&
    !std::is_pointer_v<std::remove_cvref_t<Inner>> &&
    !std::is_array_v<std::remove_cvref_t<Inner>> &&
    !internal::has_read_reflector<Outer> &&
    !internal::has_write_reflector<Outer> &&
    !internal::is_default_val_v<Outer> &&
    !internal::is_default_val_v<std::remove_cvref_t<Inner>> &&
    (internal::is_skip_v<Outer> ==
     internal::is_skip_v<std::remove_cvref_t<Inner>>) &&
    (internal::is_extra_fields_v<Outer> ==
     internal::is_extra_fields_v<std::remove_cvref_t<Inner>>) &&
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
  static constexpr bool is_peelable = can_peel_wrapper_step_v<Outer, Inner>;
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
  static constexpr bool is_peelable = can_peel_wrapper_step_v<Outer, Inner>;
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
  static constexpr bool is_peelable = can_peel_wrapper_step_v<Outer, Inner>;
  using next_type = std::conditional_t<is_peelable, Inner, Outer>;
  static constexpr bool has_schema_meta = false;
};

template <internal::StringLiteral _name, class Inner>
struct transparent_wrapper_step<Short<_name, Inner>> {
  using Outer = Short<_name, Inner>;
  static constexpr bool is_peelable = can_peel_wrapper_step_v<Outer, Inner>;
  using next_type = std::conditional_t<is_peelable, Inner, Outer>;
  static constexpr bool has_schema_meta = false;
};

/// Unconditional peeling (used by write and to_schema paths, which do not
/// consult R::has_custom_constructor).
template <class FieldT, bool _step = transparent_wrapper_step<
                            std::remove_cv_t<FieldT>>::is_peelable>
struct peel_transparent_traits {
  using type = std::remove_cv_t<FieldT>;
  static constexpr bool is_peeled = false;
  static constexpr std::size_t schema_meta_count = 0;
};

template <class FieldT>
struct peel_transparent_traits<FieldT, true> {
 private:
  using Step = transparent_wrapper_step<std::remove_cv_t<FieldT>>;
  using Next = peel_transparent_traits<typename Step::next_type>;

 public:
  using type = typename Next::type;
  static constexpr bool is_peeled = true;
  static constexpr std::size_t schema_meta_count =
      (Step::has_schema_meta ? std::size_t{1} : std::size_t{0}) +
      Next::schema_meta_count;
};

template <class FieldT>
using peeled_type_t = typename peel_transparent_traits<FieldT>::type;

template <class FieldT>
inline constexpr bool is_peeled_field_v =
    peel_transparent_traits<FieldT>::is_peeled;

/// Reader-aware peeling (stops if the reader declares a custom constructor for
/// the wrapper type).
template <class FieldT, class R,
          bool _step =
              transparent_wrapper_step<std::remove_cv_t<FieldT>>::is_peelable &&
              !R::template has_custom_constructor<std::remove_cv_t<FieldT>>>
struct peel_read_traits {
  using type = std::remove_cv_t<FieldT>;
  static constexpr bool is_peeled = false;
};

template <class FieldT, class R>
struct peel_read_traits<FieldT, R, true> {
 private:
  using Step = transparent_wrapper_step<std::remove_cv_t<FieldT>>;
  using Next = peel_read_traits<typename Step::next_type, R>;

 public:
  using type = typename Next::type;
  static constexpr bool is_peeled = true;
};

template <class FieldT, class R>
using peeled_read_type_t = typename peel_read_traits<FieldT, R>::type;

template <class FieldT, class R>
inline constexpr bool is_peeled_read_v = peel_read_traits<FieldT, R>::is_peeled;

/// Re-wraps a parsed core value back through the peeled read wrapper layers.
template <class FieldT, class R>
  requires(is_peeled_read_v<FieldT, R>)
RFL_PEEL_ALWAYS_INLINE FieldT
wrap_peeled_read(peeled_read_type_t<FieldT, R>&& _val) {
  using Next = typename transparent_wrapper_step<
      std::remove_cv_t<FieldT>>::next_type;
  if constexpr (is_peeled_read_v<Next, R>) {
    return FieldT(wrap_peeled_read<Next, R>(std::move(_val)));
  } else {
    return FieldT(std::move(_val));
  }
}

/// Returns a mutable pointer to the peeled core subobject inside an already-
/// constructed non-const wrapper.
template <class R, class FieldT>
RFL_PEEL_ALWAYS_INLINE peeled_read_type_t<FieldT, R>* peel_read_mut_ptr(
    FieldT& _ref) noexcept {
  static_assert(!std::is_const_v<FieldT>,
                "peel_read_mut_ptr must only be called on non-const fields.");
  if constexpr (is_peeled_read_v<FieldT, R>) {
    return peel_read_mut_ptr<R>(_ref.value());
  } else {
    return std::addressof(_ref);
  }
}

/// Returns a const reference to the peeled core subobject for write().
template <class FieldT>
RFL_PEEL_ALWAYS_INLINE const peeled_type_t<FieldT>& peel_const_ref(
    const FieldT& _ref) noexcept {
  if constexpr (is_peeled_field_v<FieldT>) {
    return peel_const_ref(_ref.value());
  } else {
    return _ref;
  }
}

/// Peels a NamedTupleParser write argument (either a pointer view slot or a
/// value slot) while preserving null-pointer safety.
template <class ValueType>
RFL_PEEL_ALWAYS_INLINE decltype(auto) peel_write_value(
    const ValueType& _value) noexcept {
  if constexpr (std::is_pointer_v<ValueType>) {
    using Pointee = std::remove_cv_t<std::remove_pointer_t<ValueType>>;
    if constexpr (is_peeled_field_v<Pointee>) {
      using PeeledPointee = peeled_type_t<Pointee>;
      return _value ? std::addressof(peel_const_ref(*_value))
                    : static_cast<const PeeledPointee*>(nullptr);
    } else {
      return _value;
    }
  } else if constexpr (is_peeled_field_v<ValueType>) {
    return peel_const_ref(_value);
  } else {
    return _value;
  }
}

/// Collects outer-to-inner Description/Deprecated metadata along a peeled
/// field wrapper chain at compile time.
template <class FieldT>
  requires(peel_transparent_traits<FieldT>::schema_meta_count > 0)
constexpr void append_field_schema_metas(SchemaWrapperMeta* _out,
                                         std::size_t& _pos) noexcept {
  using Step = transparent_wrapper_step<std::remove_cv_t<FieldT>>;
  if constexpr (Step::has_schema_meta) {
    _out[_pos++] = Step::schema_meta;
  }
  if constexpr (peel_transparent_traits<
                    typename Step::next_type>::schema_meta_count > 0) {
    append_field_schema_metas<typename Step::next_type>(_out, _pos);
  }
}

template <class FieldT>
  requires(peel_transparent_traits<FieldT>::schema_meta_count > 0)
constexpr auto make_field_schema_metas() noexcept {
  constexpr std::size_t kCount =
      peel_transparent_traits<FieldT>::schema_meta_count;
  std::array<SchemaWrapperMeta, kCount> metas{};
  std::size_t pos = 0;
  append_field_schema_metas<FieldT>(metas.data(), pos);
  return metas;
}

}  // namespace rfl::parsing

#endif
