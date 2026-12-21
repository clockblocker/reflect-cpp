#ifndef RFL_INTERNAL_DIRECT_TYPETRAITS_HPP_
#define RFL_INTERNAL_DIRECT_TYPETRAITS_HPP_

#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include <version>

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202211L
#include <expected>
#endif

#include "../../Box.hpp"
#include "../../Bytestring.hpp"
#include "../../Commented.hpp"
#include "../../DefaultTag.hpp"
#include "../../DefaultVal.hpp"
#include "../../Deprecated.hpp"
#include "../../Description.hpp"
#include "../../Literal.hpp"
#include "../../Object.hpp"
#include "../../Omittable.hpp"
#include "../../Positional.hpp"
#include "../../Present.hpp"
#include "../../Processors.hpp"
#include "../../Ref.hpp"
#include "../../Rename.hpp"
#include "../../Result.hpp"
#include "../../Short.hpp"
#include "../../TaggedUnion.hpp"
#include "../../TransformEnumNames.hpp"
#include "../../Tuple.hpp"
#include "../../Variant.hpp"
#include "../../Vectorstring.hpp"
#include "../../parsing/is_string_map.hpp"
#include "../../parsing/is_vector_like.hpp"
#include "../Array.hpp"
#include "../StringLiteral.hpp"
#include "../all_fields.hpp"
#include "../always_inline.hpp"
#include "../bind_to_tuple.hpp"
#include "../has_reflector.hpp"
#include "../is_basic_type.hpp"
#include "../is_default_val_v.hpp"
#include "../is_extra_fields.hpp"
#include "../is_field.hpp"
#include "../is_flatten_field.hpp"
#include "../is_positional.hpp"
#include "../is_rename.hpp"
#include "../is_short.hpp"
#include "../is_skip.hpp"
#include "../is_validator.hpp"

namespace rfl {
struct DefaultIfMissing;
struct NoExtraFields;
struct NoOptionals;
struct FailFast;
struct UnderlyingEnums;
struct EnumNamesOnly;
struct DurationsAsCount;
struct AllowRawPtrs;
struct SnakeCaseToCamelCase;
struct SnakeCaseToPascalCase;
struct CamelCaseToSnakeCase;
struct CamelCaseToKebabCase;
struct SnakeCaseToKebabCase;
struct ToAllCaps;
struct VariantsAsOneOf;
struct IntegerBounds;
}  // namespace rfl

