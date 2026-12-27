#ifndef RFL_JSON_PARSER_HPP_
#define RFL_JSON_PARSER_HPP_

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Bytestring.hpp"
#include "../Vectorstring.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/allow_raw_ptrs_v.hpp"
#include "../internal/default_if_missing_v.hpp"
#include "../internal/emit_record.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_named_tuple.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/to_ptr_named_tuple.hpp"
#include "../parsing/Parser.hpp"
#include "../wire.hpp"
#include "Reader.hpp"
#include "Writer.hpp"

namespace rfl::parsing::detail {

template <class R, class VecType, class ProcessorsType>
struct CompactRecordArrayWriter<R, ::rfl::json::Writer, VecType,
                                ProcessorsType> {
  using W = ::rfl::json::Writer;
  using ElemType = std::remove_cvref_t<typename VecType::value_type>;

  static consteval bool is_contiguous_range() noexcept {
    return requires(const VecType& c) {
      { c.data() } -> std::convertible_to<const ElemType*>;
      { c.size() } -> std::convertible_to<std::size_t>;
      requires std::contiguous_iterator<decltype(c.begin())>;
    };
  }

  static constexpr bool enabled =
#if defined(RFL_JSON_V3_DISABLE_COMPACT_WRITER) && \
    ((RFL_JSON_V3_DISABLE_COMPACT_WRITER + 0) != 0)
      false;
#else
      is_contiguous_range() &&
      ProcessorsType::preserves_bindings &&
      ProcessorsType::added_prefix_fields == 0U &&
      !internal::no_field_names_v<ProcessorsType> &&
      std::is_class_v<ElemType> &&
      std::is_aggregate_v<ElemType> &&
      !std::is_same_v<ElemType, std::string> &&
      !internal::has_write_reflector<ElemType> &&
      !internal::has_reflection_type_v<ElemType> &&
      !requires(const ElemType& e) { e.named_tuple(); } &&
      !requires { std::tuple_size<ElemType>::value; } &&
      !requires(const ElemType& e) { e.begin(); e.end(); } &&
      !requires(const ElemType& e) { e.has_value(); } &&
      !requires(const ElemType& e) { e.index(); } &&
      !internal::is_named_tuple_v<ElemType>;
#endif

  /// Narrow byte-emission sink driven exclusively by `internal::emit_record_fields`.
  /// `emit_record.hpp` owns 100% of omission, static-skip, reflector, and
  /// custom-writer precedence; this sink specializes ONLY compact byte output
  /// for proven emitted integral and empty-vector leaves.
  struct CompactRecordSink {
    char*& p;
    bool& obj_empty;
    bool& ok;

    template <class U>
    static consteval bool is_custom_writer() noexcept {
      using P = Parser<R, W, U, ProcessorsType>;
      if constexpr (requires { typename P::DefaultDispatch; }) {
        return !std::is_same_v<typename P::DefaultDispatch, P>;
      } else {
        return true;
      }
    }

    template <internal::StringLiteral Name, int /*PriorState*/ = -1>
    struct StaticKeyTag {
      static constexpr auto name = Name;
    };

    template <internal::StringLiteral Name, int PriorState = -1>
    static constexpr auto make_static_parent(void*) noexcept {
      return StaticKeyTag<Name, PriorState>{};
    }

    template <class Tag>
    static constexpr Tag as_attribute(Tag t) noexcept {
      return t;
    }

    template <class LeafT, class Tag>
    RFL_ALWAYS_INLINE void write_leaf(const LeafT& val, Tag,
                                      const std::string*) noexcept {
      if (!ok) [[unlikely]] return;
      using U = std::remove_cvref_t<LeafT>;
      if constexpr (std::is_integral_v<U> && sizeof(U) <= 8U &&
                    !std::is_same_v<U, char> && !std::is_same_v<U, wchar_t> &&
                    !std::is_same_v<U, char8_t> &&
                    !std::is_same_v<U, char16_t> &&
                    !std::is_same_v<U, char32_t>) {
        if (obj_empty) {
          p = W::template write_compact_key_ptr<Tag::name, false>(p);
          obj_empty = false;
        } else {
          p = W::template write_compact_key_ptr<Tag::name, true>(p);
        }
        p = W::write_compact_int_ptr(p, val);
      } else if constexpr (requires(const U& v) {
                             v.empty();
                             typename U::value_type;
                           }) {
        if (val.empty()) [[likely]] {
          if (obj_empty) {
            p = W::template write_compact_key_ptr<Tag::name, false>(p);
            obj_empty = false;
          } else {
            p = W::template write_compact_key_ptr<Tag::name, true>(p);
          }
          std::memcpy(p, "[]", 2U);
          p += 2U;
        } else {
          ok = false;
        }
      } else {
        ok = false;
      }
    }

    template <class Tag>
    RFL_ALWAYS_INLINE void write_null(Tag, const std::string*) noexcept {
      ok = false;
    }

    template <class V>
    RFL_ALWAYS_INLINE void write_extra(const std::string&, const V&,
                                       void*) noexcept {
      ok = false;
    }
  };

  static bool write(const W& _w, const VecType& _vec,
                    typename W::OutputArrayType* _arr) {
    if constexpr (!enabled) {
      return false;
    } else if constexpr (!requires(const ElemType& e) {
                           ProcessorsType::template process<ElemType>(
                               internal::to_ptr_named_tuple(e));
                         }) {
      return false;
    } else {
      using ElemParser = Parser<R, W, ElemType, ProcessorsType>;
      constexpr bool kDefaultElemParser = []() consteval {
        if constexpr (requires { typename ElemParser::DefaultDispatch; }) {
          return std::is_same_v<typename ElemParser::DefaultDispatch,
                                ElemParser>;
        }
        return false;
      }();
      if constexpr (!kDefaultElemParser) {
        return false;
      } else {
        using PtrNT = std::remove_cvref_t<decltype(
            ProcessorsType::template process<ElemType>(
                internal::to_ptr_named_tuple(
                    std::declval<const ElemType&>())))>;
        using NTP = Parser<R, W, PtrNT, ProcessorsType>;
        constexpr bool kBuiltinNT = []() consteval {
          if constexpr (requires { typename NTP::DefaultNamedTupleWrite; }) {
            return std::is_same_v<typename NTP::DefaultNamedTupleWrite, NTP>;
          } else if constexpr (requires {
                                 typename NTP::DefaultNamedTupleDispatch;
                               }) {
            return std::is_same_v<typename NTP::DefaultNamedTupleDispatch, NTP>;
          }
          return false;
        }();
        if constexpr (!kBuiltinNT) {
          return false;
        } else {
          using FieldsTuple = typename PtrNT::Fields;
          constexpr std::size_t kNF = PtrNT::size();
          constexpr bool kAllReq = NTP::all_required_;
          constexpr bool kIgnEmp = NTP::ignore_empty_containers_;

          auto is_flat_field = []<class F>() consteval -> bool {
            using FieldPtrT = typename F::Type;
            if constexpr (!std::is_pointer_v<FieldPtrT> ||
                          std::is_volatile_v<std::remove_pointer_t<FieldPtrT>>) {
              return false;
            } else {
              using Raw =
                  std::remove_cvref_t<std::remove_pointer_t<FieldPtrT>>;
              if constexpr (internal::is_extra_fields_v<Raw> ||
                            internal::has_write_reflector<Raw> ||
                            std::is_same_v<Raw, rfl::Bytestring> ||
                            std::is_same_v<Raw, rfl::Vectorstring>) {
                return false;
              }
              if constexpr (CompactRecordSink::template is_custom_writer<Raw>()) {
                return false;
              }
              if constexpr (internal::is_static_skip_field<
                                Raw, ProcessorsType, kAllReq, kIgnEmp,
                                /*NoFieldNames=*/false, /*IsSchemaful=*/false,
                                CompactRecordSink>()) {
                return true;
              }
              if constexpr (!W::template kCompactStaticKeyClean<F::name_>) {
                return false;
              }
              if constexpr (std::is_same_v<Raw, bool> ||
                            (std::is_integral_v<Raw> && sizeof(Raw) <= 8U &&
                             !std::is_same_v<Raw, char> &&
                             !std::is_same_v<Raw, wchar_t> &&
                             !std::is_same_v<Raw, char8_t> &&
                             !std::is_same_v<Raw, char16_t> &&
                             !std::is_same_v<Raw, char32_t>)) {
                return true;
              } else if constexpr (requires(const Raw& v) {
                                     v.empty();
                                     typename Raw::value_type;
                                   }) {
                using V = typename Raw::value_type;
                return std::is_same_v<Raw, std::vector<V>> &&
                       !std::is_same_v<V, std::byte> &&
                       !std::is_same_v<V, char>;
              } else {
                return false;
              }
            }
          };

          constexpr bool kFlatEligible =
              (kNF >= 1U && kNF <= 8U) &&
              [&]<std::size_t... Is>(std::index_sequence<Is...>) consteval {
                return (is_flat_field.template operator()<
                            rfl::tuple_element_t<Is, FieldsTuple>>() &&
                        ...);
              }(std::make_index_sequence<kNF>{});

          if constexpr (!kFlatEligible) {
            return false;
          } else {
            if (!_w.is_compact()) [[unlikely]] {
              return false;
            }
            constexpr std::size_t kMaxElemBytes =
                3U +
                [&]<std::size_t... Is>(std::index_sequence<Is...>) consteval {
                  return (std::size_t{0} + ... +
                          (W::template kCompactStaticKeyBytes<
                               rfl::tuple_element_t<Is, FieldsTuple>::name_> +
                           24U));
                }(std::make_index_sequence<kNF>{});

            const ElemType* const data = _vec.data();
            const std::size_t total = _vec.size();
            std::size_t idx = 0U;
            while (idx < total) {
              const std::size_t rem = total - idx;
              const std::size_t chunk = rem < 32U ? rem : 32U;
              char* p = _w.compact_ensure_ptr(chunk * kMaxElemBytes);
              const std::size_t limit = idx + chunk;
              bool fell_back = false;
              for (; idx < limit; ++idx) {
                const auto pnt = ProcessorsType::template process<ElemType>(
                    internal::to_ptr_named_tuple(data[idx]));
                const bool prev_empty = _arr->empty;
                char* const start_p = p;
                if (!prev_empty) {
                  *p++ = ',';
                } else {
                  _arr->empty = false;
                }
                *p++ = '{';
                bool obj_empty = true;
                bool ok = true;
                CompactRecordSink sink{p, obj_empty, ok};
                internal::emit_record_fields<
                    PtrNT, ProcessorsType, kAllReq, kIgnEmp,
                    /*NoFieldNames=*/false, /*IsSchemaful=*/false, ElemType,
                    /*NonNullOuterPtrs=*/false>(
                    sink, pnt, static_cast<void*>(nullptr),
                    /*skip_extra_check=*/true,
                    std::make_integer_sequence<int, static_cast<int>(kNF)>{});
                if (!ok) [[unlikely]] {
                  _arr->empty = prev_empty;
                  _w.compact_commit_ptr(start_p);
                  const auto new_parent = typename Parent<W>::Array{_arr};
                  // Reuse already-computed `pnt` — zero double `process()` call!
                  NTP::template write_for_owner<ElemType>(_w, pnt, new_parent);
                  ++idx;
                  fell_back = true;
                  break;
                }
                *p++ = '}';
              }
              if (!fell_back) [[likely]] {
                _w.compact_commit_ptr(p);
              }
            }
            return true;
          }
        }
      }
    }
  }
};

enum class OrderedFieldKind : std::uint8_t {
  unsupported = 0,
  boolean = 1,
  fast_int = 2,
  f64 = 3,
  f64_arr = 4,
};

template <class T>
struct is_compact_double_array : std::false_type {};
template <std::size_t K>
  requires(K >= 1U && K <= 4U)
struct is_compact_double_array<std::array<double, K>> : std::true_type {};

#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS) && \
    !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
template <std::size_t K>
RFL_ALWAYS_INLINE bool try_parse_compact_f64_array(
    const char*& q, const char* const end,
    std::array<double, K>& arr) noexcept {
  if (q >= end || *q != '[') [[unlikely]] return false;
  ++q;
  if (q < end && static_cast<unsigned char>(*q) <= 32U) [[unlikely]] {
    q = ::rfl::json::detail::skip_rfc_ws_fast(q, end);
  }
  for (std::size_t j = 0U; j < K; ++j) {
    if (j > 0U) {
      if (q < end && *q == ',') [[likely]] {
        ++q;
        if (q < end && static_cast<unsigned char>(*q) <= 32U) [[unlikely]] {
          q = ::rfl::json::detail::skip_rfc_ws_fast(q, end);
        }
      } else {
        q = ::rfl::json::detail::skip_rfc_ws_fast(q, end);
        if (q >= end || *q != ',') [[unlikely]] return false;
        q = ::rfl::json::detail::skip_rfc_ws_fast(q + 1, end);
      }
    }
    if (!::rfl::json::detail::try_parse_stream_f64_inline(q, end, arr[j],
                                                          true)) [[unlikely]] {
      return false;
    }
  }
  if (q < end && *q == ']') [[likely]] {
    ++q;
  } else {
    q = ::rfl::json::detail::skip_rfc_ws_fast(q, end);
    if (q >= end || *q != ']') [[unlikely]] return false;
    ++q;
  }
  return true;
}
#endif

/// Single shared constrained ordered-record operation across roots, nested
/// members, and vector rows. Derives field eligibility from the actual default
/// `Parser` and `wire::Rules` / `RecordCore` on the bounded safe intersection
/// of pure scalar and small fixed double-array fields (zero unbounded rollback,
/// zero recursive containers, zero heap speculation). Reuses `RecordCore`
/// `ScopedRawSlots` for private lifetime, rollback, and single-transfer
/// construction. Returns `FastReadStatus`:
/// - `Success`: advances cursor past `}` with all raw_slots constructed; caller
///   owns delimiter / root EOF / append.
/// - `Decline`: leaves cursor and session untouched, destroys any private
///   raw_slots, and resumes the exact same operation once via ordinary
///   `RecordReader`.
/// - `Mismatch`: propagates real errors (syntax/depth) without speculating.
template <class W, class Elem, class ProcessorsType>
struct OrderedRecordReader<::rfl::json::Reader, W, Elem, ProcessorsType> {
  using R = ::rfl::json::Reader;

