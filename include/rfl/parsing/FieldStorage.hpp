#ifndef RFL_PARSING_FIELDSTORAGE_HPP_
#define RFL_PARSING_FIELDSTORAGE_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../internal/default_tag.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_array.hpp"
#include "../internal/is_basic_type.hpp"
#include "../internal/is_literal.hpp"
#include "../internal/is_validator.hpp"
#include "EffectGuard.hpp"
#include "RecordReader.hpp"
#include "detail/DuplicateKeySet.hpp"
#include "schemaful/IsSchemafulReader.hpp"

namespace rfl::parsing {

// Two storage modes for parsed fields (North-Star Wall #3: dead `slot` mode
// deleted in SIMP-144):
//   raw  — uninitialized storage, constructed via placement new (supports const)
//   live — already-constructed object, updated by move assignment or in-place
enum class Storage { raw, live };

/// Internal access bridge allowing `FieldStorage::convert` to construct a
/// `rfl::Validator` directly after its zero-Result `is_valid()` check succeeds
/// without exposing an unchecked public constructor.
struct ValidatorAccess {
  template <class ValidatorT, class ValT>
  static constexpr ValidatorT make_validated(ValT&& _val) noexcept(
      std::is_nothrow_constructible_v<typename ValidatorT::ValueType, ValT&&>) {
    return ValidatorT(typename ValidatorT::AlreadyValidated{},
                      std::forward<ValT>(_val));
  }
};

namespace field_storage_detail {

template <class T>
struct is_std_optional : std::false_type {};

template <class U>
struct is_std_optional<std::optional<U>> : std::true_type {};

template <class T>
inline constexpr bool is_std_optional_v =
    is_std_optional<std::remove_cvref_t<T>>::value;

template <class T>
struct std_optional_inner {
  using type = void;
};

template <class U>
struct std_optional_inner<std::optional<U>> {
  using type = U;
};

template <class T>
struct presence_leaf_arg {
  using type = void;
};

template <template <class...> class Wrap, class Arg, class... Rest>
struct presence_leaf_arg<Wrap<Arg, Rest...>> {
  using type = Arg;
};

template <class T>
using presence_leaf_arg_t =
    typename presence_leaf_arg<std::remove_cvref_t<T>>::type;

template <class T>
concept OmittablePresenceLeaf =
    internal::UnwrapField<std::remove_cvref_t<T>>::presence ==
        internal::PresenceMode::omittable &&
    !std::is_void_v<presence_leaf_arg_t<T>> &&
    requires(std::remove_cvref_t<T>& w) {
      w.has_value();
      w.reset();
    };

template <class Leaf>
consteval FastLeafKind classify_fast_leaf_basic() noexcept {
  if constexpr (std::is_same_v<Leaf, bool>) {
    return FastLeafKind::boolean;
  } else if constexpr (std::is_same_v<Leaf, std::int8_t>) {
    return FastLeafKind::i8;
  } else if constexpr (std::is_same_v<Leaf, std::int16_t>) {
    return FastLeafKind::i16;
  } else if constexpr (std::is_same_v<Leaf, std::int32_t>) {
    return FastLeafKind::i32;
  } else if constexpr (std::is_same_v<Leaf, std::int64_t>) {
    return FastLeafKind::i64;
  } else if constexpr (std::is_same_v<Leaf, std::uint8_t>) {
    return FastLeafKind::u8;
  } else if constexpr (std::is_same_v<Leaf, std::uint16_t>) {
    return FastLeafKind::u16;
  } else if constexpr (std::is_same_v<Leaf, std::uint32_t>) {
    return FastLeafKind::u32;
  } else if constexpr (std::is_same_v<Leaf, std::uint64_t>) {
    return FastLeafKind::u64;
  } else if constexpr (std::is_same_v<Leaf, float>) {
    return FastLeafKind::f32;
  } else if constexpr (std::is_same_v<Leaf, double>) {
    return FastLeafKind::f64;
  } else if constexpr (std::is_same_v<Leaf, std::string>) {
    return FastLeafKind::string;
  } else {
    return FastLeafKind::none;
  }
}

template <class R, class W, class T, class P>
inline constexpr bool is_default_parser_v =
    rfl::parsing::is_default_parser_v<R, W, T, P>;

template <class R, class W, class V, class P>
inline constexpr bool is_fast_basic_validator_v = []() consteval {
  using U = std::remove_cvref_t<V>;
  if constexpr (std::is_pointer_v<U> || !internal::is_validator<U>::value ||
                internal::has_read_reflector<U> ||
                R::template has_custom_constructor<U> ||
                !is_default_parser_v<R, W, U, P>) {
    return false;
  } else {
    using BasicT = typename U::ValueType;
    return !std::is_const_v<BasicT> && !std::is_volatile_v<BasicT> &&
           internal::is_basic_type_v<BasicT> &&
           is_default_parser_v<R, W, BasicT, P> &&
           requires(const R& r, const typename R::InputVarType& val,
                    BasicT& out, std::optional<Error>& err) {
             r.template read_basic_into<BasicT>(val, out, err);
           };
  }
}();

template <class R, class W, class T, class P>
consteval bool has_direct_read_into() noexcept {
  if constexpr (is_default_parser_v<R, W, T, P> &&
                requires {
                  { Parser<R, W, T, P>::supports_read_into() } -> std::same_as<bool>;
                }) {
    return Parser<R, W, T, P>::supports_read_into();
  } else {
    return false;
  }
}

template <class R, class W, class T, class P>
consteval bool has_direct_read_into_raw() noexcept {
  if constexpr (requires {
                  {
                    Parser<R, W, T, P>::supports_read_into_raw()
                  } -> std::same_as<bool>;
                }) {
    return Parser<R, W, T, P>::supports_read_into_raw();
  } else {
    return false;
  }
}

}  // namespace field_storage_detail

/// Shared O(P + M) exception-safe ExtraFields preset merger used across
/// RecordSlots, Storage::live, and raw-defaulted paths. Preserves preset key
/// order, lets incoming values replace matching presets without creating
/// duplicate keys, and constructs fresh entries without destroy_at/construct_at
/// on live mapped values (safe for non-assignable and throwing-move types).
template <class PresetObj, class IncomingObj>
void merge_extra_fields_presets(PresetObj& preset, IncomingObj& incoming) {
  if (preset.empty()) return;
  if (incoming.empty() && preset.size() == 1U) {
    IncomingObj merged;
    merged.reserve(1U);
    auto& [pk, pv] = *preset.begin();
    if constexpr (std::is_const_v<PresetObj>) {
      merged.emplace(pk, pv);
    } else {
      merged.emplace(std::move(pk), std::move(pv));
    }
    incoming = std::move(merged);
    return;
  }
  IncomingObj merged;
  merged.reserve(preset.size() + incoming.size());
  auto in_begin = incoming.begin();
  std::vector<std::uint8_t> used(incoming.size(), 0U);
  {
    constexpr std::size_t kEmitted =
        (std::numeric_limits<std::size_t>::max)();
    struct KeySlot {
      std::string_view key{};
      std::size_t val = 0U;
      bool occupied = false;
    };
    const std::size_t need = (preset.size() + incoming.size()) * 2U + 8U;
    std::size_t cap = 16U;
    while (cap < need) cap <<= 1U;
    const std::size_t mask = cap - 1U;
    std::vector<KeySlot> table(cap);
    auto hash_sv = [](const std::string_view sv) noexcept -> std::size_t {
      std::uint64_t h = 14695981039346656037ULL;
      for (const unsigned char c : sv) {
        h ^= c;
        h *= 1099511628211ULL;
      }
      return static_cast<std::size_t>(h ^ (h >> 32U));
    };
    auto find_slot = [&](const std::string_view sv) noexcept -> KeySlot& {
      std::size_t pos = hash_sv(sv) & mask;
      while (table[pos].occupied && table[pos].key != sv) {
        pos = (pos + 1U) & mask;
      }
      return table[pos];
    };
    for (std::size_t i = 0; i < incoming.size(); ++i) {
      const std::string_view sv(in_begin[i].first);
      auto& slot = find_slot(sv);
      if (!slot.occupied) {
        slot.occupied = true;
        slot.key = sv;
        slot.val = i;
      }
    }
    for (auto& [pk, pv] : preset) {
      const std::string_view psv(pk);
      auto& slot = find_slot(psv);
      if (slot.occupied) {
        if (slot.val == kEmitted) {
          continue;
        }
        const std::size_t idx = slot.val;
        used[idx] = 1U;
        slot.val = kEmitted;
        // Never move `in_begin[idx].first` while `table` holds views into it.
        if constexpr (std::is_const_v<PresetObj>) {
          merged.emplace(pk, std::move(in_begin[idx].second));
        } else {
          merged.emplace(std::move(pk), std::move(in_begin[idx].second));
        }
      } else {
        if constexpr (std::is_const_v<PresetObj>) {
          merged.emplace(pk, pv);
        } else {
          merged.emplace(std::move(pk), std::move(pv));
        }
        // `merged` was reserved to `preset.size() + incoming.size()`, so its
        // storage never reallocates during this loop and the newly emplaced key
        // stays stable for `table` deduplication.
        slot.occupied = true;
        slot.key = std::string_view((merged.end() - 1)->first);
        slot.val = kEmitted;
      }
    }
  }
  for (std::size_t i = 0; i < incoming.size(); ++i) {
    if (!used[i]) {
      merged.emplace(std::move(in_begin[i].first),
                     std::move(in_begin[i].second));
    }
  }
  incoming = std::move(merged);
}

/// Shared type-erased flat ExtraFields duplicate tracker (SIMP-19/SIMP-37).
/// Avoids `<unordered_set>` node allocations and skips allocating a temporary
/// `std::string` on duplicate keys.
struct ExtraKeyTracker {
  detail::DuplicateKeySet seen;
  static bool remember(void* state, std::string_view key) {
    return static_cast<ExtraKeyTracker*>(state)->seen.insert(key);
  }
};

// No DTO type or field index in these functions. A hundred records containing
// int share the same conversion. Never write into a disengaged optional.
template <class R, class W, class P, class Member, Storage Mode>
struct FieldStorage {
  using T = std::remove_cv_t<Member>;
  using UnwrappedT = typename internal::UnwrapField<T>::Inner;
  static_assert(
      !(std::is_pointer_v<UnwrappedT> &&
        internal::is_extra_fields_v<std::remove_pointer_t<UnwrappedT>>),
      "Deserializing into a raw pointer rfl::ExtraFields<T>* is unsupported.");
  using Input = typename R::InputVarType;
  using Target = T;

