#ifndef RFL_PARSING_VECTORREADER_HPP_
#define RFL_PARSING_VECTORREADER_HPP_

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/is_basic_type.hpp"
#include "../wire.hpp"
#include "EffectGuard.hpp"
#include "Parser_base.hpp"
#include "ReadOwnership.hpp"
#include "is_inplace_vector.hpp"
#include "is_map_like.hpp"
#include "is_set_like.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

namespace vector_reader_detail {

template <class R, class W, class P, class T>
consteval bool compute_provably_pure_movable_for() noexcept;

template <class R, class W, class P, class... Fs>
consteval bool all_members_pure_movable_for(
    internal::MemberTypeList<Fs...>) noexcept {
  return (compute_provably_pure_movable_for<
              R, W, P, std::remove_const_t<std::remove_reference_t<Fs>>>() &&
          ...);
}

template <class R, class W, class P, class... Ts>
consteval bool all_tuple_elems_pure_movable_for(std::tuple<Ts...>*) noexcept {
  return (compute_provably_pure_movable_for<
              R, W, P, std::remove_const_t<std::remove_reference_t<Ts>>>() &&
          ...);
}

// Volatile-preserving pure-movable whitelist for skipped-on-deserialization
// payloads (`rfl::Skip<T>`): peels wrapper layers and `optional`/`array` while
// never decomposing aggregates.
template <class T>
consteval bool is_pure_movable_skipped_payload() noexcept {
  if constexpr (std::is_volatile_v<std::remove_reference_t<T>>) {
    return false;
  } else {
    using U = std::remove_cvref_t<T>;
    if constexpr (internal::is_value_wrapper_v<U> ||
                  internal::is_commented_wrapper_v<U>) {
      if constexpr (requires { typename U::Type; }) {
        return is_pure_movable_skipped_payload<typename U::Type>();
      } else {
        return false;
      }
    } else if constexpr (effect_guard_detail::is_std_optional_v<U> ||
                         effect_guard_detail::is_std_array<U>::value) {
      return is_pure_movable_skipped_payload<typename U::value_type>();
    } else {
      return effect_guard_detail::is_known_pure_movable_non_aggregate<U>();
    }
  }
}

template <class R, class W, class P, class T>
consteval bool compute_provably_pure_movable_for() noexcept {
  if constexpr (std::is_volatile_v<std::remove_reference_t<T>>) {
    return false;
  } else {
    using U = std::remove_cvref_t<T>;
    if constexpr (!is_default_parser_v<R, W, U, P> ||
                  internal::has_read_reflector<U> ||
                  effect_guard_detail::reader_has_custom_ctor<R, U>()) {
      return false;
    } else if constexpr (internal::is_value_wrapper_v<U> ||
                         internal::is_commented_wrapper_v<U>) {
      if constexpr (requires { U::skip_deserialization_; }) {
        if constexpr (U::skip_deserialization_) {
          return is_pure_movable_skipped_payload<typename U::Type>();
        } else {
          return compute_provably_pure_movable_for<R, W, P, typename U::Type>();
        }
      } else if constexpr (requires { typename U::Type; }) {
        // Peel one wrapper layer at a time so intermediate reflectors or custom
        // parsers (e.g. Rename<"x", Attribute<Custom>>) stop recursion cleanly.
        return compute_provably_pure_movable_for<R, W, P, typename U::Type>();
      } else {
        return false;
      }
    } else if constexpr (internal::has_reflection_type_v<U>) {
      return false;
    } else if constexpr (effect_guard_detail::is_std_optional_v<U> ||
                         effect_guard_detail::is_std_array<U>::value) {
      return compute_provably_pure_movable_for<R, W, P,
                                               typename U::value_type>();
    } else if constexpr (effect_guard_detail::is_std_pair<U>::value) {
      using TupleT = std::tuple<typename U::first_type, typename U::second_type>;
      if constexpr (!is_default_parser_v<R, W, TupleT, P>) {
        return false;
      } else if constexpr (!compute_provably_pure_movable_for<
                               R, W, P, typename U::first_type>()) {
        return false;
      } else {
        return compute_provably_pure_movable_for<R, W, P,
                                                 typename U::second_type>();
      }
    } else if constexpr (effect_guard_detail::is_std_tuple<U>::value) {
      return all_tuple_elems_pure_movable_for<R, W, P>(
          static_cast<U*>(nullptr));
    } else if constexpr (effect_guard_detail::
                             is_known_pure_movable_non_aggregate<U>()) {
      return true;
    } else if constexpr (!P::preserves_bindings ||
                         !std::is_move_constructible_v<U>) {
      // Short-circuits BEFORE `is_decomposable_plain_aggregate_prefix<U>()` so
      // non-binding-preserving processors and move-assign-only aggregates never
      // instantiate `num_fields`/`processed_t` or recurse into dropped members.
      return false;
    } else if constexpr (effect_guard_detail::
                             is_decomposable_plain_aggregate_prefix<U>()) {
      using Members = internal::member_type_list_t<U>;
      if constexpr (!effect_guard_detail::aggregate_no_base_no_user_dtor_impl<
                        U>(Members{}) ||
                    wire::detail::wire_owner_has_flatten<U>()) {
        return false;
      } else if constexpr (wire::detail::aggregate_has_wire_skip_input<U, P>()) {
        return false;
      } else {
        return all_members_pure_movable_for<R, W, P>(Members{});
      }
    } else {
      return false;
    }
  }
}

}  // namespace vector_reader_detail

