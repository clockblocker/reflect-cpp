#ifndef RFL_JSON_INTERNAL_DIRECTJSONREADERVARIANTS_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONREADERVARIANTS_HPP_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../../Generic.hpp"
#include "../../internal/bind_to_tuple.hpp"
#include "../../internal/default_tag.hpp"
#include "../../internal/direct/KeyHash.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/has_default_val_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/noinline.hpp"
#include "../../internal/nth_element_t.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../Reader.hpp"
#include "DirectJsonKeyHash.hpp"
#include "DirectJsonPrimitives.hpp"
#include "DirectJsonTraits.hpp"

namespace rfl::json::internal {

// ---------------------------------------------------------------------------
// Reader-specific JSON eligibility & leading-token bitmask
// ---------------------------------------------------------------------------

template <class T, class ProcessorsType>
inline constexpr bool is_direct_plain_struct_v =
    direct::is_direct_plain_struct_base_v<T, ProcessorsType> &&
    !Reader::template has_custom_constructor<std::remove_cvref_t<T>>;

template <class T, class ProcessorsType>
inline constexpr bool is_direct_struct_v =
    direct::is_direct_struct_base_v<T, ProcessorsType> &&
    !Reader::template has_custom_constructor<std::remove_cvref_t<T>>;

template <class T, class ProcessorsType>
inline constexpr bool is_direct_json_read_root_v =
    (is_json_raw_v<T> ||
     !Reader::template has_custom_constructor<std::remove_cvref_t<T>>) &&
    is_direct_json_root_base_v<false, T, ProcessorsType>;

template <class T, class ProcessorsType>
inline constexpr bool is_direct_json_root_v =
    is_direct_json_read_root_v<T, ProcessorsType>;

template <class T, class ProcessorsType, class... Visited>
consteval std::uint8_t direct_json_token_mask() noexcept {
  using U = std::remove_cvref_t<T>;
  if constexpr ((std::is_same_v<U, Visited> || ...) ||
                Reader::template has_custom_constructor<U> ||
                std::is_same_v<U, Generic> || is_json_raw_v<U>) {
    return kTokAny;
  } else if constexpr (direct::has_effective_read_reflector_v<U>) {
    return direct_json_token_mask<typename Reflector<U>::ReflType,
                                  ProcessorsType, Visited..., U>();
  } else if constexpr (std::is_same_v<U, bool>) {
    return kTokBool;
  } else if constexpr (std::is_floating_point_v<U>) {
    return kTokInt | kTokFloat;
  } else if constexpr (std::is_integral_v<U>) {
    return rfl::internal::decimal_int64_v<U, ProcessorsType> ? kTokStr
                                                             : kTokInt;
  } else if constexpr (std::is_same_v<U, std::string> ||
                       direct::is_filepath_v<U> ||
                       rfl::internal::is_literal_v<U>) {
    return kTokStr;
  } else if constexpr (direct::is_optional_v<U> || direct::is_unique_ptr_v<U> ||
                       direct::is_shared_ptr_v<U>) {
    return kTokNull | direct_json_token_mask<direct::single_child_t<U>,
                                             ProcessorsType, Visited..., U>();
  } else if constexpr (direct::is_box_v<U> || direct::is_ref_v<U> ||
                       direct::is_wrapper_v<U> || direct::is_omittable_v<U> ||
                       direct::is_present_v<U> ||
                       rfl::internal::is_validator_v<U>) {
    return direct_json_token_mask<direct::single_child_t<U>, ProcessorsType,
                                  Visited..., U>();
  } else if constexpr (direct::is_skip_v<U>) {
    if constexpr (U::skip_deserialization_) {
      return kTokAny;
    } else {
      return direct_json_token_mask<typename U::Type, ProcessorsType,
                                    Visited..., U>();
    }
  } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
    if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
      return std::is_same_v<std::underlying_type_t<U>, bool> ? kTokBool
                                                             : kTokInt;
    } else {
      return kTokStr;
    }
  } else if constexpr (direct::direct_std_vector_any<U>::value ||
                       direct::is_direct_seq_container_v<U> ||
                       direct::is_direct_set_container_v<U> ||
                       direct::is_array_v<U> || direct::is_rfl_array_v<U> ||
                       direct::is_tuple_v<U> || direct::is_rfl_tuple_v<U> ||
                       direct::is_pair_v<U>) {
    return kTokArr;
  } else if constexpr (direct::is_direct_str_map_v<U> ||
                       direct::is_tagged_union_v<U> ||
                       is_direct_plain_struct_v<U, ProcessorsType>) {
    return kTokObj;
  } else if constexpr (direct::is_variant_v<U> || direct::is_rfl_variant_v<U>) {
    return []<class... Alts>(rfl::internal::MemberTypeList<Alts...>) consteval {
      return static_cast<std::uint8_t>(
          (std::uint8_t{0} | ... |
           direct_json_token_mask<Alts, ProcessorsType, Visited..., U>()));
    }(direct::type_pack_t<U>{});
  } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
    return direct_json_token_mask<typename U::ReflectionType, ProcessorsType,
                                  Visited..., U>();
  } else {
    return kTokAny;
  }
}