  static consteval bool is_basic_candidate() noexcept {
#if defined(RFL_JSON_FORCE_ORDINARY_RECORDS) && \
    ((RFL_JSON_FORCE_ORDINARY_RECORDS + 0) != 0)
    return false;
#else
    using Prs = Parser<R, W, Elem, ProcessorsType>;
    if constexpr (!is_default_parser_v<R, W, Elem, ProcessorsType> ||
                  !requires {
                    { Prs::supports_read_into_raw() } -> std::same_as<bool>;
                  }) {
      return false;
    } else if constexpr (!(ProcessorsType::preserves_bindings &&
                           ProcessorsType::added_prefix_fields == 0U &&
                           !internal::no_field_names_v<ProcessorsType> &&
                           !internal::default_if_missing_v<ProcessorsType> &&
                           !internal::allow_raw_ptrs_v<ProcessorsType> &&
                           internal::max_depth_v<ProcessorsType> == 0U &&
                           Prs::supports_read_into_raw())) {
      return false;
    } else {
      return aggregate_has_no_own_user_ctor_or_dtor<Elem>() &&
             !internal::metadata_owner_needs_meta_flags_v<Elem> &&
             !wire::detail::wire_owner_has_flatten<Elem>();
    }
#endif
  }

  template <class F, bool AllReq, bool IgnEmp>
  static consteval OrderedFieldKind classify_field() noexcept {
    if constexpr (std::is_const_v<typename F::Type> ||
                  std::is_reference_v<typename F::Type>) {
      return OrderedFieldKind::unsupported;
    } else {
      using OrigT = std::remove_const_t<typename F::Type>;
      using SlotT =
          slot_detail::peel_transparent_read_t<R, W, ProcessorsType, OrigT>;
      using Rules = wire::Rules<OrigT, ProcessorsType, AllReq, IgnEmp>;
      if constexpr (!Rules::required || Rules::presence_optional ||
                    Rules::nullable || Rules::defaulted || Rules::skip_read ||
                    Rules::extra || internal::has_read_reflector<OrigT> ||
                    internal::has_read_reflector<SlotT> ||
                    R::template has_custom_constructor<OrigT> ||
                    R::template has_custom_constructor<SlotT> ||
                    !is_default_parser_v<R, W, OrigT, ProcessorsType> ||
                    !is_default_parser_v<R, W, SlotT, ProcessorsType>) {
        return OrderedFieldKind::unsupported;
      } else if constexpr (std::is_same_v<SlotT, bool>) {
        return OrderedFieldKind::boolean;
      } else if constexpr (::rfl::json::detail::bytes_detail::
                               is_fast_int_elem_v<SlotT>) {
        return OrderedFieldKind::fast_int;
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS) && \
    !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
      } else if constexpr (std::is_same_v<SlotT, double>) {
        return OrderedFieldKind::f64;
      } else if constexpr (is_compact_double_array<SlotT>::value &&
                           is_default_parser_v<R, W, double, ProcessorsType> &&
                           !internal::has_read_reflector<double> &&
                           !R::template has_custom_constructor<double>) {
        return OrderedFieldKind::f64_arr;
#endif
      } else {
        return OrderedFieldKind::unsupported;
      }
    }
  }

