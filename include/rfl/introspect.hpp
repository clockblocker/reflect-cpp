#ifndef RFL_INTROSPECT_HPP_
#define RFL_INTROSPECT_HPP_

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "Metadata.hpp"
#include "NamedTuple.hpp"
#include "Processors.hpp"
#include "Result.hpp"
#include "SchemaName.hpp"
#include "Tuple.hpp"
#include "Validator.hpp"
#include "internal/StringLiteral.hpp"
#include "internal/default_if_missing_v.hpp"
#include "internal/is_named_tuple.hpp"
#include "internal/no_optionals_v.hpp"
#include "internal/ptr_named_tuple_t.hpp"
#include "named_tuple_t.hpp"

namespace rfl {

// Forward declarations of field wrappers so `<rfl/introspect.hpp>` remains
// lightweight when callers do not include every wrapper header.
template <class T>
struct Attribute;

template <class T>
struct Commented;

template <class T>
struct DefaultVal;

template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct Deprecated;

template <internal::StringLiteral _description, class T>
struct Description;

template <class T>
class ExtraFields;

template <class T>
class Omittable;

template <class T>
struct Positional;

template <class T>
struct Present;

template <internal::StringLiteral _name, class T>
struct Rename;

template <internal::StringLiteral _name, class T>
struct Short;

namespace internal {

template <class T, bool _skip_serialization, bool _skip_deserialization>
class Skip;

template <class TupleA, class TupleB>
struct TupleTypeCat;

template <class... As, class... Bs>
struct TupleTypeCat<std::tuple<As...>, std::tuple<Bs...>> {
  using type = std::tuple<As..., Bs...>;
};

template <class TupleA, class TupleB>
using tuple_type_cat_t = typename TupleTypeCat<TupleA, TupleB>::type;

}  // namespace internal

/// Unwraps `rfl::Readonly<T>` to its underlying `rfl::NamedTuple`, leaving all
/// other types unchanged (cvref-stripped).
template <class T>
using unwrap_readonly_t = internal::readonly_unwrap_t<T>;

/// Wire key presence semantics of a reflected field.
enum class FieldPresence {
  /// Key must be present on the wire (plain `T` or `rfl::Present<T>`).
  Required,
  /// Key may be omitted and value may be `null` (`std::optional`,
  /// `std::unique_ptr`, `std::shared_ptr`).
  Optional,
  /// Key may be omitted via `rfl::Omittable<T>` (nullability depends on `T`).
  Omittable,
  /// Key may be omitted and falls back to its default (`rfl::DefaultVal<T>`,
  /// `rfl::DefaultIfMissing`, or `rfl::Metadata<T>` `default_if_missing`).
  DefaultVal,
};

/// Lightweight type tag passed when visiting validator constraints.
template <class C>
struct ConstraintTag {
  using type = C;
};

namespace internal {

template <class Tuple, std::size_t... _is, class Fn>
constexpr void for_each_tuple_type_impl(std::index_sequence<_is...>, Fn&& _fn) {
  (_fn(ConstraintTag<std::tuple_element_t<_is, Tuple>>{}), ...);
}

template <class Tuple, class Fn>
constexpr void for_each_tuple_type(Fn&& _fn) {
  constexpr std::size_t kN = std::tuple_size_v<Tuple>;
  if constexpr (kN > 0) {
    for_each_tuple_type_impl<Tuple>(std::make_index_sequence<kN>{},
                                    std::forward<Fn>(_fn));
  } else {
    (void)_fn;
  }
}

}  // namespace internal

/// Recursively peels `reflect-cpp` field wrappers (`rfl::Omittable`,
/// `rfl::Present`, `std::optional`, `std::unique_ptr`, `std::shared_ptr`,
/// `rfl::DefaultVal`, `rfl::Description`, `rfl::Deprecated`, `rfl::Rename`,
/// `rfl::Positional`, `rfl::Short`, `rfl::Attribute`, `rfl::Commented`,
/// `rfl::Skip*`, `rfl::ExtraFields`, and `rfl::Validator`) to expose
/// presence, nullability, unwrapped value type, inline documentation, skip
/// flags, and attached validator constraints.
template <class T>
struct FieldTypeInfo {
  using RawType = std::remove_cvref_t<T>;
  using ValueType = RawType;
  using ValidatedType = RawType;
  using Constraints = std::tuple<>;