/// Tagged-union and untagged-variant direct JSON readers, split into a sibling
/// internal header to keep `DirectJsonReader.hpp` modular and concise.
template <class DirectReader>
struct DirectJsonReaderVariants {
  using ProcessorsType = typename DirectReader::ProcessorsT;
  static constexpr bool kNoExtraFields = DirectReader::kNoExtraFields;

  // --- TaggedUnion Reader ---

  template <bool _in_place, class TU, class Target>
  RFL_NOINLINE static const char* read_tagged_union_impl(const char* p,
                                                         const char* const _end,
                                                         Target& _target,
                                                         const int _depth) {
    using Info = direct::TaggedUnionInfo<TU>;
    using Lookup = typename Info::Lookup;
    static_assert(!Lookup::has_duplicates(),
                  "Duplicate tags are not allowed inside tagged unions.");
    static constexpr std::string_view kDisc = Info::kDisc.string_view();
    static constexpr bool kHasDefaultTag =
        rfl::internal::has_default_tag_v<ProcessorsType, Info::kDisc>;
    if constexpr (kHasDefaultTag) {
      static_assert(
          rfl::internal::default_tag_count_v<ProcessorsType, Info::kDisc> <= 1,
          "Multiple rfl::DefaultTag processors for the same discriminator are "
          "not allowed.");
      static_assert(
          Lookup::find(rfl::internal::default_tag_literal_v<ProcessorsType,
                                                            Info::kDisc>
                           .string_view()) >= 0,
          "rfl::DefaultTag default value must match one of the TaggedUnion "
          "alternatives' tags.");
    }

    if (p >= _end || *p != '{') [[unlikely]]
      return nullptr;
    if (_depth >= DirectReader::kMaxReadDepth) [[unlikely]]
      return signal_direct_depth_exceeded();
    const char* const obj_start = p;
    p = skip_ws_fast(p + 1, _end);
    if (p >= _end) [[unlikely]]
      return nullptr;
    if constexpr (!kHasDefaultTag) {
      if (*p == '}') [[unlikely]]
        return nullptr;
    }

    bool disc_was_first = false;
    bool disc_defaulted = false;
    std::string_view tag_sv;
    const char* after_disc_val = nullptr;
    int alt_idx = -1;

    if (*p != '}') {
      if constexpr (is_simple_json_key(kDisc)) {
        constexpr auto kCk = make_prefixed_key_colon<',', kDisc.size()>(kDisc);
        constexpr std::size_t kKeyColonLen = kDisc.size() + 3U;
        if (static_cast<std::size_t>(_end - p) >= kKeyColonLen &&
            std::memcmp(p, kCk.data + 1, kKeyColonLen) == 0) [[likely]] {
          const char* vp = skip_ws_fast(p + kKeyColonLen, _end);
          if (vp < _end && *vp == '"') [[likely]] {
            const char* const tstart = vp + 1;
            const char* const tsp = find_json_str_special(tstart, _end);
            if (tsp < _end && *tsp == '"') [[likely]] {
              tag_sv = std::string_view(tstart,
                                        static_cast<std::size_t>(tsp - tstart));
              after_disc_val = tsp + 1;
              disc_was_first = true;
              alt_idx = Lookup::find(tag_sv);
            }
          }
        }
      }
      if (!disc_was_first) [[unlikely]] {
        std::string tag_scratch;
        bool key_missing = false;
        if (!peek_discriminator_in_object(p, _end, kDisc, tag_sv, tag_scratch,
                                          _depth + 1, &key_missing)) {
          if constexpr (kHasDefaultTag) {
            if (key_missing) {
              tag_sv = rfl::internal::default_tag_literal_v<ProcessorsType,
                                                            Info::kDisc>
                           .string_view();
              alt_idx = Lookup::find(tag_sv);
              disc_defaulted = true;
            } else {
              return nullptr;
            }
          } else {
            return nullptr;
          }
        } else {
          alt_idx = Lookup::find(tag_sv);
        }
      }
    } else if constexpr (kHasDefaultTag) {
      tag_sv = rfl::internal::default_tag_literal_v<ProcessorsType, Info::kDisc>
                   .string_view();
      alt_idx = Lookup::find(tag_sv);
      disc_defaulted = true;
    }
    if (alt_idx < 0) [[unlikely]]
      return nullptr;

    const char* res_end = nullptr;
    [&]<class... Alts, std::size_t... _is>(
        rfl::internal::MemberTypeList<Alts...>, std::index_sequence<_is...>) {
      auto parse_alt = [&]<std::size_t _i>() {
        using CleanAlt =
            std::remove_cvref_t<rfl::internal::nth_element_t<_i, Alts...>>;
        constexpr bool kOwnsDisc = direct::tagged_union_owns_disc_v<
            CleanAlt, Info::kDisc,
            is_direct_struct_v<CleanAlt, ProcessorsType>>;
        auto assign_or_emplace = [&](CleanAlt&& _val) {
          if constexpr (_in_place) {
            _target.variant().template emplace<static_cast<int>(_i)>(
                std::move(_val));
          } else {
            _target.emplace(std::move(_val));
          }
        };

        if constexpr (kOwnsDisc) {
          auto read_owns_opt = [&]() {
            std::optional<CleanAlt> alt_opt;
            res_end =
                DirectReader::read_val_opt(obj_start, _end, alt_opt, _depth);
            if (res_end) assign_or_emplace(std::move(*alt_opt));
          };
          if constexpr (_in_place) {
            if constexpr (direct::is_default_init_safe<CleanAlt>()) {
              auto& alt =
                  _target.variant().template emplace<static_cast<int>(_i)>();
              res_end = DirectReader::read_val(obj_start, _end, alt, _depth);
            } else {
              read_owns_opt();
            }
          } else {
            read_owns_opt();
          }
        } else if constexpr (is_direct_struct_v<CleanAlt, ProcessorsType>) {
          const char* field_p = p;
          const std::string_view* ign = disc_defaulted ? nullptr : &kDisc;
          if (disc_was_first) {
            const char* q = skip_ws_fast(after_disc_val, _end);
            if (q >= _end) return;
            if (*q == ',') {
              q = skip_ws_fast(q + 1, _end);
              if (q >= _end || *q == '}') return;
            } else if (*q != '}') {
              return;
            }
            field_p = q;
            ign = nullptr;
          }
          if constexpr (direct::is_default_init_safe<CleanAlt>() &&
                        !rfl::internal::has_default_val_v<CleanAlt>) {
            auto read_into = [&](CleanAlt& _alt) {
              return DirectReader::template read_struct_fields<true, CleanAlt>(
                  field_p, _end, static_cast<void*>(std::addressof(_alt)),
                  _depth + 1, ign, nullptr,
                  DirectReader::fresh_default_flag(_alt));
            };
            if constexpr (_in_place) {
              res_end = read_into(
                  _target.variant().template emplace<static_cast<int>(_i)>());
            } else if constexpr (direct::pack_first_default_init_safe<TU>()) {
              _target.emplace();
              res_end = read_into(
                  _target->variant().template emplace<static_cast<int>(_i)>());
              if (!res_end) [[unlikely]]
                _target.reset();
            } else {
              CleanAlt alt{};
              res_end = read_into(alt);
              if (res_end) _target.emplace(std::move(alt));
            }
          } else {
            direct::ScopedDirectRawSlot<CleanAlt> alt_raw;
            res_end =
                DirectReader::template read_struct_fields<false, CleanAlt>(
                    field_p, _end,
                    static_cast<void*>(std::addressof(alt_raw.raw)), _depth + 1,
                    ign);
            if (res_end) assign_or_emplace(std::move(*alt_raw));
          }
        } else if constexpr (direct::is_direct_empty_struct_v<CleanAlt> &&
                             std::is_default_constructible_v<CleanAlt>) {
          if (disc_defaulted) {
            if (p < _end && *p == '}') [[likely]] {
              assign_or_emplace(CleanAlt{});
              res_end = p + 1;
              return;
            }
          } else if (disc_was_first) {
            const char* q = skip_ws_fast(after_disc_val, _end);
            if (q < _end && *q == '}') [[likely]] {
              assign_or_emplace(CleanAlt{});
              res_end = q + 1;
              return;
            }
          }
          if constexpr (!kNoExtraFields) {
            if (const char* end_obj =
                    skip_json_value_cold(obj_start, _end, _depth)) {
              assign_or_emplace(CleanAlt{});
              res_end = end_obj;
            }
          } else if (!disc_was_first && !disc_defaulted) {
            // Verify the object contains ONLY the single discriminator key.
            std::string_view ksv;
            std::string kscratch;
            const char* q =
                scan_string_view_or_unescape(p, _end, ksv, kscratch);
            if (q && ksv == kDisc) {
              q = skip_ws_fast(q, _end);
              if (q < _end && *q == ':') {
                q = skip_ws_fast(q + 1, _end);
                q = skip_json_value_fast(q, _end, _depth);
                if (q) {
                  q = skip_ws_fast(q, _end);
                  if (q < _end && *q == '}') {
                    assign_or_emplace(CleanAlt{});
                    res_end = q + 1;
                  }
                }
              }
            }
          }
        } else {
          res_end = DirectReader::template read_fallback_target<_in_place, TU>(
              obj_start, _end, _target, _depth);
        }
      };
      (void)((alt_idx == static_cast<int>(_is)
                  ? (parse_alt.template operator()<_is>(), true)
                  : false) ||
             ...);
    }(typename Info::AltsList{}, std::make_index_sequence<Info::kNumAlts>{});
    return res_end;
  }