template <class R, class W, class P, class T>
inline constexpr bool is_provably_pure_movable_for_v =
    vector_reader_detail::compute_provably_pure_movable_for<R, W, P, T>();

template <class R, class W, class VecType, class ProcessorsType>
class VectorReader {
 private:
  using InputVarType = typename R::InputVarType;
  using T = typename VecType::value_type;

  static constexpr auto parsed_type() {
    if constexpr (is_map_like_v<VecType>) {
      using K = std::remove_cvref_t<typename T::first_type>;
      using V = std::remove_cvref_t<typename T::second_type>;
      return std::type_identity<std::pair<K, V>>{};
    } else {
      return std::type_identity<std::remove_cvref_t<T>>{};
    }
  }

  using ParsedType = typename decltype(parsed_type())::type;

  static consteval bool is_default_element_parser() noexcept {
    return is_default_parser_v<R, W, ParsedType, ProcessorsType>;
  }

  static consteval bool has_direct_read_basic_into() noexcept {
    return internal::is_basic_type_v<ParsedType> &&
           is_default_element_parser() &&
           requires(const R& r, const InputVarType& v, ParsedType& out,
                    std::optional<Error>& err) {
             r.template read_basic_into<ParsedType>(v, out, err);
           };
  }

  static consteval bool has_direct_read_into() noexcept {
    using Prs = Parser<R, W, ParsedType, ProcessorsType>;
    if constexpr (is_default_element_parser() &&
                  requires {
                    { Prs::supports_read_into() } -> std::same_as<bool>;
                  }) {
      return Prs::supports_read_into();
    } else {
      return false;
    }
  }

  static consteval bool has_direct_read_into_raw() noexcept {
    using Prs = Parser<R, W, ParsedType, ProcessorsType>;
    if constexpr (is_default_element_parser() &&
                  is_standard_vector_container_v<VecType> &&
                  std::is_move_constructible_v<ParsedType> &&
                  !std::is_trivially_move_constructible_v<ParsedType> &&
                  requires {
                    { Prs::supports_read_into_raw() } -> std::same_as<bool>;
                  }) {
      return Prs::supports_read_into_raw();
    } else {
      return false;
    }
  }

  static consteval bool can_emplace_and_rollback_back() noexcept {
    return !is_map_like_v<VecType> && !is_set_like_v<VecType> &&
           !is_inplace_vector_v<VecType> &&
           requires(VecType& v) {
             { v.emplace_back() } -> std::same_as<ParsedType&>;
             v.pop_back();
           };
  }

  static consteval bool has_bounded_reserve_hints() noexcept {
    if constexpr (requires { R::PullSource::has_bounded_container_sizes; }) {
      return static_cast<bool>(R::PullSource::has_bounded_container_sizes);
    } else {
      return false;
    }
  }

 public:
  static consteval bool compute_prefers_exact_stream_reserve() noexcept {
    if constexpr (!(requires(VecType& v) { v.reserve(std::size_t{0}); } &&
                    !is_inplace_vector_v<VecType>)) {
      return false;
    } else if constexpr (std::is_trivially_move_constructible_v<T> &&
                         std::is_trivially_destructible_v<T>) {
      return false;
    } else if constexpr (!is_default_element_parser()) {
      return true;
    } else {
      return !is_provably_pure_movable_for_v<R, W, ProcessorsType, ParsedType>;
    }
  }