  static constexpr FieldPresence presence = FieldPresence::Required;
  static constexpr bool nullable = false;
  static constexpr bool has_validator = false;
  static constexpr bool is_extra_fields = false;
  static constexpr bool skip_read = false;
  static constexpr bool skip_write = false;
  static constexpr std::string_view inline_description = {};
  static constexpr std::string_view inline_deprecation_message = {};
};

template <class T>
  requires(!std::is_same_v<T, std::remove_cvref_t<T>>)
struct FieldTypeInfo<T> : FieldTypeInfo<std::remove_cvref_t<T>> {};

template <class T>
struct FieldTypeInfo<Omittable<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Omittable<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Omittable;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<Present<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Present<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Required;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<std::optional<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = std::optional<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = true;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T, class Deleter>
struct FieldTypeInfo<std::unique_ptr<T, Deleter>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = std::unique_ptr<T, Deleter>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = true;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<std::shared_ptr<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = std::shared_ptr<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = true;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<DefaultVal<T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = DefaultVal<T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = FieldPresence::DefaultVal;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <internal::StringLiteral _description, class T>
struct FieldTypeInfo<Description<_description, T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Description<_description, T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      _description.string_view().empty() ? Inner::inline_description
                                         : _description.string_view();
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <internal::StringLiteral _deprecation_message,
          internal::StringLiteral _description, class T>
struct FieldTypeInfo<Deprecated<_deprecation_message, _description, T>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Deprecated<_deprecation_message, _description, T>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      _description.string_view().empty() ? Inner::inline_description
                                         : _description.string_view();
  static constexpr std::string_view inline_deprecation_message =
      _deprecation_message.string_view().empty()
          ? Inner::inline_deprecation_message
          : _deprecation_message.string_view();
};

template <internal::StringLiteral _name, class T>
struct FieldTypeInfo<Rename<_name, T>> : FieldTypeInfo<T> {
  using RawType = Rename<_name, T>;
};

template <internal::StringLiteral _name, class T>
struct FieldTypeInfo<Short<_name, T>> : FieldTypeInfo<T> {
  using RawType = Short<_name, T>;
};

template <class T>
struct FieldTypeInfo<Positional<T>> : FieldTypeInfo<T> {
  using RawType = Positional<T>;
};

template <class T>
struct FieldTypeInfo<Attribute<T>> : FieldTypeInfo<T> {
  using RawType = Attribute<T>;
};

template <class T>
struct FieldTypeInfo<Commented<T>> : FieldTypeInfo<T> {
  using RawType = Commented<T>;
};

template <class T, bool _skip_serialization, bool _skip_deserialization>
struct FieldTypeInfo<
    internal::Skip<T, _skip_serialization, _skip_deserialization>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = internal::Skip<T, _skip_serialization, _skip_deserialization>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = typename Inner::ValidatedType;
  using Constraints = typename Inner::Constraints;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = Inner::has_validator;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = _skip_deserialization || Inner::skip_read;
  static constexpr bool skip_write = _skip_serialization || Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

template <class T>
struct FieldTypeInfo<ExtraFields<T>> {
  using RawType = ExtraFields<T>;
  using ValueType = ExtraFields<T>;
  using ValidatedType = ExtraFields<T>;
  using Constraints = std::tuple<>;

  static constexpr FieldPresence presence = FieldPresence::Optional;
  static constexpr bool nullable = false;
  static constexpr bool has_validator = false;
  static constexpr bool is_extra_fields = true;
  static constexpr bool skip_read = false;
  static constexpr bool skip_write = false;
  static constexpr std::string_view inline_description = {};
  static constexpr std::string_view inline_deprecation_message = {};
};

