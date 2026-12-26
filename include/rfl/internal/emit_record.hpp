#ifndef RFL_INTERNAL_EMIT_RECORD_HPP_
#define RFL_INTERNAL_EMIT_RECORD_HPP_

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Generic.hpp"
#include "../NamedTuple.hpp"
#include "../wire.hpp"
#include "always_inline.hpp"
#include "has_reflection_method_v.hpp"
#include "has_reflection_type_v.hpp"
#include "has_reflector.hpp"
#include "is_attribute.hpp"
#include "is_basic_type.hpp"
#include "is_extra_fields.hpp"
#include "nth_element_t.hpp"
#include "unwrap_field.hpp"

namespace rfl::internal {

namespace emit_detail {

template <class U>
inline constexpr bool is_range_container_v = requires(const U& c) {
  c.begin();
  c.end();
} && !std::is_same_v<U, std::string> && !std::is_same_v<U, std::string_view>;

}  // namespace emit_detail

/// Single leaf emptiness predicate shared across ordinary writes and
/// codec-free schema default materialization (SIMP-67).
template <class U>
inline bool is_leaf_empty(const U& value) {
  using Raw = std::remove_cvref_t<U>;
  if constexpr (UnwrapField<Raw>::presence == PresenceMode::omittable) {
    return !value.has_value();
  } else if constexpr (UnwrapField<Raw>::presence == PresenceMode::present) {
    return false;
  } else if constexpr (emit_detail::is_range_container_v<Raw>) {
    return value.begin() == value.end();
  } else {
    return !value;
  }
}

/// O(E) ExtraFields collision check against all declared non-extra output
/// names via the shared NameIndex. Instantiated ONLY for records containing
/// ExtraFields. Shared across ordinary writers and schema defaults.
template <class NamedTupleType>
inline void check_extra_collisions(const auto& entries) {
  using DeclaredIndex =
      typename wire::detail::NamedTupleIndexTraits<NamedTupleType>::
          template Index<5U>;
  for (const auto& [k, _] : entries) {
    if (DeclaredIndex::contains(k)) {
      throw std::runtime_error("Extra field collides with declared key '" + k +
                               "'.");
    }
  }
}

/// Single static-skip decision shared by ordinary writers (streaming and
/// counted) and codec-free schema default materialization.
template <class V, class ProcessorsType, bool AllRequired, bool IgnoreEmpty,
          bool NoFieldNames, bool IsSchemaful, class Sink>
consteval bool is_static_skip_field() noexcept {
  using U = std::remove_cvref_t<V>;
  if constexpr (NoFieldNames || IsSchemaful) {
    return false;
  } else if constexpr (std::is_pointer_v<U>) {
    return is_static_skip_field<std::remove_pointer_t<U>, ProcessorsType,
                                AllRequired, IgnoreEmpty, NoFieldNames,
                                IsSchemaful, Sink>();
  } else if constexpr (wire::Rules<U, ProcessorsType, AllRequired,
                                   IgnoreEmpty>::skip_write &&
                       !has_write_reflector<U> &&
                       !Sink::template is_custom_writer<U>()) {
    return true;
  } else {
    return false;
  }
}

/// Pure O(1) presence check for `PresenceMode::omittable` on non-schemaful counted
/// writers (e.g. MessagePack / UBJSON without `rfl::NoOptionals`), enabling
/// 3-state PATCH omission without staging or repeating conversions (A-P1-1).
template <class V, class ProcessorsType, bool AllRequired, bool IgnoreEmpty,
          bool NoFieldNames, bool IsSchemaful, class Sink>
inline bool is_counted_omittable_absent(const V& value) noexcept {
  using U = std::remove_cvref_t<V>;
  if constexpr (NoFieldNames || IsSchemaful) {
    return false;
  } else if constexpr (std::is_pointer_v<U>) {
    return value ? is_counted_omittable_absent<
                       std::remove_pointer_t<U>, ProcessorsType, AllRequired,
                       IgnoreEmpty, NoFieldNames, IsSchemaful, Sink>(*value)
                 : false;
  } else if constexpr (has_write_reflector<U> ||
                       Sink::template is_custom_writer<U>()) {
    return false;
  } else if constexpr (wire::Rules<U, ProcessorsType, AllRequired,
                                   IgnoreEmpty>::omit_omittable) {
    if constexpr (is_value_wrapper_v<U> || is_commented_wrapper_v<U>) {
      return is_counted_omittable_absent<
          std::remove_cvref_t<decltype(value.value())>, ProcessorsType,
          AllRequired, IgnoreEmpty, NoFieldNames, IsSchemaful, Sink>(
          value.value());
    } else {
      return !value.has_value();
    }
  } else {
    return false;
  }
}

/// ONE single declaration-order member write/omission policy (D3 / SIMP-67).
///
/// Consumed by BOTH `NamedTupleParser::write` (binding any format `Writer`
/// sink) AND codec-free schema default materialization (`GenericSink`).
/// Evaluates any `.reflection()` projection at most ONCE via `const auto&`,
/// attaches comments only on emitted values, respects `Reflector` precedence
/// and custom parser overrides, and preserves positional/schemaful guards.
template <class ProcessorsType, bool AllRequired, bool IgnoreEmpty,
          bool NoFieldNames, bool IsSchemaful, class Sink, class V,
          class Parent>
RFL_ALWAYS_INLINE void emit_record_member(Sink& sink, const V& value,
                                          const Parent& parent,
                                          const std::string* comment = nullptr) {
  using U = std::remove_cvref_t<V>;

  if constexpr (NoFieldNames || IsSchemaful) {
    sink.write_leaf(value, parent, comment);
  } else if constexpr (std::is_pointer_v<U>) {
    if constexpr (is_static_skip_field<std::remove_pointer_t<U>, ProcessorsType,
                                       AllRequired, IgnoreEmpty, NoFieldNames,
                                       IsSchemaful, Sink>()) {
      return;
    } else if (value) {
      emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty, NoFieldNames,
                         IsSchemaful>(sink, *value, parent, comment);
    } else {
      sink.write_null(parent, comment);
    }
  } else if constexpr (has_write_reflector<U> ||
                       Sink::template is_custom_writer<U>()) {
    sink.write_leaf(value, parent, comment);
  } else {
    using Rules = wire::Rules<U, ProcessorsType, AllRequired, IgnoreEmpty>;
    constexpr bool omit_omittable = Rules::omit_omittable;
    if constexpr (Rules::skip_write) {
      return;
    } else if constexpr (AllRequired && !omit_omittable) {
      sink.write_leaf(value, parent, comment);
    } else if constexpr (is_commented_wrapper_v<U>) {
      const std::string* cmt =
          value.comment() ? std::addressof(*value.comment()) : comment;
      emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty, NoFieldNames,
                         IsSchemaful>(sink, value.value(), parent, cmt);
    } else if constexpr (is_value_wrapper_v<U>) {
      emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty, NoFieldNames,
                         IsSchemaful>(sink, value.value(), parent, comment);
    } else if constexpr (Rules::omit_empty && has_reflection_type_v<U> &&
                         !std::is_same_v<U, Generic>) {
      if constexpr (has_reflection_method_v<U>) {
        const auto& refl = value.reflection();
        emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty,
                           NoFieldNames, IsSchemaful>(sink, refl, parent,
                                                      comment);
      } else {
        const auto& [inner] = value;
        emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty,
                           NoFieldNames, IsSchemaful>(sink, inner, parent,
                                                      comment);
      }
    } else if constexpr (Rules::omit_empty) {
      if (!is_leaf_empty(value)) {
        if constexpr (UnwrapField<U>::presence == PresenceMode::omittable &&
                      requires { *value; }) {
          sink.write_leaf(*value, parent, comment);
        } else {
          sink.write_leaf(value, parent, comment);
        }
      }
    } else if constexpr (UnwrapField<U>::presence == PresenceMode::present &&
                         requires { value.value(); }) {
      sink.write_leaf(value.value(), parent, comment);
    } else {
      sink.write_leaf(value, parent, comment);
    }
  }
}

template <class T>
inline constexpr bool is_extra_field_slot_v =
    is_extra_fields_v<T> ||
    (std::is_pointer_v<std::remove_cvref_t<T>> &&
     is_extra_fields_v<std::remove_pointer_t<std::remove_cvref_t<T>>>);

template <class T>
const auto* deref_extra_slot(const T& v) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<U>) {
    return v ? deref_extra_slot(*v) : nullptr;
  } else {
    return std::addressof(v);
  }
}

