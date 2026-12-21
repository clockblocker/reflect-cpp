#ifndef RFL_JSON_INTERNAL_DIRECTJSONWRITER_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONWRITER_HPP_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iosfwd>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "../../Bytestring.hpp"
#include "../../TaggedUnion.hpp"
#include "../../Tuple.hpp"
#include "../../Variant.hpp"
#include "../../enums.hpp"
#include "../../internal/DirectFieldNames.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/direct/KeyHash.hpp"
#include "../../internal/direct/StructMeta.hpp"
#include "../../internal/direct/TypeTraits.hpp"
#include "../../internal/enum_name_transform_v.hpp"
#include "../../internal/enums/is_flag_enum.hpp"
#include "../../internal/enums/is_scoped_enum.hpp"
#include "../../internal/exceptions.hpp"
#include "../../internal/has_reflection_method_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/has_tag_v.hpp"
#include "../../internal/is_extra_fields.hpp"
#include "../../internal/is_literal.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/make_tag.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../internal/noinline.hpp"
#include "../../internal/underlying_enums_v.hpp"
#include "../../parsing/Parent.hpp"
#include "../../parsing/Parser_base.hpp"
#include "../../parsing/TaggedUnionWrapper.hpp"
#include "../../parsing/is_empty.hpp"
#include "../../visit.hpp"
#include "../Reader.hpp"
#include "../Writer.hpp"
#include "DirectGeneric.hpp"
#include "DirectJsonBuf.hpp"
#include "DirectJsonFastWriters.hpp"
#include "DirectJsonKeyHash.hpp"
#include "DirectJsonPrimitives.hpp"
#include "stream_io.hpp"

namespace rfl::json::internal {

// ---------------------------------------------------------------------------
// Direct Monomorphized Writer
// ---------------------------------------------------------------------------

template <class ProcessorsType>
struct DirectJsonWriter {
  static constexpr bool kAllRequired =
      rfl::internal::no_optionals_v<ProcessorsType>;

  template <class T>
  RFL_COLD static void write_fallback(DirectJsonBuf& _buf, const T& _v) {
    using U = std::remove_cvref_t<T>;
    using ParentType = parsing::Parent<Writer>;
    auto w = Writer();
    parsing::Parser<Reader, Writer, U, ProcessorsType>::write(
        w, _v, typename ParentType::Root{});
    const std::string s = write_doc_to_string(
        w.doc(), _buf.allow_inf_and_nan ? allow_inf_and_nan : 0U);
    _buf.append(s.data(), s.size());
  }

  /// Zero-branch simple-key emitter for the common case (ASCII keys, no
  /// `meta_skip_write`, no `ExtraFields`). Avoids per-field ternary branches
  /// in the pack fold so Sema AST CFG stays flat (`O(1)` blocks) and LLVM
  /// constant-folds `_key_ptr`/`_key_len` into inline copies.
  template <bool _kAlways, bool _kPrior, class F>
  RFL_ALWAYS_INLINE static void emit_simple_field(DirectJsonBuf& _buf,
                                                  const F& _f,
                                                  const char* const _key_ptr,
                                                  const std::size_t _key_len,
                                                  bool& _comma) {
    using CleanF = std::remove_cvref_t<F>;
    constexpr bool kIsSkipSer = direct::is_skip_serialization_v<CleanF>;
    if constexpr (!_kAlways) {
      if constexpr (kIsSkipSer) {
        return;
      } else if (parsing::is_empty(_f)) {
        return;
      }
    }
    _buf.ensure(_key_len);
    if constexpr (_kPrior) {
      std::memcpy(_buf.ptr, _key_ptr, _key_len);
      _buf.ptr += _key_len;
    } else {
      const std::size_t off = _comma ? 0U : 1U;
      std::memcpy(_buf.ptr, _key_ptr + off, _key_len - off);
      _buf.ptr += _key_len - off;
      _comma = true;
    }
    if constexpr (kIsSkipSer) {
      _buf.write_null();
    } else {
      write_val(_buf, _f);
    }
  }

