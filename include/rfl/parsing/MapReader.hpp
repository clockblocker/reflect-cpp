#ifndef RFL_PARSING_MAPREADER_HPP_
#define RFL_PARSING_MAPREADER_HPP_

#include <charconv>
#include <concepts>
#include <cstddef>
#include <exception>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../Object.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/allow_raw_ptrs_v.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/is_basic_type.hpp"
#include "../internal/is_validator.hpp"
#include "../internal/no_duplicate_keys_v.hpp"
#include "../internal/parse_float_c_locale.hpp"
#include "../wire.hpp"
#include "EffectGuard.hpp"
#include "FieldErrors.hpp"
#include "Parser_base.hpp"
#include "StringMapKey.hpp"
#include "is_map_like_not_multimap.hpp"
#include "wrap_error.hpp"

namespace rfl::parsing {

namespace map_reader_detail {

template <class... Ts>
struct VisitedTypes {};

template <class U, class VisitedList>
struct is_in_visited : std::false_type {};

template <class U, class... Vs>
struct is_in_visited<U, VisitedTypes<Vs...>>
    : std::bool_constant<(std::is_same_v<U, Vs> || ...)> {};

template <class U, class VisitedList>
struct append_visited;

template <class U, class... Vs>
struct append_visited<U, VisitedTypes<Vs...>> {
  using type = VisitedTypes<Vs..., U>;
};

template <class R, class W, class P, class T, std::size_t Depth = 0U,
          class VisitedList = VisitedTypes<>>
consteval bool compute_provably_pure_parse_and_destroy_for() noexcept;

template <class R, class W, class P, std::size_t Depth, class VisitedList,
          class... Fs>
consteval bool all_members_pure_parse_and_destroy_for(
    internal::MemberTypeList<Fs...>) noexcept {
  return (compute_provably_pure_parse_and_destroy_for<
              R, W, P, std::remove_const_t<std::remove_reference_t<Fs>>, Depth,
              VisitedList>() &&
          ...);
}

template <class R, class W, class P, std::size_t Depth, class VisitedList,
          class... Ts>
consteval bool all_tuple_elems_pure_parse_and_destroy_for(
    std::tuple<Ts...>*) noexcept {
  return (compute_provably_pure_parse_and_destroy_for<
              R, W, P, std::remove_const_t<std::remove_reference_t<Ts>>, Depth,
              VisitedList>() &&
          ...);
}

/// Minimal strict whitelist for speculative parse-first + discard on duplicate
/// map keys: every non-whitelisted type safely uses lookup-first (`find` then
/// `emplace`), avoiding all wrapper/smart-pointer/allocator/processor holes.
template <class R, class W, class P, class T, std::size_t Depth,
          class VisitedList>
consteval bool compute_provably_pure_parse_and_destroy_for() noexcept {
  if constexpr (std::is_volatile_v<std::remove_reference_t<T>>) {
    return false;
  } else {
    using U = std::remove_cvref_t<T>;
    using NextVisited = typename append_visited<U, VisitedList>::type;
    if constexpr (!P::preserves_bindings || P::added_prefix_fields != 0U ||
                  internal::allow_raw_ptrs_v<P> ||
                  internal::default_if_missing_v<P> || Depth >= 8U ||
                  is_in_visited<U, VisitedList>::value) {
      return false;
    } else if constexpr (!is_default_parser_v<R, W, U, P> ||
                         internal::has_read_reflector<U> ||
                         internal::has_reflection_type_v<U> ||
                         effect_guard_detail::reader_has_custom_ctor<R, U>()) {
      return false;
    } else if constexpr (std::is_arithmetic_v<U> ||
                         std::is_same_v<U, std::string>) {
      return true;
    } else if constexpr (std::is_enum_v<U>) {
      return !std::is_same_v<U, std::byte>;
    } else if constexpr (effect_guard_detail::is_std_optional_v<U> ||
                         effect_guard_detail::is_std_vector_default_v<U> ||
                         effect_guard_detail::is_std_array<U>::value) {
      return compute_provably_pure_parse_and_destroy_for<
          R, W, P, typename U::value_type, Depth + 1U, NextVisited>();
    } else if constexpr (effect_guard_detail::is_std_pair<U>::value) {
      using TupleT = std::tuple<typename U::first_type, typename U::second_type>;
      if constexpr (!is_default_parser_v<R, W, TupleT, P>) {
        return false;
      } else if constexpr (!compute_provably_pure_parse_and_destroy_for<
                               R, W, P, typename U::first_type, Depth + 1U,
                               NextVisited>()) {
        return false;
      } else {
        return compute_provably_pure_parse_and_destroy_for<
            R, W, P, typename U::second_type, Depth + 1U, NextVisited>();
      }
    } else if constexpr (effect_guard_detail::is_std_tuple<U>::value) {
      return all_tuple_elems_pure_parse_and_destroy_for<R, W, P, Depth + 1U,
                                                        NextVisited>(
          static_cast<U*>(nullptr));
    } else if constexpr (!std::is_move_constructible_v<U>) {
      return false;
    } else if constexpr (effect_guard_detail::
                             is_decomposable_plain_aggregate_prefix<U>()) {
      using Members = internal::member_type_list_t<U>;
      if constexpr (!effect_guard_detail::aggregate_no_base_no_user_dtor_impl<
                        U>(Members{}) ||
                    wire::detail::wire_owner_has_flatten<U>()) {
        return false;
      } else if constexpr (wire::detail::aggregate_has_wire_skip_input<U, P>()) {
        // Guarded in its own `else if constexpr` so `processed_t<U, P>` is
        // never instantiated for flattened/ineligible aggregates, and checked
        // BEFORE member recursion so skipped payloads are never decomposed.
        return false;
      } else {
        return all_members_pure_parse_and_destroy_for<
            R, W, P, Depth + 1U, NextVisited>(Members{});
      }
    } else {
      return false;
    }
  }
}

template <class M>
struct map_kind {
  static constexpr bool is_std_map = false;
  static constexpr bool is_std_unordered_map = false;
  static constexpr bool is_exact_std_string_key_eq = false;
  static constexpr bool has_transparent_std_string_lookup = false;
};

template <class K, class V, class Compare, class Alloc>
struct map_kind<std::map<K, V, Compare, Alloc>> {
  static constexpr bool is_std_map = true;
  static constexpr bool is_std_unordered_map = false;
  // Raw-unique wire keys under NoDuplicateKeys only guarantee map-level
  // uniqueness when KeyType is std::string and the comparator uses exact
  // standard string ordering (never custom comparators such as
  // case-insensitive orderings).
  static constexpr bool is_exact_std_string_key_eq =
      std::is_same_v<K, std::string> &&
      (std::is_same_v<Compare, std::less<std::string>> ||
       std::is_same_v<Compare, std::less<void>>);
  static constexpr bool has_transparent_std_string_lookup =
      std::is_same_v<K, std::string> &&
      requires { typename Compare::is_transparent; } &&
      requires(std::map<K, V, Compare, Alloc>& m, const Compare& c,
               const std::string& s, std::string_view sv) {
        m.lower_bound(sv);
        { c(sv, s) } -> std::convertible_to<bool>;
        { c(s, sv) } -> std::convertible_to<bool>;
      };
};

template <class K, class V, class Hash, class KeyEqual, class Alloc>
struct map_kind<std::unordered_map<K, V, Hash, KeyEqual, Alloc>> {
  static constexpr bool is_std_map = false;
  static constexpr bool is_std_unordered_map = true;
  // Raw-unique wire keys under NoDuplicateKeys only guarantee map-level
  // uniqueness when KeyType is std::string and KeyEqual is exact standard
  // string equality (never custom equivalence predicates).
  static constexpr bool is_exact_std_string_key_eq =
      std::is_same_v<K, std::string> &&
      (std::is_same_v<KeyEqual, std::equal_to<std::string>> ||
       std::is_same_v<KeyEqual, std::equal_to<void>>);
  static constexpr bool has_transparent_std_string_lookup =
      std::is_same_v<K, std::string> &&
      requires {
        typename Hash::is_transparent;
        typename KeyEqual::is_transparent;
      } &&
      requires(const std::unordered_map<K, V, Hash, KeyEqual, Alloc>& m,
               const Hash& h, const KeyEqual& eq, const std::string& s,
               std::string_view sv) {
        m.find(sv);
        { h(sv) } -> std::convertible_to<std::size_t>;
        { eq(sv, s) } -> std::convertible_to<bool>;
        { eq(s, sv) } -> std::convertible_to<bool>;
      };
};

// Side-effect-free, nothrow-default-constructible standard containers/wrappers
// that can be safely default-emplaced via try_emplace and move-assigned in a
// single hash probe on std::unordered_map.
template <class T>
inline constexpr bool is_cheap_default_move_assignable_v = false;

template <class E>
inline constexpr bool
    is_cheap_default_move_assignable_v<std::vector<E, std::allocator<E>>> =
        true;

template <class E>
inline constexpr bool is_cheap_default_move_assignable_v<
    std::unique_ptr<E, std::default_delete<E>>> = true;

template <class E>
inline constexpr bool is_cheap_default_move_assignable_v<std::shared_ptr<E>> =
    true;

template <class E>
inline constexpr bool is_cheap_default_move_assignable_v<std::optional<E>> =
    std::is_nothrow_move_assignable_v<std::optional<E>>;

template <class E>
inline constexpr bool is_cheap_default_move_assignable_v<rfl::Object<E>> =
    std::is_nothrow_move_assignable_v<rfl::Object<E>>;

}  // namespace map_reader_detail

/// Strict recursive parse-and-destroy purity whitelist (stricter than
/// `is_provably_pure_movable_for_v`): only whitelisted primitives, default-alloc
/// STL containers (`optional`/`vector`/`array`/`pair`/`tuple`), and plain
/// decomposable aggregates without `wire::skip_input`, reflectors, custom
/// parsers, or user destructors return `true`.
template <class R, class W, class P, class T>
inline constexpr bool is_provably_pure_parse_and_destroy_for_v =
    map_reader_detail::compute_provably_pure_parse_and_destroy_for<R, W, P,
                                                                   T>();

template <class R, class W, class MapType, class ProcessorsType>
class MapReader {
 private:
  using InputVarType = typename R::InputVarType;
  using CleanMapType = std::remove_cvref_t<MapType>;
  using MapKind = map_reader_detail::map_kind<CleanMapType>;
  using KeyType = std::remove_cvref_t<typename MapType::value_type::first_type>;
  using RawMappedType = typename MapType::value_type::second_type;
  using ValueType = std::remove_cvref_t<RawMappedType>;