template <int I, class NamedTupleType, class ProcessorsType, bool AllRequired,
          bool IgnoreEmpty, bool NoFieldNames, bool IsSchemaful,
          class Owner, bool NonNullOuterPtrs, class Sink, class ObjPtr>
RFL_ALWAYS_INLINE void emit_record_field_at(Sink& sink,
                                            const NamedTupleType& tup,
                                            ObjPtr* obj,
                                            const bool skip_extra_check) {
  using FieldType = tuple_element_t<static_cast<std::size_t>(I),
                                    typename NamedTupleType::Fields>;
  using ValueType = std::remove_cvref_t<typename FieldType::Type>;
  {
    const auto& value = rfl::get<I>(tup);
    if constexpr (is_extra_field_slot_v<ValueType>) {
      if constexpr (is_static_skip_field<ValueType, ProcessorsType, AllRequired,
                                         IgnoreEmpty, NoFieldNames, IsSchemaful,
                                         Sink>()) {
        return;
      } else {
        const auto* extra_ptr = deref_extra_slot(value);
        if (!extra_ptr) {
          return;
        }
        const auto& entries = unwrap_field_value(*extra_ptr);
        if (!skip_extra_check) {
          check_extra_collisions<NamedTupleType>(entries);
        }
        for (const auto& [k, v] : entries) {
          sink.write_extra(k, v, obj);
        }
      }
    } else {
      const auto parent =
          sink.template make_static_parent<FieldType::name_>(obj);
      if constexpr (NonNullOuterPtrs && std::is_pointer_v<ValueType>) {
        using DerefType =
            std::remove_cvref_t<std::remove_pointer_t<ValueType>>;
        if constexpr (is_attribute_v<DerefType>) {
          emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty,
                             NoFieldNames, IsSchemaful>(
              sink, *value, sink.as_attribute(parent));
        } else {
          emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty,
                             NoFieldNames, IsSchemaful>(sink, *value, parent);
        }
      } else if constexpr (is_attribute_v<ValueType>) {
        emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty,
                           NoFieldNames, IsSchemaful>(
            sink, value, sink.as_attribute(parent));
      } else {
        emit_record_member<ProcessorsType, AllRequired, IgnoreEmpty,
                           NoFieldNames, IsSchemaful>(sink, value, parent);
      }
    }
  }
}