  /// General type-keyed field emitter handling `meta_skip_write`,
  /// `rfl::ExtraFields`, and non-ASCII/escaped JSON keys.
  template <bool _kSkip, bool _kAlways, bool _kPrior, bool _kSimple, class F>
  RFL_ALWAYS_INLINE static void emit_typed_field(
      DirectJsonBuf& _buf, const F& _f, const char* const _key_ptr,
      const std::size_t _key_len, const std::string_view _raw_name,
      bool& _comma) {
    if constexpr (_kSkip) {
      return;
    } else {
      using CleanF = std::remove_cvref_t<F>;
      if constexpr (rfl::internal::is_extra_fields_v<CleanF>) {
        for (const auto& [ek, ev] : _f) {
          _buf.write_key(ek, _kPrior ? true : _comma);
          if constexpr (!_kPrior) _comma = true;
          write_val(_buf, ev);
        }
      } else if constexpr (_kSimple) {
        emit_simple_field<_kAlways, _kPrior>(_buf, _f, _key_ptr, _key_len,
                                             _comma);
      } else {
        constexpr bool kIsSkipSer = direct::is_skip_serialization_v<CleanF>;
        if constexpr (!_kAlways) {
          if constexpr (kIsSkipSer) {
            return;
          } else if (parsing::is_empty(_f)) {
            return;
          }
        }
        _buf.write_key(_raw_name, _kPrior ? true : _comma);
        if constexpr (!_kPrior) _comma = true;
        if constexpr (kIsSkipSer) {
          _buf.write_null();
        } else {
          write_val(_buf, _f);
        }
      }
    }
  }

  template <bool _has_prefix, class M, class Keys, std::size_t... _is,
            class... Fs>
  RFL_ALWAYS_INLINE static void emit_bound_fields_pack(
      DirectJsonBuf& _buf, bool& _comma, std::index_sequence<_is...>,
      const Fs&... _fs) {
    constexpr bool kHasExtra =
        (false || ... || rfl::internal::is_extra_fields_v<std::remove_cvref_t<Fs>>);
    if constexpr (Keys::kAllSimple && !Keys::kHasSkipWrite && !kHasExtra) {
      (emit_simple_field<
           M::kAlwaysEmitArr[_is],
           (_is == 0U && Keys::kFirstBakedOpen)
               ? true
               : M::template kHasPriorEmitted<_has_prefix>[_is]>(
           _buf, _fs, Keys::kBlob.data() + Keys::kMeta.off[_is],
           Keys::kMeta.len[_is], _comma),
       ...);
    } else {
      using Names = typename M::Names;
      (emit_typed_field<
           M::kMetaSkipWriteMask.template test_c<_is>(),
           M::kAlwaysEmitArr[_is],
           (_is == 0U && Keys::kFirstBakedOpen)
               ? true
               : M::template kHasPriorEmitted<_has_prefix>[_is],
           (Keys::kMeta.len[_is] > 0U)>(
           _buf, _fs, Keys::kBlob.data() + Keys::kMeta.off[_is],
           Keys::kMeta.len[_is],
           Keys::kMeta.len[_is] > 0U ? std::string_view{} : Names::names_[_is],
           _comma),
       ...);
    }
  }

  template <bool _has_prefix, class M, class Keys, class RefsT,
            std::size_t... _is>
  RFL_ALWAYS_INLINE static void emit_refs_fields_seq(
      DirectJsonBuf& _buf, const RefsT& _refs, bool& _comma,
      std::index_sequence<_is...>) {
    constexpr bool kHasExtra =
        direct::extra_fields_info<typename M::FlatList>::count_ > 0;
    if constexpr (Keys::kAllSimple && !Keys::kHasSkipWrite && !kHasExtra) {
      (emit_simple_field<
           M::kAlwaysEmitArr[_is],
           (_is == 0U && Keys::kFirstBakedOpen)
               ? true
               : M::template kHasPriorEmitted<_has_prefix>[_is]>(
           _buf, fast_get_field<_is>(_refs),
           Keys::kBlob.data() + Keys::kMeta.off[_is], Keys::kMeta.len[_is],
           _comma),
       ...);
    } else {
      using Names = typename M::Names;
      (emit_typed_field<
           M::kMetaSkipWriteMask.template test_c<_is>(),
           M::kAlwaysEmitArr[_is],
           (_is == 0U && Keys::kFirstBakedOpen)
               ? true
               : M::template kHasPriorEmitted<_has_prefix>[_is],
           (Keys::kMeta.len[_is] > 0U)>(
           _buf, fast_get_field<_is>(_refs),
           Keys::kBlob.data() + Keys::kMeta.off[_is], Keys::kMeta.len[_is],
           Keys::kMeta.len[_is] > 0U ? std::string_view{} : Names::names_[_is],
           _comma),
       ...);
    }
  }

