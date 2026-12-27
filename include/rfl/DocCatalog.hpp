#ifndef RFL_DOC_CATALOG_HPP_
#define RFL_DOC_CATALOG_HPP_

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "Documentation.hpp"

namespace rfl {

namespace internal {

struct NoDocPayload {};
inline constexpr NoDocPayload kMissingDocPayload{};
struct NoDocExtra {};

template <class Proc>
struct DefaultDocPayload {
  using type = NoDocPayload;
};

template <class Proc>
  requires requires { typename Proc::Payload; }
struct DefaultDocPayload<Proc> {
  using type = typename Proc::Payload;
};

template <class Proc>
  requires(!requires { typename Proc::Payload; } &&
           requires { typename Proc::Data; })
struct DefaultDocPayload<Proc> {
  using type = typename Proc::Data;
};

template <class Proc>
struct DefaultDocSuccess {
  using type = NoDocPayload;
};

template <class Proc>
  requires requires { typename Proc::Success; }
struct DefaultDocSuccess<Proc> {
  using type = typename Proc::Success;
};

}  // namespace internal

/// Customization point mapping a procedure or event contract type `Proc` to its
/// request/event-data DTO (`Payload`) and response DTO (`Success`).
///
/// Defaults automatically recognize:
/// - `rfl::rpc::Procedure` (exposing `Payload` and `Success`)
/// - event contract types exposing `Data`
///
/// Specialize `rfl::DocProcedureTraits<MyProc>` for custom contract types.
template <class Proc>
struct DocProcedureTraits {
  using Payload =
      typename internal::DefaultDocPayload<std::remove_cvref_t<Proc>>::type;
  using Success =
      typename internal::DefaultDocSuccess<std::remove_cvref_t<Proc>>::type;
};

template <class Proc>
using doc_payload_t =
    typename DocProcedureTraits<std::remove_cvref_t<Proc>>::Payload;

template <class Proc>
using doc_success_t =
    typename DocProcedureTraits<std::remove_cvref_t<Proc>>::Success;

namespace internal {

template <class T, std::size_t _n>
struct DocArray {
  std::array<T, _n> data{};

