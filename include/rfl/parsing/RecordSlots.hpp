#ifndef RFL_PARSING_RECORDSLOTS_HPP_
#define RFL_PARSING_RECORDSLOTS_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../internal/always_inline.hpp"
#include "../internal/bind_to_tuple.hpp"
#include "../internal/default_tag.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_flatten_field.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/nth_element_t.hpp"
#include "../internal/processed_t.hpp"
#include "../internal/ptr_cast.hpp"
#include "../internal/tuple/calculate_positions.hpp"
#include "../to_view.hpp"
#include "../type_name_t.hpp"
#include "EffectGuard.hpp"
#include "FieldStorage.hpp"
#include "cold_errors.hpp"

namespace rfl::parsing {

namespace detail {
template <class R, class W, class T, class ProcessorsType>
struct OrderedRecordReader {
  static constexpr bool enabled = false;
};
}  // namespace detail

namespace slot_detail {

#ifdef REFLECTCPP_USE_STD_EXPECTED
template <class T, class Fn>
RFL_ALWAYS_INLINE Result<T> make_result_from(Fn&& _fn) noexcept(
    noexcept(Result<T>(std::forward<Fn>(_fn)()))) {
  return Result<T>(std::forward<Fn>(_fn)());
}
#else
template <class T, class Fn>
RFL_ALWAYS_INLINE Result<T> make_result_from(Fn&& _fn) noexcept(
    noexcept(Result<T>(internal::cpp20::FromFactoryTag{},
                       std::forward<Fn>(_fn)))) {
  return Result<T>(internal::cpp20::FromFactoryTag{}, std::forward<Fn>(_fn));
}
#endif

// Pure metadata wrappers whose wire::Rules match their inner `Type` exactly
// and whose construction is just forwarding `Type&&` into `value_`.
template <class T>
inline constexpr bool is_pure_metadata_wrapper_v = false;

template <internal::StringLiteral N, class T>
inline constexpr bool is_pure_metadata_wrapper_v<Rename<N, T>> = true;

template <internal::StringLiteral N, class T>
inline constexpr bool is_pure_metadata_wrapper_v<Short<N, T>> = true;

template <class T>
inline constexpr bool is_pure_metadata_wrapper_v<Positional<T>> = true;

template <internal::StringLiteral D, class T>
inline constexpr bool is_pure_metadata_wrapper_v<Description<D, T>> = true;

template <internal::StringLiteral M, internal::StringLiteral D, class T>
inline constexpr bool is_pure_metadata_wrapper_v<Deprecated<M, D, T>> = true;

template <class T>
inline constexpr bool is_pure_metadata_wrapper_v<Attribute<T>> = true;

// Avoid instantiating `U::Type` when `!can_peel()`.
template <class R, class W, class P, class T, bool Peel>
struct PeelTransparentStep {
  using type = std::remove_cvref_t<T>;
};

template <class R, class W, class P, class T>
consteval bool can_peel_transparent_once() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (!is_pure_metadata_wrapper_v<U> ||
                internal::has_read_reflector<U>) {
    return false;
  } else if constexpr (!field_storage_detail::is_default_parser_v<R, W, U, P>) {
    return false;
  } else {
    using Next = std::remove_cvref_t<typename U::Type>;
    return !std::is_const_v<typename U::Type> &&
           !std::is_reference_v<typename U::Type> &&
           std::is_nothrow_constructible_v<U, Next&&>;
  }
}

template <class R, class W, class P, class T>
struct PeelTransparentStep<R, W, P, T, true> {
  using Next = std::remove_cvref_t<typename std::remove_cvref_t<T>::Type>;
  using type = typename PeelTransparentStep<
      R, W, P, Next, can_peel_transparent_once<R, W, P, Next>()>::type;
};

template <class R, class W, class P, class T>
using peel_transparent_read_t =
    typename PeelTransparentStep<R, W, P, std::remove_cvref_t<T>,
                                 can_peel_transparent_once<R, W, P, T>()>::type;

template <class Target, class Val>
RFL_ALWAYS_INLINE Target wrap_slot_value(Val&& v) noexcept(
    std::is_same_v<std::remove_cvref_t<Target>, std::remove_cvref_t<Val>>
        ? std::is_nothrow_constructible_v<Target, Val&&>
        : true) {
  if constexpr (std::is_same_v<std::remove_cvref_t<Target>,
                               std::remove_cvref_t<Val>>) {
    return std::forward<Val>(v);
  } else {
    using Next = std::remove_cvref_t<typename Target::Type>;
    return Target(wrap_slot_value<Next>(std::forward<Val>(v)));
  }
}

template <class R, class W, class P, class T>
RFL_ALWAYS_INLINE decltype(auto) unwrap_transparent_value(T& v) noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr (can_peel_transparent_once<R, W, P, U>()) {
    return unwrap_transparent_value<R, W, P>(v.value());
  } else {
    return (v);
  }
}

// Strict zero-cost, side-effect-free default-constructible type detection for
// direct in-place `T out{}` reads (no staging buffer, no post-read move).
template <class T>
inline constexpr bool is_std_vector_v = false;
template <class E>
inline constexpr bool is_std_vector_v<std::vector<E, std::allocator<E>>> = true;

template <class T>
inline constexpr bool is_std_unique_ptr_v = false;
template <class E>
inline constexpr bool is_std_unique_ptr_v<std::unique_ptr<E, std::default_delete<E>>> =
    true;

template <class T>
inline constexpr bool is_std_shared_ptr_v = false;
template <class E>
inline constexpr bool is_std_shared_ptr_v<std::shared_ptr<E>> = true;

template <class T>
inline constexpr bool is_std_array_v = false;
template <class E, std::size_t K>
inline constexpr bool is_std_array_v<std::array<E, K>> = true;

template <class R, class W, class P, class T>
consteval bool is_safe_live_type() noexcept {
  if constexpr (std::is_const_v<T> || std::is_volatile_v<T> ||
                std::is_reference_v<T> || std::is_array_v<T>) {
    return false;
  } else {
    using U = std::remove_cvref_t<T>;
    if constexpr (!std::is_move_assignable_v<U>) {
      return false;
    } else if constexpr (std::is_arithmetic_v<U> || std::is_enum_v<U> ||
                         std::is_same_v<U, std::string> ||
                         (internal::is_literal_v<U> &&
                          !internal::has_read_reflector<U> &&
                          field_storage_detail::is_default_parser_v<R, W, U,
                                                                    P>) ||
                         field_storage_detail::is_std_optional_v<U> ||
                         is_std_vector_v<U> || is_std_unique_ptr_v<U> ||
                         is_std_shared_ptr_v<U>) {
      return true;
    } else if constexpr (field_storage_detail::OmittablePresenceLeaf<U>) {
      using Inner = field_storage_detail::presence_leaf_arg_t<U>;
      return std::is_nothrow_default_constructible_v<U> &&
             is_safe_live_type<R, W, P, Inner>();
    } else if constexpr (is_std_array_v<U>) {
      return is_safe_live_type<R, W, P, typename U::value_type>();
    } else if constexpr (can_peel_transparent_once<R, W, P, U>()) {
      return is_safe_live_type<R, W, P, typename U::Type>();
    } else if constexpr (std::is_class_v<U> && std::is_aggregate_v<U> &&
                         std::is_nothrow_default_constructible_v<U> &&
                         field_storage_detail::is_default_parser_v<R, W, U, P> &&
                         !R::template has_custom_constructor<U>) {
      return field_storage_detail::has_direct_read_into<R, W, U, P>();
    } else {
      return false;
    }
  }
}

/// Zero-overhead aligned raw slot buffer: 0-instruction ctor, 0-instruction
/// dtor, zero `std::optional` bool/alignment padding, O(1) template instantiation
/// cost up to 1,024 fields. Every constructed element's lifetime is tracked by
/// the `written` bitmask and cleaned up deterministically via `CleanupGuard`.
template <class... Us>
struct RawSlotTuple {
  static constexpr std::size_t kSize = sizeof...(Us);
  static constexpr auto kPositions =
      internal::tuple::calculate_positions<Us...>();
  static constexpr std::size_t kBytes = kPositions[kSize];