  static void initialize(void* address) {
    auto* p = static_cast<Target*>(address);
    ::new (p) T();
  }

  template <internal::StringLiteral TagValue>
  static consteval bool can_construct_defaulted_tag() noexcept {
    using Inner = typename internal::UnwrapField<T>::Inner;
    if constexpr (internal::is_literal<Inner>::value) {
      return Inner::template contains<TagValue>() &&
             std::is_constructible_v<T, Inner>;
    }
    return false;
  }

  template <internal::StringLiteral TagValue>
  static void initialize_defaulted_tag(void* address) {
    auto* p = static_cast<Target*>(address);
    using Inner = typename internal::UnwrapField<T>::Inner;
    if constexpr (Mode == Storage::raw) {
      ::new (p) T(Inner::template from_name<TagValue>());
    } else if constexpr (!std::is_const_v<Member> &&
                         std::is_assignable_v<Target&, T>) {
      *p = T(Inner::template from_name<TagValue>());
    }
  }

  static void reset_live(void* address) {
    auto* p = static_cast<Target*>(address);
    if constexpr (Mode == Storage::live) {
      if constexpr (field_storage_detail::is_std_optional_v<T> ||
                    field_storage_detail::OmittablePresenceLeaf<T>) {
        if (p->has_value()) p->reset();
      } else if constexpr (effect_guard_detail::is_std_vector_default_v<T>) {
        p->clear();
      } else if constexpr (effect_guard_detail::is_std_unique_ptr_default_v<
                               T>) {
        p->reset();
      } else if constexpr (std::is_move_assignable_v<T> &&
                           std::is_default_constructible_v<T>) {
        *p = T();
      }
    }
  }