  static consteval bool compute_enabled() noexcept {
    if constexpr (!is_basic_candidate()) {
      return false;
    } else {
      using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
      using Core = RecordSlotsFor<Elem, ProcessorsType, Policy::all_required,
                                  Policy::ignore_empty_containers,
                                  Policy::no_field_names>;
      if constexpr (!Policy::default_named_tuple_dispatch || !Core::supported ||
                    Core::n < 1U || Core::n > 5U || Core::has_extra ||
                    Core::needs_seed || Core::external || Core::positional) {
        return false;
      } else {
        using FieldsTuple = typename Core::NamedTupleType::Fields;
        return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
          std::array<std::string_view, Core::n> names{
              rfl::tuple_element_t<Is, FieldsTuple>::name_.string_view()...};
          for (std::size_t i = 0U; i < Core::n; ++i) {
            if (!is_clean_quoted_key(names[i])) return false;
            for (std::size_t j = i + 1U; j < Core::n; ++j) {
              if (names[i] == names[j]) return false;
            }
          }
          return ((classify_field<rfl::tuple_element_t<Is, FieldsTuple>,
                                  Core::all_required, Core::ignore_empty>() !=
                   OrderedFieldKind::unsupported) &&
                  ...);
        }(std::make_index_sequence<Core::n>{});
      }
    }
  }

  static constexpr bool enabled = compute_enabled();

  template <class Core>
  static consteval std::size_t min_row_bytes() noexcept {
    using FieldsTuple = typename Core::NamedTupleType::Fields;
    return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
      return std::size_t{2U} + (Core::n > 0U ? Core::n - 1U : 0U) +
             (std::size_t{0} + ... +
              (rfl::tuple_element_t<Is, FieldsTuple>::name_.length +
               std::size_t{4U}));
    }(std::make_index_sequence<Core::n>{});
  }

  template <internal::StringLiteral Name>
  RFL_ALWAYS_INLINE static bool match_quoted_key(
      const char*& q, const char* const end) noexcept {
    constexpr std::size_t kLen = Name.length + 3U;
    static constexpr auto kQuoted = []() consteval {
      std::array<char, kLen> buf{};
      buf[0] = '"';
      for (std::size_t i = 0U; i < Name.length; ++i) buf[i + 1U] = Name.arr_[i];
      buf[Name.length + 1U] = '"';
      buf[Name.length + 2U] = ':';
      return buf;
    }();
    if (static_cast<std::size_t>(end - q) <= kLen) [[unlikely]] return false;
    if (std::memcmp(q, kQuoted.data(), kLen) == 0) [[likely]] {
      q += kLen;
      if (*q == ' ' && q + 1 < end &&
          static_cast<unsigned char>(q[1]) > 32U) [[likely]] {
        ++q;
      } else if (static_cast<unsigned char>(*q) <= 32U) [[unlikely]] {
        q = ::rfl::json::detail::skip_rfc_ws_fast(q, end);
      }
      return q < end;
    }
    constexpr std::size_t kKeyLen = Name.length + 2U;
    if (std::memcmp(q, kQuoted.data(), kKeyLen) == 0 &&
        ::rfl::json::detail::is_rfc_ws_inline(q[kKeyLen])) [[unlikely]] {
      const char* t = ::rfl::json::detail::skip_rfc_ws_fast(q + kKeyLen, end);
      if (t < end && *t == ':') {
        t = ::rfl::json::detail::skip_rfc_ws_fast(t + 1, end);
        if (t < end) {
          q = t;
          return true;
        }
      }
    }
    return false;
  }

  template <class Core, class FieldsTuple, std::size_t I, class SlotsScope>
  RFL_ALWAYS_INLINE static bool parse_field_one(
      const char*& q, const char* const end,
      [[maybe_unused]] const std::uint32_t obj_depth,
      [[maybe_unused]] const ::rfl::json::detail::StreamSession* sess,
      SlotsScope& raw_slots) noexcept {
    using F = rfl::tuple_element_t<I, FieldsTuple>;
    using OrigT = std::remove_const_t<typename F::Type>;
    using SlotT =
        slot_detail::peel_transparent_read_t<R, W, ProcessorsType, OrigT>;
    constexpr OrderedFieldKind kKind =
        classify_field<F, Core::all_required, Core::ignore_empty>();
    if constexpr (I > 0U) {
      if (q < end && *q == ',') [[likely]] {
        ++q;
        if (q < end && static_cast<unsigned char>(*q) <= 32U) [[unlikely]] {
          q = ::rfl::json::detail::skip_rfc_ws_sse2_inline(q, end);
        }
      } else {
        if (q < end && static_cast<unsigned char>(*q) <= 32U) {
          q = ::rfl::json::detail::skip_rfc_ws_sse2_inline(q, end);
        }
        if (q >= end || *q != ',') [[unlikely]] return false;
        q = ::rfl::json::detail::skip_rfc_ws_sse2_inline(q + 1, end);
      }
    }
    if (!match_quoted_key<F::name_>(q, end)) [[unlikely]] return false;
    auto* const slot_ptr = static_cast<SlotT*>(raw_slots.template slot_addr<I>());
    if constexpr (kKind == OrderedFieldKind::boolean) {
      if (*q == 't' && end - q >= 4 && std::memcmp(q, "true", 4) == 0 &&
          (q + 4 == end || ::rfl::json::detail::is_rfc_delim_inline(q[4]))) {
        std::construct_at(slot_ptr, true);
        raw_slots.mark_written(I);
        q += 4;
        return true;
      }
      if (*q == 'f' && end - q >= 5 && std::memcmp(q, "false", 5) == 0 &&
          (q + 5 == end || ::rfl::json::detail::is_rfc_delim_inline(q[5]))) {
        std::construct_at(slot_ptr, false);
        raw_slots.mark_written(I);
        q += 5;
        return true;
      }
      return false;
    } else if constexpr (kKind == OrderedFieldKind::fast_int) {
      SlotT v{};
      if (!::rfl::json::detail::try_parse_stream_int_fast<SlotT>(q, end, v))
          [[unlikely]] {
        return false;
      }
      std::construct_at(slot_ptr, v);
      raw_slots.mark_written(I);
      return true;
#if !defined(RFL_JSON_V5_DISABLE_FAST_RECORDS) && \
    !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
    } else if constexpr (kKind == OrderedFieldKind::f64) {
      double v = 0.0;
      if (!::rfl::json::detail::try_parse_stream_f64_inline(q, end, v, true))
          [[unlikely]] {
        return false;
      }
      std::construct_at(slot_ptr, v);
      raw_slots.mark_written(I);
      return true;
    } else {
      static_assert(kKind == OrderedFieldKind::f64_arr);
      if (obj_depth + 1U >= sess->max_depth) [[unlikely]] return false;
      SlotT arr{};
      if (!try_parse_compact_f64_array(q, end, arr)) [[unlikely]] return false;
      std::construct_at(slot_ptr, arr);
      raw_slots.mark_written(I);
      return true;
    }
#else
    } else {
      return false;
    }