namespace rfl::internal::direct {

/// Maximum flattened field count supported by direct streaming readers and
/// diagnostics (bounded by 128-bit `seen` masks and compact key-hash tables).
inline constexpr std::size_t kMaxStructFields = 128;
/// Maximum flattened field count supported by direct streaming writers
/// (decoupled from reader `seen` masks and matching C++20 `bind_to_tuple`'s
/// 256-member limit).
inline constexpr std::size_t kMaxWriteStructFields = 256;
inline constexpr int kMaxDepth = 128;

// ---------------------------------------------------------------------------
// Processor pack classification & canonicalization
// ---------------------------------------------------------------------------

template <class T, class... Ts>
inline constexpr bool is_one_of_v = (std::is_same_v<T, Ts> || ...);

template <class T>
concept IsDirectDocPolicyMarker = requires {
  requires T::is_marker_processor;
  requires T::is_doc_policy;
};

template <class T>
concept IsDirectSchemaNamePolicyMarker = requires {
  requires T::is_marker_processor;
  requires T::is_schema_name_policy;
};

template <class T>
struct is_known_direct_processor
    : std::bool_constant<is_one_of_v<
                             T, DefaultIfMissing, NoExtraFields, NoOptionals,
                             FailFast, UnderlyingEnums, EnumNamesOnly,
                             DurationsAsCount, AllowRawPtrs,
                             SnakeCaseToCamelCase, SnakeCaseToPascalCase,
                             CamelCaseToSnakeCase, CamelCaseToKebabCase,
                             SnakeCaseToKebabCase, ToAllCaps, VariantsAsOneOf,
                             IntegerBounds> ||
                         IsDirectDocPolicyMarker<T> ||
                         IsDirectSchemaNamePolicyMarker<T>> {};

template <EnumNameTransform _transform>
struct is_known_direct_processor<TransformEnumNames<_transform>>
    : std::true_type {};

template <rfl::internal::StringLiteral _discriminator,
          rfl::internal::StringLiteral _default_tag>
struct is_known_direct_processor<DefaultTag<_discriminator, _default_tag>>
    : std::true_type {};

template <class T>
struct is_known_direct_processor_pack : is_known_direct_processor<T> {};

template <class... Ps>
struct is_known_direct_processor_pack<Processors<Ps...>>
    : std::bool_constant<(is_known_direct_processor_pack<Ps>::value && ...)> {};

template <class ProcessorsType>
inline constexpr bool is_direct_processor_pack_v =
    is_known_direct_processor_pack<ProcessorsType>::value;

// Strip processors that have zero effect on writing (read-only / schema-only)
// or reading (schema-only) so identical codecs collapse into a single
// instantiation (e.g. `Processors<NoExtraFields>` and `Processors<>` share one
// writer instantiation).
template <class P>
struct is_direct_writer_relevant_processor
    : std::bool_constant<
          !is_one_of_v<P, DefaultIfMissing, NoExtraFields, FailFast,
                       EnumNamesOnly, VariantsAsOneOf, IntegerBounds> &&
          !IsDirectDocPolicyMarker<P> && !IsDirectSchemaNamePolicyMarker<P>> {};

template <rfl::internal::StringLiteral _discriminator,
          rfl::internal::StringLiteral _default_tag>
struct is_direct_writer_relevant_processor<
    DefaultTag<_discriminator, _default_tag>> : std::false_type {};

template <class P>
struct is_direct_reader_relevant_processor
    : std::bool_constant<!is_one_of_v<P, VariantsAsOneOf, IntegerBounds> &&
                         !IsDirectDocPolicyMarker<P> &&
                         !IsDirectSchemaNamePolicyMarker<P>> {};

template <class P>
struct is_direct_enum_processor
    : std::bool_constant<is_one_of_v<P, EnumNamesOnly, UnderlyingEnums>> {};

template <EnumNameTransform _transform>
struct is_direct_enum_processor<TransformEnumNames<_transform>>
    : std::true_type {};

template <class P>
struct is_direct_reader_relevant_no_enum_processor
    : std::bool_constant<is_direct_reader_relevant_processor<P>::value &&
                         !is_direct_enum_processor<P>::value> {};

template <template <class> class Pred, class Acc, class... Rest>
struct filter_direct_processors;

template <template <class> class Pred, class... Kept>
struct filter_direct_processors<Pred, Processors<Kept...>> {
  using type = Processors<Kept...>;
};

template <template <class> class Pred, class... Kept, class Head, class... Tail>
struct filter_direct_processors<Pred, Processors<Kept...>, Head, Tail...>
    : filter_direct_processors<
          Pred,
          std::conditional_t<Pred<Head>::value, Processors<Kept..., Head>,
                             Processors<Kept...>>,
          Tail...> {};

template <template <class> class Pred, class ProcessorsType>
struct filter_direct_processor_pack {
  using type = ProcessorsType;
};

template <template <class> class Pred, class... Ps>
struct filter_direct_processor_pack<Pred, Processors<Ps...>>
    : filter_direct_processors<Pred, Processors<>, Ps...> {};

template <class ProcessorsType>
using canonical_direct_writer_processors_t =
    typename filter_direct_processor_pack<is_direct_writer_relevant_processor,
                                          ProcessorsType>::type;

template <class ProcessorsType>
using canonical_direct_reader_processors_t =
    typename filter_direct_processor_pack<is_direct_reader_relevant_processor,
                                          ProcessorsType>::type;

template <class ProcessorsType>
using canonical_direct_reader_processors_no_enum_t =
    typename filter_direct_processor_pack<
        is_direct_reader_relevant_no_enum_processor, ProcessorsType>::type;

// ---------------------------------------------------------------------------
// Literal metadata & compact field bitmask
// ---------------------------------------------------------------------------

template <class T>
struct DirectLiteralStrings;

template <rfl::internal::StringLiteral... _names>
struct DirectLiteralStrings<rfl::Literal<_names...>> {
  static constexpr std::size_t count_ = sizeof...(_names);
  static constexpr std::array<std::string_view, count_> names_ = {
      _names.string_view()...};
  static constexpr const std::string_view* data_ = names_.data();
};

template <>
struct DirectLiteralStrings<rfl::Literal<>> {
  static constexpr std::size_t count_ = 0;
  static constexpr std::array<std::string_view, 0> names_ = {};
  static constexpr const std::string_view* data_ = nullptr;
};

template <class T>
struct single_literal_info {
  static constexpr bool is_single_literal = false;
};

template <rfl::internal::StringLiteral _name>
struct single_literal_info<rfl::Literal<_name>> {
  static constexpr bool is_single_literal = true;
  static constexpr auto kName = _name;
};

template <std::size_t _kN>
struct FieldMask {
  static constexpr std::size_t kWords =
      (_kN == 0U) ? 1U : ((_kN + 63U) / 64U);
  std::uint64_t w[kWords]{};