  template <class U, class V>
  static void store(U* p, V&& value) {
    if constexpr (std::is_array_v<U>) {
      if constexpr (internal::is_array_v<std::remove_cvref_t<V>>) {
        store(p, std::forward<V>(value).arr_);
      } else {
        constexpr size_t kExtent = std::extent_v<U>;
        size_t constructed = 0;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
        try {
#endif
          for (; constructed < kExtent; ++constructed) {
            if constexpr (std::is_lvalue_reference_v<V>) {
              store(&(*p)[constructed], value[constructed]);
            } else {
              store(&(*p)[constructed], std::move(value[constructed]));
            }
          }
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
        } catch (...) {
          if constexpr (Mode == Storage::raw) {
            while (constructed > 0) {
              --constructed;
              std::destroy_at(&(*p)[constructed]);
            }
          }
          throw;
        }
#endif
      }
    } else if constexpr (Mode == Storage::raw) {
      std::construct_at(p, std::forward<V>(value));
    } else {
      static_assert(
          !std::is_const_v<Member> && std::is_assignable_v<U&, V&&>,
          "Storage::live only accepts mutable assignable fields; const or "
          "non-assignable fields must use Storage::raw.");
      *p = std::forward<V>(value);
    }
  }

  template <class ValidatorT, class ChildP, class EmplaceFn>
  static bool read_fast_basic_validator(const R& reader, const Input& value,
                                        EmplaceFn&& emplace_val,
                                        std::optional<Error>& err_out) {
    using BasicT = typename ValidatorT::ValueType;
    BasicT tmp{};
    if (!reader.template read_basic_into<BasicT>(value, tmp, err_out))
        [[unlikely]] {
      return false;
    }
    if constexpr (!is_pure_validator_constraints_v<ValidatorT>) {
      if (!guard_observable_effect(reader)) [[unlikely]] {
        err_out.emplace("Could not parse document.");
        return false;
      }
    }
    if constexpr (ValidatorT::kHasFastIsValid) {
      if constexpr (noexcept(ValidatorT::is_valid(tmp)) &&
                    std::is_nothrow_move_constructible_v<BasicT>) {
        if (ValidatorT::is_valid(tmp)) [[likely]] {
          emplace_val(
              ValidatorAccess::make_validated<ValidatorT>(std::move(tmp)));
          return true;
        }
      }
    }
    auto res = ValidatorT::from_value(std::move(tmp));
    if (!res) [[unlikely]] {
      err_out.emplace(std::move(res).error());
      return false;
    }
    emplace_val(std::move(*res));
    return true;
  }