#endif
  }

  template <class Core, class FieldsTuple, class SlotsScope, std::size_t... Is>
  RFL_ALWAYS_INLINE static bool parse_all_fields(
      const char*& q, const char* const end,
      [[maybe_unused]] const std::uint32_t obj_depth,
      [[maybe_unused]] const ::rfl::json::detail::StreamSession* sess,
      SlotsScope& raw_slots, std::index_sequence<Is...>) noexcept {
    return (parse_field_one<Core, FieldsTuple, Is>(q, end, obj_depth, sess,
                                                   raw_slots) &&
            ...);
  }

  template <class Core>
  RFL_ALWAYS_INLINE static FastReadStatus try_read_into_slots(
      const char*& p_io, const char* const end,
      const std::uint32_t obj_depth,
      ::rfl::json::detail::StreamSession* const sess,
      typename Core::template ScopedRawSlots<R, W>& raw_slots,
      std::optional<Error>& err_out) {
    if (sess->syntax_error) [[unlikely]] {
      err_out.emplace("Could not parse document.");
      return FastReadStatus::mismatch;
    }
    const char* q = p_io;
    if (q >= end || *q != '{') [[unlikely]] {
      return FastReadStatus::decline;
    }
    if (obj_depth >= sess->max_depth) [[unlikely]] {
      sess->set_syntax_error(q, 5U /*DepthExceeded*/, 0,
                             sess->requested_max_depth);
      err_out.emplace("Could not parse document.");
      return FastReadStatus::mismatch;
    }
    ++q;
    if (q < end && static_cast<unsigned char>(*q) <= 32U) [[unlikely]] {
      q = ::rfl::json::detail::skip_rfc_ws_sse2_inline(q, end);
    }

    using FieldsTuple = typename Core::NamedTupleType::Fields;
    if (!parse_all_fields<Core, FieldsTuple>(
            q, end, obj_depth, sess, raw_slots,
            std::make_index_sequence<Core::n>{})) [[unlikely]] {
      return FastReadStatus::decline;
    }

    if (q < end && *q == '}') [[likely]] {
      ++q;
    } else {
      q = ::rfl::json::detail::skip_rfc_ws_sse2_inline(q, end);
      if (q >= end || *q != '}') [[unlikely]] return FastReadStatus::decline;
      ++q;
    }

    raw_slots.mark_all_written();
#ifdef RFL_JSON_PROTO_COUNTERS
    ::rfl::json::detail::g_fast_leaf_commits += Core::n;
#endif
    p_io = q;
    return FastReadStatus::success;
  }

  template <class Core>
  RFL_ALWAYS_INLINE static FastReadStatus try_read_token(
      const ::rfl::json::detail::Token& value,
      typename Core::template ScopedRawSlots<R, W>& raw_slots,
      std::optional<Error>& err_out) {
    if (!value.is_streaming() || value.flags.raw() != 0U ||
        value.bytes.empty() || value.bytes.front() != '{') [[unlikely]] {
      return FastReadStatus::decline;
    }
    ::rfl::json::detail::StreamSession* const sess = value.session;
    const char* const obj_start = value.bytes.data();
    const char* p = obj_start;
    const char* const end = obj_start + value.bytes.size();
    const FastReadStatus st =
        try_read_into_slots<Core>(p, end, value.depth, sess, raw_slots, err_out);
    if (st == FastReadStatus::success) [[likely]] {
      sess->record_consumed(obj_start, p);
    } else if (st == FastReadStatus::decline) {
#ifdef RFL_JSON_PROTO_COUNTERS
      ++::rfl::json::detail::g_declines;
#endif
    }
    return st;
  }
};