  static constexpr bool kRawKeyIsStdString =
      std::is_same_v<KeyType, std::string> &&
      !StringMapKey<KeyType, ProcessorsType>::enabled;

  static consteval bool is_default_value_parser() noexcept {
    return is_default_parser_v<R, W, ValueType, ProcessorsType>;
  }

  static consteval bool has_direct_value_read_basic_into() noexcept {
    return !std::is_const_v<RawMappedType> &&
           internal::is_basic_type_v<ValueType> &&
           is_default_value_parser() &&
           requires(const R& r, const InputVarType& v, ValueType& out,
                    std::optional<Error>& err) {
             r.template read_basic_into<ValueType>(v, out, err);
           };
  }

  static consteval bool has_direct_value_read_into() noexcept {
    using Prs = Parser<R, W, ValueType, ProcessorsType>;
    if constexpr (!can_speculatively_default_construct_v<R, ValueType>) {
      return false;
    } else if constexpr (!std::is_const_v<RawMappedType> &&
                         is_default_value_parser() &&
                         requires {
                           { Prs::supports_read_into() } -> std::same_as<bool>;
                         }) {
      return Prs::supports_read_into();
    } else {
      return false;
    }
  }

  static consteval bool has_bounded_reserve_hints() noexcept {
    if constexpr (requires { R::PullSource::has_bounded_container_sizes; }) {
      return static_cast<bool>(R::PullSource::has_bounded_container_sizes);
    } else {
      return false;
    }
  }