  template <class InnerVal, class ChildP>
  static bool convert_present_wrapper(const R& reader, const Input& value,
                                      Target* const p,
                                      std::optional<Error>& err_out) {
    using Inner = std::remove_cvref_t<InnerVal>;
    if constexpr (!std::is_const_v<InnerVal> &&
                  field_storage_detail::is_fast_basic_validator_v<R, W, Inner,
                                                                  ChildP>) {
      return read_fast_basic_validator<Inner, ChildP>(
          reader, value,
          [&](auto&& v) {
            if constexpr (Mode == Storage::raw) {
              std::construct_at(p, std::in_place,
                                std::forward<decltype(v)>(v));
            } else {
              static_assert(!std::is_const_v<Member>,
                            "Storage::live must never modify a const member.");
              p->emplace(std::forward<decltype(v)>(v));
            }
          },
          err_out);
    } else if constexpr (!std::is_const_v<InnerVal> &&
                         internal::is_basic_type_v<Inner> &&
                         field_storage_detail::is_default_parser_v<
                             R, W, Inner, ChildP> &&
                         requires(Inner& out) {
                           reader.template read_basic_into<Inner>(value, out,
                                                                  err_out);
                         }) {
      if constexpr (Mode == Storage::live) {
        static_assert(!std::is_const_v<Member>,
                      "Storage::live must never modify a const member.");
        if (!p->has_value()) p->emplace();
        if (!reader.template read_basic_into<Inner>(value, **p, err_out))
            [[unlikely]] {
          p->reset();
          return false;
        }
        return true;
      } else {
        Inner tmp{};
        if (!reader.template read_basic_into<Inner>(value, tmp, err_out))
            [[unlikely]] {
          return false;
        }
        std::construct_at(p, std::in_place, std::move(tmp));
        return true;
      }
    } else if constexpr (!std::is_const_v<InnerVal> &&
                         field_storage_detail::has_direct_read_into<
                             R, W, Inner, ChildP>() &&
                         can_speculatively_default_construct_v<R, Inner>) {
      if constexpr (Mode == Storage::live) {
        static_assert(!std::is_const_v<Member>,
                      "Storage::live must never modify a const member.");
        return Parser<R, W, Inner, ChildP>::read_into_lazy(
            reader, value, [&]() -> Inner& { return p->emplace(); },
            [&]() noexcept { p->reset(); }, err_out);
      } else {
        return Parser<R, W, Inner, ChildP>::read_into_lazy(
            reader, value,
            [&]() -> Inner& { return **std::construct_at(p, std::in_place); },
            [&]() noexcept { std::destroy_at(p); }, err_out);
      }
    } else {
      auto result =
          guarded_parser_read<Parser<R, W, Inner, ChildP>>(reader, value);
      if (!result) [[unlikely]] {
        err_out.emplace(std::move(result).error());
        return false;
      }
      if constexpr (Mode == Storage::raw) {
        std::construct_at(p, std::in_place, std::move(*result));
      } else {
        static_assert(!std::is_const_v<Member>,
                      "Storage::live must never modify a const member.");
        p->emplace(std::move(*result));
      }
      return true;
    }
  }