  alignas(Us...) unsigned char data_[kBytes];

  RawSlotTuple() noexcept = default;
  ~RawSlotTuple() noexcept = default;
  RawSlotTuple(const RawSlotTuple&) = delete;
  RawSlotTuple& operator=(const RawSlotTuple&) = delete;

  template <std::size_t K>
  RFL_ALWAYS_INLINE void* addr() noexcept {
    return static_cast<void*>(data_ + kPositions[K]);
  }

  RFL_ALWAYS_INLINE std::array<void*, kSize> addrs() noexcept {
    std::array<void*, kSize> out{};
    for (std::size_t k = 0U; k < kSize; ++k) {
      out[k] = static_cast<void*>(data_ + kPositions[k]);
    }
    return out;
  }

  template <std::size_t K>
  RFL_ALWAYS_INLINE auto& get() noexcept {
    using U = internal::nth_element_t<K, Us...>;
    return *std::launder(internal::ptr_cast<U*>(data_ + kPositions[K]));
  }

  template <std::size_t Idx, class U>
  RFL_ALWAYS_INLINE void destroy_one_unconditional() noexcept {
    if constexpr (!std::is_trivially_destructible_v<U>) {
      std::destroy_at(
          std::launder(internal::ptr_cast<U*>(data_ + kPositions[Idx])));
    }
  }

  RFL_ALWAYS_INLINE void destroy_all_inline() noexcept {
    [this]<std::size_t... K>(std::index_sequence<K...>) noexcept {
      (this->template destroy_one_unconditional<K, Us>(), ...);
    }(std::make_index_sequence<kSize>{});
  }

  template <std::size_t Idx, class U, std::size_t Words>
  RFL_ALWAYS_INLINE void destroy_one_if_written(
      const std::array<std::uint64_t, Words>& written) noexcept {
    if constexpr (!std::is_trivially_destructible_v<U>) {
      if ((written[Idx >> 6U] & (std::uint64_t{1} << (Idx & 63U))) != 0U) {
        std::destroy_at(
            std::launder(internal::ptr_cast<U*>(data_ + kPositions[Idx])));
      }
    }
  }

  template <std::size_t Words>
  RFL_ALWAYS_INLINE void destroy_written_inline(
      const std::array<std::uint64_t, Words>& written) noexcept {
    [this, &written]<std::size_t... K>(std::index_sequence<K...>) noexcept {
      (this->template destroy_one_if_written<K, Us>(written), ...);
    }(std::make_index_sequence<kSize>{});
  }
};

template <>
struct RawSlotTuple<> {
  static constexpr std::size_t kSize = 0U;
  RawSlotTuple() noexcept = default;
  ~RawSlotTuple() noexcept = default;
  RFL_ALWAYS_INLINE std::array<void*, 0U> addrs() noexcept { return {}; }
  RFL_ALWAYS_INLINE void destroy_all_inline() noexcept {}
  template <std::size_t Words>
  RFL_ALWAYS_INLINE void destroy_written_inline(
      const std::array<std::uint64_t, Words>&) noexcept {}
};

template <class U>
void destroy_raw_slot(void* p) noexcept {
  std::destroy_at(std::launder(static_cast<U*>(p)));
}

/// Single shared width-erased cleanup helper across all non-trivial records.
inline void destroy_written_slots(
    std::span<void* const> targets,
    std::span<void (*const)(void*) noexcept> dtors,
    std::span<const std::uint64_t> written,
    std::span<const std::uint64_t> nontrivial_mask) noexcept {
  for (std::size_t w = 0U; w < written.size(); ++w) {
    std::uint64_t live = written[w] & nontrivial_mask[w];
    while (live != 0U) {
      const std::size_t bit = static_cast<std::size_t>(std::countr_zero(live));
      live &= (live - 1U);
      const std::size_t idx = (w << 6U) + bit;
      dtors[idx](targets[idx]);
    }
  }
}

// Only instantiated for structs containing rfl::Flatten (Zero-Unused-Feature:
// plain non-flattened structs bypass Flatten helpers completely — SIMP-62).
template <class Target, std::size_t Offset>
consteval auto member_leaf_offsets() noexcept {
  using Members = internal::member_type_list_t<std::remove_cvref_t<Target>>;
  return []<class... Ms>(internal::MemberTypeList<Ms...>) consteval {
    constexpr std::size_t kM = sizeof...(Ms);
    constexpr std::array<std::size_t, kM> sizes{
        wire::detail::wire_member_leaf_count<Ms>()...};
    std::array<std::size_t, kM> out{};
    std::size_t cur = Offset;
    for (std::size_t k = 0; k < kM; ++k) {
      out[k] = cur;
      cur += sizes[k];
    }
    return out;
  }(Members{});
}

template <class Member, std::size_t Offset, class OrigTuple,
          bool IsFlatten =
              internal::is_flatten_field<std::remove_cvref_t<Member>>::value>
struct ConstructedMember {
  using type = std::remove_const_t<tuple_element_t<Offset, OrigTuple>>;
};

template <class Member, std::size_t Offset, class OrigTuple>
struct ConstructedMember<Member, Offset, OrigTuple, true> {
  using type = std::remove_cvref_t<Member>;
};

template <class Member, std::size_t Offset, class OrigTuple>
using constructed_member_t =
    typename ConstructedMember<Member, Offset, OrigTuple>::type;

template <class Target, std::size_t Offset, class OrigTuple, class StorageT>
auto construct_flattened_aggregate(StorageT& storage);

template <class Member, std::size_t Offset, class OrigTuple, class StorageT>
auto construct_flattened_member(StorageT& storage) {
  using U = std::remove_cvref_t<Member>;
  if constexpr (internal::is_flatten_field<U>::value) {
    using Next = std::remove_cvref_t<typename U::Type>;
    if constexpr (internal::is_flatten_field<Next>::value) {
      return U(construct_flattened_member<Next, Offset, OrigTuple>(storage));
    } else {
      return U(construct_flattened_aggregate<Next, Offset, OrigTuple>(storage));
    }
  } else {
    using OrigFieldT = std::remove_const_t<tuple_element_t<Offset, OrigTuple>>;
    return wrap_slot_value<OrigFieldT>(
        std::move(storage.template get<Offset>()));
  }
}

template <class Target, std::size_t Offset, class OrigTuple, class StorageT>
auto construct_flattened_aggregate(StorageT& storage) {
  using U = std::remove_cvref_t<Target>;
  if constexpr (internal::is_named_tuple_v<U>) {
    return [&]<std::size_t... K>(std::index_sequence<K...>) {
      return U(wrap_slot_value<
               std::remove_const_t<tuple_element_t<Offset + K, OrigTuple>>>(
          std::move(storage.template get<Offset + K>()))...);
    }(std::make_index_sequence<U::size()>{});
  } else if constexpr (!wire::detail::wire_owner_has_flatten<U>()) {
    constexpr std::size_t kCnt = wire::detail::wire_owner_leaf_count<U>();
    return [&]<std::size_t... K>(std::index_sequence<K...>) {
      return U{wrap_slot_value<
          std::remove_const_t<tuple_element_t<Offset + K, OrigTuple>>>(
          std::move(storage.template get<Offset + K>()))...};
    }(std::make_index_sequence<kCnt>{});
  } else {
    using Members = internal::member_type_list_t<U>;
    constexpr auto offsets = member_leaf_offsets<U, Offset>();
    return [&]<class... Ms>(internal::MemberTypeList<Ms...>) {
      return [&]<std::size_t... K>(std::index_sequence<K...>) {
        return U{construct_flattened_member<internal::nth_element_t<K, Ms...>,
                                            offsets[K], OrigTuple>(storage)...};
      }(std::make_index_sequence<sizeof...(Ms)>{});
    }(Members{});
  }
}

template <class Target, std::size_t Offset, class OrigTuple>
consteval bool can_construct_flattened_aggregate() noexcept;