  /// Unified struct field serializer. When `_has_prefix == false`, emits
  /// opening `{` (or baked `{"key0":`) and closing `}`; when `_has_prefix ==
  /// true` (TaggedUnion body after `{"disc":"Tag"`), every emitted field
  /// unconditionally leads with `,` and caller emits closing `}`.
  template <bool _has_prefix, class S>
  RFL_ALWAYS_INLINE static void write_struct_fields_impl(DirectJsonBuf& _buf,
                                                         const S& _s) {
    using CleanS = std::remove_cvref_t<S>;
    using M = FastLayoutMeta<CleanS, ProcessorsType>;
    using Keys = DirectStructWriteKeys<M, _has_prefix>;
    constexpr std::size_t kN = M::kN;
    if constexpr (Keys::kMeta.min_struct_bytes >
                  sizeof(DirectJsonBuf::stack_)) {
      _buf.reserve_hint(Keys::kMeta.min_struct_bytes +
                        (Keys::kMeta.min_struct_bytes >> 1));
    }
    bool comma = _has_prefix;
    if constexpr (!_has_prefix && !Keys::kFirstBakedOpen) {
      _buf.put('{');
    }
    if constexpr (rfl::internal::is_named_tuple_spec<CleanS>::value) {
      decltype(auto) refs = fast_tie_fields(_s);
      emit_refs_fields_seq<_has_prefix, M, Keys>(_buf, refs, comma,
                                                 std::make_index_sequence<kN>{});
    } else if constexpr (rfl::internal::has_direct_flatten_fields_v<CleanS>) {
      decltype(auto) refs = fast_tie_fields(_s);
      emit_refs_fields_seq<_has_prefix, M, Keys>(_buf, refs, comma,
                                                 std::make_index_sequence<kN>{});
    } else {
      rfl::internal::apply_to_fields(_s, [&](const auto&... _fs) {
        emit_bound_fields_pack<_has_prefix, M, Keys>(
            _buf, comma, std::make_index_sequence<kN>{}, _fs...);
      });
    }
    if constexpr (!_has_prefix) {
      _buf.put('}');
    }
  }

  template <class S>
  RFL_NOINLINE static void write_struct_outlined(DirectJsonBuf& _buf,
                                                 const void* const _s) {
    write_struct_fields_impl<false>(_buf, *static_cast<const S*>(_s));
  }

