#ifndef RFL_PARSING_PARSER_BASE_HPP_
#define RFL_PARSING_PARSER_BASE_HPP_

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>

#include "../internal/default_if_missing_v.hpp"
#include "../internal/has_default_val_v.hpp"
#include "../internal/is_named_tuple.hpp"

#include "../Result.hpp"
#include "../internal/always_inline.hpp"
#include "AreReaderAndWriter.hpp"

namespace rfl::parsing {

/**
 * @brief The main parser struct, which must be specialized for each type.
 *
 * @tparam R The reader type.
 * @tparam W The writer type.
 * @tparam T The type to be parsed.
 * @tparam ProcessorsType The processors to use.
 */
template <class R, class W, class T, class ProcessorsType>
  requires AreReaderAndWriter<R, W, T>
struct Parser;

/// Three-state local fast-path status shared across vector/record readers.
/// Uses lowercase enumerators to avoid Linux `<X11/X.h>` (`#define Success 0`)
/// macro collisions. On `decline`, cursor, output, ownership, and observable
/// state stay untouched.
enum class FastReadStatus : std::uint8_t {
  success = 0,
  mismatch = 1,
  decline = 2,
};

template <class R>
inline constexpr bool reader_has_deferred_validation_v =
    requires(const R& r) {
      { r.ensure_syntax_validated() } -> std::convertible_to<bool>;
    };

/// Provably sound Effect Barrier: runs full-document zero-BoundaryBuf syntax
/// validation ONCE before any potentially observable user action.
template <class R>
RFL_ALWAYS_INLINE bool guard_observable_effect(const R& reader) noexcept {
  if constexpr (reader_has_deferred_validation_v<R>) {
    return static_cast<bool>(reader.ensure_syntax_validated());
  } else {
    (void)reader;
    return true;
  }
}

template <class R>
RFL_ALWAYS_INLINE bool reader_has_syntax_error(const R& reader) noexcept {
  if constexpr (requires(const R& r) {
                  { r.has_syntax_error() } -> std::convertible_to<bool>;
                }) {
    return static_cast<bool>(reader.has_syntax_error());
  } else {
    (void)reader;
    return false;
  }
}

/// Notifies a deferred-validation streaming reader that parsing rewound or
/// speculated across alternatives, invalidating any proven-prefix resume point.
template <class R>
RFL_ALWAYS_INLINE void notify_reader_rewind(const R& reader) noexcept {
  if constexpr (requires(const R& r) { r.invalidate_prefix_proof(); }) {
    reader.invalidate_prefix_proof();
  } else {
    (void)reader;
  }
}

/// True iff `T` may be default-constructed before full document syntax proof
/// (uniform across all formats: only trivially default-constructible and
/// trivially destructible types may be speculatively default-constructed).
template <class R, class T>
inline constexpr bool can_speculatively_default_construct_v =
    std::is_trivially_default_constructible_v<std::remove_cvref_t<T>> &&
    std::is_trivially_destructible_v<std::remove_cvref_t<T>>;

/// Single shared eager default-seed contract for `RecordSlots` and
/// `Parser_default::read_struct_raw<true>`: both `rfl::DefaultVal` and explicit
/// `rfl::DefaultIfMissing` seed parent `T{}` before reading children (matching
/// upstream Queue `157bc519`), guarded by `guard_observable_effect`.
template <class T, class ProcessorsType>
inline constexpr bool needs_eager_default_seed_v =
    !internal::is_named_tuple_v<T> &&
    (internal::has_default_val_v<T> ||
     internal::default_if_missing_v<ProcessorsType>);

template <class R, class W, class T, class P>
inline constexpr bool is_default_parser_v = []() consteval {
  using Prs = Parser<R, W, T, P>;
  if constexpr (requires { typename Prs::DefaultDispatch; }) {
    return std::is_same_v<typename Prs::DefaultDispatch, Prs>;
  } else {
    return false;
  }
}();

template <class ParserT>
inline constexpr bool is_builtin_parser_dispatch_v = []() consteval {
  if constexpr (requires { typename ParserT::DefaultDispatch; }) {
    return std::is_same_v<typename ParserT::DefaultDispatch, ParserT>;
  } else if constexpr (requires { typename ParserT::DefaultNamedTupleDispatch; }) {
    return std::is_same_v<typename ParserT::DefaultNamedTupleDispatch, ParserT>;
  } else {
    return false;
  }
}();

/// Common parser invocation barrier: guards unknown/custom `Parser`
/// specializations ONCE before executing user `Parser::read`, while adding zero
/// overhead on built-in `DefaultDispatch` / `DefaultNamedTupleDispatch` paths.
template <class ParserT, class R, class Var>
RFL_ALWAYS_INLINE auto guarded_parser_read(const R& reader, const Var& var) {
  if constexpr (!is_builtin_parser_dispatch_v<ParserT>) {
    if (!guard_observable_effect(reader)) [[unlikely]] {
      return decltype(ParserT::read(reader, var))(
          error("Could not parse document."));
    }
  }
  return ParserT::read(reader, var);
}

template <class E>
inline constexpr bool has_class_new_or_delete_v =
    std::is_class_v<E> &&
    (requires { E::operator new(std::size_t{}); } ||
     requires(void* p) { E::operator delete(p); } ||
     requires(void* p) { E::operator delete(p, std::size_t{}); } ||
     requires { E::operator new(std::size_t{}, std::align_val_t{}); } ||
     requires(void* p) { E::operator delete(p, std::align_val_t{}); } ||
     requires(void* p) {
       E::operator delete(p, std::size_t{}, std::align_val_t{});
     }
#if defined(__cpp_impl_destroying_delete) && \
    defined(__cpp_lib_destroying_delete)
     || requires(E* p) { E::operator delete(p, std::destroying_delete); } ||
     requires(E* p) {
       E::operator delete(p, std::destroying_delete, std::size_t{});
     } ||
     requires(E* p) {
       E::operator delete(p, std::destroying_delete, std::align_val_t{});
     } ||
     requires(E* p) {
       E::operator delete(p, std::destroying_delete, std::size_t{},
                          std::align_val_t{});
     }
#endif
    );

/// Common heap-allocation effect barrier shared by `Box`, `Ref`, `shared_ptr`,
/// and `unique_ptr`: guards class-specific `operator new`/`operator delete`.
template <class E, class R>
RFL_ALWAYS_INLINE bool guard_heap_allocation(const R& reader) noexcept {
  if constexpr (has_class_new_or_delete_v<std::remove_cvref_t<E>>) {
    return guard_observable_effect(reader);
  } else {
    (void)reader;
    return true;
  }
}

}  // namespace rfl::parsing

#endif