template <class T, class V, class... Vs>
struct FieldTypeInfo<Validator<T, V, Vs...>> {
  using Inner = FieldTypeInfo<T>;
  using RawType = Validator<T, V, Vs...>;
  using ValueType = typename Inner::ValueType;
  using ValidatedType = Validator<T, V, Vs...>;
  using Constraints =
      internal::tuple_type_cat_t<std::tuple<V, Vs...>,
                                 typename Inner::Constraints>;

  static constexpr FieldPresence presence = Inner::presence;
  static constexpr bool nullable = Inner::nullable;
  static constexpr bool has_validator = true;
  static constexpr bool is_extra_fields = Inner::is_extra_fields;
  static constexpr bool skip_read = Inner::skip_read;
  static constexpr bool skip_write = Inner::skip_write;
  static constexpr std::string_view inline_description =
      Inner::inline_description;
  static constexpr std::string_view inline_deprecation_message =
      Inner::inline_deprecation_message;
};

/// Plain, non-templated runtime view of a reflected field's processed wire
/// name, pre-processor name, presence, nullability, skip flags, documentation,
/// and matched out-of-band `rfl::FieldMeta`.
///
/// Consumers (such as protocol catalog or documentation exporters) can pass
/// `const rfl::FieldInfo&` into non-templated formatting functions to avoid
/// instantiating per-field template specializations across large DTO surfaces.
struct FieldInfo {
  /// Zero-based index of this field in the processed `NamedTuple`.
  std::size_t index = 0;

  /// Processed wire name (after processors `Ps...`, `rfl::Rename`, and
  /// `rfl::Metadata<T>::fields` `rename`).
  std::string_view name{};

  /// Pre-processor C++ member name (or wire name for `NamedTuple` / synthetic
  /// processor fields).
  std::string_view raw_name{};

  /// Wire presence requirement for this field's key.
  FieldPresence presence = FieldPresence::Required;

  /// Whether explicit `null` is accepted for this field's value.
  bool nullable = false;

  /// Whether the field is wrapped in one or more `rfl::Validator`s.
  bool has_validator = false;

  /// Whether the field represents `rfl::ExtraFields<T>`.
  bool is_extra_fields = false;

  /// Whether deserialization skips this field (inline `rfl::Skip*` or
  /// `rfl::Metadata<T>::fields` `skip_read`).
  bool skip_read = false;

  /// Whether serialization skips this field (inline `rfl::Skip*` or
  /// `rfl::Metadata<T>::fields` `skip_write`).
  bool skip_write = false;

  /// Effective description (`rfl::Metadata<T>` overrides non-empty inline
  /// `rfl::Description` / `rfl::Deprecated`).
  std::string_view description{};

  /// Effective deprecation message (`rfl::Metadata<T>` overrides non-empty
  /// inline `rfl::Deprecated`).
  std::string_view deprecation_message{};

  /// Matched out-of-band `rfl::FieldMeta` entry, if any.
  std::optional<FieldMeta> metadata{};

  constexpr bool is_required() const noexcept {
    return presence == FieldPresence::Required;
  }

  constexpr bool is_optional() const noexcept {
    return presence != FieldPresence::Required;
  }

  constexpr bool is_deprecated() const noexcept {
    return !deprecation_message.empty();
  }
};

/// Typed descriptor passed to the visitor in `rfl::for_each_field<T, Ps...>`.
///
/// Inherits publicly from `rfl::FieldInfo`, so consumers can either inspect
/// compile-time type aliases (`OwnerType`, `FieldType`, `ValueType`,
/// `ValidatedType`, `Constraints`) or upcast to `const rfl::FieldInfo&` for
/// shared, non-templated runtime formatting.
template <class Owner, class RawFieldType, std::size_t Index>
struct FieldDescriptor : FieldInfo {
  using OwnerType = Owner;
  using FieldType = RawFieldType;
  using Info = FieldTypeInfo<RawFieldType>;
  using ValueType = typename Info::ValueType;
  using ValidatedType = typename Info::ValidatedType;
  using Constraints = typename Info::Constraints;