 public:
  static constexpr bool no_duplicate_keys =
      internal::no_duplicate_keys_v<ProcessorsType>;
  static_assert(!no_duplicate_keys ||
                    internal::reader_supports_no_duplicate_keys_v<R>,
                "rfl::NoDuplicateKeys is not supported by this reader.");

  /// True iff the reader already guarantees raw-key uniqueness AND the map's
  /// key type + comparator/equality predicate uses exact std::string identity,
  /// making a redundant pre-parse duplicate lookup provably unnecessary.
  static constexpr bool elides_duplicate_key_check =
      no_duplicate_keys &&
      internal::reader_supports_no_duplicate_keys_v<R> &&
      MapKind::is_exact_std_string_key_eq &&
      !StringMapKey<KeyType, ProcessorsType>::enabled;

  /**
   * @brief Constructor.
   *
   * @param _r The reader to use.
   * @param _map The map to write to.
   * @param _errors The error collector.
   */
  MapReader(const R* _r, MapType* _map, FieldErrors<ProcessorsType>* _errors)
      : r_(_r), map_(_map), errors_(_errors) {}

  ~MapReader() = default;

  std::optional<Error> reserve(const std::size_t _size) const noexcept {
    if constexpr (requires { map_->reserve(_size); }) {
      if (_size == 0U) {
        return std::nullopt;
      }
      if constexpr (requires { map_->max_size(); }) {
        if (_size > map_->max_size()) [[unlikely]] {
          return Error("Requested container reserve size exceeds max_size.");
        }
      }
      std::size_t to_reserve = _size;
      if constexpr (!has_bounded_reserve_hints()) {
        constexpr std::size_t kMaxUntrustedElems = 65536U;
        constexpr std::size_t kMaxUntrustedBytes = 16U * 1024U * 1024U;
        constexpr std::size_t kElemBytes =
            sizeof(typename MapType::value_type) > 0U
                ? sizeof(typename MapType::value_type)
                : 1U;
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
        map_->reserve(to_reserve);
      } catch (const std::exception& e) {
        return Error(e.what());
      } catch (...) {
        return Error("Unknown exception while reserving map capacity.");
      }
#else
      map_->reserve(to_reserve);
#endif
    }
    return std::nullopt;
  }