template <class Member, std::size_t Offset, class OrigTuple>
consteval bool can_construct_flattened_member() noexcept {
  using U = std::remove_cvref_t<Member>;
  if constexpr (std::is_array_v<U>) {
    return false;
  } else if constexpr (internal::is_flatten_field<U>::value) {
    using Next = std::remove_cvref_t<typename U::Type>;
    if constexpr (std::is_pointer_v<typename U::Type>) {
      return false;
    } else if constexpr (internal::is_flatten_field<Next>::value) {
      return can_construct_flattened_member<Next, Offset, OrigTuple>() &&
             std::is_constructible_v<U, Next&&>;
    } else {
      return can_construct_flattened_aggregate<Next, Offset, OrigTuple>() &&
             std::is_constructible_v<U, Next&&>;
    }
  } else {
    using SlotVal = std::remove_const_t<tuple_element_t<Offset, OrigTuple>>;
    return !internal::is_array_v<SlotVal> &&
           std::is_constructible_v<U, SlotVal&&>;
  }
}

template <class Target, std::size_t Offset, class OrigTuple>
consteval bool can_construct_flattened_aggregate() noexcept {
  using U = std::remove_cvref_t<Target>;
  if constexpr (internal::is_named_tuple_v<U>) {
    return []<std::size_t... K>(std::index_sequence<K...>) consteval {
      return (true && ... &&
              std::is_constructible_v<
                  typename tuple_element_t<K, typename U::Fields>::Type,
                  std::remove_const_t<
                      tuple_element_t<Offset + K, OrigTuple>>&&>) &&
             requires {
               U(std::declval<std::remove_const_t<
                     tuple_element_t<Offset + K, OrigTuple>>>()...);
             };
    }(std::make_index_sequence<U::size()>{});
  } else if constexpr (!std::is_aggregate_v<U>) {
    return false;
  } else if constexpr (!wire::detail::wire_owner_has_flatten<U>()) {
    constexpr std::size_t kCnt = wire::detail::wire_owner_leaf_count<U>();
    return []<std::size_t... K>(std::index_sequence<K...>) consteval {
      return (true && ... &&
              !internal::is_array_v<std::remove_const_t<
                  tuple_element_t<Offset + K, OrigTuple>>>) &&
             requires {
               U{std::declval<std::remove_const_t<
                   tuple_element_t<Offset + K, OrigTuple>>>()...};
             };
    }(std::make_index_sequence<kCnt>{});
  } else {
    using Members = internal::member_type_list_t<U>;
    constexpr auto offsets = member_leaf_offsets<U, Offset>();
    return [&]<class... Ms>(internal::MemberTypeList<Ms...>) consteval {
      return [&]<std::size_t... K>(std::index_sequence<K...>) consteval {
        return (true && ... &&
                can_construct_flattened_member<
                    internal::nth_element_t<K, Ms...>, offsets[K],
                    OrigTuple>()) &&
               requires {
                 U{std::declval<constructed_member_t<
                     internal::nth_element_t<K, Ms...>, offsets[K],
                     OrigTuple>>()...};
               };
      }(std::make_index_sequence<sizeof...(Ms)>{});
    }(Members{});
  }
}

inline constexpr std::uint8_t kRecordFlagAllRequired = 1U << 0;
inline constexpr std::uint8_t kRecordFlagIgnoreEmpty = 1U << 1;
inline constexpr std::uint8_t kRecordFlagPositional = 1U << 2;

consteval std::uint8_t pack_record_flags(const bool all_required,
                                         const bool ignore_empty,
                                         const bool positional) noexcept {
  return static_cast<std::uint8_t>(
      (all_required ? kRecordFlagAllRequired : 0U) |
      (ignore_empty ? kRecordFlagIgnoreEmpty : 0U) |
      (positional ? kRecordFlagPositional : 0U));
}

template <class... Ts>
struct TypePack {};

template <class T, class P, bool IsNt = internal::is_named_tuple<T>::value>
struct CanonicalRecordNt {
  using type = internal::processed_t<T, P>;
};

template <class T, class P>
struct CanonicalRecordNt<T, P, true> {
  using type = T;
};

template <class T, class P>
using canonical_record_nt_t = typename CanonicalRecordNt<T, P>::type;

template <class R, class W, class P, class Members, class Fields>
struct AllSafeLiveFields : std::false_type {};

template <class R, class W, class P, class... Ms, class... F>
  requires(sizeof...(Ms) == sizeof...(F))
struct AllSafeLiveFields<R, W, P, internal::MemberTypeList<Ms...>,
                         TypePack<F...>>
    : std::bool_constant<
          (true && ... &&
           (std::is_same_v<std::remove_cvref_t<Ms>,
                           std::remove_cvref_t<typename F::Type>> &&
            is_safe_live_type<R, W, P, Ms>()))> {};

template <class R, class W, class P, bool HasActiveExtra, std::size_t Idx,
          class OrigT, class StorageT, class MemberT, std::size_t Words>
RFL_ALWAYS_INLINE void fill_seeded_slot_one(
    StorageT& storage, MemberT&& member,
    std::array<std::uint64_t, Words>& written_storage) {
  using SlotT = peel_transparent_read_t<R, W, P, OrigT>;
  auto* dst = internal::ptr_cast<SlotT*>(storage.template addr<Idx>());
  const bool present =
      (written_storage[Idx >> 6U] & (std::uint64_t{1} << (Idx & 63U))) != 0U;
  if constexpr (std::is_pointer_v<std::remove_cvref_t<MemberT>>) {
    if (!present) {
      if constexpr (internal::is_extra_fields_v<SlotT> && HasActiveExtra) {
        SlotT* const live_dst = std::construct_at(dst);
        written_storage[Idx >> 6U] |= (std::uint64_t{1} << (Idx & 63U));
        merge_extra_fields_presets(internal::unwrap_field_value(*member),
                                   internal::unwrap_field_value(*live_dst));
      } else {
        auto&& src_val = unwrap_transparent_value<R, W, P>(*member);
        std::construct_at(dst, std::move(src_val));
        written_storage[Idx >> 6U] |= (std::uint64_t{1} << (Idx & 63U));
      }
    } else if constexpr (internal::is_extra_fields_v<SlotT>) {
      merge_extra_fields_presets(
          internal::unwrap_field_value(*member),
          internal::unwrap_field_value(*std::launder(dst)));
    }
  } else {
    if (!present) {
      if constexpr (std::is_same_v<std::remove_cvref_t<MemberT>, SlotT>) {
        std::construct_at(dst, std::forward<MemberT>(member));
      } else {
        auto&& src_val = unwrap_transparent_value<R, W, P>(member);
        std::construct_at(dst, std::move(src_val));
      }
      written_storage[Idx >> 6U] |= (std::uint64_t{1} << (Idx & 63U));
    }
  }
}

template <std::size_t L>
consteval void append_name_chars(char* dst, std::size_t& cur,
                                 const internal::StringLiteral<L> s) noexcept {
  for (std::size_t j = 0U; j < L - 1U; ++j) {
    dst[cur++] = s.arr_[j];
  }
  dst[cur++] = '\0';
}

template <std::size_t L>
consteval void append_quoted_name_chars(
    char* dst, std::size_t& cur, const internal::StringLiteral<L> s) noexcept {
  dst[cur++] = '"';
  for (std::size_t j = 0U; j < L - 1U; ++j) {
    dst[cur++] = s.arr_[j];
  }
  dst[cur++] = '"';
  dst[cur++] = ':';
}

template <class FieldT>
consteval void append_quoted_field_if_clean(
    [[maybe_unused]] char* dst, [[maybe_unused]] std::size_t& cur) noexcept {
  if constexpr (is_clean_quoted_key(FieldT::name_.string_view()) &&
                !internal::is_extra_fields_v<typename FieldT::Type>) {
    append_quoted_name_chars(dst, cur, FieldT::name_);
  }
}

template <class NT>
struct RecordNtTraits;

template <class... F>
struct RecordNtTraits<NamedTuple<F...>> {
  using FieldPack = TypePack<F...>;
  using OrigTypes = Tuple<std::remove_const_t<typename F::Type>...>;
  static constexpr std::size_t size = sizeof...(F);
  static constexpr bool any_extra_fields =
      (... || internal::is_extra_fields_v<typename F::Type>);
  static constexpr std::size_t kNameBlobSize =
      (std::size_t{0} + ... +
       (std::remove_cvref_t<decltype(F::name_)>::length + std::size_t{1}));
  static constexpr std::size_t kQuotedBlobSize =
      (std::size_t{0} + ... +
       ((is_clean_quoted_key(F::name_.string_view()) &&
         !internal::is_extra_fields_v<typename F::Type>)
            ? (std::remove_cvref_t<decltype(F::name_)>::length + std::size_t{3})
            : std::size_t{0}));