/// ONE single declaration-order field walker for `NamedTuple<FieldTypes...>`,
/// unifying declared fields, attributes, `ExtraFields` null-pointer safety,
/// `ExtraFields` collision checks, and `NoFieldNames` static guards across
/// ordinary writers and codec-free schema default materialization.
template <class NamedTupleType, class ProcessorsType, bool AllRequired,
          bool IgnoreEmpty, bool NoFieldNames, bool IsSchemaful,
          class Owner = void, bool NonNullOuterPtrs = false, class Sink,
          class ObjPtr, int... _is>
RFL_ALWAYS_INLINE void emit_record_fields(Sink& sink,
                                          const NamedTupleType& tup,
                                          ObjPtr* obj,
                                          const bool skip_extra_check,
                                          std::integer_sequence<int, _is...>) {
  constexpr bool has_extra = NamedTupleType::pos_extra_fields() != -1;
  static_assert(!(NoFieldNames && has_extra),
                "Positional records cannot expand extra fields.");
  (emit_record_field_at<_is, NamedTupleType, ProcessorsType, AllRequired,
                        IgnoreEmpty, NoFieldNames, IsSchemaful, Owner,
                        NonNullOuterPtrs>(sink, tup, obj, skip_extra_check),
   ...);
}

}  // namespace rfl::internal

#endif
