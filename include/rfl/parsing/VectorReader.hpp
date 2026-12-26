#ifndef RFL_PARSING_VECTORREADER_HPP_
#define RFL_PARSING_VECTORREADER_HPP_

#include <concepts>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/is_basic_type.hpp"
#include "Parser_base.hpp"
#include "ReadOwnership.hpp"
#include "is_inplace_vector.hpp"
#include "is_map_like.hpp"
#include "is_set_like.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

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
    using Prs = Parser<R, W, ParsedType, ProcessorsType>;
    if constexpr (requires { typename Prs::DefaultDispatch; }) {
      return std::is_same_v<typename Prs::DefaultDispatch, Prs>;
    } else {
      return false;
    }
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
                         has_direct_read_into()) {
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
    } else {
      auto res = Parser<R, W, ParsedType, ProcessorsType>::read(*r_, _var);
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