  static consteval std::array<std::size_t, size> make_name_offsets() noexcept {
    std::array<std::size_t, size> offs{};
    if constexpr (size > 0U) {
      constexpr std::array<std::size_t, size> lens{
          std::remove_cvref_t<decltype(F::name_)>::length...};
      std::size_t cur = 0U;
      for (std::size_t i = 0U; i < size; ++i) {
        offs[i] = cur;
        cur += lens[i] + 1U;
      }
    }
    return offs;
  }

  static consteval std::array<char, (kNameBlobSize > 0U ? kNameBlobSize : 1U)>
  make_name_blob() noexcept {
    std::array<char, (kNameBlobSize > 0U ? kNameBlobSize : 1U)> blob{};
    if constexpr (size > 0U) {
      std::size_t cur = 0U;
      (append_name_chars(blob.data(), cur, F::name_), ...);
    }
    return blob;
  }

  static consteval std::array<std::uint32_t, size + 1U>
  make_quoted_offsets() noexcept {
    std::array<std::uint32_t, size + 1U> offs{};
    if constexpr (size > 0U) {
      constexpr std::array<std::size_t, size> qlens{
          ((is_clean_quoted_key(F::name_.string_view()) &&
            !internal::is_extra_fields_v<typename F::Type>)
               ? (std::remove_cvref_t<decltype(F::name_)>::length +
                  std::size_t{3})
               : std::size_t{0})...};
      std::size_t cur = 0U;
      for (std::size_t i = 0U; i < size; ++i) {
        offs[i] = static_cast<std::uint32_t>(cur);
        cur += qlens[i];
      }
      offs[size] = static_cast<std::uint32_t>(cur);
    }
    return offs;
  }

  static consteval std::array<char,
                              (kQuotedBlobSize > 0U ? kQuotedBlobSize : 1U)>
  make_quoted_blob() noexcept {
    std::array<char, (kQuotedBlobSize > 0U ? kQuotedBlobSize : 1U)> blob{};
    if constexpr (size > 0U) {
      std::size_t cur = 0U;
      (append_quoted_field_if_clean<F>(blob.data(), cur), ...);
    }
    return blob;
  }

  template <class R, class W, class P>
  using RawStorage = RawSlotTuple<peel_transparent_read_t<
      R, W, P, std::remove_const_t<typename F::Type>>...>;

  template <class R, class W, class P>
  static constexpr bool all_trivial_dtor =
      (true && ... &&
       std::is_trivially_destructible_v<peel_transparent_read_t<
           R, W, P, std::remove_const_t<typename F::Type>>>);

  template <class R, class W, class P>
  static constexpr std::size_t nontrivial_count =
      (std::size_t{0} + ... +
       (std::is_trivially_destructible_v<peel_transparent_read_t<
            R, W, P, std::remove_const_t<typename F::Type>>>
            ? std::size_t{0}
            : std::size_t{1}));

  template <class R, class W, class P>
  static consteval std::array<void (*)(void*) noexcept, size>
  make_dtors() noexcept {
    return std::array<void (*)(void*) noexcept, size>{
        (std::is_trivially_destructible_v<peel_transparent_read_t<
             R, W, P, std::remove_const_t<typename F::Type>>>
             ? nullptr
             : &destroy_raw_slot<peel_transparent_read_t<
                   R, W, P, std::remove_const_t<typename F::Type>>>)...};
  }

  template <class R, class W, class P, std::size_t Words>
  static consteval std::array<std::uint64_t, Words>
  make_nontrivial_mask() noexcept {
    std::array<std::uint64_t, Words> m{};
    constexpr std::array<bool, size> nt{
        (!std::is_trivially_destructible_v<peel_transparent_read_t<
            R, W, P, std::remove_const_t<typename F::Type>>>)...};
    for (std::size_t k = 0U; k < size; ++k) {
      if (nt[k]) m[k >> 6U] |= (std::uint64_t{1} << (k & 63U));
    }
    return m;
  }

  template <class T, class StorageT>
  static RFL_ALWAYS_INLINE T construct_named_tuple(StorageT& storage) {
    return [&]<std::size_t... K>(std::index_sequence<K...>) {
      return T(wrap_slot_value<std::remove_const_t<typename F::Type>>(
          std::move(storage.template get<K>()))...);
    }(std::make_index_sequence<size>{});
  }

  template <class T, class StorageT>
  static RFL_ALWAYS_INLINE T construct_plain(StorageT& storage) {
    return [&]<std::size_t... K>(std::index_sequence<K...>) {
      return T{wrap_slot_value<std::remove_const_t<typename F::Type>>(
          std::move(storage.template get<K>()))...};
    }(std::make_index_sequence<size>{});
  }

  template <class R, class W, class P, bool HasActiveExtra, class StorageT,
            class ViewT, std::size_t Words>
  static RFL_ALWAYS_INLINE void fill_seeded_slots(
      StorageT& storage, ViewT& view,
      std::array<std::uint64_t, Words>& written_storage) {
    [&]<std::size_t... K>(std::index_sequence<K...>) {
      (fill_seeded_slot_one<R, W, P, HasActiveExtra, K,
                            std::remove_const_t<typename F::Type>>(
           storage, rfl::get<K>(view), written_storage),
       ...);
    }(std::make_index_sequence<size>{});
  }
};

}  // namespace slot_detail

/// Short-mangled record deserialization engine keyed only on `(T, P, Flags,
/// Owner)` — never on `NamedTuple<Field<StringLiteral<...>, ...>...>` or
/// `std::size_t... I` — eliminating per-field name/index bloat from `.strtab`,
/// descriptors, `record_index_view`, and out-of-line read functions.
template <class T, class P, std::uint8_t Flags, class Owner = T>
struct RecordCore {
  using NamedTupleType = slot_detail::canonical_record_nt_t<T, P>;
  using Traits = slot_detail::RecordNtTraits<NamedTupleType>;
  using OrigTypes = typename Traits::OrigTypes;
  static constexpr bool all_required =
      (Flags & slot_detail::kRecordFlagAllRequired) != 0U;
  static constexpr bool ignore_empty =
      (Flags & slot_detail::kRecordFlagIgnoreEmpty) != 0U;
  static constexpr bool positional =
      (Flags & slot_detail::kRecordFlagPositional) != 0U;
  static constexpr std::size_t n = Traits::size;
  static constexpr std::size_t kPrefix = P::added_prefix_fields;
  static constexpr bool defaults =
      internal::has_default_val_v<T> && !internal::is_named_tuple_v<T>;
  static constexpr bool global =
      internal::default_if_missing_v<P> && !internal::is_named_tuple_v<T>;
  static constexpr bool external = []() consteval {
    const auto& flags = wire::detail::kSkipInputFlags<
        Owner, wire::detail::named_tuple_names_t<NamedTupleType>,
        P::preserves_bindings, kPrefix>;
    for (const bool f : flags) {
      if (f) return true;
    }
    return false;
  }();
  static constexpr bool can_seed =
      std::is_default_constructible_v<T> && !internal::is_named_tuple_v<T>;
  static constexpr bool meta_needs_seed =
      can_seed &&
      wire::meta_any_default_or_skip_read_v<Owner, NamedTupleType, P>;
  static constexpr bool needs_seed =
      defaults || global || (!internal::is_named_tuple_v<T> && external) ||
      meta_needs_seed;