  constexpr void set(const std::size_t _i) noexcept {
    if constexpr (kWords == 1U) {
      w[0] |= (std::uint64_t{1} << _i);
    } else {
      w[_i >> 6] |= (std::uint64_t{1} << (_i & 63U));
    }
  }
  constexpr void clear(const std::size_t _i) noexcept {
    if constexpr (kWords == 1U) {
      w[0] &= ~(std::uint64_t{1} << _i);
    } else {
      w[_i >> 6] &= ~(std::uint64_t{1} << (_i & 63U));
    }
  }
  template <std::size_t _i>
  constexpr bool test_c() const noexcept {
    static_assert(_i < _kN, "FieldMask::test_c index out of bounds.");
    if constexpr (kWords == 1U) {
      return (w[0] & (std::uint64_t{1} << _i)) != 0ULL;
    } else {
      return (w[_i >> 6] & (std::uint64_t{1} << (_i & 63U))) != 0ULL;
    }
  }
  constexpr bool test(const std::size_t _i) const noexcept {
    if constexpr (kWords == 1U) {
      return (w[0] & (std::uint64_t{1} << _i)) != 0ULL;
    } else {
      return (w[_i >> 6] & (std::uint64_t{1} << (_i & 63U))) != 0ULL;
    }
  }
  constexpr bool any() const noexcept {
    if constexpr (kWords == 1U) {
      return w[0] != 0ULL;
    } else if constexpr (kWords == 2U) {
      return (w[0] | w[1]) != 0ULL;
    } else {
      std::uint64_t acc = 0ULL;
      for (std::size_t i = 0; i < kWords; ++i) {
        acc |= w[i];
      }
      return acc != 0ULL;
    }
  }
  constexpr std::uint64_t lo_word() const noexcept { return w[0]; }
  constexpr FieldMask and_not(const FieldMask& _other) const noexcept {
    FieldMask out{};
    for (std::size_t i = 0; i < kWords; ++i) {
      out.w[i] = w[i] & ~_other.w[i];
    }
    return out;
  }
  static constexpr FieldMask all_low() noexcept {
    FieldMask out{};
    if constexpr (_kN == 0U) {
    } else if constexpr (kWords == 1U) {
      if constexpr (_kN == 64U) {
        out.w[0] = ~std::uint64_t{0};
      } else {
        out.w[0] = (std::uint64_t{1} << _kN) - 1ULL;
      }
    } else {
      for (std::size_t i = 0; i + 1U < kWords; ++i) {
        out.w[i] = ~std::uint64_t{0};
      }
      constexpr std::size_t kRem = _kN - (kWords - 1U) * 64U;
      if constexpr (kRem == 64U) {
        out.w[kWords - 1U] = ~std::uint64_t{0};
      } else {
        out.w[kWords - 1U] = (std::uint64_t{1} << kRem) - 1ULL;
      }
    }
    return out;
  }
};

// ---------------------------------------------------------------------------
// Self-contained thin std / rfl type predicates (zero Parser_default drag-in)
// ---------------------------------------------------------------------------

namespace detail {
template <class T>
inline constexpr bool is_opt = false;
template <class T>
inline constexpr bool is_opt<std::optional<T>> = true;
template <class T>
inline constexpr bool is_omit = false;
template <class T>
inline constexpr bool is_omit<Omittable<T>> = true;
template <class T>
inline constexpr bool is_pres = false;
template <class T>
inline constexpr bool is_pres<Present<T>> = true;
template <class T>
inline constexpr bool is_uptr = false;
template <class T, class D>
inline constexpr bool is_uptr<std::unique_ptr<T, D>> = true;
template <class T>
inline constexpr bool is_sptr = false;
template <class T>
inline constexpr bool is_sptr<std::shared_ptr<T>> = true;
template <class T>
inline constexpr bool is_var = false;
template <class... Ts>
inline constexpr bool is_var<std::variant<Ts...>> = true;
template <class T>
inline constexpr bool is_rfl_var = false;
template <class... Ts>
inline constexpr bool is_rfl_var<Variant<Ts...>> = true;
template <class T>
inline constexpr bool is_tu = false;
template <rfl::internal::StringLiteral _d, class... Ts>
inline constexpr bool is_tu<TaggedUnion<_d, Ts...>> = true;
template <class T>
inline constexpr bool is_tup = false;
template <class... Ts>
inline constexpr bool is_tup<std::tuple<Ts...>> = true;
template <class T>
inline constexpr bool is_rfl_tup = false;
template <class... Ts>
inline constexpr bool is_rfl_tup<Tuple<Ts...>> = true;
template <class T>
inline constexpr bool is_pr = false;
template <class A, class B>
inline constexpr bool is_pr<std::pair<A, B>> = true;
template <class T>
inline constexpr bool is_rfl_arr = false;
template <class T>
inline constexpr bool is_rfl_arr<rfl::internal::Array<T>> = true;
template <class T>
inline constexpr bool is_spn = false;
template <class T, std::size_t E>
inline constexpr bool is_spn<std::span<T, E>> = true;
template <class T>
inline constexpr bool is_atm = false;
template <class T>
inline constexpr bool is_atm<std::atomic<T>> = true;
template <class T>
inline constexpr bool is_res = false;
template <class T>
inline constexpr bool is_res<Result<T>> = true;
template <class T>
inline constexpr bool is_exp = false;
#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202211L
template <class T, class E>
inline constexpr bool is_exp<std::expected<T, E>> = true;
#endif
template <class T>
inline constexpr bool is_cmt = false;
template <class T>
inline constexpr bool is_cmt<Commented<T>> = true;
}  // namespace detail

template <class T>
struct is_box : std::false_type {};
template <class T, Copyability C>
struct is_box<Box<T, C>> : std::true_type {
  using element_type = T;
};
template <class T>
struct is_ref : std::false_type {};
template <class T>
struct is_ref<Ref<T>> : std::true_type {
  using element_type = T;
};
template <class T>
struct is_array : std::false_type {};
template <class T, std::size_t N>
struct is_array<std::array<T, N>> : std::true_type {
  using element_type = T;
};

template <class T>
inline constexpr bool is_optional_v = detail::is_opt<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_omittable_v = detail::is_omit<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_present_v = detail::is_pres<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_unique_ptr_v = detail::is_uptr<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_shared_ptr_v = detail::is_sptr<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_box_v = is_box<std::remove_cvref_t<T>>::value;
template <class T>
inline constexpr bool is_ref_v = is_ref<std::remove_cvref_t<T>>::value;
template <class T>
inline constexpr bool is_variant_v = detail::is_var<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_rfl_variant_v =
    detail::is_rfl_var<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_tagged_union_v = detail::is_tu<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_tuple_v = detail::is_tup<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_rfl_tuple_v =
    detail::is_rfl_tup<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_pair_v = detail::is_pr<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_array_v = is_array<std::remove_cvref_t<T>>::value;
template <class T>
inline constexpr bool is_rfl_array_v =
    detail::is_rfl_arr<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_span_v = detail::is_spn<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_reference_wrapper_v =
    !std::is_same_v<std::unwrap_reference_t<std::remove_cvref_t<T>>,
                    std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_atomic_v = detail::is_atm<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_atomic_flag_v =
    std::is_same_v<std::remove_cvref_t<T>, std::atomic_flag>;
template <class T>
inline constexpr bool is_result_v = detail::is_res<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_expected_v = detail::is_exp<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_bytestring_v =
    std::is_same_v<std::remove_cvref_t<T>, Bytestring>;
template <class T>
inline constexpr bool is_vectorstring_v =
    std::is_same_v<std::remove_cvref_t<T>, Vectorstring>;
template <class T>
inline constexpr bool is_string_view_v =
    std::is_same_v<std::remove_cvref_t<T>, std::string_view>;
template <class T>
inline constexpr bool is_wstring_v =
    std::is_same_v<std::remove_cvref_t<T>, std::wstring>;
template <class T>
inline constexpr bool is_commented_v = detail::is_cmt<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_c_array_v = std::is_array_v<std::remove_cvref_t<T>>;
template <class T>
inline constexpr bool is_skip_v =
    rfl::internal::is_skip<std::remove_cvref_t<T>>::value;
template <class T>
inline constexpr bool is_default_val_v =
    rfl::internal::is_default_val_v<std::remove_cvref_t<T>>;

/// Structural C++20 detector for `std::chrono::duration<Rep, Period>` without
/// including `<chrono>` (which drags `<sstream>`/`<ostream>` in C++20).
template <class T>
inline constexpr bool is_duration_v =
    !std::is_aggregate_v<std::remove_cvref_t<T>> &&
    requires(const std::remove_cvref_t<T>& _d) {
      typename std::remove_cvref_t<T>::rep;
      typename std::remove_cvref_t<T>::period;
      { std::remove_cvref_t<T>::period::num };
      { std::remove_cvref_t<T>::period::den };
      { _d.count() } -> std::same_as<typename std::remove_cvref_t<T>::rep>;
      {
        std::remove_cvref_t<T>::zero()
      } -> std::same_as<std::remove_cvref_t<T>>;
      { std::remove_cvref_t<T>::min() } -> std::same_as<std::remove_cvref_t<T>>;
      { std::remove_cvref_t<T>::max() } -> std::same_as<std::remove_cvref_t<T>>;
    };

/// Structural C++20 detector for `std::chrono::time_point<Clock, Duration>`
/// without including `<chrono>`.
template <class T>
inline constexpr bool is_time_point_v =
    !std::is_aggregate_v<std::remove_cvref_t<T>> &&
    requires(const std::remove_cvref_t<T>& _tp) {
      typename std::remove_cvref_t<T>::clock;
      typename std::remove_cvref_t<T>::duration;
      typename std::remove_cvref_t<T>::rep;
      typename std::remove_cvref_t<T>::period;
      {
        _tp.time_since_epoch()
      } -> std::same_as<typename std::remove_cvref_t<T>::duration>;
      { std::remove_cvref_t<T>::min() } -> std::same_as<std::remove_cvref_t<T>>;
      { std::remove_cvref_t<T>::max() } -> std::same_as<std::remove_cvref_t<T>>;
    };

/// Structural C++20 detector for `std::filesystem::path` without including
/// `<filesystem>` or `<codecvt>`.
template <class T>
inline constexpr bool is_filepath_v =
    !std::is_aggregate_v<std::remove_cvref_t<T>> &&
    requires(const std::remove_cvref_t<T>& _p) {
      typename std::remove_cvref_t<T>::value_type;
      typename std::remove_cvref_t<T>::string_type;
      typename std::remove_cvref_t<T>::format;
      { std::remove_cvref_t<T>::preferred_separator };
      { _p.u8string() };
      { _p.root_path() } -> std::same_as<std::remove_cvref_t<T>>;
      { _p.lexically_normal() } -> std::same_as<std::remove_cvref_t<T>>;
    };

// ---------------------------------------------------------------------------
// Canonical container taxonomy & Reflector precedence
// ---------------------------------------------------------------------------

template <class T>
struct direct_std_vector_any : std::false_type {};
template <class E>
struct direct_std_vector_any<std::vector<E>>
    : std::bool_constant<!std::is_same_v<std::vector<E>, Bytestring> &&
                         !std::is_same_v<std::vector<E>, Vectorstring>> {
  using elem_type = E;
};

namespace detail {

template <class T>
inline constexpr bool is_std_deque_v = false;
template <class E>
inline constexpr bool is_std_deque_v<std::deque<E>> = true;

template <class T>
inline constexpr bool is_std_list_v = false;
template <class E>
inline constexpr bool is_std_list_v<std::list<E>> = true;

template <class T>
inline constexpr bool is_std_set_v = false;
template <class E, class C, class A>
inline constexpr bool is_std_set_v<std::set<E, C, A>> = true;

template <class T>
inline constexpr bool is_std_unordered_set_v = false;
template <class E, class H, class P, class A>
inline constexpr bool is_std_unordered_set_v<std::unordered_set<E, H, P, A>> =
    true;

}  // namespace detail

template <class T>
struct direct_std_map_str_any : std::false_type {};
template <class V, class C, class A>
struct direct_std_map_str_any<std::map<std::string, V, C, A>> : std::true_type {
  using val_type = V;
};

template <class T>
struct direct_std_unordered_map_str : std::false_type {};
template <class V, class H, class P, class A>
struct direct_std_unordered_map_str<std::unordered_map<std::string, V, H, P, A>>
    : std::true_type {
  using val_type = V;
};

template <class T>
struct direct_rfl_object : std::false_type {};
template <class V>
struct direct_rfl_object<Object<V>> : std::true_type {
  using val_type = V;
};

template <class T>
inline constexpr bool is_direct_seq_container_v =
    detail::is_std_deque_v<T> || detail::is_std_list_v<T>;

template <class T>
inline constexpr bool is_direct_set_container_v =
    detail::is_std_set_v<T> || detail::is_std_unordered_set_v<T>;

template <class T>
inline constexpr bool is_direct_str_map_v =
    direct_std_map_str_any<T>::value ||
    direct_std_unordered_map_str<T>::value || direct_rfl_object<T>::value;

template <class T>
inline constexpr bool is_direct_any_container_v =
    direct_std_vector_any<T>::value || is_direct_seq_container_v<T> ||
    is_direct_set_container_v<T> || is_direct_str_map_v<T>;

/// Types handled by built-in core codec branches BEFORE `Reflector<T>`
/// (excluding enums, where enum codecs check `Reflector<E>` first).
template <class T>
inline constexpr bool is_builtin_before_reflector_v = []() constexpr {
  using U = std::remove_cvref_t<T>;
  return rfl::internal::is_basic_type_v<U> || is_bytestring_v<U> ||
         is_vectorstring_v<U> || parsing::is_string_map_v<U> ||
         parsing::is_vector_like_v<U> || is_shared_ptr_v<U> ||
         is_unique_ptr_v<U> || is_optional_v<U> || is_omittable_v<U> ||
         is_present_v<U> || is_box_v<U> || is_ref_v<U> ||
         is_variant_v<U> || is_rfl_variant_v<U> || is_tagged_union_v<U> ||
         rfl::internal::is_rename<U>::value || is_result_v<U> ||
         is_expected_v<U> || is_duration_v<U> || is_filepath_v<U> ||
         is_skip_v<U> || is_span_v<U> || is_time_point_v<U> ||
         is_default_val_v<U> || rfl::internal::is_short<U>::value ||
         rfl::internal::is_positional<U>::value || is_reference_wrapper_v<U> ||
         is_array_v<U> || is_rfl_array_v<U> || is_tuple_v<U> ||
         is_rfl_tuple_v<U> || is_pair_v<U> || is_wstring_v<U> ||
         is_string_view_v<U> || is_commented_v<U> || std::is_pointer_v<U> ||
         is_c_array_v<U>;
}();

template <class T>
inline constexpr bool has_effective_read_reflector_v =
    rfl::internal::has_read_reflector<std::remove_cvref_t<T>> &&
    !is_builtin_before_reflector_v<T>;

template <class T>
inline constexpr bool has_effective_write_reflector_v =
    rfl::internal::has_write_reflector<std::remove_cvref_t<T>> &&
    !is_builtin_before_reflector_v<T> && !is_atomic_v<std::remove_cvref_t<T>> &&
    !is_atomic_flag_v<std::remove_cvref_t<T>>;

// ---------------------------------------------------------------------------
// Transparent wrapper peeling & unseen-field reset
// ---------------------------------------------------------------------------

// Transparent non-DefaultVal metadata wrappers (`Rename`, `Description`,
// `Deprecated`, `Short`, `Positional`). `DefaultVal` is intentionally excluded
// from peeling here to match `is_required` / `is_empty` / `NamedTupleParser`:
// `DefaultVal<Skip<T>>` emits `null` rather than being omitted, and absent
// `DefaultVal<std::optional<T>>` preserves its default initializer.
template <class T>
struct non_default_wrapper : std::false_type {};
template <rfl::internal::StringLiteral _d, class Inner>
struct non_default_wrapper<Description<_d, Inner>> : std::true_type {
  using inner_type = Inner;
};
template <rfl::internal::StringLiteral _m, rfl::internal::StringLiteral _d,
          class Inner>
struct non_default_wrapper<Deprecated<_m, _d, Inner>> : std::true_type {
  using inner_type = Inner;
};
template <rfl::internal::StringLiteral _n, class Inner>
struct non_default_wrapper<Rename<_n, Inner>> : std::true_type {
  using inner_type = Inner;
};
template <rfl::internal::StringLiteral _n, class Inner>
struct non_default_wrapper<Short<_n, Inner>> : std::true_type {
  using inner_type = Inner;
};
template <class Inner>
struct non_default_wrapper<Positional<Inner>> : std::true_type {
  using inner_type = Inner;
};

template <class T>
struct is_wrapper : non_default_wrapper<T> {};
template <class Inner>
struct is_wrapper<DefaultVal<Inner>> : std::true_type {
  using inner_type = Inner;
};

template <class T>
inline constexpr bool is_wrapper_v = is_wrapper<std::remove_cvref_t<T>>::value;

template <class T,
          bool _is_wrap = non_default_wrapper<std::remove_cvref_t<T>>::value>
struct peel_non_default_wrapper {
  using type = std::remove_cvref_t<T>;
};

template <class T>
struct peel_non_default_wrapper<T, true>
    : peel_non_default_wrapper<
          typename non_default_wrapper<std::remove_cvref_t<T>>::inner_type> {};

template <class T>
using peel_non_default_wrapper_t = typename peel_non_default_wrapper<T>::type;

template <class T>
inline constexpr bool is_skip_serialization_v = []() consteval {
  using P = peel_non_default_wrapper_t<T>;
  if constexpr (is_skip_v<P>) {
    return P::skip_serialization_;
  } else {
    return false;
  }
}();

template <class T>
inline constexpr bool is_skip_deserialization_v = []() consteval {
  using P = peel_non_default_wrapper_t<T>;
  if constexpr (is_skip_v<P>) {
    return P::skip_deserialization_;
  } else {
    return false;
  }
}();

/// True when a field wraps (possibly through Rename/Description/Deprecated/
/// Short/Positional — NOT DefaultVal or Skip) a nullable std::optional,
/// std::unique_ptr, or std::shared_ptr that must be reset when absent under
/// non-DefaultIfMissing mode (handles non-empty default member initializers).
template <class T>
inline constexpr bool should_reset_unseen_v = []() consteval {
  using P = peel_non_default_wrapper_t<T>;
  return is_optional_v<P> || is_omittable_v<P> || is_unique_ptr_v<P> ||
         is_shared_ptr_v<P>;
}();

template <class FieldT>
RFL_ALWAYS_INLINE void reset_unseen_field(FieldT& _f) noexcept {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (is_optional_v<U> || is_omittable_v<U> || is_unique_ptr_v<U> ||
                is_shared_ptr_v<U>) {
    _f.reset();
  } else if constexpr (is_wrapper_v<U>) {
    reset_unseen_field(_f.value_);
  }
}

// ---------------------------------------------------------------------------
// Unified pack / single-child extractors
// ---------------------------------------------------------------------------

template <class T>
struct type_pack;
template <class... Ts>
struct type_pack<std::tuple<Ts...>> {
  using type = rfl::internal::MemberTypeList<Ts...>;
};
template <class... Ts>
struct type_pack<Tuple<Ts...>> {
  using type = rfl::internal::MemberTypeList<Ts...>;
};
template <class A, class B>
struct type_pack<std::pair<A, B>> {
  using type = rfl::internal::MemberTypeList<A, B>;
};
template <class... Alts>
struct type_pack<std::variant<Alts...>> {
  using type = rfl::internal::MemberTypeList<Alts...>;
};
template <class... Alts>
struct type_pack<Variant<Alts...>> {
  using type = rfl::internal::MemberTypeList<Alts...>;
};
template <rfl::internal::StringLiteral _disc, class... Alts>
struct type_pack<TaggedUnion<_disc, Alts...>> {
  using type = rfl::internal::MemberTypeList<Alts...>;
};
template <class... Fs>
struct type_pack<rfl::internal::MemberTypeList<Fs...>> {
  using type = rfl::internal::MemberTypeList<Fs...>;
};

template <class T>
using type_pack_t = typename type_pack<std::remove_cvref_t<T>>::type;

template <class U>
inline constexpr std::size_t tuple_size_any_v = []() consteval {
  using Clean = std::remove_cvref_t<U>;
  if constexpr (is_rfl_tuple_v<Clean>) {
    return rfl::tuple_size_v<Clean>;
  } else {
    return std::tuple_size_v<Clean>;
  }
}();

template <class Var>
inline constexpr bool all_fields_pack_v =
    []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) consteval {
      return rfl::internal::all_fields_v<Alts...>;
    }(type_pack_t<Var>{});