  static bool convert(const R& reader, const Input& value, void* address,
                      std::string_view name, std::optional<Error>& err_out) {
    // Strip top-level DefaultedTagField markers on field descent so
    // self-recursive union alternatives keep child discriminators required
    // (SIMP-110).
    using ChildP = internal::strip_defaulted_tag_fields_t<P>;
    auto* p = static_cast<Target*>(address);
    if constexpr (internal::is_extra_fields_v<T>) {
      using ExtraLeaf = typename internal::UnwrapField<T>::Inner;
      auto result =
          guarded_parser_read<Parser<R, W, typename ExtraLeaf::Type, ChildP>>(
              reader, value);
      if (!result) [[unlikely]] {
        err_out.emplace(std::move(result).error());
        return false;
      }
      if constexpr (Mode == Storage::live) {
        static_assert(
            !std::is_const_v<Member>,
            "Storage::live must never modify a const ExtraFields subobject.");
        internal::unwrap_field_value(*p).emplace(std::string(name),
                                                 std::move(*result));
      } else {
        internal::unwrap_field_value(*std::launder(p))
            .emplace(std::string(name), std::move(*result));
      }
      return true;
    } else if constexpr (internal::is_basic_type_v<T> &&
                         field_storage_detail::is_default_parser_v<R, W, T,
                                                                   ChildP> &&
                         requires(T& out) {
                           reader.template read_basic_into<T>(value, out,
                                                              err_out);
                         }) {
      if constexpr (Mode == Storage::live) {
        static_assert(!std::is_const_v<Member>,
                      "Storage::live must never modify a const member.");
        return reader.template read_basic_into<T>(value, *p, err_out);
      } else if constexpr (requires {
                             reader.template construct_basic_at<T>(value, p,
                                                                   err_out);
                           }) {
        return reader.template construct_basic_at<T>(value, p, err_out);
      } else {
        T tmp{};
        if (!reader.template read_basic_into<T>(value, tmp, err_out))
            [[unlikely]] {
          return false;
        }
        store(p, std::move(tmp));
        return true;
      }
    } else if constexpr (field_storage_detail::is_fast_basic_validator_v<
                             R, W, T, ChildP>) {
      return read_fast_basic_validator<T, ChildP>(
          reader, value,
          [&](auto&& v) { store(p, std::forward<decltype(v)>(v)); }, err_out);
    } else if constexpr (field_storage_detail::is_std_optional_v<T> &&
                         !schemaful::IsSchemafulReader<R> &&
                         field_storage_detail::is_default_parser_v<R, W, T,
                                                                   ChildP>) {
      using InnerVal = typename T::value_type;
      if (reader.is_empty(value)) {
        if constexpr (Mode == Storage::live) {
          if (p->has_value()) p->reset();
        } else {
          std::construct_at(p);
        }
        return true;
      }
      return convert_present_wrapper<InnerVal, ChildP>(reader, value, p,
                                                       err_out);
    } else if constexpr (field_storage_detail::OmittablePresenceLeaf<T> &&
                         !schemaful::IsSchemafulReader<R> &&
                         field_storage_detail::is_default_parser_v<R, W, T,
                                                                   ChildP>) {
      using InnerVal = field_storage_detail::presence_leaf_arg_t<T>;
      // Unlike std::optional, presence-omittable wrappers never treat `null`
      // as omitted: when the key is present on the wire, parse strictly as
      // `InnerVal`.
      return convert_present_wrapper<InnerVal, ChildP>(reader, value, p,
                                                       err_out);
    } else if constexpr (field_storage_detail::has_direct_read_into<R, W, T,
                                                                    ChildP>() &&
                         can_speculatively_default_construct_v<R, T>) {
      if constexpr (Mode == Storage::live) {
        static_assert(!std::is_const_v<Member>,
                      "Storage::live must never modify a const member.");
        return Parser<R, W, T, ChildP>::read_into(reader, value, *p, err_out);
      } else {
        return Parser<R, W, T, ChildP>::read_into_lazy(
            reader, value, [&]() -> T& { return *std::construct_at(p); },
            [&]() noexcept { std::destroy_at(p); }, err_out);
      }
    } else if constexpr (Mode == Storage::raw &&
                         field_storage_detail::has_direct_read_into_raw<
                             R, W, T, ChildP>() &&
                         field_storage_detail::is_default_parser_v<R, W, T,
                                                                   ChildP> &&
                         !std::is_trivially_move_constructible_v<T>) {
      return Parser<R, W, T, ChildP>::read_into_raw_at(reader, value, p,
                                                       err_out);
    } else {
      auto result = guarded_parser_read<Parser<R, W, T, ChildP>>(reader, value);
      if (!result) [[unlikely]] {
        err_out.emplace(std::move(result).error());
        return false;
      }
      store(p, std::move(*result));
      return true;
    }
  }