  static constexpr std::size_t field_index = Index;
  static constexpr bool field_has_validator = Info::has_validator;
  static constexpr bool field_is_extra_fields = Info::is_extra_fields;

  constexpr const FieldInfo& info() const noexcept { return *this; }

  /// Invokes `_fn(rfl::ConstraintTag<C>{})` for each validator constraint type
  /// `C` attached to this field.
  template <class Fn>
  static constexpr void for_each_constraint(Fn&& _fn) {
    internal::for_each_tuple_type<Constraints>(std::forward<Fn>(_fn));
  }
};

namespace internal {

struct StaticFieldSpec {
  std::size_t index;
  std::string_view wire_name;
  std::string_view raw_name;
  FieldPresence base_presence;
  bool nullable;
  bool has_validator;
  bool is_extra_fields;
  bool base_skip_read;
  bool base_skip_write;
  std::string_view inline_description;
  std::string_view inline_deprecation_message;
};

inline FieldInfo make_field_info(const StaticFieldSpec& _spec,
                                 const std::span<const FieldMeta> _meta,
                                 const bool _struct_default_if_missing,
                                 const bool _proc_default_if_missing,
                                 const bool _proc_no_optionals) noexcept {
  const auto m =
      rfl::find_field_metadata(_meta, _spec.wire_name, _spec.raw_name);
  const bool field_default_if_missing = m.has_value() && m->default_if_missing;
  const bool effective_default_if_missing = _proc_default_if_missing ||
                                            _struct_default_if_missing ||
                                            field_default_if_missing;

  FieldPresence pres = _spec.base_presence;
  if (_proc_no_optionals && !_spec.is_extra_fields &&
      !effective_default_if_missing) {
    pres = FieldPresence::Required;
  } else if (effective_default_if_missing && pres == FieldPresence::Required) {
    pres = FieldPresence::DefaultVal;
  }

  std::string_view desc = _spec.inline_description;
  if (m.has_value() && !m->description.empty()) {
    desc = m->description;
  }

  std::string_view depr = _spec.inline_deprecation_message;
  if (m.has_value() && !m->deprecation_message.empty()) {
    depr = m->deprecation_message;
  }

  return FieldInfo{
      .index = _spec.index,
      .name = _spec.wire_name,
      .raw_name = _spec.raw_name,
      .presence = pres,
      .nullable = _spec.nullable,
      .has_validator = _spec.has_validator,
      .is_extra_fields = _spec.is_extra_fields,
      .skip_read = _spec.base_skip_read || (m.has_value() && m->skip_read),
      .skip_write = _spec.base_skip_write || (m.has_value() && m->skip_write),
      .description = desc,
      .deprecation_message = depr,
      .metadata = m,
  };
}

template <class Owner, class FieldTuple, class ProcessorsType,
          std::size_t... _is, class Fn>
void visit_fields_impl(const std::span<const FieldMeta> _meta,
                       const std::span<const std::string_view> _raw_names,
                       const bool _struct_default_if_missing,
                       std::index_sequence<_is...>, Fn&& _fn) {
  constexpr bool kProcDefaultIfMissing = default_if_missing_v<ProcessorsType>;
  constexpr bool kProcNoOptionals = no_optionals_v<ProcessorsType>;

  auto visit_one = [&]<std::size_t _i>() {
    using F = tuple_element_t<_i, FieldTuple>;
    using RawT = typename F::Type;
    using Info = FieldTypeInfo<RawT>;

    const std::string_view wire_name = F::name();
    const std::string_view raw_name =
        (_i < _raw_names.size() && !_raw_names[_i].empty()) ? _raw_names[_i]
                                                            : wire_name;
    const StaticFieldSpec spec{
        .index = _i,
        .wire_name = wire_name,
        .raw_name = raw_name,
        .base_presence = Info::presence,
        .nullable = Info::nullable,
        .has_validator = Info::has_validator,
        .is_extra_fields = Info::is_extra_fields,
        .base_skip_read = Info::skip_read,
        .base_skip_write = Info::skip_write,
        .inline_description = Info::inline_description,
        .inline_deprecation_message = Info::inline_deprecation_message,
    };
    const FieldDescriptor<Owner, RawT, _i> fd{make_field_info(
        spec, _meta, _struct_default_if_missing, kProcDefaultIfMissing,
        kProcNoOptionals)};
    _fn(fd);
  };

  (visit_one.template operator()<_is>(), ...);
}

template <class U, class NT, class ProcessorsType, bool _need_raw_names>
inline std::span<const std::string_view> compute_introspect_raw_names() noexcept {
  if constexpr (!_need_raw_names) {
    return {};
  } else if constexpr (is_named_tuple_v<U>) {
    if constexpr (U::size() > 0 && NT::size() >= U::size()) {
      static constexpr auto kNames =
          []<std::size_t... _is>(std::index_sequence<_is...>) {
            constexpr std::size_t kPrefix = NT::size() - U::size();
            std::array<std::string_view, NT::size()> arr{};
            ((arr[kPrefix + _is] =
                  tuple_element_t<_is, typename U::Fields>::name()),
             ...);
            return arr;
          }(std::make_index_sequence<U::size()>{});
      return kNames;
    } else {
      return {};
    }
  } else {
    using RawNT = ptr_named_tuple_t<U>;
    if constexpr (RawNT::size() > 0 && NT::size() >= RawNT::size()) {
      static constexpr auto kNames =
          []<std::size_t... _is>(std::index_sequence<_is...>) {
            constexpr std::size_t kPrefix = NT::size() - RawNT::size();
            std::array<std::string_view, NT::size()> arr{};
            ((arr[kPrefix + _is] =
                  tuple_element_t<_is, typename RawNT::Fields>::name()),
             ...);
            return arr;
          }(std::make_index_sequence<RawNT::size()>{});
      return kNames;
    } else {
      return {};
    }
  }
}

}  // namespace internal