  template <rfl::internal::StringLiteral _disc, class Alt>
  static void write_tagged_union_alt(DirectJsonBuf& _buf, const Alt& _v) {
    using CleanAlt = std::remove_cvref_t<Alt>;
    constexpr bool kIsDirect =
        direct::is_direct_write_struct_base_v<CleanAlt, ProcessorsType>;
    constexpr bool kOwnsDisc =
        direct::tagged_union_owns_disc_v<CleanAlt, _disc, kIsDirect>;
    if constexpr (kOwnsDisc) {
      write_val(_buf, _v);
    } else if constexpr (!rfl::internal::has_reflection_type_v<CleanAlt> &&
                         !rfl::internal::has_write_reflector<CleanAlt> &&
                         (kIsDirect ||
                          (direct::is_zero_field_aggregate_v<CleanAlt> &&
                           !direct::is_builtin_before_reflector_v<CleanAlt>))) {
      constexpr bool kIsEmptyAlt = !kIsDirect;
      constexpr std::string_view kDisc = _disc.string_view();
      static constexpr auto kTagHolder = []() consteval {
        if constexpr (rfl::internal::has_tag_v<CleanAlt>) {
          return CleanAlt::Tag::template name_of<0>();
        } else {
          return rfl::internal::remove_namespaces<
              rfl::internal::get_type_name<CleanAlt>()>();
        }
      }();
      constexpr std::string_view kTagName = []() consteval {
        if constexpr (rfl::internal::has_tag_v<CleanAlt>) {
          return decltype(kTagHolder)::name_view();
        } else {
          return kTagHolder.string_view();
        }
      }();
      if constexpr (is_simple_json_key(kDisc) && is_simple_json_key(kTagName)) {
        constexpr auto kPrefix =
            make_tagged_union_prefix<kDisc.size(), kTagName.size()>(kDisc,
                                                                    kTagName);
        if constexpr (kIsEmptyAlt) {
          _buf.ensure(kPrefix.size + 1U);
          std::memcpy(_buf.ptr, kPrefix.data, kPrefix.size);
          _buf.ptr[kPrefix.size] = '}';
          _buf.ptr += kPrefix.size + 1U;
        } else {
          _buf.ensure(kPrefix.size);
          std::memcpy(_buf.ptr, kPrefix.data, kPrefix.size);
          _buf.ptr += kPrefix.size;
          write_struct_fields_impl<true>(_buf, _v);
          _buf.put('}');
        }
      } else {
        _buf.put('{');
        _buf.write_key(kDisc, false);
        _buf.write_string(kTagName.data(), kTagName.size());
        if constexpr (!kIsEmptyAlt) {
          write_struct_fields_impl<true>(_buf, _v);
        }
        _buf.put('}');
      }
    } else {
      using ParentType = parsing::Parent<Writer>;
      auto w = Writer();
      const auto root = typename ParentType::Root{};
      const auto tag = rfl::internal::make_tag<_disc, CleanAlt>(_v);
      using TagType = std::remove_cvref_t<decltype(tag)>;
      if constexpr (rfl::internal::has_fields<CleanAlt>()) {
        using WrapperType =
            parsing::TaggedUnionWrapperWithFields<CleanAlt, TagType, _disc>;
        const WrapperType wrapped{.tag = tag, .fields = &_v};
        parsing::Parser<Reader, Writer, WrapperType, ProcessorsType>::write(
            w, wrapped, root);
      } else {
        using WrapperType =
            parsing::TaggedUnionWrapperNoFields<CleanAlt, TagType, _disc>;
        const WrapperType wrapped{.tag = tag, .fields = &_v};
        parsing::Parser<Reader, Writer, WrapperType, ProcessorsType>::write(
            w, wrapped, root);
      }
      const std::string s = write_doc_to_string(
          w.doc(), _buf.allow_inf_and_nan ? allow_inf_and_nan : 0U);
      _buf.append(s.data(), s.size());
    }
  }

  RFL_ALWAYS_INLINE static void reserve_remaining_adaptive(
      DirectJsonBuf& _buf, const std::size_t _sample_bytes,
      const std::size_t _sampled, const std::size_t _remaining) {
    if (_remaining == 0U || _buf.has_direct_output()) return;
    constexpr std::size_t kMaxReserve = std::size_t{32U} << 20;
    const std::size_t avg = _sample_bytes / _sampled;
    const std::size_t headroom = (avg >> 3) + 16U;
    const std::size_t per_elem =
        (avg > kMaxReserve - headroom)
            ? kMaxReserve
            : ((avg + headroom) > 32U ? (avg + headroom) : 32U);
    const std::size_t need =
        (_remaining < (kMaxReserve / per_elem)) ? (_remaining * per_elem)
                                                : kMaxReserve;
    _buf.reserve_hint(need);
  }