  /**
   * @brief Reads a single field into the map.
   *
   * @param _name The name of the field.
   * @param _var The input variable to read from.
   */
  void read(const std::string_view& _name, const InputVarType& _var) const {
    if (should_stop_on_field_error<ProcessorsType>(*errors_)) return;
    // Non-standard map containers (custom allocator/comparator/hasher/key) are
    // already guarded once by `MapParser::make_map_impl` before constructing
    // `MapType map;`.

#if RFL_HAS_EXCEPTIONS
    try {
#endif
      if constexpr (elides_duplicate_key_check) {
        // Raw key is guaranteed unique by reader + exact std::string identity.
        // Note: has_direct_value_read_into() is never true under
        // NoDuplicateKeys (RecordSlots::can_read_live() is false).
        read_and_insert_value(_name, _var, [&](auto&& _val) {
          map_->emplace(std::string(_name), std::move(_val));
        });
      } else if constexpr (MapKind::is_std_map) {
        read_std_map(_name, _var);
      } else if constexpr (MapKind::is_std_unordered_map) {
        read_std_unordered_map(_name, _var);
      } else {
        read_generic_map(_name, _var);
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      errors_->emplace_back(wrap_field_error(_name, Error(e.what())));
    } catch (...) {
      errors_->emplace_back(wrap_field_error(
          _name, Error("Unknown exception while reading map entry.")));
    }
#endif
  }

  bool stopped() const {
    return should_stop_on_field_error<ProcessorsType>(*errors_);
  }

  void add_error(Error&& _err) const { errors_->emplace_back(std::move(_err)); }

 private:
  template <class InsertFn>
  void read_and_insert_value(const std::string_view _name,
                             const InputVarType& _var,
                             InsertFn&& _insert_fn) const {
    if constexpr (has_direct_value_read_basic_into()) {
      ValueType val{};
      std::optional<Error> err;
      if (!r_->template read_basic_into<ValueType>(_var, val, err))
          [[unlikely]] {
        errors_->emplace_back(wrap_field_error(_name, std::move(*err)));
        return;
      }
      _insert_fn(std::move(val));
    } else {
      auto value =
          guarded_parser_read<Parser<R, W, ValueType, ProcessorsType>>(*r_,
                                                                       _var);
      if (!value) [[unlikely]] {
        errors_->emplace_back(
            wrap_field_error(_name, std::move(value).error()));
        return;
      }
      _insert_fn(std::move(*value));
    }
  }

  template <class HintIt>
  void insert_std_map_with_hint(const HintIt _hint,
                                const std::string_view _name, KeyType&& _key,
                                const InputVarType& _var) const {
    if constexpr (has_direct_value_read_into()) {
      typename MapType::iterator inserted_it{};
      std::optional<Error> err;
      const bool ok =
          Parser<R, W, ValueType, ProcessorsType>::read_into_lazy(
              *r_, _var,
              [&]() -> ValueType& {
                inserted_it = map_->try_emplace(_hint, std::move(_key));
                return inserted_it->second;
              },
              [&]() noexcept { map_->erase(inserted_it); }, err);
      if (!ok) [[unlikely]] {
        errors_->emplace_back(wrap_field_error(_name, std::move(*err)));
      }
    } else {
      read_and_insert_value(_name, _var, [&](auto&& _val) {
        map_->emplace_hint(_hint, std::move(_key), std::move(_val));
      });
    }
  }

  void read_std_map(const std::string_view _name,
                    const InputVarType& _var) const {
    if constexpr (kRawKeyIsStdString && MapKind::is_exact_std_string_key_eq) {
      if (map_->empty() || std::string_view(map_->rbegin()->first) < _name)
          [[likely]] {
        insert_std_map_with_hint(map_->end(), _name, std::string(_name), _var);
        return;
      }
    }
    auto lookup_and_insert = [&](const auto& _lookup_key, auto&& _make_owned) {
      const auto it = map_->lower_bound(_lookup_key);
      if (it != map_->end() && !map_->key_comp()(_lookup_key, it->first)) {
        return;
      }
      insert_std_map_with_hint(it, _name, _make_owned(), _var);
    };
    if constexpr (kRawKeyIsStdString &&
                  MapKind::has_transparent_std_string_lookup) {
      lookup_and_insert(_name, [&] { return std::string(_name); });
    } else if constexpr (kRawKeyIsStdString) {
      std::string key(_name);
      lookup_and_insert(key, [&] { return std::move(key); });
    } else if (auto key = make_key(_name)) [[likely]] {
      // Normalize first. Unique maps retain the first inserted value even
      // when the next spelling differs, e.g. "1" and "+1".
      lookup_and_insert(*key, [&] { return std::move(*key); });
    } else {
      errors_->emplace_back(wrap_field_error(_name, std::move(key).error()));
    }
  }

  void emplace_unordered_single_probe(const std::string_view _name,
                                      KeyType&& _key,
                                      const InputVarType& _var) const {
    auto [it, inserted] = map_->try_emplace(std::move(_key));
    if (!inserted) {
      return;
    }
    struct EraseGuard {
      MapType* map;
      typename MapType::iterator it;
      bool armed = true;
      // C++20 [unord.req.except]: iterator erase on unordered containers
      // never throws.
      ~EraseGuard() noexcept {
        if (armed) map->erase(it);
      }
    } guard{map_, it};
    if constexpr (has_direct_value_read_basic_into()) {
      std::optional<Error> err;
      if (!r_->template read_basic_into<ValueType>(_var, it->second, err))
          [[unlikely]] {
        errors_->emplace_back(wrap_field_error(_name, std::move(*err)));
        return;
      }
      guard.armed = false;
    } else if constexpr (has_direct_value_read_into()) {
      std::optional<Error> err;
      if (!Parser<R, W, ValueType, ProcessorsType>::read_into(
              *r_, _var, it->second, err)) [[unlikely]] {
        errors_->emplace_back(wrap_field_error(_name, std::move(*err)));
        return;
      }
      guard.armed = false;
    } else {
      auto value =
          guarded_parser_read<Parser<R, W, ValueType, ProcessorsType>>(*r_,
                                                                       _var);
      if (!value) [[unlikely]] {
        errors_->emplace_back(
            wrap_field_error(_name, std::move(value).error()));
        return;
      }
      it->second = std::move(*value);
      guard.armed = false;
    }
  }

  // Single-probe parse-first path ONLY when ValueType is provably pure
  // (zero user conversion/ctor/dtor/reflector side effects), avoiding
  // LazyValueProxy / MapParseAbort while preserving 1 hash/key (#198) and
  // std::pmr::unordered_map compatibility. Effectful mapped types always take
  // safe lookup-first below so duplicate keys never run a second conversion.
  template <class LookupKey, class MakeOwned>
  void emplace_unordered_pure_parse_first(const std::string_view _name,
                                          const LookupKey& _lookup_key,
                                          MakeOwned&& _make_owned,
                                          const InputVarType& _var) const {
    auto value =
        guarded_parser_read<Parser<R, W, ValueType, ProcessorsType>>(*r_, _var);
    if (value) [[likely]] {
      (void)map_->try_emplace(_make_owned(), std::move(*value));
      return;
    }
    if (!reader_has_syntax_error(*r_) &&
        map_->find(_lookup_key) != map_->end()) {
      return;
    }
    errors_->emplace_back(wrap_field_error(_name, std::move(value).error()));
  }

  void read_std_unordered_map(const std::string_view _name,
                              const InputVarType& _var) const {
    constexpr bool kCanSingleProbeTryEmplace =
        has_direct_value_read_basic_into() || has_direct_value_read_into() ||
        (!std::is_const_v<RawMappedType> &&
         map_reader_detail::is_cheap_default_move_assignable_v<ValueType>);
    if constexpr (kCanSingleProbeTryEmplace) {
      if constexpr (kRawKeyIsStdString) {
        emplace_unordered_single_probe(_name, std::string(_name), _var);
      } else if (auto key = make_key(_name)) [[likely]] {
        emplace_unordered_single_probe(_name, std::move(*key), _var);
      } else {
        errors_->emplace_back(wrap_field_error(_name, std::move(key).error()));
      }
    } else {
      constexpr bool kCanPureParseFirst = []() consteval {
        if constexpr (!std::is_const_v<RawMappedType> &&
                      std::is_move_constructible_v<ValueType>) {
          return is_provably_pure_parse_and_destroy_for_v<
              R, W, ProcessorsType, ValueType>;
        } else {
          return false;
        }
      }();
      if constexpr (kCanPureParseFirst) {
        if constexpr (kRawKeyIsStdString &&
                      MapKind::has_transparent_std_string_lookup) {
          emplace_unordered_pure_parse_first(
              _name, _name, [&] { return std::string(_name); }, _var);
        } else if constexpr (kRawKeyIsStdString) {
          std::string key(_name);
          emplace_unordered_pure_parse_first(
              _name, key, [&] { return std::move(key); }, _var);
        } else if (auto key = make_key(_name)) [[likely]] {
          emplace_unordered_pure_parse_first(
              _name, *key, [&] { return std::move(*key); }, _var);
        } else {
          errors_->emplace_back(
              wrap_field_error(_name, std::move(key).error()));
        }
      } else {
      auto find_and_emplace = [&](const auto& _lookup_key, auto&& _make_owned) {
        if (map_->find(_lookup_key) != map_->end()) return;
        read_and_insert_value(_name, _var, [&](auto&& _val) {
          map_->emplace(_make_owned(), std::move(_val));
        });
      };
      if constexpr (kRawKeyIsStdString &&
                    MapKind::has_transparent_std_string_lookup) {
        find_and_emplace(_name, [&] { return std::string(_name); });
      } else if constexpr (kRawKeyIsStdString) {
        std::string key(_name);
        find_and_emplace(key, [&] { return std::move(key); });
      } else if (auto key = make_key(_name)) [[likely]] {
        // Normalize first. Unique maps retain the first inserted value even
        // when the next spelling differs, e.g. "1" and "+1".
        find_and_emplace(*key, [&] { return std::move(*key); });
      } else {
        errors_->emplace_back(wrap_field_error(_name, std::move(key).error()));
      }
      }
    }
  }

  void read_generic_map(const std::string_view _name,
                        const InputVarType& _var) const {
    if constexpr (kRawKeyIsStdString) {
      if constexpr (is_map_like_not_multimap<CleanMapType>::value) {
        if constexpr (requires(const CleanMapType& m,
                               const std::string_view sv) {
                        { m.find(sv) != m.end() } -> std::convertible_to<bool>;
                      }) {
          if (contains_unique_key(*map_, _name)) return;
        } else {
          std::string key(_name);
          if (contains_unique_key(*map_, key)) return;
          read_and_insert_value(_name, _var, [&](auto&& _val) {
            map_->emplace(std::move(key), std::move(_val));
          });
          return;
        }
      }
      read_and_insert_value(_name, _var, [&](auto&& _val) {
        map_->emplace(std::string(_name), std::move(_val));
      });
    } else {
      auto key = make_key(_name);
      if (!key) [[unlikely]] {
        errors_->emplace_back(wrap_field_error(_name, std::move(key).error()));
        return;
      }
      // Normalize first. Unique maps retain the first inserted value even
      // when the next spelling differs, e.g. "1" and "+1".
      if (contains_unique_key(*map_, *key)) return;
      read_and_insert_value(_name, _var, [&](auto&& _val) {
        map_->emplace(std::move(*key), std::move(_val));
      });
    }
  }
  static bool is_ascii_space(const char _c) noexcept {
    return _c == ' ' || _c == '\t' || _c == '\n' || _c == '\r' || _c == '\f' ||
           _c == '\v';
  }

  static std::string_view trim_numeric_key(std::string_view _sv) noexcept {
    while (!_sv.empty() && is_ascii_space(_sv.front())) {
      _sv.remove_prefix(1);
    }
    while (!_sv.empty() && is_ascii_space(_sv.back())) {
      _sv.remove_suffix(1);
    }
    if (_sv.size() >= 2 && _sv[0] == '+' && _sv[1] != '-' && _sv[1] != '+' &&
        !is_ascii_space(_sv[1])) {
      _sv.remove_prefix(1);
    }
    return _sv;
  }

  template <class T>
  Result<T> key_to_numeric(const std::string_view _name) const {
    const std::string_view sv = trim_numeric_key(_name);
    if (sv.empty()) {
      return error("Could not parse numeric map key '" + std::string(_name) +
                   "'.");
    }
    if constexpr (std::is_floating_point_v<T>) {
      T val{};
      if (!internal::parse_float_c_locale(sv, val)) {
        return error("Could not parse numeric map key '" +
                     std::string(_name) + "'.");
      }
      return val;
    } else if constexpr (std::is_same_v<T, bool>) {
      const char* begin = sv.data();
      const char* end = begin + sv.size();
      unsigned long long val = 0;
      const auto [ptr, ec] = std::from_chars(begin, end, val);
      if (ec != std::errc{} || ptr != end) {
        return error("Could not parse numeric map key '" + std::string(_name) +
                     "'.");
      }
      return val != 0;
    } else if constexpr (std::is_integral_v<T>) {
      const char* begin = sv.data();
      const char* end = begin + sv.size();
      if constexpr (requires(const char* b, const char* e, T& v) {
                      std::from_chars(b, e, v);
                    }) {
        T val{};
        const auto [ptr, ec] = std::from_chars(begin, end, val);
        if (ec != std::errc{} || ptr != end) {
          return error("Could not parse numeric map key '" +
                       std::string(_name) + "'.");
        }
        return val;
      } else {
        using Wide = std::conditional_t<std::is_signed_v<T>, long long,
                                        unsigned long long>;
        Wide val{};
        const auto [ptr, ec] = std::from_chars(begin, end, val);
        if (ec != std::errc{} || ptr != end ||
            val < static_cast<Wide>((std::numeric_limits<T>::min)()) ||
            val > static_cast<Wide>((std::numeric_limits<T>::max)())) {
          return error("Could not parse numeric map key '" +
                       std::string(_name) + "'.");
        }
        return static_cast<T>(val);
      }
    } else {
      static_assert(always_false_v<T>, "Unsupported type");
    }
  }

  Result<KeyType> make_key(std::string_view _name) const {
    // Non-standard map containers (custom key types, Validators, custom
    // comparators/hashers/allocators) are already guarded by
    // `MapParser::make_map_impl`. Guard here only when `StringMapKey` is
    // enabled on a standard map key (e.g. `Reflector<std::string>`).
    if constexpr (StringMapKey<KeyType, ProcessorsType>::enabled) {
      if (!guard_observable_effect(*r_)) [[unlikely]] {
        return error("Could not parse document.");
      }
    }
    const auto to_key = [](auto&& _key) -> Result<KeyType> {
      using K = decltype(_key);
      if constexpr (internal::is_validator_v<KeyType>) {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          return KeyType::from_value(std::forward<K>(_key));
#if RFL_HAS_EXCEPTIONS
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error(
              "Unknown exception while constructing validated map key.");
        }
#endif
      } else {
#if RFL_HAS_EXCEPTIONS
        try {
#endif
          return KeyType(std::forward<K>(_key));
#if RFL_HAS_EXCEPTIONS
        } catch (const std::exception& e) {
          return error(e.what());
        } catch (...) {
          return error("Unknown exception while constructing map key.");
        }
#endif
      }
    };

    if constexpr (StringMapKey<KeyType, ProcessorsType>::enabled) {
      return StringMapKey<KeyType, ProcessorsType>::read(std::string(_name))
          .and_then(to_key);
    } else if constexpr (std::is_integral_v<KeyType> ||
                         std::is_floating_point_v<KeyType>) {
      return key_to_numeric<KeyType>(_name).and_then(to_key);

    } else if constexpr (internal::has_reflection_type_v<KeyType>) {
      using ReflT = typename KeyType::ReflectionType;

      if constexpr (std::is_integral_v<ReflT> ||
                    std::is_floating_point_v<ReflT>) {
        return key_to_numeric<ReflT>(_name).and_then(to_key);
      } else {
        return to_key(std::string(_name));
      }

    } else {
      return std::string(_name);
    }
  }

 private:
  /// The underlying reader.
  const R* r_;

  /// The underlying map.
  MapType* map_;

  /// Collects any errors we may have come across.
  FieldErrors<ProcessorsType>* errors_;
};

}  // namespace rfl::parsing

#endif