/// Visits every reflected field of `Struct` (an aggregate struct,
/// `rfl::NamedTuple`, `rfl::Readonly<T>`, or `rfl::Nothing`) after applying
/// processors `Ps...` and `rfl::Metadata<Struct>` wire traits.
///
/// The visitor `_fn` is invoked in declaration order with a
/// `rfl::FieldDescriptor<std::remove_cvref_t<Struct>, RawFieldType, Index>`.
template <class Struct, class... Ps, class Fn>
void for_each_field(Fn&& _fn) {
  using Raw = std::remove_cvref_t<Struct>;
  using U = unwrap_readonly_t<Raw>;
  if constexpr (std::is_same_v<U, Nothing>) {
    (void)_fn;
    return;
  } else {
    using NT = named_tuple_t<U, Ps...>;
    constexpr std::size_t kN = NT::size();
    if constexpr (kN > 0) {
      using ProcessorsType = Processors<Ps...>;
      const auto meta = field_metadata<Raw>();
      constexpr bool kNeedRawNames =
          (sizeof...(Ps) > 0) ||
          internal::metadata_has_field_renames_v<Raw> ||
          internal::metadata_has_field_renames_v<
              internal::metadata_fallback_target_t<Raw>>;
      const auto raw_names =
          internal::compute_introspect_raw_names<U, NT, ProcessorsType,
                                                 kNeedRawNames>();
      internal::visit_fields_impl<Raw, typename NT::Fields, ProcessorsType>(
          meta, raw_names, struct_default_if_missing_v<Raw>,
          std::make_index_sequence<kN>{}, std::forward<Fn>(_fn));
    } else {
      (void)_fn;
    }
  }
}

}  // namespace rfl

#endif  // RFL_INTROSPECT_HPP_