  static consteval bool can_initialize() {
    using Inner = typename internal::UnwrapField<T>::Inner;
    return std::is_default_constructible_v<Inner> &&
           std::is_default_constructible_v<T>;
  }

  template <bool All, bool IgnoreEmpty, bool FromRecord = false,
            bool Skip = false, bool MetaDefault = false,
            bool HasDefaultTag = false,
            internal::StringLiteral DefaultTagVal = "", bool ResetLive = false>
  static consteval auto describe(std::string_view name) {
    using Rules = wire::Rules<T, P, All, IgnoreEmpty>;
    using Field = typename RecordReader<R, P>::Field;
    constexpr bool effective_required =
        Rules::required &&
        !(Rules::omit_omittable && !schemaful::IsSchemafulReader<R>);
    Field field{name, nullptr, nullptr,
                effective_required && !Skip && !MetaDefault && !HasDefaultTag,
                Rules::extra && !Rules::skip_read && !Skip};
    static_assert(
        !(schemaful::IsSchemafulReader<R> && (Skip || Rules::skip_read)),
        "rfl::Skip / WireMetadata skip_read / wire::skip_input is unsupported "
        "on schemaful formats.");
    field.clean_key = is_clean_quoted_key(field.name);
    field.pure_init = is_provably_pure_default_init_v<T>;
    if constexpr (!Skip && !(Rules::skip_read &&
                             (FromRecord || Mode == Storage::live ||
                              Rules::extra || !can_initialize()))) {
      using ChildP = internal::strip_defaulted_tag_fields_t<P>;
      struct FastLeafSpec {
        FastLeafKind kind = FastLeafKind::none;
        FastLeafWrap wrap = FastLeafWrap::bare;
      };
      constexpr FastLeafSpec kFast = []() consteval -> FastLeafSpec {
        if constexpr (!RecordReader<R, P>::kHasPullBasicInto ||
                      (Mode == Storage::live && std::is_const_v<Member>)) {
          return {};
        } else if constexpr (internal::is_basic_type_v<T> &&
                             field_storage_detail::is_default_parser_v<R, W, T,
                                                                       ChildP>) {
          return {field_storage_detail::classify_fast_leaf_basic<T>(),
                  FastLeafWrap::bare};
        } else if constexpr (!schemaful::IsSchemafulReader<R> &&
                             field_storage_detail::is_std_optional_v<T> &&
                             field_storage_detail::is_default_parser_v<R, W, T,
                                                                       ChildP>) {
          using InnerVal =
              typename field_storage_detail::std_optional_inner<T>::type;
          if constexpr (!std::is_const_v<InnerVal> &&
                        !std::is_volatile_v<InnerVal> &&
                        internal::is_basic_type_v<InnerVal> &&
                        field_storage_detail::is_default_parser_v<
                            R, W, InnerVal, ChildP>) {
            return {field_storage_detail::classify_fast_leaf_basic<InnerVal>(),
                    FastLeafWrap::optional};
          } else {
            return {};
          }
        } else if constexpr (!schemaful::IsSchemafulReader<R> && !FromRecord &&
                             (Mode == Storage::raw || ResetLive) &&
                             internal::max_depth_v<P> == 0U &&
                             effect_guard_detail::is_std_vector_default_v<T>) {
          if constexpr (!std::is_same_v<typename T::value_type, std::byte> &&
                        !std::is_same_v<typename T::value_type, char> &&
                        field_storage_detail::is_default_parser_v<R, W, T,
                                                                  ChildP> &&
                        can_initialize()) {
            return {FastLeafKind::empty_vec, FastLeafWrap::bare};
          } else {
            return {};
          }
        } else if constexpr (
            !schemaful::IsSchemafulReader<R> && !FromRecord &&
            (Mode == Storage::raw || ResetLive) &&
            effect_guard_detail::is_std_unique_ptr_default_v<T>) {
          if constexpr (!has_class_new_or_delete_v<typename T::element_type> &&
                        field_storage_detail::is_default_parser_v<R, W, T,
                                                                  ChildP> &&
                        can_initialize()) {
            return {FastLeafKind::null_ptr, FastLeafWrap::bare};
          } else {
            return {};
          }
        } else if constexpr (
            !schemaful::IsSchemafulReader<R> &&
            internal::max_depth_v<P> == 0U &&
            std::is_same_v<T, std::array<std::int64_t, 2>> &&
            !internal::has_read_reflector<T> &&
            !internal::has_read_reflector<std::int64_t> &&
            field_storage_detail::is_default_parser_v<R, W, T, ChildP> &&
            field_storage_detail::is_default_parser_v<R, W, std::int64_t,
                                                      ChildP>) {
          return {FastLeafKind::i64_arr2, FastLeafWrap::bare};
        } else {
          return {};
        }
      }();
      if constexpr (kFast.kind != FastLeafKind::none) {
        field.fast_leaf = kFast.kind;
        field.live_leaf = (Mode == Storage::live);
        field.leaf_wrap = kFast.wrap;
        if constexpr (kFast.kind == FastLeafKind::empty_vec ||
                      kFast.kind == FastLeafKind::null_ptr) {
          field.initialize = (Mode == Storage::live) ? reset_live : initialize;
        }
      }
      field.convert = convert;
    }
    constexpr bool can_construct_tag =
        HasDefaultTag && can_construct_defaulted_tag<DefaultTagVal>();
    if constexpr (can_construct_tag &&
                  (Mode != Storage::live ||
                   (!std::is_const_v<Member> &&
                    std::is_assignable_v<Target&, T>))) {
      field.initialize = &initialize_defaulted_tag<DefaultTagVal>;
    } else if constexpr (Mode == Storage::raw && Rules::extra && !Skip &&
                         !(Rules::skip_read && FromRecord)) {
      // Raw storage must always placement-construct ExtraFields before the
      // first dynamic insertion, even when FromRecord = true (SIMP-32),
      // unless deserialization is skipped and seeded from the record.
      if constexpr (can_initialize()) field.initialize = initialize;
    } else if constexpr ((Mode != Storage::live || ResetLive) && !FromRecord &&
                         (!effective_required || MetaDefault || Skip ||
                          HasDefaultTag)) {
      if constexpr (can_initialize()) {
        field.initialize = (Mode == Storage::live) ? reset_live : initialize;
      } else if constexpr (Skip) {
        static_assert(
            can_initialize(),
            "WireMetadata skip_read / skip_input requires a "
            "default-constructible field or a default-constructible owner "
            "struct so the skipped member can be safely initialized.");
      } else {
        field.required = true;
      }
    }
    return field;
  }
};
}  // namespace rfl::parsing
#endif