  template <class T>
  static void write_val(DirectJsonBuf& _buf, const T& _v) {
    using U = std::remove_cvref_t<T>;
    if constexpr (is_json_raw_v<U>) {
      const auto& s = _v.str();
      if (s.empty()) {
        _buf.write_null();
      } else {
        _buf.append(s.data(), s.size());
      }
    } else if constexpr (direct::has_effective_write_reflector_v<U>) {
      if constexpr (requires { typename Reflector<U>::ReflType; }) {
        using ReflT = std::remove_cvref_t<typename Reflector<U>::ReflType>;
        const ReflT& reflected = Reflector<U>::from(_v);
        write_val(_buf, reflected);
      } else {
        write_val(_buf, Reflector<U>::from(_v));
      }
    } else if constexpr (std::is_same_v<U, bool>) {
      _buf.write_bool(_v);
    } else if constexpr (std::is_floating_point_v<U>) {
      _buf.write_double(static_cast<double>(_v));
    } else if constexpr (std::is_unsigned_v<U>) {
      _buf.write_u64(static_cast<std::uint64_t>(_v));
    } else if constexpr (std::is_integral_v<U>) {
      _buf.write_i64(static_cast<std::int64_t>(_v));
    } else if constexpr (direct_max_serialized_bytes<U, ProcessorsType>() > 0) {
      DirectJsonFastWriters<ProcessorsType>::write_bounded_val(_buf, _v);
    } else if constexpr (std::is_same_v<U, std::string>) {
      _buf.write_string(_v.data(), _v.size());
    } else if constexpr (std::is_same_v<U, Bytestring>) {
      const auto enc = rfl::internal::encode_base64(_v);
      _buf.write_string(enc.data(), enc.size());
    } else if constexpr (std::is_same_v<U, Generic>) {
      write_generic_into_buf(_buf, _v);
    } else if constexpr (direct::is_optional_v<U> ||
                         direct::is_omittable_v<U>) {
      if (!_v.has_value())
        _buf.write_null();
      else
        write_val(_buf, *_v);
    } else if constexpr (direct::is_unique_ptr_v<U> ||
                         direct::is_shared_ptr_v<U>) {
      if (!_v)
        _buf.write_null();
      else
        write_val(_buf, *_v);
    } else if constexpr (direct::is_box_v<U> || direct::is_ref_v<U>) {
      write_val(_buf, *_v);
    } else if constexpr (direct::is_wrapper_v<U> || direct::is_present_v<U> ||
                         rfl::internal::is_validator_v<U>) {
      write_val(_buf, _v.value());
    } else if constexpr (direct::is_skip_v<U>) {
      if constexpr (U::skip_serialization_)
        _buf.write_null();
      else
        write_val(_buf, _v.value());
    } else if constexpr (rfl::internal::is_literal_v<U> &&
                         !rfl::internal::has_write_reflector<U>) {
      if constexpr (direct::DirectLiteralStrings<U>::count_ == 0) {
        _buf.write_string("", 0);
      } else {
        const auto idx = static_cast<std::size_t>(_v.value());
        const auto sv = idx < direct::DirectLiteralStrings<U>::count_
                            ? direct::DirectLiteralStrings<U>::names_[idx]
                            : std::string_view{};
        _buf.write_string(sv.data(), sv.size());
      }
    } else if constexpr (direct::is_filepath_v<U>) {
      const auto u8 = _v.u8string();
      _buf.write_string(reinterpret_cast<const char*>(u8.data()), u8.size());
    } else if constexpr (rfl::internal::enums::is_non_byte_enum<U>) {
      if constexpr (rfl::internal::underlying_enums_v<ProcessorsType>) {
        using Raw = std::underlying_type_t<U>;
        if constexpr (std::is_same_v<Raw, bool>) {
          _buf.write_bool(static_cast<bool>(_v));
        } else if constexpr (std::is_unsigned_v<Raw>) {
          _buf.write_u64(static_cast<std::uint64_t>(_v));
        } else {
          _buf.write_i64(static_cast<std::int64_t>(_v));
        }
      } else if constexpr (!rfl::internal::enums::is_flag_enum<U> &&
                           !rfl::internal::has_custom_enum_names_v<
                               U, ProcessorsType>) {
        if (const auto sv = direct::lookup_enum_single_wire_name<U>(_v);
            sv.has_value()) [[likely]] {
          _buf.write_string(sv->data(), sv->size());
        } else {
          using Raw = std::underlying_type_t<U>;
          char tmp[32];
          tmp[0] = '"';
          char* next =
              std::is_unsigned_v<Raw>
                  ? write_u64_fast(tmp + 1, static_cast<std::uint64_t>(_v))
                  : write_i64_fast(tmp + 1, static_cast<std::int64_t>(_v));
          *next++ = '"';
          _buf.append(tmp, static_cast<std::size_t>(next - tmp));
        }
      } else {
        const auto s = rfl::internal::enum_to_string_with_transform<
            U, rfl::internal::enum_name_transform_v<ProcessorsType>>(_v);
        _buf.write_string(s.data(), s.size());
      }
    } else if constexpr (direct::direct_std_vector_any<U>::value) {
      using E = typename direct::direct_std_vector_any<U>::elem_type;
      const std::size_t n = _v.size();
      if (n == 0) {
        _buf.ensure(2);
        _buf.ptr[0] = '[';
        _buf.ptr[1] = ']';
        _buf.ptr += 2;
        return;
      }
      if constexpr (constexpr std::size_t kElemMax =
                        direct_max_serialized_bytes<E, ProcessorsType>();
                    kElemMax > 0 && !std::is_same_v<E, bool>) {
        DirectJsonFastWriters<ProcessorsType>::write_bounded_vector(
            _buf, _v.data(), n);
      } else if constexpr (direct_struct_flat_str_fixed_v<E, ProcessorsType>() >
                           0) {
        DirectJsonFastWriters<ProcessorsType>::write_flat_str_vector(
            _buf, _v.data(), n);
      } else if constexpr (std::is_same_v<E, std::string> &&
                           !rfl::internal::has_write_reflector<std::string>) {
        write_string_vector(_buf, _v.data(), n);
      } else if constexpr (std::is_same_v<E, bool>) {
        constexpr std::size_t kMaxReserve = std::size_t{4U} << 20;
        if (n > 32) {
          _buf.reserve_hint(n < (kMaxReserve / 6U) ? n * 6U + 2U : kMaxReserve);
        }
        constexpr std::size_t kChunk = 256U;
        _buf.put('[');
        std::size_t i = 0;
        while (i < n) {
          std::size_t cnt = (n - i < kChunk) ? (n - i) : kChunk;
          const std::size_t need = cnt * 6U + 1U;
          if (_buf.has_direct_output()) [[unlikely]] {
            const std::size_t avail =
                static_cast<std::size_t>(_buf.end - _buf.ptr);
            if (avail < need) {
              const std::size_t fit = avail > 1U ? ((avail - 1U) / 6U) : 0U;
              if (fit == 0U) {
                if (i > 0) _buf.put(',');
                _buf.write_bool(static_cast<bool>(_v[i]));
                ++i;
                continue;
              }
              cnt = fit;
            }
          } else {
            _buf.ensure(need);
          }
          char* p = _buf.ptr;
          for (std::size_t j = 0; j < cnt; ++j, ++i) {
            if (i > 0) *p++ = ',';
            if (static_cast<bool>(_v[i])) {
              std::memcpy(p, "true", 4);
              p += 4;
            } else {
              std::memcpy(p, "false", 5);
              p += 5;
            }
          }
          _buf.ptr = p;
        }
        _buf.put(']');
      } else {
        _buf.put('[');
        const E* const data = _v.data();
        if (n > 16U && !_buf.has_direct_output()) {
          const std::size_t max_sample = (n >= 64U) ? 4U : 1U;
          const std::size_t start = _buf.size();
          std::size_t sampled = 0U;
          while (sampled < max_sample) {
            if (sampled > 0U) _buf.put(',');
            write_val(_buf, data[sampled]);
            ++sampled;
            if (_buf.on_heap || _buf.size() - start >= 1024U) break;
          }
          reserve_remaining_adaptive(_buf, _buf.size() - start, sampled,
                                     n - sampled);
          for (std::size_t i = sampled; i < n; ++i) {
            _buf.put(',');
            write_val(_buf, data[i]);
          }
        } else {
          write_val(_buf, data[0]);
          for (std::size_t i = 1; i < n; ++i) {
            _buf.put(',');
            write_val(_buf, data[i]);
          }
        }
        _buf.put(']');
      }
    } else if constexpr (direct::is_direct_seq_container_v<U> ||
                         direct::is_direct_set_container_v<U> ||
                         direct::is_array_v<U>) {
      _buf.put('[');
      bool comma = false;
      for (const auto& elem : _v) {
        if (comma) _buf.put(',');
        comma = true;
        write_val(_buf, elem);
      }
      _buf.put(']');
    } else if constexpr (direct::is_rfl_array_v<U>) {
      write_val(_buf, _v.arr_);
    } else if constexpr (direct::is_pair_v<U> || direct::is_tuple_v<U> ||
                         direct::is_rfl_tuple_v<U>) {
      constexpr std::size_t kSz = direct::tuple_size_any_v<U>;
      _buf.put('[');
      [&]<std::size_t... _is>(std::index_sequence<_is...>) {
        auto emit_one = [&]<std::size_t _i>() {
          if constexpr (_i > 0) _buf.put(',');
          if constexpr (direct::is_rfl_tuple_v<U>) {
            write_val(_buf, rfl::get<_i>(_v));
          } else {
            write_val(_buf, std::get<_i>(_v));
          }
        };
        (emit_one.template operator()<_is>(), ...);
      }(std::make_index_sequence<kSz>{});
      _buf.put(']');
    } else if constexpr (direct::is_direct_str_map_v<U>) {
      _buf.put('{');
      const std::size_t sz = _v.size();
      if (sz > 16U && !_buf.has_direct_output()) {
        const std::size_t max_sample = (sz >= 64U) ? 4U : 1U;
        const std::size_t start = _buf.size();
        auto it = _v.begin();
        std::size_t sampled = 0U;
        while (sampled < max_sample) {
          _buf.write_key(it->first, sampled > 0U);
          write_val(_buf, it->second);
          ++it;
          ++sampled;
          if (_buf.on_heap || _buf.size() - start >= 1024U) break;
        }
        reserve_remaining_adaptive(_buf, _buf.size() - start, sampled,
                                   sz - sampled);
        for (auto end_it = _v.end(); it != end_it; ++it) {
          _buf.write_key(it->first, true);
          write_val(_buf, it->second);
        }
      } else {
        bool comma = false;
        for (const auto& [k, elem] : _v) {
          _buf.write_key(k, comma);
          comma = true;
          write_val(_buf, elem);
        }
      }
      _buf.put('}');
    } else if constexpr (direct::is_tagged_union_v<U>) {
      write_tagged_union_dispatch(_buf, _v);
    } else if constexpr (direct::is_variant_v<U> ||
                         direct::is_rfl_variant_v<U>) {
      write_variant_impl(_buf, _v);
    } else if constexpr (rfl::internal::has_reflection_type_v<U>) {
      using ReflT = std::remove_cvref_t<typename U::ReflectionType>;
      if constexpr (rfl::internal::has_reflection_method_v<U>) {
        const ReflT& reflected = _v.reflection();
        write_val(_buf, reflected);
      } else {
        const auto& [r] = _v;
        const ReflT& reflected = r;
        write_val(_buf, reflected);
      }
    } else if constexpr (direct::is_direct_write_struct_base_v<
                             U, ProcessorsType> ||
                         is_direct_nonempty_named_tuple_v<U, ProcessorsType>) {
      if constexpr (direct_struct_flat_str_fixed_v<U, ProcessorsType>() > 0) {
        DirectJsonFastWriters<ProcessorsType>::template write_struct_flat_str<
            U>(_buf, &_v);
      } else if constexpr (FastLayoutMeta<U, ProcessorsType>::kN <= 3) {
        write_struct_fields_impl<false>(_buf, _v);
      } else {
        write_struct_outlined<U>(_buf, &_v);
      }
    } else if constexpr (direct::is_direct_empty_struct_v<U> ||
                         is_direct_empty_named_tuple_v<U, ProcessorsType>) {
      _buf.ensure(2);
      _buf.ptr[0] = '{';
      _buf.ptr[1] = '}';
      _buf.ptr += 2;
    } else {
      write_fallback(_buf, _v);
    }
  }