  // --- Unified Untagged Variant Reader (std::variant & rfl::Variant) ---

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
  template <bool _is_rfl, bool _in_place, class Var, class Target>
  RFL_NOINLINE static const char* read_variant_impl(const char* p,
                                                    const char* const _end,
                                                    Target& _target,
                                                    const int _depth) {
    using Pack = direct::type_pack_t<Var>;
    if constexpr (direct::all_fields_pack_v<Var>) {
      return DirectReader::template read_fallback_target<_in_place, Var>(
          p, _end, _target, _depth);
    } else {
      if (p >= _end) [[unlikely]]
        return nullptr;
      std::uint8_t tok = leading_char_token_mask(*p);
      if ((tok == 0U || *p == 'n') && direct_reader_allow_inf_nan_flag())
          [[unlikely]] {
        const char c0 = *p;
        if (c0 == 'N' || c0 == 'n' || c0 == 'I' || c0 == 'i' || c0 == '+') {
          tok |= kTokFloat;
        }
      }
      if (tok == 0U) [[unlikely]]
        return nullptr;
      DirectVariantProbeGuard bailout_guard;
      const char* res_end = nullptr;
      [&]<class... Alts>(rfl::internal::MemberTypeList<Alts...>) {
        [&]<std::size_t... _is>(std::index_sequence<_is...>) {
          auto try_alt = [&]<std::size_t _i>() -> bool {
            using Alt =
                std::remove_cvref_t<rfl::internal::nth_element_t<_i, Alts...>>;
            constexpr std::uint8_t kAltMask =
                direct_json_token_mask<Alt, ProcessorsType>();
            if ((kAltMask & tok) == 0U) return false;
            std::optional<Alt> alt_opt;
            const char* const next =
                DirectReader::read_val_opt(p, _end, alt_opt, _depth);
            if (!next) return bailout_guard.tls.bailout;
            if (next < _end) {
              const char ch = *next;
              if (ch != ',' && ch != '}' && ch != ']' && !is_json_ws(ch)) {
                return false;
              }
            }
            if constexpr (_in_place) {
              if constexpr (_is_rfl) {
                _target.template emplace<static_cast<int>(_i)>(
                    std::move(*alt_opt));
              } else {
                _target.template emplace<_i>(std::move(*alt_opt));
              }
            } else {
              _target.emplace(std::in_place_index<_i>, std::move(*alt_opt));
            }
            res_end = next;
            return true;
          };
          (void)(try_alt.template operator()<_is>() || ...);
        }(std::index_sequence_for<Alts...>{});
      }(Pack{});
      if (!res_end && bailout_guard.tls.bailout) [[unlikely]] {
        bailout_guard.propagate();
      }
      return res_end;
    }
  }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
};

}  // namespace rfl::json::internal

#endif
