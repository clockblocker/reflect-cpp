#ifndef RFL_JSON_PARSER_HPP_
#define RFL_JSON_PARSER_HPP_

#include <concepts>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Bytestring.hpp"
#include "../Vectorstring.hpp"
#include "../internal/has_reflection_type_v.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_extra_fields.hpp"
#include "../internal/is_named_tuple.hpp"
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
              // Check custom Parser override BEFORE Rules::skip_write (D3
              // precedence matching emit_record.hpp:97, SIMP-395).
              using FP = Parser<R, W, Raw, ProcessorsType>;
              constexpr bool kDefF = []() consteval {
                if constexpr (requires { typename FP::DefaultDispatch; }) {
                  return std::is_same_v<typename FP::DefaultDispatch, FP>;
                }
                return false;
              }();
              if constexpr (!kDefF) {
                return false;
              }
              using Rules = wire::Rules<Raw, ProcessorsType, kAllReq, kIgnEmp>;
              if constexpr (Rules::skip_write) {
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
                [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                  (([&]() {
                     if (!ok) return;
                     using F = rfl::tuple_element_t<Is, FieldsTuple>;
                     using Raw = std::remove_cvref_t<
                         std::remove_pointer_t<typename F::Type>>;
                     using Rules =
                         wire::Rules<Raw, ProcessorsType, kAllReq, kIgnEmp>;
                     if constexpr (!Rules::skip_write) {
                       const Raw* const fptr = rfl::get<Is>(pnt.values());
                       if (fptr == nullptr) [[unlikely]] {
                         ok = false;
                         return;
                       }
                       const Raw& val = *fptr;
                       if constexpr (std::is_integral_v<Raw>) {
                         if (obj_empty) {
                           p = W::template write_compact_key_ptr<F::name_,
                                                                 false>(p);
                           obj_empty = false;
                         } else {
                           p = W::template write_compact_key_ptr<F::name_,
                                                                 true>(p);
                         }
                         p = W::write_compact_int_ptr(p, val);
                       } else {
                         if (val.empty()) [[likely]] {
                           if constexpr (!Rules::omit_empty) {
                             if (obj_empty) {
                               p = W::template write_compact_key_ptr<F::name_,
                                                                     false>(p);
                               obj_empty = false;
                             } else {
                               p = W::template write_compact_key_ptr<F::name_,
                                                                     true>(p);
                             }
                             std::memcpy(p, "[]", 2U);
                             p += 2U;
                           }
                         } else {
                           ok = false;
                         }
                       }
                     }
                   }()),
                   ...);
                }(std::make_index_sequence<kNF>{});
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

}  // namespace rfl::parsing::detail

namespace rfl::json {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

}  // namespace rfl::json

#endif