  template <rfl::internal::StringLiteral _disc, class... Alts>
  static void write_tagged_union_dispatch(
      DirectJsonBuf& _buf, const rfl::TaggedUnion<_disc, Alts...>& _tu) {
    rfl::visit(
        [&](const auto& _alt) { write_tagged_union_alt<_disc>(_buf, _alt); },
        _tu.variant());
  }

  template <class Var>
  static void write_variant_impl(DirectJsonBuf& _buf, const Var& _v) {
    if constexpr (direct::all_fields_pack_v<Var>) {
      write_fallback(_buf, _v);
    } else if constexpr (direct::is_rfl_variant_v<Var>) {
      rfl::visit([&](const auto& _alt) { write_val(_buf, _alt); }, _v);
    } else {
      std::visit([&](const auto& _alt) { write_val(_buf, _alt); }, _v);
    }
  }

  template <class T>
  static std::string write_str(const T& _obj) {
    using U = std::remove_cvref_t<T>;
    if constexpr (!is_json_raw_v<U> &&
                  !direct::has_effective_write_reflector_v<U> &&
                  !rfl::internal::has_reflection_type_v<U> &&
                  direct_max_serialized_bytes<U, ProcessorsType>() > 0U &&
                  direct_max_serialized_bytes<U, ProcessorsType>() <= 512U) {
      constexpr std::size_t kMax =
          direct_max_serialized_bytes<U, ProcessorsType>();
      char tmp[kMax];
      char* const end =
          DirectJsonFastWriters<ProcessorsType>::write_bounded_raw(tmp, _obj,
                                                                   false);
      return std::string(tmp, static_cast<std::size_t>(end - tmp));
    } else if constexpr ((direct::is_direct_write_struct_base_v<
                              U, ProcessorsType> ||
                          is_direct_nonempty_named_tuple_v<U,
                                                           ProcessorsType>) &&
                         !rfl::internal::has_reflection_type_v<U> &&
                         !direct::has_effective_write_reflector_v<U>) {
      if constexpr (direct_struct_flat_str_fixed_v<U, ProcessorsType>() > 0U) {
        return write_direct_to_string_driver(
            &DirectJsonFastWriters<ProcessorsType>::
                template write_struct_flat_str<U>,
            &_obj);
      } else {
        return write_direct_to_string_driver(&write_struct_outlined<U>, &_obj);
      }
    } else {
      DirectJsonBuf buf;
      write_val(buf, _obj);
      return buf.to_string();
    }
  }