namespace detail {

RFL_ALWAYS_INLINE bool range_overlaps_out(const void* _ptr,
                                          const std::size_t _nbytes,
                                          const std::string& _out) noexcept {
  if (_ptr == nullptr || _nbytes == 0) return false;
  const auto p_lo = reinterpret_cast<std::uintptr_t>(_ptr);
  const auto p_hi = p_lo + _nbytes;
  const auto obj_lo = reinterpret_cast<std::uintptr_t>(std::addressof(_out));
  const auto obj_hi = obj_lo + sizeof(std::string);
  if (p_lo < obj_hi && obj_lo < p_hi) return true;
  if (_out.capacity() > 0U) {
    const auto buf_lo = reinterpret_cast<std::uintptr_t>(_out.data());
    const auto buf_hi = buf_lo + _out.capacity();
    if (p_lo < buf_hi && buf_lo < p_hi) return true;
  }
  return false;
}

}  // namespace detail

/// True when `_out` directly aliases `_obj`, is a subobject inside `_obj`, or
/// overlaps a root `std::string_view`, `std::span`, `std::reference_wrapper`,
/// `std::optional`, transparent `rfl` wrapper, raw pointer, or smart pointer.
template <class T>
RFL_ALWAYS_INLINE bool direct_output_may_alias(
    const T& _obj, const std::string& _out) noexcept {
  const auto obj_addr = reinterpret_cast<std::uintptr_t>(std::addressof(_obj));
  const auto out_addr = reinterpret_cast<std::uintptr_t>(std::addressof(_out));
  if (out_addr >= obj_addr && out_addr < obj_addr + sizeof(T)) {
    return true;
  }
  using U = std::remove_cvref_t<T>;
  if constexpr (std::is_same_v<U, std::string_view>) {
    return detail::range_overlaps_out(_obj.data(), _obj.size(), _out);
  } else if constexpr (is_span_v<U>) {
    return detail::range_overlaps_out(_obj.data(), _obj.size_bytes(), _out);
  } else if constexpr (is_reference_wrapper_v<U>) {
    return direct_output_may_alias(_obj.get(), _out);
  } else if constexpr (is_optional_v<U> || is_omittable_v<U>) {
    return _obj.has_value() && direct_output_may_alias(*_obj, _out);
  } else if constexpr (is_wrapper_v<U> || is_present_v<U> ||
                       rfl::internal::is_validator_v<U>) {
    return direct_output_may_alias(_obj.value(), _out);
  } else if constexpr (is_unique_ptr_v<U> || is_shared_ptr_v<U> ||
                       is_box_v<U> || is_ref_v<U>) {
    const auto* raw = _obj.get();
    return raw != nullptr && direct_output_may_alias(*raw, _out);
  } else if constexpr (std::is_pointer_v<U>) {
    if (_obj == nullptr) return false;
    using Pointee = std::remove_pointer_t<U>;
    if constexpr (std::is_void_v<Pointee> || !requires { sizeof(Pointee); }) {
      return detail::range_overlaps_out(_obj, 1U, _out);
    } else {
      if (detail::range_overlaps_out(_obj, sizeof(Pointee), _out)) return true;
      return direct_output_may_alias(*_obj, _out);
    }
  }
  return false;
}