  /// True when the container supports `.reserve()` and its element type may
  /// have a non-trivial user-defined move constructor (so exact streaming
  /// element pre-counting avoids geometric-growth element moves).
  static constexpr bool prefers_exact_stream_reserve =
      compute_prefers_exact_stream_reserve();

  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _vec The vector to read into.
   */
  VectorReader(const R* _r, VecType* _vec)
      : num_inserted_(0), r_(_r), vec_(_vec) {}

  ~VectorReader() = default;

  std::optional<Error> reserve(const std::size_t _size) const noexcept {
    if constexpr (requires { vec_->reserve(_size); } &&
                  !is_inplace_vector_v<VecType>) {
      if (_size == 0U) {
        return std::nullopt;
      }
      if constexpr (requires { vec_->max_size(); }) {
        if (_size > vec_->max_size()) [[unlikely]] {
          return Error("Requested container reserve size exceeds max_size.");
        }
      }
      std::size_t to_reserve = _size;
      if constexpr (!has_bounded_reserve_hints()) {
        constexpr std::size_t kMaxUntrustedElems = 65536U;
        constexpr std::size_t kMaxUntrustedBytes = 16U * 1024U * 1024U;
        constexpr std::size_t kElemBytes = sizeof(T) > 0U ? sizeof(T) : 1U;
        constexpr std::size_t kByteElems = kMaxUntrustedBytes / kElemBytes;
        constexpr std::size_t kCap =
            kByteElems == 0U
                ? 1U
                : (kByteElems < kMaxUntrustedElems ? kByteElems
                                                   : kMaxUntrustedElems);
        if (to_reserve > kCap) {
          to_reserve = kCap;
        }
      }
#if RFL_HAS_EXCEPTIONS
      try {
        vec_->reserve(to_reserve);
      } catch (const std::exception& e) {
        return Error(e.what());
      } catch (...) {
        return Error("Unknown exception while reserving vector capacity.");
      }
#else
      vec_->reserve(to_reserve);
#endif
    }
    return std::nullopt;
  }

  /// MC-guarded bounded streaming reserve hint for top-level / depth-1 vectors
  /// when exact array cardinality is unavailable (no BoundaryBuf).
  /// - Empty `[]` passes `_rem_bytes == 0U` -> zero mallocs.
  /// - Nested arrays (`_depth > 1U`) and small slices (`< max(512, 8*sizeof)`)
  ///   perform zero pre-allocation.
  /// - Capped to <= 256 KiB and <= 128 elements (32 for small elems) so peak
  ///   live RAM stays <= 1.60 MiB on 65K/1M scaling while eliminating realloc
  ///   cascades on large top-level record arrays (e.g. Twitter `statuses`).
  std::optional<Error> reserve_stream_hint(
      [[maybe_unused]] const std::size_t _rem_bytes,
      [[maybe_unused]] const std::uint32_t _depth) const noexcept {
#if !defined(RFL_PARSING_DISABLE_STREAM_VEC_RESERVE)
    if constexpr (is_standard_vector_container_v<VecType>) {
      constexpr std::size_t kElemBytes = sizeof(T) > 0U ? sizeof(T) : 1U;
      constexpr std::size_t kMinRem =
          (kElemBytes * 8U > 512U) ? (kElemBytes * 8U) : 512U;
      if (_depth <= 1U && _rem_bytes >= kMinRem && vec_->capacity() == 0U) {
        constexpr std::size_t kDiv =
            (kElemBytes * 4U > 64U) ? (kElemBytes * 4U) : 64U;
        constexpr std::size_t kMaxBySize = (kElemBytes >= 200U) ? 128U : 32U;
        constexpr std::size_t kMaxByMem =
            (262144U / kElemBytes > 4U) ? (262144U / kElemBytes) : 4U;
        constexpr std::size_t kMaxCap =
            kMaxBySize < kMaxByMem ? kMaxBySize : kMaxByMem;
        const std::size_t est = _rem_bytes / kDiv;
        if (est >= 2U) {
          std::size_t cap = std::bit_ceil(est < 4U ? std::size_t{4U} : est);
          if (cap > kMaxCap) cap = kMaxCap;
          return reserve(cap);
        }
      }
    }
#endif
    return std::nullopt;
  }