/// Vector-owned iteration, separator, growth, and element-commit loop calling
/// the single shared `OrderedRecordReader` per element. When element `k`
/// declines, elements `0..k-1` stay committed and ONLY element `k` falls back
/// once to ordinary `Parser::read_ordinary`.
template <class W, class VecType, class ProcessorsType>
struct CompactRecordArrayReader<::rfl::json::Reader, W, VecType,
                                ProcessorsType> {
  using R = ::rfl::json::Reader;
  using CleanVec = std::remove_cvref_t<VecType>;

  static consteval bool is_enabled() noexcept {
#if defined(RFL_JSON_V3_DISABLE_COMPACT_READER) && ((RFL_JSON_V3_DISABLE_COMPACT_READER + 0) != 0)
    return false;
#else
    if constexpr (!is_standard_vector_container_v<CleanVec>) {
      return false;
    } else {
      using Elem = std::remove_cvref_t<typename CleanVec::value_type>;
      return OrderedRecordReader<R, W, Elem, ProcessorsType>::enabled;
    }
#endif
  }

  static constexpr bool enabled = is_enabled();

#if defined(__GNUC__) || defined(__clang__)
  [[gnu::noinline]]
#endif
  static FastReadStatus read(const R& r,
                             const ::rfl::json::detail::Token& value,
                             VecType& out, std::optional<Error>& err_out) {
    // Bind only this validated array. Siblings still see bounded tokens.
    if (value.is_bounded_scanned() && value.flags.raw() == 0U &&
        value.is_array()) {
      ::rfl::json::detail::StreamSession slice;
      const std::size_t proven_depth = value.effective_validated_max_depth();
      slice.max_depth =
          proven_depth > 0U ? proven_depth
                            : (std::numeric_limits<std::size_t>::max)();
      slice.doc_begin = value.bytes.data();
      slice.doc_end = slice.doc_begin + value.bytes.size();
      slice.flags = value.flags;
      slice.syntax_validated = true;
      auto input = value;
      input.session = &slice;
      auto reader = r;
      reader.session = &slice;
      return read(reader, input, out, err_out);
    }
    using Elem = std::remove_cvref_t<typename CleanVec::value_type>;
    using Ordered = OrderedRecordReader<R, W, Elem, ProcessorsType>;
    using Policy = RecordReaderPolicy<R, W, ProcessorsType>;
    using Core = RecordSlotsFor<Elem, ProcessorsType, Policy::all_required,
                                Policy::ignore_empty_containers,
                                Policy::no_field_names>;

    const char *container_start = nullptr, *p = nullptr, *end = nullptr;
    ::rfl::json::detail::StreamSession* sess = nullptr;
    bool empty = false;
    const auto open_st = ::rfl::json::detail::bytes_detail::open_stream_array(
        value, container_start, p, end, sess, empty, err_out);
    if (open_st != FastReadStatus::success || empty) return open_st;

    if (out.capacity() == 0U) {
      constexpr std::size_t kMinRowBytes =
          Ordered::template min_row_bytes<Core>();
      const std::size_t max_rows =
          static_cast<std::size_t>(end - p) / kMinRowBytes;
      if (max_rows >= 2U) {
        constexpr std::size_t kOuterMaxCap = (sizeof(Elem) <= 16U) ? 64U : 8U;
        out.reserve(max_rows < kOuterMaxCap ? max_rows : kOuterMaxCap);
      }
    }

    const std::uint32_t elem_depth = value.depth + 1U;
    for (;;) {
      const char* const row_start = p;
      typename Core::template ScopedRawSlots<R, W> raw_slots;
      const FastReadStatus row_st = Ordered::template try_read_into_slots<Core>(
          p, end, elem_depth, sess, raw_slots, err_out);
      if (row_st == FastReadStatus::success) [[likely]] {
        Core::emplace_from_storage(out, raw_slots.storage);
      } else if (row_st == FastReadStatus::mismatch) [[unlikely]] {
        return FastReadStatus::mismatch;
      } else {
        sess->invalidate_prefix_proof();
#ifdef RFL_JSON_PROTO_COUNTERS
        ++::rfl::json::detail::g_declines;
#endif
        const ::rfl::json::detail::Token row_tok{
            {row_start, static_cast<std::size_t>(end - row_start)}, nullptr, 0U,
            value.flags, ::rfl::json::detail::TokenKind::Unknown, false, sess,
            elem_depth, nullptr};
        auto row_res =
            Parser<R, W, Elem, ProcessorsType>::read_ordinary(r, row_tok);
        if (!row_res) [[unlikely]] {
          err_out.emplace(sess->syntax_error
                              ? Error("Could not parse document.")
                              : wrap_error("", out.size(),
                                           std::move(row_res).error()));
          return FastReadStatus::mismatch;
        }
        out.emplace_back(std::move(*row_res));
        if (!::rfl::json::detail::bytes_detail::advance_after_fallback_elem(
                row_start, p, end, elem_depth, sess, err_out)) [[unlikely]] {
          return FastReadStatus::mismatch;
        }
      }
      if (end - p >= 2 && p[0] == ',' && p[1] == '{') [[likely]] {
        ++p;
        continue;
      }
      bool done = false;
      const auto sep_st =
          ::rfl::json::detail::bytes_detail::advance_stream_array_sep<true>(
              p, end, container_start, sess, err_out, done);
      if (sep_st != FastReadStatus::success || done) return sep_st;
    }
  }
};

}  // namespace rfl::parsing::detail

namespace rfl::json {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

}  // namespace rfl::json

#endif