  static constexpr std::size_t size() noexcept { return _n; }
  constexpr std::span<const T> span() const noexcept { return data; }
};

template <class T>
struct DocArray<T, 0> {
  static constexpr std::size_t size() noexcept { return 0; }
  constexpr std::span<const T> span() const noexcept { return {}; }
};

enum class DocPartRole {
  TypeFields,
  ReqFields,
  RespFields,
  ReqOverrides,
  RespOverrides,
  HiddenReq,
  HiddenResp,
  TypeExtras,
  ReqExtras,
  RespExtras,
};

template <DocPartRole _role, std::size_t _n>
struct TaggedFieldDocsPart {
  static constexpr bool is_rfl_doc_part = true;
  static constexpr DocPartRole role = _role;
  static constexpr std::size_t count = _n;
  std::array<FieldDoc, _n> items{};
};

template <DocPartRole _role, std::size_t _n>
struct TaggedFieldNamesPart {
  static constexpr bool is_rfl_doc_part = true;
  static constexpr DocPartRole role = _role;
  static constexpr std::size_t count = _n;
  std::array<std::string_view, _n> items{};
};

template <DocPartRole _role, class Extra, std::size_t _n>
struct TaggedFieldExtrasPart {
  static constexpr bool is_rfl_doc_part = true;
  static constexpr DocPartRole role = _role;
  using ExtraType = Extra;
  static constexpr std::size_t count = _n;
  std::array<Extra, _n> items{};
};

struct IdentityDocDefaults {
  template <class Meta>
  constexpr Meta operator()(Meta _meta) const noexcept {
    return _meta;
  }
};

// Non-constexpr traps invoked only on invalid compile-time catalog declarations
// so errors are actionable under both exceptions and `-fno-exceptions`.
inline void rfl_invalid_doc_field_or_override_name() noexcept {}
inline void rfl_invalid_doc_hidden_field_name() noexcept {}
inline void rfl_invalid_doc_extra_field_name() noexcept {}

template <class Target, std::size_t _n>
consteval void validate_doc_fields_for_target(
    const std::array<FieldDoc, _n>& _items) noexcept {
  if constexpr (!std::is_same_v<Target, NoDocPayload>) {
    if (find_invalid_field_doc_for_type<Target>(_items).has_value()) {
      rfl_invalid_doc_field_or_override_name();
    }
  }
}

template <class Target, std::size_t _n>
consteval void validate_doc_names_for_target(
    const std::array<std::string_view, _n>& _items) noexcept {
  if constexpr (!std::is_same_v<Target, NoDocPayload>) {
    if (find_invalid_field_name<Target>(_items).has_value()) {
      rfl_invalid_doc_hidden_field_name();
    }
  }
}

template <class Target, class Extra, std::size_t _n>
consteval void validate_doc_extras_for_target(
    const std::array<Extra, _n>& _items) noexcept {
  assert_borrowed_doc_extra_field_name<Extra>();
  if constexpr (!std::is_same_v<Target, NoDocPayload> &&
                HasAutoDocExtraFieldName<Extra>) {
    const auto invalid = find_invalid_field_key_for_type<Target>(
        _n, AutoDocExtraSpanKeyAt<Extra>{_items});
    if (invalid.has_value()) {
      rfl_invalid_doc_extra_field_name();
    }
  }
}

}  // namespace internal

/// Checked field documentation list for `rfl::type_doc<T>(...)`.
template <std::size_t _n>
consteval internal::TaggedFieldDocsPart<internal::DocPartRole::TypeFields, _n>
fields(const FieldDoc (&_items)[_n]) noexcept {
  internal::TaggedFieldDocsPart<internal::DocPartRole::TypeFields, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Checked request / payload / event-data field documentation list for
/// `rfl::proc_doc<Proc>(...)`. Registers `FieldDoc` entries under `Proc`'s
/// payload/data DTO in `rfl::DocCatalog` (and therefore `rfl::CatalogDocs`).
/// For procedures sharing a DTO (such as a common selector), use
/// `rfl::req_overrides(...)` instead.
template <std::size_t _n>
consteval internal::TaggedFieldDocsPart<internal::DocPartRole::ReqFields, _n>
req_fields(const FieldDoc (&_items)[_n]) noexcept {
  internal::TaggedFieldDocsPart<internal::DocPartRole::ReqFields, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Alias for `rfl::req_fields(...)` when documenting event data fields.
template <std::size_t _n>
consteval internal::TaggedFieldDocsPart<internal::DocPartRole::ReqFields, _n>
data_fields(const FieldDoc (&_items)[_n]) noexcept {
  return req_fields(_items);
}

/// Checked response / success field documentation list for
/// `rfl::proc_doc<Proc>(...)`. Registers `FieldDoc` entries under `Proc`'s
/// success DTO in `rfl::DocCatalog` (and therefore `rfl::CatalogDocs`).
template <std::size_t _n>
consteval internal::TaggedFieldDocsPart<internal::DocPartRole::RespFields, _n>
resp_fields(const FieldDoc (&_items)[_n]) noexcept {
  internal::TaggedFieldDocsPart<internal::DocPartRole::RespFields, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Checked procedure-scoped request/payload field documentation overrides for
/// `rfl::proc_doc<Proc>(...)`. Validated against `Proc`'s payload DTO without
/// claiming type-level ownership of shared DTOs.
template <std::size_t _n>
consteval internal::TaggedFieldDocsPart<internal::DocPartRole::ReqOverrides, _n>
req_overrides(const FieldDoc (&_items)[_n]) noexcept {
  internal::TaggedFieldDocsPart<internal::DocPartRole::ReqOverrides, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Checked procedure-scoped response/success field documentation overrides for
/// `rfl::proc_doc<Proc>(...)`.
template <std::size_t _n>
consteval internal::TaggedFieldDocsPart<internal::DocPartRole::RespOverrides,
                                        _n>
resp_overrides(const FieldDoc (&_items)[_n]) noexcept {
  internal::TaggedFieldDocsPart<internal::DocPartRole::RespOverrides, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Checked procedure-scoped list of hidden request/payload field names for
/// `rfl::proc_doc<Proc>(...)`.
template <std::size_t _n>
consteval internal::TaggedFieldNamesPart<internal::DocPartRole::HiddenReq, _n>
hidden_req_fields(const std::string_view (&_names)[_n]) noexcept {
  internal::TaggedFieldNamesPart<internal::DocPartRole::HiddenReq, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _names[i];
  }
  return out;
}

/// Checked procedure-scoped list of hidden response/success field names for
/// `rfl::proc_doc<Proc>(...)`.
template <std::size_t _n>
consteval internal::TaggedFieldNamesPart<internal::DocPartRole::HiddenResp, _n>
hidden_resp_fields(const std::string_view (&_names)[_n]) noexcept {
  internal::TaggedFieldNamesPart<internal::DocPartRole::HiddenResp, _n> out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _names[i];
  }
  return out;
}

/// Checked extensible per-field extras list for `rfl::type_doc<T>(...)` or
/// `rfl::extras_doc<T>(...)`.
template <class Extra, std::size_t _n>
consteval internal::TaggedFieldExtrasPart<internal::DocPartRole::TypeExtras,
                                          Extra, _n>
extras(const Extra (&_items)[_n]) noexcept {
  internal::TaggedFieldExtrasPart<internal::DocPartRole::TypeExtras, Extra, _n>
      out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Checked extensible per-field extras list attached to `Proc`'s payload/data
/// DTO inside `rfl::proc_doc<Proc>(...)`.
template <class Extra, std::size_t _n>
consteval internal::TaggedFieldExtrasPart<internal::DocPartRole::ReqExtras,
                                          Extra, _n>
req_extras(const Extra (&_items)[_n]) noexcept {
  internal::TaggedFieldExtrasPart<internal::DocPartRole::ReqExtras, Extra, _n>
      out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Checked extensible per-field extras list attached to `Proc`'s success DTO
/// inside `rfl::proc_doc<Proc>(...)`.
template <class Extra, std::size_t _n>
consteval internal::TaggedFieldExtrasPart<internal::DocPartRole::RespExtras,
                                          Extra, _n>
resp_extras(const Extra (&_items)[_n]) noexcept {
  internal::TaggedFieldExtrasPart<internal::DocPartRole::RespExtras, Extra, _n>
      out{};
  for (std::size_t i = 0; i < _n; ++i) {
    out.items[i] = _items[i];
  }
  return out;
}

/// Compile-time procedure or event documentation entry produced by
/// `rfl::proc_doc<Proc>(...)` or `DocSectionBuilder::proc<Proc>(...)`.
template <class Proc, class Meta, std::size_t _req_n, std::size_t _resp_n,
          std::size_t _req_ov_n, std::size_t _resp_ov_n, std::size_t _hid_req_n,
          std::size_t _hid_resp_n, class ReqExtra, std::size_t _req_ex_n,
          class RespExtra, std::size_t _resp_ex_n, bool _has_req_fields,
          bool _has_resp_fields>
struct ProcDocEntry {
  using KeyType = Proc;
  using MetaType = Meta;
  using PayloadType = doc_payload_t<Proc>;
  using SuccessType = doc_success_t<Proc>;
  using ReqExtraType = ReqExtra;
  using RespExtraType = RespExtra;

  static constexpr bool is_rfl_proc_doc_entry = true;
  static constexpr bool is_rfl_type_doc_entry = false;
  static constexpr bool has_req_fields = _has_req_fields;
  static constexpr bool has_resp_fields = _has_resp_fields;
  static constexpr std::size_t req_field_count = _req_n;
  static constexpr std::size_t resp_field_count = _resp_n;
  static constexpr std::size_t req_override_count = _req_ov_n;
  static constexpr std::size_t resp_override_count = _resp_ov_n;
  static constexpr std::size_t hidden_req_count = _hid_req_n;
  static constexpr std::size_t hidden_resp_count = _hid_resp_n;
  static constexpr std::size_t req_extra_count = _req_ex_n;
  static constexpr std::size_t resp_extra_count = _resp_ex_n;

  Meta meta{};
  [[no_unique_address]] internal::DocArray<FieldDoc, _req_n> req_fields{};
  [[no_unique_address]] internal::DocArray<FieldDoc, _resp_n> resp_fields{};
  [[no_unique_address]] internal::DocArray<FieldDoc, _req_ov_n> req_overrides{};
  [[no_unique_address]] internal::DocArray<FieldDoc, _resp_ov_n>
      resp_overrides{};
  [[no_unique_address]] internal::DocArray<std::string_view, _hid_req_n>
      hidden_req{};
  [[no_unique_address]] internal::DocArray<std::string_view, _hid_resp_n>
      hidden_resp{};
  [[no_unique_address]] internal::DocArray<ReqExtra, _req_ex_n> req_extras{};
  [[no_unique_address]] internal::DocArray<RespExtra, _resp_ex_n> resp_extras{};
};

/// Compile-time type/DTO documentation entry produced by `rfl::type_doc<T>(...)`
/// or `rfl::extras_doc<T>(...)`.
template <class T, std::size_t _fields_n, class Extra, std::size_t _extras_n,
          bool _has_type_doc, bool _is_provider>
struct TypeDocEntry {
  using KeyType = T;
  using ExtraType = Extra;

  static constexpr bool is_rfl_proc_doc_entry = false;
  static constexpr bool is_rfl_type_doc_entry = true;
  static constexpr bool has_type_doc = _has_type_doc;
  static constexpr bool is_provider = _is_provider;
  static constexpr std::size_t field_count = _fields_n;
  static constexpr std::size_t extra_count = _extras_n;

  std::string_view description{};
  [[no_unique_address]] internal::DocArray<FieldDoc, _fields_n> fields{};
  [[no_unique_address]] internal::DocArray<Extra, _extras_n> extras{};
  DocProvider provider{};
};

namespace internal {

template <DocPartRole _role, class... Parts>
inline constexpr std::size_t count_parts_with_role_v =
    (std::size_t{0} + ... +
     (std::remove_cvref_t<Parts>::role == _role ? std::size_t{1}
                                                : std::size_t{0}));

template <DocPartRole _role, class... Parts>
inline constexpr std::size_t part_array_count_v =
    (std::size_t{0} + ... +
     (std::remove_cvref_t<Parts>::role == _role
          ? std::remove_cvref_t<Parts>::count
          : std::size_t{0}));

template <DocPartRole _role, class DefaultExtra, class... Parts>
struct FindPartExtraType {
  using type = DefaultExtra;
};

template <DocPartRole _role, class DefaultExtra, class Extra, std::size_t _n,
          class... Tail>
struct FindPartExtraType<_role, DefaultExtra,
                         TaggedFieldExtrasPart<_role, Extra, _n>, Tail...> {
  using type = Extra;
};

template <DocPartRole _role, class DefaultExtra, class Head, class... Tail>
struct FindPartExtraType<_role, DefaultExtra, Head, Tail...>
    : FindPartExtraType<_role, DefaultExtra, Tail...> {};

template <DocPartRole _role, class... Parts>
inline constexpr bool has_part_with_role_v =
    (count_parts_with_role_v<_role, Parts...> > 0);

template <class Proc, class Entry, class Part>
consteval void assign_one_proc_part(Entry& _out, const Part& _part) noexcept {
  constexpr DocPartRole kRole = std::remove_cvref_t<Part>::role;
  constexpr bool kIsReqPart =
      (kRole == DocPartRole::ReqFields || kRole == DocPartRole::ReqOverrides ||
       kRole == DocPartRole::HiddenReq || kRole == DocPartRole::ReqExtras);
  using Target =
      std::conditional_t<kIsReqPart, doc_payload_t<Proc>, doc_success_t<Proc>>;
  static_assert(
      !std::is_same_v<Target, NoDocPayload>,
      "rfl::proc_doc<Proc> request/response field part targets a missing "
      "Payload/Data or Success type (NoDocPayload); define Payload/Data or "
      "Success on Proc (or specialize rfl::DocProcedureTraits<Proc>).");
  if constexpr (kRole == DocPartRole::ReqFields) {
    validate_doc_fields_for_target<Target>(_part.items);
    _out.req_fields.data = _part.items;
  } else if constexpr (kRole == DocPartRole::RespFields) {
    validate_doc_fields_for_target<Target>(_part.items);
    _out.resp_fields.data = _part.items;
  } else if constexpr (kRole == DocPartRole::ReqOverrides) {
    validate_doc_fields_for_target<Target>(_part.items);
    _out.req_overrides.data = _part.items;
  } else if constexpr (kRole == DocPartRole::RespOverrides) {
    validate_doc_fields_for_target<Target>(_part.items);
    _out.resp_overrides.data = _part.items;
  } else if constexpr (kRole == DocPartRole::HiddenReq) {
    validate_doc_names_for_target<Target>(_part.items);
    _out.hidden_req.data = _part.items;
  } else if constexpr (kRole == DocPartRole::HiddenResp) {
    validate_doc_names_for_target<Target>(_part.items);
    _out.hidden_resp.data = _part.items;
  } else if constexpr (kRole == DocPartRole::ReqExtras) {
    validate_doc_extras_for_target<Target>(_part.items);
    _out.req_extras.data = _part.items;
  } else if constexpr (kRole == DocPartRole::RespExtras) {
    validate_doc_extras_for_target<Target>(_part.items);
    _out.resp_extras.data = _part.items;
  }
}

template <class Part>
inline constexpr bool is_valid_proc_part_v =
    requires { Part::is_rfl_doc_part; } &&
    (Part::role == DocPartRole::ReqFields ||
     Part::role == DocPartRole::RespFields ||
     Part::role == DocPartRole::ReqOverrides ||
     Part::role == DocPartRole::RespOverrides ||
     Part::role == DocPartRole::HiddenReq ||
     Part::role == DocPartRole::HiddenResp ||
     Part::role == DocPartRole::ReqExtras ||
     Part::role == DocPartRole::RespExtras);

template <class Entry>
consteval auto apply_type_part(Entry _acc) noexcept {
  return _acc;
}

template <class T, std::size_t _fields_n, class Extra, std::size_t _extras_n,
          bool _has_doc, bool _is_prov, std::size_t _n, class... Rest>
consteval auto apply_type_part(
    TypeDocEntry<T, _fields_n, Extra, _extras_n, _has_doc, _is_prov> _acc,
    const TaggedFieldDocsPart<DocPartRole::TypeFields, _n>& _part,
    Rest&&... _rest) noexcept {
  static_assert(_fields_n == 0 && !_is_prov,
                "Duplicate rfl::fields(...) or conflict with rfl::doc_provider "
                "in rfl::type_doc<T>.");
  validate_doc_fields_for_target<T>(_part.items);
  TypeDocEntry<T, _n, Extra, _extras_n, true, false> next{
      .description = _acc.description,
      .fields = {_part.items},
      .extras = _acc.extras,
      .provider = {}};
  return apply_type_part(next, std::forward<Rest>(_rest)...);
}

template <class T, std::size_t _fields_n, class Extra, std::size_t _extras_n,
          bool _has_doc, bool _is_prov, class NewExtra, std::size_t _n,
          class... Rest>
consteval auto apply_type_part(
    TypeDocEntry<T, _fields_n, Extra, _extras_n, _has_doc, _is_prov> _acc,
    const TaggedFieldExtrasPart<DocPartRole::TypeExtras, NewExtra, _n>& _part,
    Rest&&... _rest) noexcept {
  static_assert(_extras_n == 0,
                "Duplicate rfl::extras(...) in rfl::type_doc<T>.");
  validate_doc_extras_for_target<T>(_part.items);
  TypeDocEntry<T, _fields_n, NewExtra, _n, _has_doc, _is_prov> next{
      .description = _acc.description,
      .fields = _acc.fields,
      .extras = {_part.items},
      .provider = _acc.provider};
  return apply_type_part(next, std::forward<Rest>(_rest)...);
}

template <class T, std::size_t _fields_n, class Extra, std::size_t _extras_n,
          bool _has_doc, bool _is_prov, class... Rest>
consteval auto apply_type_part(
    TypeDocEntry<T, _fields_n, Extra, _extras_n, _has_doc, _is_prov> _acc,
    const DocProvider _provider, Rest&&... _rest) noexcept {
  static_assert(!_has_doc && _fields_n == 0,
                "rfl::doc_provider cannot be combined with inline description "
                "or rfl::fields(...) in rfl::type_doc<T>.");
  TypeDocEntry<T, 0, Extra, _extras_n, true, true> next{
      .description = {},
      .fields = {},
      .extras = _acc.extras,
      .provider = _provider};
  return apply_type_part(next, std::forward<Rest>(_rest)...);
}

}  // namespace internal

/// Constructs a compile-time procedure or event documentation entry for `Proc`
/// with extensible contract metadata `_meta` and any combination of checked
/// `rfl::req_fields`, `rfl::data_fields`, `rfl::resp_fields`,
/// `rfl::req_overrides`, `rfl::resp_overrides`, `rfl::hidden_req_fields`,
/// `rfl::hidden_resp_fields`, `rfl::req_extras`, and `rfl::resp_extras`.
template <class Proc, class Meta, class... Parts>
consteval auto proc_doc(Meta _meta, const Parts&... _parts) noexcept {
  using P = std::remove_cvref_t<Proc>;
  using M = std::remove_cvref_t<Meta>;
  using R = internal::DocPartRole;
  static_assert((internal::is_valid_proc_part_v<std::remove_cvref_t<Parts>> &&
                 ...),
                "Invalid part passed to rfl::proc_doc<Proc>.");
  static_assert(internal::count_parts_with_role_v<R::ReqFields, Parts...> <= 1,
                "Duplicate rfl::req_fields(...) / rfl::data_fields(...) in "
                "rfl::proc_doc<Proc>.");
  static_assert(internal::count_parts_with_role_v<R::RespFields, Parts...> <= 1,
                "Duplicate rfl::resp_fields(...) in rfl::proc_doc<Proc>.");
  static_assert(
      internal::count_parts_with_role_v<R::ReqOverrides, Parts...> <= 1,
      "Duplicate rfl::req_overrides(...) in rfl::proc_doc<Proc>.");
  static_assert(
      internal::count_parts_with_role_v<R::RespOverrides, Parts...> <= 1,
      "Duplicate rfl::resp_overrides(...) in rfl::proc_doc<Proc>.");
  static_assert(internal::count_parts_with_role_v<R::HiddenReq, Parts...> <= 1,
                "Duplicate rfl::hidden_req_fields(...) in rfl::proc_doc<Proc>.");
  static_assert(
      internal::count_parts_with_role_v<R::HiddenResp, Parts...> <= 1,
      "Duplicate rfl::hidden_resp_fields(...) in rfl::proc_doc<Proc>.");
  static_assert(internal::count_parts_with_role_v<R::ReqExtras, Parts...> <= 1,
                "Duplicate rfl::req_extras(...) in rfl::proc_doc<Proc>.");
  static_assert(internal::count_parts_with_role_v<R::RespExtras, Parts...> <= 1,
                "Duplicate rfl::resp_extras(...) in rfl::proc_doc<Proc>.");

  constexpr std::size_t kReqN =
      internal::part_array_count_v<R::ReqFields, Parts...>;
  constexpr std::size_t kRespN =
      internal::part_array_count_v<R::RespFields, Parts...>;
  constexpr std::size_t kReqOvN =
      internal::part_array_count_v<R::ReqOverrides, Parts...>;
  constexpr std::size_t kRespOvN =
      internal::part_array_count_v<R::RespOverrides, Parts...>;
  constexpr std::size_t kHidReqN =
      internal::part_array_count_v<R::HiddenReq, Parts...>;
  constexpr std::size_t kHidRespN =
      internal::part_array_count_v<R::HiddenResp, Parts...>;
  constexpr std::size_t kReqExN =
      internal::part_array_count_v<R::ReqExtras, Parts...>;
  constexpr std::size_t kRespExN =
      internal::part_array_count_v<R::RespExtras, Parts...>;
  constexpr bool kHasReq =
      internal::has_part_with_role_v<R::ReqFields, Parts...>;
  constexpr bool kHasResp =
      internal::has_part_with_role_v<R::RespFields, Parts...>;
  using ReqExtra =
      typename internal::FindPartExtraType<R::ReqExtras, internal::NoDocExtra,
                                           Parts...>::type;
  using RespExtra =
      typename internal::FindPartExtraType<R::RespExtras, internal::NoDocExtra,
                                           Parts...>::type;

  ProcDocEntry<P, M, kReqN, kRespN, kReqOvN, kRespOvN, kHidReqN, kHidRespN,
               ReqExtra, kReqExN, RespExtra, kRespExN, kHasReq, kHasResp>
      out{.meta = std::move(_meta)};
  (internal::assign_one_proc_part<P>(out, _parts), ...);
  return out;
}

/// Constructs a compile-time type/DTO documentation entry for `T` with struct
/// description `_description` and any combination of checked `rfl::fields(...)`
/// and `rfl::extras<Extra>(...)`.
template <class T, class... Parts>
consteval auto type_doc(const std::string_view _description,
                        Parts&&... _parts) noexcept {
  TypeDocEntry<std::remove_cvref_t<T>, 0, internal::NoDocExtra, 0, true, false>
      init{.description = _description};
  return internal::apply_type_part(init, std::forward<Parts>(_parts)...);
}

/// Constructs a compile-time type/DTO documentation entry for `T` from
/// `rfl::fields(...)`, `rfl::extras<Extra>(...)`, or `rfl::doc_provider(&fn)`.
template <class T, class FirstPart, class... RestParts>
  requires(!std::is_convertible_v<FirstPart, std::string_view>)
consteval auto type_doc(FirstPart&& _first, RestParts&&... _rest) noexcept {
  TypeDocEntry<std::remove_cvref_t<T>, 0, internal::NoDocExtra, 0, false, false>
      init{};
  return internal::apply_type_part(init, std::forward<FirstPart>(_first),
                                   std::forward<RestParts>(_rest)...);
}

/// Constructs a standalone checked field-extras entry for `T` (without
/// defining type-level prose for `T`).
template <class T, class Extra, std::size_t _n>
consteval auto extras_doc(
    const internal::TaggedFieldExtrasPart<internal::DocPartRole::TypeExtras,
                                          Extra, _n>& _part) noexcept {
  internal::validate_doc_extras_for_target<std::remove_cvref_t<T>>(_part.items);
  return TypeDocEntry<std::remove_cvref_t<T>, 0, Extra, _n, false, false>{
      .extras = {_part.items}};
}

/// Section-scoped helper binding an extensible contract `Meta` type, a
/// section/category defaults functor `DefaultsFn`, and an optional default
/// per-field `Extra` type so category files can use concise braced designated
/// initializers (`d.proc<Proc>({.description = "..."}, ...)`) without repeating
/// `.category = "..."` or template arguments.
template <class Meta, class DefaultsFn = internal::IdentityDocDefaults,
          class DefaultExtra = internal::NoDocExtra>
struct DocSectionBuilder {
  using MetaType = Meta;
  using DefaultsType = DefaultsFn;
  using ExtraType = DefaultExtra;

  DefaultsFn defaults{};

  template <class Proc, class... Parts>
  consteval auto proc(Meta _meta, Parts&&... _parts) const noexcept {
    return proc_doc<Proc>(defaults(std::move(_meta)),
                          std::forward<Parts>(_parts)...);
  }

  template <class T, class... Parts>
  consteval auto type(const std::string_view _description,
                      Parts&&... _parts) const noexcept {
    return type_doc<T>(_description, std::forward<Parts>(_parts)...);
  }

  template <class T, class FirstPart, class... RestParts>
    requires(!std::is_convertible_v<FirstPart, std::string_view>)
  consteval auto type(FirstPart&& _first, RestParts&&... _rest) const noexcept {
    return type_doc<T>(std::forward<FirstPart>(_first),
                       std::forward<RestParts>(_rest)...);
  }

  template <std::size_t _n>
    requires(!std::is_same_v<DefaultExtra, internal::NoDocExtra>)
  static consteval auto extras(const DefaultExtra (&_items)[_n]) noexcept {
    return rfl::extras<DefaultExtra>(_items);
  }

  template <std::size_t _n>
    requires(!std::is_same_v<DefaultExtra, internal::NoDocExtra>)
  static consteval auto req_extras(const DefaultExtra (&_items)[_n]) noexcept {
    return rfl::req_extras<DefaultExtra>(_items);
  }

  template <std::size_t _n>
    requires(!std::is_same_v<DefaultExtra, internal::NoDocExtra>)
  static consteval auto resp_extras(const DefaultExtra (&_items)[_n]) noexcept {
    return rfl::resp_extras<DefaultExtra>(_items);
  }

  template <class T, std::size_t _n>
    requires(!std::is_same_v<DefaultExtra, internal::NoDocExtra>)
  static consteval auto extras_for(const DefaultExtra (&_items)[_n]) noexcept {
    return extras_doc<T>(rfl::extras<DefaultExtra>(_items));
  }
};

/// Creates a `DocSectionBuilder<Meta, DefaultsFn, DefaultExtra>` for compact
/// category/section documentation files.
template <class Meta, class DefaultExtra = internal::NoDocExtra,
          class DefaultsFn = internal::IdentityDocDefaults>
consteval DocSectionBuilder<Meta, std::remove_cvref_t<DefaultsFn>, DefaultExtra>
doc_builder(DefaultsFn&& _defaults = {}) noexcept {
  return DocSectionBuilder<Meta, std::remove_cvref_t<DefaultsFn>, DefaultExtra>{
      .defaults = std::forward<DefaultsFn>(_defaults)};
}

namespace internal {

template <class T>
struct IsDocEntryTrait : std::false_type {};

template <class Proc, class Meta, std::size_t _req_n, std::size_t _resp_n,
          std::size_t _req_ov_n, std::size_t _resp_ov_n, std::size_t _hid_req_n,
          std::size_t _hid_resp_n, class ReqExtra, std::size_t _req_ex_n,
          class RespExtra, std::size_t _resp_ex_n, bool _has_req,
          bool _has_resp>
struct IsDocEntryTrait<ProcDocEntry<
    Proc, Meta, _req_n, _resp_n, _req_ov_n, _resp_ov_n, _hid_req_n, _hid_resp_n,
    ReqExtra, _req_ex_n, RespExtra, _resp_ex_n, _has_req, _has_resp>>
    : std::true_type {};

template <class T, std::size_t _fields_n, class Extra, std::size_t _extras_n,
          bool _has_doc, bool _is_prov>
struct IsDocEntryTrait<
    TypeDocEntry<T, _fields_n, Extra, _extras_n, _has_doc, _is_prov>>
    : std::true_type {};

template <class T>
inline constexpr bool is_doc_entry_v =
    IsDocEntryTrait<std::remove_cvref_t<T>>::value;

// Key tags & O(1) split base-class deduction maps (zero linear overload scans
// and zero dummy base classes for unused entries).
template <class T, class Extra>
struct DocExtrasKeyTag {};

enum class DocOrigin {
  Proc,
  TypeDoc,
  ProcReqDoc,
  ProcRespDoc,
  TypeExtras,
  ProcReqExtras,
  ProcRespExtras,
};

template <class Section, std::size_t _entry_idx, DocOrigin _origin>
struct DocLocator {
  using SectionType = Section;
  static constexpr std::size_t entry_index = _entry_idx;
  static constexpr DocOrigin origin = _origin;
};

struct NoDocLocator {};

template <class Key, class Locator>
struct DocKeySlot {};

template <class Key, class Locator>
consteval Locator rfl_deduce_doc_slot(
    const DocKeySlot<Key, Locator>*) noexcept {
  return {};
}

template <class Map, class Key>
inline constexpr bool map_has_unique_key_v =
    requires { rfl_deduce_doc_slot<Key>(static_cast<const Map*>(nullptr)); };

template <bool _enabled, class Key, class Locator>
struct MaybeDocKeySlot {};

template <class Key, class Locator>
struct MaybeDocKeySlot<true, Key, Locator> : DocKeySlot<Key, Locator> {};

template <std::size_t _idx, class Entry>
struct DocSectionStorageLeaf {
  Entry entry;
};

template <class Seq, class... Entries>
struct DocSectionStorage;

template <std::size_t... _is, class... Entries>
struct DocSectionStorage<std::index_sequence<_is...>, Entries...>
    : DocSectionStorageLeaf<_is, Entries>... {
  template <std::size_t _i, class E>
  static constexpr const E& get_leaf(
      const DocSectionStorageLeaf<_i, E>& _leaf) noexcept {
    return _leaf.entry;
  }

  template <std::size_t _i>
  constexpr const auto& entry_at() const noexcept {
    return get_leaf<_i>(*this);
  }
};

// Per-entry active bindings, partitioned into three independent maps so Proc,
// Type, and Extras lookups never scan unrelated entries.
template <class Section, std::size_t _idx, class Entry>
struct EntryProcSlot {};

template <class Section, std::size_t _idx, class Proc, class Meta,
          std::size_t _req_n, std::size_t _resp_n, std::size_t _req_ov_n,
          std::size_t _resp_ov_n, std::size_t _hid_req_n,
          std::size_t _hid_resp_n, class ReqExtra, std::size_t _req_ex_n,
          class RespExtra, std::size_t _resp_ex_n, bool _has_req,
          bool _has_resp>
struct EntryProcSlot<
    Section, _idx,
    ProcDocEntry<Proc, Meta, _req_n, _resp_n, _req_ov_n, _resp_ov_n, _hid_req_n,
                 _hid_resp_n, ReqExtra, _req_ex_n, RespExtra, _resp_ex_n,
                 _has_req, _has_resp>>
    : DocKeySlot<Proc, DocLocator<Section, _idx, DocOrigin::Proc>> {};

template <class Section, std::size_t _idx, class Entry>
struct EntryTypeSlots {};

template <class Section, std::size_t _idx, class Proc, class Meta,
          std::size_t _req_n, std::size_t _resp_n, std::size_t _req_ov_n,
          std::size_t _resp_ov_n, std::size_t _hid_req_n,
          std::size_t _hid_resp_n, class ReqExtra, std::size_t _req_ex_n,
          class RespExtra, std::size_t _resp_ex_n, bool _has_req,
          bool _has_resp>
struct EntryTypeSlots<
    Section, _idx,
    ProcDocEntry<Proc, Meta, _req_n, _resp_n, _req_ov_n, _resp_ov_n, _hid_req_n,
                 _hid_resp_n, ReqExtra, _req_ex_n, RespExtra, _resp_ex_n,
                 _has_req, _has_resp>>
    : MaybeDocKeySlot<_has_req &&
                          !std::is_same_v<doc_payload_t<Proc>, NoDocPayload>,
                      doc_payload_t<Proc>,
                      DocLocator<Section, _idx, DocOrigin::ProcReqDoc>>,
      MaybeDocKeySlot<_has_resp &&
                          !std::is_same_v<doc_success_t<Proc>, NoDocPayload>,
                      doc_success_t<Proc>,
                      DocLocator<Section, _idx, DocOrigin::ProcRespDoc>> {};

template <class Section, std::size_t _idx, class T, std::size_t _fields_n,
          class Extra, std::size_t _extras_n, bool _has_doc, bool _is_prov>
struct EntryTypeSlots<
    Section, _idx,
    TypeDocEntry<T, _fields_n, Extra, _extras_n, _has_doc, _is_prov>>
    : MaybeDocKeySlot<_has_doc, T,
                      DocLocator<Section, _idx, DocOrigin::TypeDoc>> {};

template <class Section, std::size_t _idx, class Entry>
struct EntryExtrasSlots {};

template <class Section, std::size_t _idx, class Proc, class Meta,
          std::size_t _req_n, std::size_t _resp_n, std::size_t _req_ov_n,
          std::size_t _resp_ov_n, std::size_t _hid_req_n,
          std::size_t _hid_resp_n, class ReqExtra, std::size_t _req_ex_n,
          class RespExtra, std::size_t _resp_ex_n, bool _has_req,
          bool _has_resp>
struct EntryExtrasSlots<
    Section, _idx,
    ProcDocEntry<Proc, Meta, _req_n, _resp_n, _req_ov_n, _resp_ov_n, _hid_req_n,
                 _hid_resp_n, ReqExtra, _req_ex_n, RespExtra, _resp_ex_n,
                 _has_req, _has_resp>>
    : MaybeDocKeySlot<(_req_ex_n > 0) &&
                          !std::is_same_v<doc_payload_t<Proc>, NoDocPayload>,
                      DocExtrasKeyTag<doc_payload_t<Proc>, ReqExtra>,
                      DocLocator<Section, _idx, DocOrigin::ProcReqExtras>>,
      MaybeDocKeySlot<(_resp_ex_n > 0) &&
                          !std::is_same_v<doc_success_t<Proc>, NoDocPayload>,
                      DocExtrasKeyTag<doc_success_t<Proc>, RespExtra>,
                      DocLocator<Section, _idx, DocOrigin::ProcRespExtras>> {};

template <class Section, std::size_t _idx, class T, std::size_t _fields_n,
          class Extra, std::size_t _extras_n, bool _has_doc, bool _is_prov>
struct EntryExtrasSlots<
    Section, _idx,
    TypeDocEntry<T, _fields_n, Extra, _extras_n, _has_doc, _is_prov>>
    : MaybeDocKeySlot<(_extras_n > 0), DocExtrasKeyTag<T, Extra>,
                      DocLocator<Section, _idx, DocOrigin::TypeExtras>> {};

template <class Entry>
consteval bool entry_has_type_doc() noexcept {
  if constexpr (Entry::is_rfl_proc_doc_entry) {
    return Entry::has_req_fields || Entry::has_resp_fields;
  } else {
    return Entry::has_type_doc;
  }
}

template <class Entry>
consteval bool entry_has_extras() noexcept {
  if constexpr (Entry::is_rfl_proc_doc_entry) {
    return Entry::req_extra_count > 0 || Entry::resp_extra_count > 0;
  } else {
    return Entry::extra_count > 0;
  }
}

template <bool _non_empty, class Section, class SectionStorage, class Seq>
struct SectionProcMapImpl {
  static constexpr bool kNonEmpty = false;
};

template <class Section, class... Entries, std::size_t... _is>
struct SectionProcMapImpl<
    true, Section, DocSectionStorage<std::index_sequence<_is...>, Entries...>,
    std::index_sequence<_is...>> : EntryProcSlot<Section, _is, Entries>... {
  static constexpr bool kNonEmpty = true;
};

template <bool _non_empty, class Section, class SectionStorage, class Seq>
struct SectionTypeMapImpl {
  static constexpr bool kNonEmpty = false;
};

template <class Section, class... Entries, std::size_t... _is>
struct SectionTypeMapImpl<
    true, Section, DocSectionStorage<std::index_sequence<_is...>, Entries...>,
    std::index_sequence<_is...>> : EntryTypeSlots<Section, _is, Entries>... {
  static constexpr bool kNonEmpty = true;
};

template <bool _non_empty, class Section, class SectionStorage, class Seq>
struct SectionExtrasMapImpl {
  static constexpr bool kNonEmpty = false;
};

template <class Section, class... Entries, std::size_t... _is>
struct SectionExtrasMapImpl<
    true, Section, DocSectionStorage<std::index_sequence<_is...>, Entries...>,
    std::index_sequence<_is...>> : EntryExtrasSlots<Section, _is, Entries>... {
  static constexpr bool kNonEmpty = true;
};

template <class Section>
struct SectionKeyMaps {
  using SectionType = std::remove_cvref_t<decltype(Section::entries)>;
  using StorageType = typename SectionType::StorageType;
  using Seq = std::make_index_sequence<SectionType::entry_count>;
  using ProcMap =
      SectionProcMapImpl<SectionType::has_any_procs, Section, StorageType, Seq>;
  using TypeMap =
      SectionTypeMapImpl<SectionType::has_any_types, Section, StorageType, Seq>;
  using ExtrasMap = SectionExtrasMapImpl<SectionType::has_any_extras, Section,
                                         StorageType, Seq>;
};

template <class ProcMap, class TypeMap, class ExtrasMap, class Entry,
          bool _cross_section>
struct ValidateEntryUnique {
  static constexpr bool ok = true;
};

template <class ProcMap, class TypeMap, class ExtrasMap, class Proc, class Meta,
          std::size_t _req_n, std::size_t _resp_n, std::size_t _req_ov_n,
          std::size_t _resp_ov_n, std::size_t _hid_req_n,
          std::size_t _hid_resp_n, class ReqExtra, std::size_t _req_ex_n,
          class RespExtra, std::size_t _resp_ex_n, bool _has_req,
          bool _has_resp, bool _cross_section>
struct ValidateEntryUnique<
    ProcMap, TypeMap, ExtrasMap,
    ProcDocEntry<Proc, Meta, _req_n, _resp_n, _req_ov_n, _resp_ov_n, _hid_req_n,
                 _hid_resp_n, ReqExtra, _req_ex_n, RespExtra, _resp_ex_n,
                 _has_req, _has_resp>,
    _cross_section> {
  static_assert(
      !(_has_req && _has_resp &&
        std::is_same_v<doc_payload_t<Proc>, doc_success_t<Proc>>),
      "rfl::proc_doc<Proc> cannot set both rfl::req_fields and "
      "rfl::resp_fields when Payload and Success are the same DTO type.");
  static_assert(
      !(_req_ex_n > 0 && _resp_ex_n > 0 &&
        std::is_same_v<doc_payload_t<Proc>, doc_success_t<Proc>> &&
        std::is_same_v<ReqExtra, RespExtra>),
      "Duplicate field extras for the same DTO type in rfl::proc_doc<Proc>.");
  static_assert(
      _cross_section || map_has_unique_key_v<ProcMap, Proc>,
      "Duplicate procedure/event entry in rfl::doc_section.");
  static_assert(
      !_cross_section || map_has_unique_key_v<ProcMap, Proc>,
      "Duplicate procedure/event documentation across rfl::DocCatalog "
      "sections.");
  static_assert(
      _cross_section || !_has_req ||
          map_has_unique_key_v<TypeMap, doc_payload_t<Proc>>,
      "Duplicate DTO documentation for Proc::Payload in rfl::doc_section. For "
      "procedures sharing a DTO, use rfl::req_overrides instead of "
      "rfl::req_fields.");
  static_assert(
      !_cross_section || !_has_req ||
          map_has_unique_key_v<TypeMap, doc_payload_t<Proc>>,
      "Duplicate DTO documentation for Proc::Payload across rfl::DocCatalog "
      "sections. For procedures sharing a DTO, use rfl::req_overrides instead "
      "of rfl::req_fields.");
  static_assert(
      _cross_section || !_has_resp ||
          map_has_unique_key_v<TypeMap, doc_success_t<Proc>>,
      "Duplicate DTO documentation for Proc::Success in rfl::doc_section. For "
      "procedures sharing a DTO, use rfl::resp_overrides instead of "
      "rfl::resp_fields.");
  static_assert(
      !_cross_section || !_has_resp ||
          map_has_unique_key_v<TypeMap, doc_success_t<Proc>>,
      "Duplicate DTO documentation for Proc::Success across rfl::DocCatalog "
      "sections. For procedures sharing a DTO, use rfl::resp_overrides instead "
      "of rfl::resp_fields.");
  static_assert(
      _cross_section || _req_ex_n == 0 ||
          map_has_unique_key_v<ExtrasMap,
                               DocExtrasKeyTag<doc_payload_t<Proc>, ReqExtra>>,
      "Duplicate field extras for (Proc::Payload, Extra) in rfl::doc_section.");
  static_assert(
      !_cross_section || _req_ex_n == 0 ||
          map_has_unique_key_v<ExtrasMap,
                               DocExtrasKeyTag<doc_payload_t<Proc>, ReqExtra>>,
      "Duplicate field extras for (Proc::Payload, Extra) across "
      "rfl::DocCatalog sections.");
  static_assert(
      _cross_section || _resp_ex_n == 0 ||
          map_has_unique_key_v<ExtrasMap,
                               DocExtrasKeyTag<doc_success_t<Proc>, RespExtra>>,
      "Duplicate field extras for (Proc::Success, Extra) in rfl::doc_section.");
  static_assert(
      !_cross_section || _resp_ex_n == 0 ||
          map_has_unique_key_v<ExtrasMap,
                               DocExtrasKeyTag<doc_success_t<Proc>, RespExtra>>,
      "Duplicate field extras for (Proc::Success, Extra) across "
      "rfl::DocCatalog sections.");
  static constexpr bool ok = true;
};

template <class ProcMap, class TypeMap, class ExtrasMap, class T,
          std::size_t _fields_n, class Extra, std::size_t _extras_n,
          bool _has_doc, bool _is_prov, bool _cross_section>
struct ValidateEntryUnique<
    ProcMap, TypeMap, ExtrasMap,
    TypeDocEntry<T, _fields_n, Extra, _extras_n, _has_doc, _is_prov>,
    _cross_section> {
  static_assert(
      _cross_section || !_has_doc || map_has_unique_key_v<TypeMap, T>,
      "Duplicate type documentation entry in rfl::doc_section.");
  static_assert(
      !_cross_section || !_has_doc || map_has_unique_key_v<TypeMap, T>,
      "Duplicate type documentation across rfl::DocCatalog sections.");
  static_assert(
      _cross_section || _extras_n == 0 ||
          map_has_unique_key_v<ExtrasMap, DocExtrasKeyTag<T, Extra>>,
      "Duplicate field extras entry for (Type, Extra) in rfl::doc_section.");
  static_assert(
      !_cross_section || _extras_n == 0 ||
          map_has_unique_key_v<ExtrasMap, DocExtrasKeyTag<T, Extra>>,
      "Duplicate field extras for (Type, Extra) across rfl::DocCatalog "
      "sections.");
  static constexpr bool ok = true;
};

template <class Entry, class DefaultsFn>
consteval auto apply_defaults_to_entry(const DefaultsFn& _defaults,
                                       Entry _entry) noexcept {
  if constexpr (Entry::is_rfl_proc_doc_entry) {
    _entry.meta = _defaults(std::move(_entry.meta));
  }
  return _entry;
}

template <std::size_t _sec_idx, class Base>
struct IndexedSectionMapBase : Base {};

template <class Seq, class... Sections>
struct CatalogProcMapImpl;

template <std::size_t... _is, class... Sections>
struct CatalogProcMapImpl<std::index_sequence<_is...>, Sections...>
    : IndexedSectionMapBase<_is, typename SectionKeyMaps<Sections>::ProcMap>... {
  static constexpr bool kNonEmpty =
      (false || ... || SectionKeyMaps<Sections>::ProcMap::kNonEmpty);
};

template <class Seq, class... Sections>
struct CatalogTypeMapImpl;

template <std::size_t... _is, class... Sections>
struct CatalogTypeMapImpl<std::index_sequence<_is...>, Sections...>
    : IndexedSectionMapBase<_is, typename SectionKeyMaps<Sections>::TypeMap>... {
  static constexpr bool kNonEmpty =
      (false || ... || SectionKeyMaps<Sections>::TypeMap::kNonEmpty);
};

template <class Seq, class... Sections>
struct CatalogExtrasMapImpl;

template <std::size_t... _is, class... Sections>
struct CatalogExtrasMapImpl<std::index_sequence<_is...>, Sections...>
    : IndexedSectionMapBase<_is,
                            typename SectionKeyMaps<Sections>::ExtrasMap>... {
  static constexpr bool kNonEmpty =
      (false || ... || SectionKeyMaps<Sections>::ExtrasMap::kNonEmpty);
};

template <class ProcMap, class TypeMap, class ExtrasMap, class SectionStorage>
struct ValidateCatalogSectionEntries;

template <class ProcMap, class TypeMap, class ExtrasMap, std::size_t... _is,
          class... Entries>
struct ValidateCatalogSectionEntries<
    ProcMap, TypeMap, ExtrasMap,
    DocSectionStorage<std::index_sequence<_is...>, Entries...>> {
  static constexpr bool ok =
      (true && ... &&
       ValidateEntryUnique<ProcMap, TypeMap, ExtrasMap, Entries, true>::ok);
};

template <class T>
struct IsDocStdTuple : std::false_type {};

template <class... Ts>
struct IsDocStdTuple<std::tuple<Ts...>> : std::true_type {};

template <class T>
struct DocProcListTraits {
  using TupleType = std::tuple<T>;
};

template <class... Ts>
struct DocProcListTraits<std::tuple<Ts...>> {
  using TupleType = std::tuple<Ts...>;
};

template <class Group>
  requires(!IsDocStdTuple<Group>::value &&
           requires { typename Group::Procedures; })
struct DocProcListTraits<Group>
    : DocProcListTraits<typename Group::Procedures> {};

// Minimal per-slot static constexpr holders so runtime pointers/spans
// (e.g. `&Catalog::proc_meta<P>()`, `req_overrides<P>()`) never ODR-use the
// entire parent `Section::entries` aggregate (keeping consteval-only
// req_fields/resp_fields out of `.data.rel.ro` with zero wasted relocations).
template <class Section, std::size_t _idx>
struct DocProcMetaHolder {
  static constexpr auto value =
      Section::entries.template entry_at<_idx>().meta;
};

template <class Section, std::size_t _idx>
struct DocReqOverridesHolder {
  static constexpr auto value =
      Section::entries.template entry_at<_idx>().req_overrides;
};

template <class Section, std::size_t _idx>
struct DocRespOverridesHolder {
  static constexpr auto value =
      Section::entries.template entry_at<_idx>().resp_overrides;
};

template <class Section, std::size_t _idx>
struct DocHiddenReqHolder {
  static constexpr auto value =
      Section::entries.template entry_at<_idx>().hidden_req;
};

template <class Section, std::size_t _idx>
struct DocHiddenRespHolder {
  static constexpr auto value =
      Section::entries.template entry_at<_idx>().hidden_resp;
};

template <class Section, std::size_t _idx, DocOrigin _origin>
struct DocExtrasHolder {
  static constexpr auto value = []() consteval {
    const auto& entry = Section::entries.template entry_at<_idx>();
    if constexpr (_origin == DocOrigin::TypeExtras) {
      return entry.extras;
    } else if constexpr (_origin == DocOrigin::ProcReqExtras) {
      return entry.req_extras;
    } else {
      return entry.resp_extras;
    }
  }();
};

template <class Extra>
constexpr std::optional<Extra> find_extra_in_span(
    const std::span<const Extra> _entries, const std::string_view _wire_name,
    const std::string_view _raw_name,
    const std::span<const FieldWireMeta> _wire_meta,
    const std::span<const FieldMeta> _legacy_meta) noexcept {
  if constexpr (!HasAutoDocExtraFieldName<Extra>) {
    (void)_entries;
    (void)_wire_name;
    (void)_raw_name;
    (void)_wire_meta;
    (void)_legacy_meta;
    return std::nullopt;
  } else {
    for (const auto& entry : _entries) {
      const std::string_view key = extract_doc_extra_field_name(entry);
      const auto mapped = lookup_wire_rename(key, _wire_meta, _legacy_meta);
      if (!mapped.empty()) {
        if (mapped == _wire_name && (_raw_name.empty() || key == _raw_name)) {
          return entry;
        }
      } else if (key == _wire_name) {
        return entry;
      }
    }
    if (!_raw_name.empty()) {
      for (const auto& entry : _entries) {
        if (extract_doc_extra_field_name(entry) == _raw_name) {
          return entry;
        }
      }
    }
    return std::nullopt;
  }
}

}  // namespace internal

/// Compile-time storage for a category/section of procedure, event, and type
/// documentation entries produced by `rfl::doc_section(...)`.
template <class... Entries>
struct DocSection {
  static_assert((internal::is_doc_entry_v<Entries> && ...),
                "All arguments to rfl::doc_section(...) must be produced by "
                "rfl::proc_doc, rfl::type_doc, rfl::extras_doc, or "
                "DocSectionBuilder.");

  using Seq = std::make_index_sequence<sizeof...(Entries)>;
  using StorageType = internal::DocSectionStorage<Seq, Entries...>;
  static constexpr std::size_t entry_count = sizeof...(Entries);
  static constexpr std::size_t proc_count =
      (std::size_t{0} + ... +
       (Entries::is_rfl_proc_doc_entry ? std::size_t{1} : std::size_t{0}));
  static constexpr bool has_any_procs = (proc_count > 0);
  static constexpr bool has_any_types =
      (false || ... || internal::entry_has_type_doc<Entries>());
  static constexpr bool has_any_extras =
      (false || ... || internal::entry_has_extras<Entries>());

  using SelfProcMap =
      internal::SectionProcMapImpl<has_any_procs, void, StorageType, Seq>;
  using SelfTypeMap =
      internal::SectionTypeMapImpl<has_any_types, void, StorageType, Seq>;
  using SelfExtrasMap =
      internal::SectionExtrasMapImpl<has_any_extras, void, StorageType, Seq>;

  static_assert(
      (true && ... &&
       internal::ValidateEntryUnique<SelfProcMap, SelfTypeMap, SelfExtrasMap,
                                     Entries, false>::ok),
      "Duplicate documentation keys inside rfl::doc_section.");

  StorageType storage;

  template <std::size_t _i>
  constexpr const auto& entry_at() const noexcept {
    return storage.template entry_at<_i>();
  }
};

namespace internal {

template <std::size_t... _is, class... Entries>
consteval DocSectionStorage<std::index_sequence<_is...>,
                            std::remove_cvref_t<Entries>...>
make_doc_section_storage(std::index_sequence<_is...>,
                         Entries&&... _entries) noexcept {
  return {DocSectionStorageLeaf<_is, std::remove_cvref_t<Entries>>{
      std::forward<Entries>(_entries)}...};
}

}  // namespace internal

/// Builds a compile-time `DocSection` from procedure, event, and type entries.
template <class... Entries>
  requires(sizeof...(Entries) > 0 && (internal::is_doc_entry_v<Entries> && ...))
consteval DocSection<std::remove_cvref_t<Entries>...> doc_section(
    Entries&&... _entries) noexcept {
  return DocSection<std::remove_cvref_t<Entries>...>{
      .storage = internal::make_doc_section_storage(
          std::make_index_sequence<sizeof...(Entries)>{},
          std::forward<Entries>(_entries)...)};
}

/// Builds a compile-time `DocSection`, applying a section/category defaults
/// functor `_defaults` to every `ProcDocEntry`'s metadata.
template <class DefaultsFn, class... Entries>
  requires(!internal::is_doc_entry_v<DefaultsFn> && sizeof...(Entries) > 0 &&
           (internal::is_doc_entry_v<Entries> && ...))
consteval auto doc_section(const DefaultsFn& _defaults,
                           Entries&&... _entries) noexcept {
  return doc_section(internal::apply_defaults_to_entry(
      _defaults, std::forward<Entries>(_entries))...);
}

/// Composes exporter-only `DocSection` structs into a single O(1)-lookup
/// compile-time catalog compatible with `rfl::CatalogDocs<MyCatalog>`,
/// `rfl::CatalogDocsOnly<MyCatalog>`, `rfl::for_each_field`,
/// `rfl::json::to_schema`, and `rfl::rpc::to_manifest`.
///
/// Each `Section` must expose `static constexpr auto entries = rfl::doc_section(...);`.
///
/// Usage:
/// ```cpp
/// struct MyCatalog : rfl::DocCatalog<GeneralDocs, InputsDocs, ScenesDocs> {};
/// ```
template <class... Sections>
struct DocCatalog {
 private:
  using SectionSeq = std::make_index_sequence<sizeof...(Sections)>;
  using ProcMap = internal::CatalogProcMapImpl<SectionSeq, Sections...>;
  using TypeMap = internal::CatalogTypeMapImpl<SectionSeq, Sections...>;
  using ExtrasMap = internal::CatalogExtrasMapImpl<SectionSeq, Sections...>;

  template <class Proc>
  static consteval std::size_t proc_section_count() noexcept {
    return (std::size_t{0} + ... +
            (internal::map_has_unique_key_v<
                 typename internal::SectionKeyMaps<Sections>::ProcMap, Proc>
                 ? std::size_t{1}
                 : std::size_t{0}));
  }

  template <class T>
  static consteval std::size_t type_section_count() noexcept {
    return (std::size_t{0} + ... +
            (internal::map_has_unique_key_v<
                 typename internal::SectionKeyMaps<Sections>::TypeMap, T>
                 ? std::size_t{1}
                 : std::size_t{0}));
  }

  template <class T, class Extra>
  static consteval std::size_t extras_section_count() noexcept {
    using Tag = internal::DocExtrasKeyTag<T, Extra>;
    return (std::size_t{0} + ... +
            (internal::map_has_unique_key_v<
                 typename internal::SectionKeyMaps<Sections>::ExtrasMap, Tag>
                 ? std::size_t{1}
                 : std::size_t{0}));
  }

  template <class Proc>
  static consteval auto try_locate_proc() noexcept {
    if constexpr (!ProcMap::kNonEmpty) {
      return internal::NoDocLocator{};
    } else if constexpr (internal::map_has_unique_key_v<ProcMap, Proc>) {
      return internal::rfl_deduce_doc_slot<Proc>(
          static_cast<const ProcMap*>(nullptr));
    } else {
      static_assert(
          proc_section_count<Proc>() == 0,
          "Duplicate procedure/event documentation across rfl::DocCatalog "
          "sections.");
      return internal::NoDocLocator{};
    }
  }

  template <class T>
  static consteval auto try_locate_type() noexcept {
    if constexpr (!TypeMap::kNonEmpty) {
      return internal::NoDocLocator{};
    } else if constexpr (internal::map_has_unique_key_v<TypeMap, T>) {
      return internal::rfl_deduce_doc_slot<T>(
          static_cast<const TypeMap*>(nullptr));
    } else {
      static_assert(
          type_section_count<T>() == 0,
          "Duplicate DTO documentation across rfl::DocCatalog sections. For "
          "procedures sharing a DTO, use rfl::req_overrides / "
          "rfl::resp_overrides instead of rfl::req_fields / rfl::resp_fields.");
      return internal::NoDocLocator{};
    }
  }

  template <class T, class Extra>
  static consteval auto try_locate_extras() noexcept {
    using Tag = internal::DocExtrasKeyTag<T, Extra>;
    if constexpr (!ExtrasMap::kNonEmpty) {
      return internal::NoDocLocator{};
    } else if constexpr (internal::map_has_unique_key_v<ExtrasMap, Tag>) {
      return internal::rfl_deduce_doc_slot<Tag>(
          static_cast<const ExtrasMap*>(nullptr));
    } else {
      static_assert(
          extras_section_count<T, Extra>() == 0,
          "Duplicate field extras for (Type, Extra) across rfl::DocCatalog "
          "sections.");
      return internal::NoDocLocator{};
    }
  }

  template <class T, class Extra>
  static constexpr std::optional<Extra> find_direct_extra(
      const std::string_view _wire_name,
      const std::string_view _raw_name) noexcept {
    using Raw = std::remove_cvref_t<T>;
    using Fallback = internal::metadata_fallback_target_t<Raw>;
    const auto direct_span = field_extras<Raw, Extra>();
    if (!direct_span.empty()) {
      std::span<const FieldWireMeta> wm{};
      if constexpr (has_wire_metadata_v<Raw>) {
        wm = rfl::wire_metadata<Raw>();
      }
      std::span<const FieldMeta> lm{};
      if constexpr (internal::LegacyMetaFieldTraitSummary<Raw>::has_renames ||
                    internal::LegacyMetaFieldTraitSummary<Fallback>::has_renames) {
        lm = internal::get_constexpr_field_metadata_with_fallback<Raw>();
      }
      if (const auto hit = internal::find_extra_in_span(direct_span, _wire_name,
                                                        _raw_name, wm, lm);
          hit.has_value()) {
        return hit;
      }
      const auto alias = internal::resolve_field_raw_alias_by_name<Raw>(
          _wire_name, _raw_name, wm, lm);
      if (!alias.empty() && alias != _raw_name) {
        if (const auto hit = internal::find_extra_in_span(
                direct_span, _wire_name, alias, wm, lm);
            hit.has_value()) {
          return hit;
        }
      }
    }
    if constexpr (!std::is_same_v<Raw, Fallback>) {
      const auto fb_span = field_extras<Fallback, Extra>();
      if (!fb_span.empty()) {
        std::span<const FieldWireMeta> wm{};
        if constexpr (has_wire_metadata_v<Fallback>) {
          wm = rfl::wire_metadata<Fallback>();
        }
        std::span<const FieldMeta> lm{};
        if constexpr (
            internal::LegacyMetaFieldTraitSummary<Fallback>::has_renames) {
          lm = internal::get_constexpr_field_metadata_with_fallback<Fallback>();
        }
        if (const auto hit = internal::find_extra_in_span(fb_span, _wire_name,
                                                          _raw_name, wm, lm);
            hit.has_value()) {
          return hit;
        }
        const auto alias = internal::resolve_field_raw_alias_by_name<Fallback>(
            _wire_name, _raw_name, wm, lm);
        if (!alias.empty() && alias != _raw_name) {
          if (const auto hit = internal::find_extra_in_span(
                  fb_span, _wire_name, alias, wm, lm);
              hit.has_value()) {
            return hit;
          }
        }
      }
    }
    return std::nullopt;
  }

  template <class Extra>
  static constexpr std::optional<Extra> find_flattened_extra_list(
      internal::MemberTypeList<>, const std::string_view,
      const std::string_view) noexcept {
    return std::nullopt;
  }

  template <class Extra, class Head, class... Tail>
  static constexpr std::optional<Extra> find_flattened_extra_list(
      internal::MemberTypeList<Head, Tail...>,
      const std::string_view _wire_name,
      const std::string_view _raw_name) noexcept {
    using CleanHead = std::remove_cvref_t<Head>;
    if constexpr (internal::is_flatten_field<CleanHead>::value) {
      using Sub = std::remove_cvref_t<
          std::remove_pointer_t<typename CleanHead::Type>>;
      if (const auto hit =
              find_field_extra<Sub, Extra>(_wire_name, _raw_name);
          hit.has_value()) {
        return hit;
      }
    }
    return find_flattened_extra_list<Extra>(internal::MemberTypeList<Tail...>{},
                                            _wire_name, _raw_name);
  }

 public:
  static constexpr std::size_t section_count = sizeof...(Sections);
  static constexpr std::size_t total_entry_count =
      (std::size_t{0} + ... +
       std::remove_cvref_t<decltype(Sections::entries)>::entry_count);
  static constexpr std::size_t total_proc_count =
      (std::size_t{0} + ... +
       std::remove_cvref_t<decltype(Sections::entries)>::proc_count);

  /// Verifies at compile time that no procedure, type, or (type, extra) key is
  /// duplicated across any sections of this catalog.
  static consteval bool validate_unique_keys() noexcept {
    return (true && ... &&
            internal::ValidateCatalogSectionEntries<
                ProcMap, TypeMap, ExtrasMap,
                typename internal::SectionKeyMaps<Sections>::StorageType>::ok);
  }

  /// True if `Proc` has a `proc_doc` entry in any section.
  template <class Proc>
  static consteval bool has_proc() noexcept {
    using Loc = decltype(try_locate_proc<std::remove_cvref_t<Proc>>());
    return !std::is_same_v<Loc, internal::NoDocLocator>;
  }

  /// True if `T` has a type-level documentation entry (`type_doc<T>` or
  /// `req_fields` / `resp_fields` from an owning procedure).
  template <class T>
  static consteval bool has_type_doc() noexcept {
    using Loc = decltype(try_locate_type<std::remove_cvref_t<T>>());
    return !std::is_same_v<Loc, internal::NoDocLocator>;
  }

  /// True if `(T, Extra)` has field-extras entries in any section.
  template <class T, class Extra>
  static consteval bool has_field_extras() noexcept {
    using Loc = decltype(try_locate_extras<std::remove_cvref_t<T>,
                                           std::remove_cvref_t<Extra>>());
    return !std::is_same_v<Loc, internal::NoDocLocator>;
  }

  /// `rfl::CatalogDocs<MyCatalog>` integration hook: returns `rfl::StaticDoc<N>`,
  /// `rfl::DocProvider`, or `rfl::no_doc` for `T`.
  template <class T>
  static consteval auto doc() noexcept {
    using Raw = std::remove_cvref_t<T>;
    using Loc = decltype(try_locate_type<Raw>());
    if constexpr (std::is_same_v<Loc, internal::NoDocLocator>) {
      return no_doc;
    } else {
      const auto& entry =
          Loc::SectionType::entries.template entry_at<Loc::entry_index>();
      if constexpr (Loc::origin == internal::DocOrigin::TypeDoc) {
        if constexpr (std::remove_cvref_t<decltype(entry)>::is_provider) {
          return entry.provider;
        } else {
          constexpr std::size_t kN =
              std::remove_cvref_t<decltype(entry)>::field_count;
          if constexpr (kN == 0) {
            return StaticDoc<0>{.description = entry.description};
          } else {
            return StaticDoc<kN>{.description = entry.description,
                                 .fields = entry.fields.data};
          }
        }
      } else if constexpr (Loc::origin == internal::DocOrigin::ProcReqDoc) {
        constexpr std::size_t kN =
            std::remove_cvref_t<decltype(entry)>::req_field_count;
        return StaticDoc<kN>{.description = {},
                             .fields = entry.req_fields.data};
      } else {
        constexpr std::size_t kN =
            std::remove_cvref_t<decltype(entry)>::resp_field_count;
        return StaticDoc<kN>{.description = {},
                             .fields = entry.resp_fields.data};
      }
    }
  }

  /// Returns a `constexpr` reference to the static `.rodata` contract metadata
  /// for `Proc` (with section/category defaults already applied).
  template <class Proc>
  static constexpr const auto& proc_meta() noexcept {
    using Raw = std::remove_cvref_t<Proc>;
    using Loc = decltype(try_locate_proc<Raw>());
    static_assert(!std::is_same_v<Loc, internal::NoDocLocator>,
                  "No rfl::proc_doc<Proc> entry registered in this "
                  "rfl::DocCatalog.");
    if constexpr (!std::is_same_v<Loc, internal::NoDocLocator>) {
      return internal::DocProcMetaHolder<typename Loc::SectionType,
                                         Loc::entry_index>::value;
    } else {
      return internal::kMissingDocPayload;
    }
  }

  /// Returns procedure-scoped request/payload field documentation overrides for
  /// `Proc` (empty span if none).
  template <class Proc>
  static constexpr std::span<const FieldDoc> req_overrides() noexcept {
    using Raw = std::remove_cvref_t<Proc>;
    using Loc = decltype(try_locate_proc<Raw>());
    if constexpr (std::is_same_v<Loc, internal::NoDocLocator>) {
      return {};
    } else {
      return internal::DocReqOverridesHolder<typename Loc::SectionType,
                                             Loc::entry_index>::value.span();
    }
  }

  /// Returns procedure-scoped response/success field documentation overrides
  /// for `Proc` (empty span if none).
  template <class Proc>
  static constexpr std::span<const FieldDoc> resp_overrides() noexcept {
    using Raw = std::remove_cvref_t<Proc>;
    using Loc = decltype(try_locate_proc<Raw>());
    if constexpr (std::is_same_v<Loc, internal::NoDocLocator>) {
      return {};
    } else {
      return internal::DocRespOverridesHolder<typename Loc::SectionType,
                                              Loc::entry_index>::value.span();
    }
  }

  /// Returns procedure-scoped hidden request/payload field names for `Proc`.
  template <class Proc>
  static constexpr std::span<const std::string_view>
  hidden_req_fields() noexcept {
    using Raw = std::remove_cvref_t<Proc>;
    using Loc = decltype(try_locate_proc<Raw>());
    if constexpr (std::is_same_v<Loc, internal::NoDocLocator>) {
      return {};
    } else {
      return internal::DocHiddenReqHolder<typename Loc::SectionType,
                                          Loc::entry_index>::value.span();
    }
  }

  /// Returns procedure-scoped hidden response/success field names for `Proc`.
  template <class Proc>
  static constexpr std::span<const std::string_view>
  hidden_resp_fields() noexcept {
    using Raw = std::remove_cvref_t<Proc>;
    using Loc = decltype(try_locate_proc<Raw>());
    if constexpr (std::is_same_v<Loc, internal::NoDocLocator>) {
      return {};
    } else {
      return internal::DocHiddenRespHolder<typename Loc::SectionType,
                                           Loc::entry_index>::value.span();
    }
  }

  /// Returns direct extensible per-field extras of type `Extra` registered for
  /// `T` (empty span if none).
  template <class T, class Extra>
  static constexpr std::span<const Extra> field_extras() noexcept {
    using Raw = std::remove_cvref_t<T>;
    using RawExtra = std::remove_cvref_t<Extra>;
    using Loc = decltype(try_locate_extras<Raw, RawExtra>());
    if constexpr (std::is_same_v<Loc, internal::NoDocLocator>) {
      return {};
    } else {
      return internal::DocExtrasHolder<typename Loc::SectionType,
                                       Loc::entry_index,
                                       Loc::origin>::value.span();
    }
  }

  /// Looks up a single per-field extra of type `Extra` for field `_wire_name`
  /// on `T` (checking `T` directly, `Readonly<...>` fallback, and recursively
  /// any `rfl::Flatten<Sub>` substructs, honoring wire renames).
  template <class T, class Extra>
  static constexpr std::optional<Extra> find_field_extra(
      const std::string_view _wire_name,
      const std::string_view _raw_name = {}) noexcept {
    using Raw = std::remove_cvref_t<T>;
    if (const auto hit = find_direct_extra<Raw, Extra>(_wire_name, _raw_name);
        hit.has_value()) {
      return hit;
    }
    using Unwrapped = internal::metadata_fallback_target_t<Raw>;
    if constexpr (internal::struct_has_flatten_member_v<Unwrapped>) {
      return find_flattened_extra_list<Extra>(
          internal::member_type_list_t<Unwrapped>{}, _wire_name, _raw_name);
    } else {
      return std::nullopt;
    }
  }

  /// Returns true if every procedure/event in `ProcTupleOrGroup` (either a
  /// `std::tuple<Procs...>` or an `rfl::rpc::Group`) has a `proc_doc` entry.
  template <class ProcTupleOrGroup>
  static consteval bool all_procs_documented() noexcept {
    using Tuple =
        typename internal::DocProcListTraits<ProcTupleOrGroup>::TupleType;
    return []<class... Procs>(std::type_identity<std::tuple<Procs...>>)
               consteval noexcept {
                 return (true && ... && has_proc<Procs>());
               }(std::type_identity<Tuple>{});
  }

  template <class Proc>
  static consteval bool assert_one_proc_documented() noexcept {
    static_assert(has_proc<Proc>(),
                  "Missing rfl::proc_doc<Proc> entry in rfl::DocCatalog.");
    return has_proc<Proc>();
  }

  /// Compile-time assertion verifying every procedure/event in
  /// `ProcTupleOrGroup` is documented, pinpointing the exact missing `Proc`
  /// type on failure.
  template <class ProcTupleOrGroup>
  static consteval bool assert_all_procs_documented() noexcept {
    using Tuple =
        typename internal::DocProcListTraits<ProcTupleOrGroup>::TupleType;
    return []<class... Procs>(std::type_identity<std::tuple<Procs...>>)
               consteval noexcept {
                 return (true && ... && assert_one_proc_documented<Procs>());
               }(std::type_identity<Tuple>{});
  }
};

}  // namespace rfl

#endif  // RFL_DOC_CATALOG_HPP_