  /**
   * @brief Reads a single variable from the input.
   *
   * @param _var The input variable to read from.
   * @return An optional error.
   */
  RFL_ALWAYS_INLINE std::optional<Error> read(const InputVarType& _var) const {
    ReadScope<ProcessorsType> scope(*r_);
    if constexpr (has_direct_read_basic_into()) {
      if constexpr (std::is_same_v<ParsedType, std::string> &&
                    can_emplace_and_rollback_back()) {
        std::string& slot = vec_->emplace_back();
        struct PopGuard {
          VecType* vec;
          bool armed = true;
          ~PopGuard() noexcept {
            if (armed) vec->pop_back();
          }
        } guard{vec_};
        std::optional<Error> err;
        if (!r_->template read_basic_into<std::string>(_var, slot, err))
            [[unlikely]] {
          guard.armed = false;
          vec_->pop_back();
          return wrap_error("", index(), std::move(*err));
        }
        guard.armed = false;
        scope.retain();
        return std::nullopt;
      } else {
        ParsedType val{};
        std::optional<Error> err;
        if (!r_->template read_basic_into<ParsedType>(_var, val, err))
            [[unlikely]] {
          return wrap_error("", index(), std::move(*err));
        }
        return append_parsed(std::move(val), scope);
      }
    } else if constexpr (can_emplace_and_rollback_back() &&
                         has_direct_read_into() &&
                         can_speculatively_default_construct_v<R, ParsedType>) {
      std::optional<Error> err;
      const bool ok =
          Parser<R, W, ParsedType, ProcessorsType>::read_into_lazy(
              *r_, _var, [&]() -> ParsedType& { return vec_->emplace_back(); },
              [&]() noexcept { vec_->pop_back(); }, err);
      if (!ok) [[unlikely]] {
        return wrap_error("", index(), std::move(*err));
      }
      scope.retain();
      return std::nullopt;
    } else if constexpr (has_direct_read_into_raw()) {
      std::optional<Error> err;
      if (!Parser<R, W, ParsedType, ProcessorsType>::read_into_raw_vec(
              *r_, _var, *vec_, err)) [[unlikely]] {
        return wrap_error("", index(), std::move(*err));
      }
      scope.retain();
      return std::nullopt;
    } else {
      auto res =
          guarded_parser_read<Parser<R, W, ParsedType, ProcessorsType>>(*r_,
                                                                        _var);
      if (!res) [[unlikely]] {
        // The message stays as it is, but the index of the element becomes
        // part of the path.
        return wrap_error("", index(), std::move(res).error());
      }
      return append_parsed(std::move(*res), scope);
    }
  }

 private:
  RFL_ALWAYS_INLINE std::optional<Error> append_parsed(
      ParsedType&& _val, ReadScope<ProcessorsType>& _scope) const {
    if constexpr (is_map_like_v<VecType> || is_set_like_v<VecType>) {
      const auto before = vec_->size();
      if constexpr (requires(VecType& _vec, ParsedType&& _v) {
                      typename VecType::key_compare;
                      _vec.emplace_hint(_vec.end(), std::move(_v));
                    }) {
        vec_->emplace_hint(vec_->end(), std::move(_val));
      } else {
        vec_->insert(std::move(_val));
      }
      ++num_inserted_;
      if (vec_->size() == before) return std::nullopt;
    } else if constexpr (is_inplace_vector_v<VecType>) {
      if (!vec_->try_emplace_back(std::move(_val))) {
        return Error("Too many elements, capacity is " +
                     std::to_string(vec_->capacity()) + ".");
      }
    } else {
      vec_->emplace_back(std::move(_val));
    }
    _scope.retain();
    return std::nullopt;
  }

  /// Returns the index of the element that is currently being read.
  size_t index() const {
    if constexpr (is_map_like_v<VecType> || is_set_like_v<VecType>) {
      // Inserting a duplicate does not change the size of a map or set.
      return num_inserted_;
    } else {
      return vec_->size();
    }
  }

 private:
  /// The number of elements inserted into a map or set so far.
  mutable size_t num_inserted_;

  /// The underlying reader.
  const R* r_;

  /// The underlying vector.
  VecType* vec_;
};

}  // namespace rfl::parsing

#endif