  static consteval bool can_construct() noexcept {
    if constexpr (!P::preserves_bindings) {
      return false;
    } else if constexpr (internal::is_named_tuple_v<T>) {
      if constexpr (kPrefix != 0U || T::size() != n) {
        return false;
      } else {
        return []<class... F>(slot_detail::TypePack<F...>) consteval {
          return (true && ... &&
                  std::is_constructible_v<
                      typename F::Type,
                      std::remove_const_t<typename F::Type>&&>) &&
                 requires {
                   T(std::declval<
                       std::remove_const_t<typename F::Type>>()...);
                 };
        }(typename Traits::FieldPack{});
      }
    } else if constexpr (!std::is_aggregate_v<T> || n < kPrefix) {
      return false;
    } else if constexpr (!wire::detail::wire_owner_has_flatten<T>()) {
      if constexpr (kPrefix == 0U) {
        return []<class... F>(slot_detail::TypePack<F...>) consteval {
          return (true && ... &&
                  !internal::is_array_v<
                      std::remove_const_t<typename F::Type>>) &&
                 requires {
                   T{std::declval<
                       std::remove_const_t<typename F::Type>>()...};
                 };
        }(typename Traits::FieldPack{});
      } else {
        constexpr std::size_t kBody = n - kPrefix;
        return []<std::size_t... K>(std::index_sequence<K...>) consteval {
          return (true && ... &&
                  !internal::is_array_v<
                      tuple_element_t<kPrefix + K, OrigTypes>>) &&
                 requires {
                   T{std::declval<
                       tuple_element_t<kPrefix + K, OrigTypes>>()...};
                 };
        }(std::make_index_sequence<kBody>{});
      }
    } else if constexpr (wire::detail::wire_owner_leaf_count<T>() !=
                         n - kPrefix) {
      return false;
    } else {
      return slot_detail::can_construct_flattened_aggregate<T, kPrefix,
                                                            OrigTypes>();
    }
  }

  static constexpr bool supported = can_construct();
  static_assert(!(positional && Traits::any_extra_fields),
                "Positional records cannot expand extra fields.");

  static constexpr std::size_t extra_index =
      wire::detail::NamedTupleIndexTraits<NamedTupleType>::kExtraIndex;
  static constexpr bool has_extra = (extra_index < n);

  /// True when `T` can be read directly into a live `T` instance without a
  /// staging buffer, post-read move, or manual `CleanupGuard`.
  template <class R, class W>
  static consteval bool can_read_live() noexcept {
    if constexpr (!supported || internal::is_named_tuple_v<T> ||
                  !std::is_aggregate_v<T> || !P::preserves_bindings ||
                  kPrefix != 0U || has_extra || needs_seed ||
                  wire::meta_any_default_or_skip_read_v<Owner, NamedTupleType,
                                                        P> ||
                  internal::has_any_defaulted_tag_field_v<P> ||
                  internal::no_duplicate_keys_v<P> ||
                  (internal::max_depth_v<P> > 0U) ||
                  wire::detail::wire_owner_has_flatten<T>() ||
                  !std::is_nothrow_default_constructible_v<T>) {
      return false;
    } else {
      return slot_detail::AllSafeLiveFields<
          R, W, P, internal::member_type_list_t<T>,
          typename Traits::FieldPack>::value;
    }
  }

  // Contiguous null-terminated `.rodata` blob storing all N effective wire
  // names under ONE short-mangled `RecordCore` symbol, eliminating per-field
  // `rfl::Field<StringLiteral<...>, T>::name_` weak COMDAT objects and
  // improving L1 dcache locality during key matching. Explicit array types keep
  // initializer instantiation lazy until `describe()` is invoked.
  static constexpr std::array<
      char, (Traits::kNameBlobSize > 0U ? Traits::kNameBlobSize : 1U)>
      kNameBlob = Traits::make_name_blob();
  static constexpr std::array<std::size_t, n> kNameOffsets =
      Traits::make_name_offsets();
  static constexpr std::array<
      char, (Traits::kQuotedBlobSize > 0U ? Traits::kQuotedBlobSize : 1U)>
      kQuotedBlob = Traits::make_quoted_blob();
  static constexpr std::array<std::uint32_t, n + 1U> kQuotedOffsets =
      Traits::make_quoted_offsets();

  template <class R, class W, std::size_t Idx, class Field, Storage Mode,
            bool ResetLive = false>
  static consteval auto describe() {
    using OrigT = std::remove_const_t<typename Field::Type>;
    using SlotT = slot_detail::peel_transparent_read_t<R, W, P, OrigT>;
    using Slot = FieldStorage<R, W, P, SlotT, Mode>;
    constexpr bool skip_wire =
        wire::skip_input_at<Owner, NamedTupleType, Idx, P>();
    constexpr bool meta_skip =
        wire::meta_skip_read_at<Owner, NamedTupleType, Idx, P>();
    constexpr bool meta_def =
        wire::meta_default_at<Owner, NamedTupleType, Idx, P>();
    constexpr bool has_def_tag =
        internal::is_defaulted_tag_field_v<P, Owner, Field::name_>;
    constexpr auto def_tag_val =
        internal::defaulted_tag_value_v<P, Owner, Field::name_>;
    constexpr bool skip = skip_wire || meta_skip;
    constexpr bool seed =
        defaults || global ||
        (!internal::is_named_tuple_v<T> && skip_wire) ||
        (can_seed && (meta_skip || meta_def));
    constexpr std::string_view packed_name(
        kNameBlob.data() + kNameOffsets[Idx],
        std::remove_cvref_t<decltype(Field::name_)>::length);
    return Slot::template describe<all_required, ignore_empty, seed, skip,
                                   meta_def, has_def_tag, def_tag_val,
                                   ResetLive>(packed_name);
  }

  template <class R, class W, Storage Mode, bool ResetLive, class... F,
            std::size_t... I>
  static consteval std::array<typename RecordReader<R, P>::Field, n>
  make_fields_impl(slot_detail::TypePack<F...>,
                   std::index_sequence<I...>) {
    return std::array<typename RecordReader<R, P>::Field, n>{
        RecordCore::template describe<R, W, I, F, Mode, ResetLive>()...};
  }

  template <class R, class W, Storage Mode, bool ResetLive>
  static consteval std::array<typename RecordReader<R, P>::Field, n>
  make_fields() {
    return make_fields_impl<R, W, Mode, ResetLive>(
        typename Traits::FieldPack{}, std::make_index_sequence<n>{});
  }

  static constexpr DefaultConstructReason default_reason() noexcept {
    if constexpr (defaults) {
      return DefaultConstructReason::default_val;
    } else if constexpr (global || meta_needs_seed) {
      return DefaultConstructReason::default_if_missing;
    } else {
      return DefaultConstructReason::skip_input;
    }
  }