  template <class T>
  static std::string write_str_flags(const T& _obj, const WriteFlag _flag) {
    DirectJsonBuf buf;
    buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
    write_val(buf, _obj);
    return buf.finish_flags_str(_flag);
  }

  template <class T>
  static void write_into(const T& _obj, std::string& _out) {
    DirectJsonBuf buf;
    const bool direct = _out.capacity() >= sizeof(buf.stack_) &&
                        !direct::direct_output_may_alias(_obj, _out);
#if defined(__cpp_lib_string_resize_and_overwrite) && \
    __cpp_lib_string_resize_and_overwrite >= 202110L
    if (direct && _out.size() < _out.capacity()) {
      const std::size_t out_cap = _out.capacity();
      _out.clear();
      bool in_place = false;
#if RFL_HAS_EXCEPTIONS
      std::exception_ptr ex;
#endif
      _out.resize_and_overwrite(
          out_cap,
          [&](char* const _dst, const std::size_t _cap) noexcept -> std::size_t {
#if RFL_HAS_EXCEPTIONS
            try {
#endif
              buf.bind_raw_output(_dst, _cap);
              write_val(buf, _obj);
              if (buf.raw_out_) [[likely]] {
                buf.raw_out_ = false;
                in_place = true;
                return buf.size();
              }
              return 0U;
#if RFL_HAS_EXCEPTIONS
            } catch (...) {
              buf.raw_out_ = false;
              ex = std::current_exception();
              return 0U;
            }
#endif
          });
#if RFL_HAS_EXCEPTIONS
      if (ex) [[unlikely]] {
        std::rethrow_exception(ex);
      }
#endif
      if (!in_place) [[unlikely]] {
        buf.to_string_into(_out);
      }
      return;
    }
#endif
    if (direct) {
      buf.bind_output(_out);
    }
    write_val(buf, _obj);
    if (direct) {
      buf.finish_into();
    } else {
      buf.to_string_into(_out);
    }
  }

  template <class T>
  static void write_into_flags(const T& _obj, std::string& _out,
                               const WriteFlag _flag) {
    DirectJsonBuf buf;
    buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
    write_val(buf, _obj);
    buf.finish_flags_into(_flag, _out);
  }

  template <class T>
  static void write_stream(const T& _obj, std::ostream& _stream) {
    DirectJsonBuf buf;
    write_val(buf, _obj);
    buf.write_to_ostream(_stream);
  }

  template <class T>
  static void write_stream_flags(const T& _obj, std::ostream& _stream,
                                 const WriteFlag _flag) {
    DirectJsonBuf buf;
    buf.allow_inf_and_nan = (_flag & allow_inf_and_nan) != 0U;
    write_val(buf, _obj);
    buf.finish_flags_stream(_stream, _flag);
  }
};

}  // namespace rfl::json::internal

#endif