template <class U>
consteval auto single_child_probe() noexcept {
  if constexpr (is_optional_v<U> || is_atomic_v<U> ||
                parsing::is_vector_like_v<U> ||
                direct_std_vector_any<U>::value ||
                is_direct_seq_container_v<U> ||
                is_direct_set_container_v<U>) {
    return std::type_identity<typename U::value_type>{};
  } else if constexpr (is_unique_ptr_v<U> || is_shared_ptr_v<U> ||
                       is_span_v<U>) {
    return std::type_identity<typename U::element_type>{};
  } else if constexpr (is_box_v<U>) {
    return std::type_identity<typename is_box<U>::element_type>{};
  } else if constexpr (is_ref_v<U>) {
    return std::type_identity<typename is_ref<U>::element_type>{};
  } else if constexpr (is_wrapper_v<U>) {
    return std::type_identity<typename is_wrapper<U>::inner_type>{};
  } else if constexpr (is_skip_v<U> || is_omittable_v<U> || is_present_v<U> ||
                       rfl::internal::is_extra_fields_v<U> ||
                       rfl::internal::is_flatten_field<U>::value ||
                       rfl::internal::is_field_v<U> || is_commented_v<U>) {
    return std::type_identity<typename U::Type>{};
  } else if constexpr (is_reference_wrapper_v<U>) {
    return std::type_identity<typename U::type>{};
  } else if constexpr (rfl::internal::is_validator_v<U>) {
    return std::type_identity<typename U::ReflectionType>{};
  } else if constexpr (is_array_v<U>) {
    return std::type_identity<typename is_array<U>::element_type>{};
  } else if constexpr (is_rfl_array_v<U>) {
    return std::type_identity<typename U::StdArrayType>{};
  } else if constexpr (is_c_array_v<U>) {
    return std::type_identity<std::remove_extent_t<U>>{};
  } else if constexpr (direct_rfl_object<U>::value) {
    return std::type_identity<typename direct_rfl_object<U>::val_type>{};
  } else if constexpr (direct_std_map_str_any<U>::value ||
                       direct_std_unordered_map_str<U>::value ||
                       parsing::is_string_map_v<U>) {
    return std::type_identity<typename U::mapped_type>{};
  } else if constexpr (std::is_pointer_v<U>) {
    return std::type_identity<std::remove_pointer_t<U>>{};
  } else {
    return std::type_identity<void>{};
  }
}

template <class U>
using single_child_t = typename decltype(single_child_probe<U>())::type;

}  // namespace rfl::internal::direct

#endif