  static RFL_COLD std::optional<Error> emplace_seed(
      std::optional<T>& initial) {
    static_assert(
        std::is_default_constructible_v<T>,
        "rfl::wire::skip_input / rfl::DefaultIfMissing / rfl::DefaultVal on an "
        "aggregate struct requires the struct to be default-constructible so "
        "skipped or omitted members can preserve their default member "
        "initializers.");
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      initial.emplace();
      return std::nullopt;
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return make_default_construction_error(type_name_t<T>::name_view(),
                                             default_reason(), e.what());
    } catch (...) {
      return make_default_construction_error(type_name_t<T>::name_view(),
                                             default_reason(),
                                             "unknown exception");
    }
#endif
  }

  /// Private RAII raw-slot lifetime owner shared by `RecordCore` and
  /// constrained ordered-record operations: marks constructed raw_slots written,
  /// transfers once via `RecordCore::construct`, and deterministically
  /// destroys written non-trivial raw_slots on decline or failure.
  template <class R, class W>
  struct ScopedRawSlots {
    using RawStorage = typename Traits::template RawStorage<R, W, P>;
    static constexpr bool all_trivial_dtor =
        Traits::template all_trivial_dtor<R, W, P>;

    RawStorage storage;
    [[no_unique_address]] std::conditional_t<
        !all_trivial_dtor, std::array<std::uint64_t, kRecordMaskWords<n>>,
        std::monostate>
        written{};
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
    [[no_unique_address]] std::conditional_t<!all_trivial_dtor, bool,
                                             std::monostate>
        all_written{};
#endif

    template <std::size_t I>
    RFL_ALWAYS_INLINE void* slot_addr() noexcept {
      return storage.template addr<I>();
    }

    RFL_ALWAYS_INLINE void mark_written(
        [[maybe_unused]] const std::size_t i) noexcept {
      if constexpr (!all_trivial_dtor) {
        written[i >> 6U] |= (std::uint64_t{1} << (i & 63U));
      }
    }

    RFL_ALWAYS_INLINE void mark_all_written() noexcept {
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
      if constexpr (!all_trivial_dtor) {
        all_written = true;
      }
#endif
    }

    RFL_ALWAYS_INLINE ~ScopedRawSlots() noexcept {
      if constexpr (!all_trivial_dtor) {
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
        if (all_written) [[likely]] {
          if constexpr (kPrefix == 0U) {
            storage.destroy_all_inline();
          } else {
            storage.destroy_written_inline(written);
          }
          return;
        }
#endif
        storage.destroy_written_inline(written);
      }
    }
  };

  template <class StorageT>
  RFL_ALWAYS_INLINE static T construct(StorageT& storage) {
    if constexpr (n == 0U) {
      return T{};
    } else if constexpr (internal::is_named_tuple_v<T>) {
      return Traits::template construct_named_tuple<T>(storage);
    } else if constexpr (!wire::detail::wire_owner_has_flatten<T>()) {
      if constexpr (kPrefix == 0U) {
        return Traits::template construct_plain<T>(storage);
      } else {
        constexpr std::size_t kBody = n - kPrefix;
        return [&]<std::size_t... K>(std::index_sequence<K...>) {
          return T{slot_detail::wrap_slot_value<
              tuple_element_t<kPrefix + K, OrigTypes>>(
              std::move(storage.template get<kPrefix + K>()))...};
        }(std::make_index_sequence<kBody>{});
      }
    } else {
      return slot_detail::construct_flattened_aggregate<T, kPrefix, OrigTypes>(
          storage);
    }
  }

  template <class Vec, class StorageT>
  RFL_ALWAYS_INLINE static void emplace_from_storage(Vec& vec,
                                                     StorageT& storage) {
    if constexpr (n >= 1U && !(std::is_trivially_destructible_v<T> &&
                               std::is_trivially_move_constructible_v<T>)) {
      struct EmplaceProxy {
        StorageT& st;
        RFL_ALWAYS_INLINE operator T() const {
          return RecordCore::construct(st);
        }
      };
      if constexpr (kPrefix == 0U &&
                    !wire::detail::wire_owner_has_flatten<T>() &&
                    !std::is_constructible_v<tuple_element_t<0, OrigTypes>,
                                             EmplaceProxy>) {
        vec.emplace_back(EmplaceProxy{storage});
        return;
      }
    }
    vec.emplace_back(construct(storage));
  }

  /// Single canonical live-mode descriptor + `NameIndex` table shared by both
  /// `read_live_into_container` (root/container path) and `read_live_into`
  /// (direct/nested path) so each `(T, P, R, W)` emits only one `.rodata` copy.
  template <class R, class W>
  struct LiveDesc {
    using Executor = RecordReader<R, P>;
    static constexpr std::array<typename Executor::Field, n> fields =
        RecordCore::template make_fields<R, W, Storage::live,
                                         /*ResetLive=*/true>();
    static constexpr auto masks = make_record_masks(fields);
    static const typename Executor::Table& table() noexcept {
      static constexpr typename Executor::Table kTable{
          n > 0U ? fields.data() : nullptr,
          n,
          kRecordMaskWords<n> > 0U ? masks.convert.data() : nullptr,
          kRecordMaskWords<n> > 0U ? masks.finish.data() : nullptr,
          kRecordMaskWords<n>,
          RecordIndexHolder<positional, extra_index, fields>::kViewPtr,
          extra_index,
          nullptr,
          []() consteval -> const char* {
            if constexpr (n > 0U && kHasFastStreamCursor<R>) {
              return kQuotedBlob.data();
            } else {
              return nullptr;
            }
          }(),
          []() consteval -> const std::uint32_t* {
            if constexpr (n > 0U && kHasFastStreamCursor<R>) {
              return kQuotedOffsets.data();
            } else {
              return nullptr;
            }
          }()};
      return kTable;
    }
  };

  template <class R, class W>
  static RFL_ALWAYS_INLINE std::array<void*, n> bind_live_targets(T& out) {
    if constexpr (n == 0U) {
      (void)out;
      return {};
    } else {
      return internal::apply_to_fields(out, [](auto&... m) {
        return std::array<void*, n>{static_cast<void*>(std::addressof(
            slot_detail::unwrap_transparent_value<R, W, P>(m)))...};
      });
    }
  }

  template <class R>
  static constexpr bool kHasFastStreamCursor =
      requires(typename R::InputObjectType& c) {
        { c.can_stream_fast() } -> std::convertible_to<bool>;
      };

  template <class R>
  static std::uint8_t* tls_next_order() noexcept {
    if constexpr (kHasFastStreamCursor<R> && !positional && n >= 2U && n <= 64U) {
      static constexpr std::array<std::uint8_t, n + 1U> kInit = []() consteval {
        std::array<std::uint8_t, n + 1U> a{};
        for (std::size_t i = 0U; i < n; ++i) {
          a[i] = static_cast<std::uint8_t>(i + 1U);
        }
        a[n] = 0U;
        return a;
      }();
      thread_local std::array<std::uint8_t, n + 1U> order = kInit;
      return order.data();
    } else {
      return nullptr;
    }
  }

  template <class R, class W, class Container>
  static bool read_live_into_container(const R& reader, Container&& container,
                                       T& out, std::optional<Error>& err_out) {
    using Desc = LiveDesc<R, W>;
    std::array<void*, n> targets = bind_live_targets<R, W>(out);
    std::array<std::uint64_t, kRecordMaskWords<n>> seen{};

    return read_record_container_table_into<positional, R, P>(
        reader, std::forward<Container>(container), Desc::table(),
        targets.data(), seen.data(), err_out, nullptr, nullptr,
        tls_next_order<R>());
  }

  /// Ordinary direct in-place read into an already-default-constructed live
  /// `T& out` (zero staging tuple, zero post-read moves, zero `CleanupGuard`).
  template <class R, class W>
  static bool read_live_into_ordinary(const R& reader,
                                      const typename R::InputVarType& input,
                                      T& out, std::optional<Error>& err_out) {
    using Desc = LiveDesc<R, W>;
    std::array<void*, n> targets = bind_live_targets<R, W>(out);
    std::array<std::uint64_t, kRecordMaskWords<n>> seen{};

    return read_record_table_into<positional, R, P, n>(
        reader, input, Desc::table(), targets.data(), seen.data(), err_out,
        nullptr, nullptr, tls_next_order<R>());
  }

  template <class R, class W>
  static consteval bool can_try_ordered() noexcept {
    if constexpr (positional || has_extra || needs_seed || external ||
                  !std::is_same_v<Owner, T>) {
      return false;
    } else {
      return detail::OrderedRecordReader<R, W, T, P>::enabled;
    }
  }

  /// Direct in-place read into an already-default-constructed live `T& out`,
  /// attempting the shared constrained ordered-record trial once when eligible.
  template <class R, class W>
  static bool read_live_into(const R& reader,
                             const typename R::InputVarType& input, T& out,
                             std::optional<Error>& err_out) {
    if constexpr (can_try_ordered<R, W>()) {
      ScopedRawSlots<R, W> raw_slots;
      const FastReadStatus st =
          detail::OrderedRecordReader<R, W, T, P>::template try_read_token<
              RecordCore>(input, raw_slots, err_out);
      if (st == FastReadStatus::success) [[likely]] {
        out = construct(raw_slots.storage);
        return true;
      }
      if (st == FastReadStatus::mismatch) [[unlikely]] {
        return false;
      }
    }
    return read_live_into_ordinary<R, W>(reader, input, out, err_out);
  }

  /// Validates/opens the container ONCE before invoking `make_target()` to
  /// construct `T` in place, rolling back via `rollback()` if reading fails or
  /// throws (SIMP-142: prevents duplicate `to_object`/`to_array` calls and
  /// premature NSDMI execution on wrong-kind inputs at root and nested levels).
  template <class R, class W, class MakeTarget, class Rollback>
  static bool read_live_into_lazy(const R& reader,
                                  const typename R::InputVarType& input,
                                  MakeTarget&& make_target,
                                  Rollback&& rollback,
                                  std::optional<Error>& err_out) {
    if constexpr (!can_speculatively_default_construct_v<R, T>) {
      if (!guard_observable_effect(reader)) [[unlikely]] {
        err_out.emplace("Could not parse document.");
        return false;
      }
    }
    struct RollbackGuard {
      Rollback& fn;
      bool armed = true;
      ~RollbackGuard() noexcept {
        if (armed) fn();
      }
    };
    if constexpr (can_try_ordered<R, W>()) {
      ScopedRawSlots<R, W> raw_slots;
      const FastReadStatus st =
          detail::OrderedRecordReader<R, W, T, P>::template try_read_token<
              RecordCore>(input, raw_slots, err_out);
      if (st == FastReadStatus::success) [[likely]] {
        T& out = make_target();
        RollbackGuard guard{rollback};
        out = construct(raw_slots.storage);
        guard.armed = false;
        return true;
      }
      if (st == FastReadStatus::mismatch) [[unlikely]] {
        return false;
      }
    }
    constexpr bool kHasDirectValue = []() consteval {
      if constexpr (positional) {
        return requires {
          reader.read_array_value(std::declval<RecordReader<R, P>&>(), input);
        };
      } else {
        return requires {
          reader.read_object_value(std::declval<RecordReader<R, P>&>(), input);
        };
      }
    }();
    if constexpr (kHasDirectValue) {
      if constexpr (positional) {
        if constexpr (requires { input.is_array(); }) {
          if (!input.is_array()) [[unlikely]] {
            err_out.emplace("Could not cast to array!");
            return false;
          }
        }
      } else {
        if constexpr (requires { input.is_object(); }) {
          if (!input.is_object()) [[unlikely]] {
            err_out.emplace("Could not cast to object!");
            return false;
          }
        }
      }
      T& out = make_target();
      RollbackGuard guard{rollback};
      if (!read_live_into_ordinary<R, W>(reader, input, out, err_out))
          [[unlikely]] {
        return false;
      }
      guard.armed = false;
      return true;
    } else {
      auto container = [&]() {
        if constexpr (positional) {
          return reader.to_array(input);
        } else {
          return reader.to_object(input);
        }
      }();
      if (!container) [[unlikely]] {
        err_out.emplace(std::move(container).error());
        return false;
      }
      T& out = make_target();
      RollbackGuard guard{rollback};
      if (!read_live_into_container<R, W>(reader, std::move(*container), out,
                                          err_out)) [[unlikely]] {
        return false;
      }
      guard.armed = false;
      return true;
    }
  }

  template <class R, class W>
  static Result<T> read_ordinary(const R& reader,
                                 const typename R::InputVarType& input) {
    if constexpr (n == 0U && !std::is_void_v<Owner>) {
      using EffectiveMeta = internal::effective_meta_target_t<Owner>;
      if constexpr (internal::metadata_needs_wire_processing_v<EffectiveMeta>) {
        (void)wire::meta_any_default_or_skip_read_v<Owner, NamedTupleType, P>;
      }
    }
    if constexpr (can_read_live<R, W>() &&
                  can_speculatively_default_construct_v<R, T>) {
      constexpr bool kHasDirectValue = []() consteval {
        if constexpr (positional) {
          return requires {
            reader.read_array_value(std::declval<RecordReader<R, P>&>(), input);
          };
        } else {
          return requires {
            reader.read_object_value(std::declval<RecordReader<R, P>&>(),
                                     input);
          };
        }
      }();
      if constexpr (kHasDirectValue) {
        if constexpr (positional) {
          if constexpr (requires { input.is_array(); }) {
            if (!input.is_array()) [[unlikely]] {
              return error("Could not cast to array!");
            }
          }
        } else {
          if constexpr (requires { input.is_object(); }) {
            if (!input.is_object()) [[unlikely]] {
              return error("Could not cast to object!");
            }
          }
        }
        T out{};
        std::optional<Error> err;
        if (!read_live_into_ordinary<R, W>(reader, input, out, err))
            [[unlikely]] {
          return error(std::move(*err));
        }
        return out;
      } else {
        auto container = [&]() {
          if constexpr (positional) {
            return reader.to_array(input);
          } else {
            return reader.to_object(input);
          }
        }();
        if (!container) [[unlikely]] {
          return error(std::move(container).error());
        }
        T out{};
        std::optional<Error> err;
        if (!read_live_into_container<R, W>(reader, std::move(*container), out,
                                            err)) [[unlikely]] {
          return error(std::move(*err));
        }
        return out;
      }
    } else {
      return read_raw_impl<R, W>(reader, input);
    }
  }

  template <class R, class W>
  static Result<T> read(const R& reader,
                        const typename R::InputVarType& input) {
    if constexpr (can_try_ordered<R, W>()) {
      ScopedRawSlots<R, W> raw_slots;
      std::optional<Error> err;
      const FastReadStatus st =
          detail::OrderedRecordReader<R, W, T, P>::template try_read_token<
              RecordCore>(input, raw_slots, err);
      if (st == FastReadStatus::success) [[likely]] {
        return slot_detail::make_result_from<T>(
            [&]() -> T { return construct(raw_slots.storage); });
      }
      if (st == FastReadStatus::mismatch) [[unlikely]] {
        return error(std::move(*err));
      }
    }
    return read_ordinary<R, W>(reader, input);
  }

  /// Placement-constructs `T` directly into uninitialized storage `dst` from
  /// raw raw_slots via C++17 guaranteed copy elision (zero move of `T`).
  template <class R, class W>
  static bool read_into_raw_at(const R& reader,
                               const typename R::InputVarType& input,
                               std::remove_reference_t<T>* dst,
                               std::optional<Error>& err_out) {
    if constexpr (can_try_ordered<R, W>()) {
      ScopedRawSlots<R, W> raw_slots;
      const FastReadStatus st =
          detail::OrderedRecordReader<R, W, T, P>::template try_read_token<
              RecordCore>(input, raw_slots, err_out);
      if (st == FastReadStatus::success) [[likely]] {
        ::new (static_cast<void*>(dst)) T(construct(raw_slots.storage));
        return true;
      }
      if (st == FastReadStatus::mismatch) [[unlikely]] {
        return false;
      }
    }
    RawScope<R, W> scope;
    if (!read_raw_fill<R, W>(reader, input, scope.storage, scope.targets,
                             scope.written_storage, err_out)) [[unlikely]] {
      return false;
    }
    ::new (static_cast<void*>(dst)) T(construct(scope.storage));
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
    scope.inline_destroy = true;
#endif
    return true;
  }

  /// Appends `T` directly into `vec` from raw raw_slots via guaranteed copy
  /// elision proxy (zero move of `T` on string/vector-heavy records).
  template <class R, class W, class Vec>
  static bool read_into_raw_vec(const R& reader,
                                const typename R::InputVarType& input,
                                Vec& vec, std::optional<Error>& err_out) {
    if constexpr (can_try_ordered<R, W>()) {
      ScopedRawSlots<R, W> raw_slots;
      const FastReadStatus st =
          detail::OrderedRecordReader<R, W, T, P>::template try_read_token<
              RecordCore>(input, raw_slots, err_out);
      if (st == FastReadStatus::success) [[likely]] {
        emplace_from_storage(vec, raw_slots.storage);
        return true;
      }
      if (st == FastReadStatus::mismatch) [[unlikely]] {
        return false;
      }
    }
    RawScope<R, W> scope;
    if (!read_raw_fill<R, W>(reader, input, scope.storage, scope.targets,
                             scope.written_storage, err_out)) [[unlikely]] {
      return false;
    }
    emplace_from_storage(vec, scope.storage);
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
    scope.inline_destroy = true;
#endif
    return true;
  }

 private:
  /// Single canonical raw-mode descriptor + `NameIndex` table for `(T, P, R, W)`.
  template <class R, class W>
  struct RawDesc {
    using Executor = RecordReader<R, P>;
    static constexpr std::array<typename Executor::Field, n> fields =
        RecordCore::template make_fields<R, W, Storage::raw,
                                         /*ResetLive=*/false>();
    static constexpr auto masks = make_record_masks(fields);
    static constexpr bool kHasActiveExtra = []() consteval {
      if constexpr (has_extra) {
        return fields[extra_index].extra;
      } else {
        return false;
      }
    }();
    static const typename Executor::Table& table() noexcept {
      static constexpr typename Executor::Table kTable{
          n > 0U ? fields.data() : nullptr,
          n,
          kRecordMaskWords<n> > 0U ? masks.convert.data() : nullptr,
          kRecordMaskWords<n> > 0U ? masks.finish.data() : nullptr,
          kRecordMaskWords<n>,
          RecordIndexHolder<positional, extra_index, fields>::kViewPtr,
          extra_index,
          kHasActiveExtra ? &ExtraKeyTracker::remember : nullptr,
          []() consteval -> const char* {
            if constexpr (n > 0U && kHasFastStreamCursor<R>) {
              return kQuotedBlob.data();
            } else {
              return nullptr;
            }
          }(),
          []() consteval -> const std::uint32_t* {
            if constexpr (n > 0U && kHasFastStreamCursor<R>) {
              return kQuotedOffsets.data();
            } else {
              return nullptr;
            }
          }()};
      return kTable;
    }
  };

  template <class R, class W>
  struct RawScope {
    using Desc = RawDesc<R, W>;
    using RawStorage = typename Traits::template RawStorage<R, W, P>;
    static constexpr bool has_active_extra = Desc::kHasActiveExtra;
    static constexpr bool all_trivial_dtor =
        Traits::template all_trivial_dtor<R, W, P>;
    static constexpr std::size_t nontrivial_count =
        Traits::template nontrivial_count<R, W, P>;
    static constexpr bool track_written =
        !all_trivial_dtor || has_active_extra || needs_seed;

    RawStorage storage;
    std::array<void*, n> targets = storage.addrs();
    std::conditional_t<track_written,
                       std::array<std::uint64_t, kRecordMaskWords<n>>,
                       std::monostate>
        written_storage{};
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
    bool inline_destroy = false;
#endif

    RFL_COLD void destroy_written_cold() noexcept {
      if constexpr (!all_trivial_dtor) {
        if constexpr (nontrivial_count <= 4U) {
          storage.destroy_written_inline(written_storage);
        } else {
          static constexpr std::array<void (*)(void*) noexcept, n> dtors =
              Traits::template make_dtors<R, W, P>();
          static constexpr auto nontrivial_mask =
              Traits::template make_nontrivial_mask<R, W, P,
                                                    kRecordMaskWords<n>>();
          slot_detail::destroy_written_slots(targets, dtors, written_storage,
                                             nontrivial_mask);
        }
      }
    }

    RFL_ALWAYS_INLINE ~RawScope() noexcept {
      if constexpr (!all_trivial_dtor) {
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
        if (inline_destroy) [[likely]] {
          if constexpr (kPrefix == 0U) {
            storage.destroy_all_inline();
          } else {
            storage.destroy_written_inline(written_storage);
          }
          return;
        }
#endif
        destroy_written_cold();
      }
    }
  };

  template <class R, class W, class RawStorage, class WrittenStorage>
  static bool read_raw_fill(const R& reader,
                            const typename R::InputVarType& input,
                            RawStorage& storage,
                            std::array<void*, n>& targets,
                            WrittenStorage& written_storage,
                            std::optional<Error>& err_out) {
    using Desc = RawDesc<R, W>;
    static constexpr bool has_active_extra = Desc::kHasActiveExtra;
    static constexpr bool track_written =
        !std::is_same_v<WrittenStorage, std::monostate>;

    std::array<std::uint64_t, kRecordMaskWords<n>> seen{};
    std::uint64_t* written_ptr = nullptr;
    if constexpr (track_written) written_ptr = written_storage.data();

    std::conditional_t<has_active_extra, ExtraKeyTracker, std::monostate>
        extras_storage{};
    void* extras_ptr = nullptr;
    if constexpr (has_active_extra) {
      extras_ptr = &extras_storage;
    }

    // DefaultVal and explicit DefaultIfMissing both promise a valid parent
    // seed T{} before parsing children (matching Queue 157bc519), guarded by
    // guard_observable_effect(reader) so malformed input triggers zero effects.
    // Catch default-construction failures only around initial.emplace() so
    // final aggregate move construction cannot be mislabeled.
    std::conditional_t<needs_seed, std::optional<T>, std::monostate> initial{};
    if constexpr (needs_eager_default_seed_v<T, P>) {
      if (!guard_observable_effect(reader)) [[unlikely]] {
        err_out.emplace("Could not parse document.");
        return false;
      }
      if (auto err = emplace_seed(initial)) [[unlikely]] {
        err_out.emplace(std::move(*err));
        return false;
      }
    }
    if (!read_record_table_into<positional, R, P, n>(
            reader, input, Desc::table(), targets.data(), seen.data(), err_out,
            written_ptr, extras_ptr, tls_next_order<R>())) [[unlikely]] {
      return false;
    }
    if (reader_has_syntax_error(reader)) [[unlikely]] {
      err_out.emplace("Could not parse document.");
      return false;
    }
    if constexpr (needs_seed && n > 0U) {
      bool missing_any = false;
      for (std::size_t w = 0U; w < kRecordMaskWords<n>; ++w) {
        const std::size_t rem = n - (w << 6U);
        const std::uint64_t full =
            rem >= 64U ? ~std::uint64_t{0} : ((std::uint64_t{1} << rem) - 1U);
        if ((written_storage[w] & full) != full) {
          missing_any = true;
          break;
        }
      }
      if (missing_any || has_active_extra) {
        if (!initial) {
          if (!guard_observable_effect(reader)) [[unlikely]] {
            err_out.emplace("Could not parse document.");
            return false;
          }
          if (auto err = emplace_seed(initial)) [[unlikely]] {
            err_out.emplace(std::move(*err));
            return false;
          }
        }
        auto view = P::template process<T>(to_view(*initial));
        Traits::template fill_seeded_slots<R, W, P, has_active_extra>(
            storage, view, written_storage);
      }
    }
    constexpr bool kPureConstruct =
        internal::is_named_tuple_v<T> ||
        aggregate_has_no_own_user_ctor_or_dtor<T>();
    if constexpr (!kPureConstruct) {
      if (!guard_observable_effect(reader)) [[unlikely]] {
        err_out.emplace("Could not parse document.");
        return false;
      }
    }
    return true;
  }

  template <class R, class W>
  static Result<T> read_raw_impl(const R& reader,
                                 const typename R::InputVarType& input) {
    RawScope<R, W> scope;
    std::optional<Error> err;
    if (!read_raw_fill<R, W>(reader, input, scope.storage, scope.targets,
                             scope.written_storage, err)) [[unlikely]] {
      return error(std::move(*err));
    }
#if !defined(RFL_PARSING_DISABLE_INLINE_RAW_DTOR)
    scope.inline_destroy = true;
#endif
    return slot_detail::make_result_from<T>(
        [&]() -> T { return construct(scope.storage); });
  }
};

template <class T, class P, bool AllRequired = internal::no_optionals_v<P>,
          bool IgnoreEmpty = false,
          bool Positional = internal::no_field_names_v<P>, class Owner = T>
using RecordSlotsFor =
    RecordCore<T, P,
               slot_detail::pack_record_flags(AllRequired, IgnoreEmpty,
                                              Positional),
               Owner>;

/// Backward-compatible public `RecordSlots` facade inheriting from short-named
/// `RecordCore` so existing callers and tests passing `NT` keep compiling while
/// all emitted descriptors and read functions mangle without `NamedTuple`.
template <class T, class P,
          class NT = slot_detail::canonical_record_nt_t<T, P>,
          bool AllRequired = internal::no_optionals_v<P>,
          bool IgnoreEmpty = false,
          bool Positional = internal::no_field_names_v<P>, class Owner = T>
struct RecordSlots
    : RecordSlotsFor<T, P, AllRequired, IgnoreEmpty, Positional, Owner> {
  static_assert(
      std::is_same_v<NT, slot_detail::canonical_record_nt_t<T, P>>,
      "RecordSlots NT must match the canonical processed NamedTuple type.");
};
}  // namespace rfl::parsing
#endif
