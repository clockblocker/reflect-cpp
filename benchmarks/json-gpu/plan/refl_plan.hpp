#pragma once
// Real C++20 compile-time reflection bridge (`rfl::named_tuple_t<T>`) ->
// trivially copyable `DeviceSchema` (shared by BOTH CPU and RTX 3070 GPU) and
// generic host materialization via V3's own converters and `rfl::from_named_tuple`.

#include "schema_wire.hpp"
#include "rfl/from_named_tuple.hpp"
#include "rfl/internal/has_reflector.hpp"
#include "rfl/json.hpp"
#include "rfl/json/internal/numconv.hpp"
#include "rfl/named_tuple_t.hpp"
#include "rfl/parsing/PullReader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace moon::refl {

using namespace moon::wire;

template <class T>
struct FieldKindTrait {
  static constexpr bool supported = false;
  static constexpr FieldKind kind = kU64;
  static constexpr u8 arity = 1;
};

template <>
struct FieldKindTrait<std::uint64_t> {
  static constexpr bool supported = true;
  static constexpr FieldKind kind = kU64;
  static constexpr u8 arity = 1;
};
template <>
struct FieldKindTrait<std::uint32_t> {
  static constexpr bool supported = true;
  static constexpr FieldKind kind = kU32;
  static constexpr u8 arity = 1;
};
template <>
struct FieldKindTrait<double> {
  static constexpr bool supported = true;
  static constexpr FieldKind kind = kF64;
  static constexpr u8 arity = 1;
};
template <>
struct FieldKindTrait<bool> {
  static constexpr bool supported = true;
  static constexpr FieldKind kind = kBool;
  static constexpr u8 arity = 1;
};
template <>
struct FieldKindTrait<std::string> {
  static constexpr bool supported = true;
  static constexpr FieldKind kind = kString;
  static constexpr u8 arity = 1;
};
template <std::size_t K>
  requires(K >= 1U && K <= 8U)
struct FieldKindTrait<std::array<double, K>> {
  static constexpr bool supported = true;
  static constexpr FieldKind kind = kF64Array;
  static constexpr u8 arity = static_cast<u8>(K);
};
template <>
struct FieldKindTrait<std::vector<std::uint32_t>> {
  static constexpr bool supported = true;
  static constexpr FieldKind kind = kU32Vec;
  static constexpr u8 arity = 1;
};

template <class T>
struct UnwrapRename {
  using type = T;
};
template <rfl::internal::StringLiteral Name, class Inner>
struct UnwrapRename<rfl::Rename<Name, Inner>> {
  using type = Inner;
};
template <class T>
using unwrap_rename_t = typename UnwrapRename<std::remove_cvref_t<T>>::type;

template <class FieldT>
consteval bool is_field_default_eligible() {
  using Orig = std::remove_cvref_t<typename FieldT::Type>;
  using Inner = unwrap_rename_t<Orig>;
  using R = rfl::json::Reader;
  using W = rfl::json::Writer;
  using P = rfl::Processors<>;
  if constexpr (!FieldKindTrait<Inner>::supported) {
    return false;
  } else {
    constexpr bool default_ok =
        rfl::parsing::is_default_parser_v<R, W, Orig, P> &&
        rfl::parsing::is_default_parser_v<R, W, Inner, P> &&
        !rfl::internal::has_read_reflector<Orig> &&
        !rfl::internal::has_read_reflector<Inner>;
    if constexpr (!default_ok) {
      return false;
    } else if constexpr (FieldKindTrait<Inner>::kind == kF64Array) {
      return rfl::parsing::is_default_parser_v<R, W, double, P> &&
             !rfl::internal::has_read_reflector<double>;
    } else if constexpr (FieldKindTrait<Inner>::kind == kU32Vec) {
      return rfl::parsing::is_default_parser_v<R, W, std::uint32_t, P> &&
             !rfl::internal::has_read_reflector<std::uint32_t>;
    } else {
      return true;
    }
  }
}

template <class NT>
struct PlanFromNamedTuple {
  static constexpr bool eligible = false;
  static constexpr DeviceSchema schema{};
};

template <class... Fields>
struct PlanFromNamedTuple<rfl::NamedTuple<Fields...>> {
  static consteval bool check_keys_and_limits() {
    if (sizeof...(Fields) == 0U || sizeof...(Fields) > 16U) return false;
    std::size_t pool_used = 0;
    std::size_t u32vecs = 0;
    bool ok = true;
    auto inspect = [&]<class F>() {
      if constexpr (!is_field_default_eligible<F>()) {
        ok = false;
      } else {
        const std::string_view nm = F::name();
        if (nm.empty() || pool_used + nm.size() > 192U) ok = false;
        for (char c : nm) {
          const unsigned char uc = static_cast<unsigned char>(c);
          if (uc < 0x20U || uc >= 0x80U || c == '"' || c == '\\') ok = false;
        }
        pool_used += nm.size();
        using Inner = unwrap_rename_t<typename F::Type>;
        if constexpr (FieldKindTrait<Inner>::kind == kU32Vec) ++u32vecs;
      }
    };
    (inspect.template operator()<Fields>(), ...);
    return ok && u32vecs <= 1U;
  }

  static constexpr bool eligible = check_keys_and_limits();

  static consteval DeviceSchema build() {
    DeviceSchema s{};
    if constexpr (!eligible) return s;
    u32 fi = 0, pool_pos = 0;
    auto add = [&]<class F>() {
      using Inner = unwrap_rename_t<typename F::Type>;
      using Tr = FieldKindTrait<Inner>;
      const std::string_view nm = F::name();
      FieldDesc fd{};
      fd.kind = static_cast<u8>(Tr::kind);
      fd.arity = Tr::arity;
      fd.key_off = static_cast<u16>(pool_pos);
      fd.key_len = static_cast<u16>(nm.size());
      for (std::size_t i = 0; i < nm.size(); ++i) {
        s.key_pool[pool_pos + i] = nm[i];
      }
      pool_pos += static_cast<u32>(nm.size());
      switch (Tr::kind) {
        case kU64:
        case kU32:
          fd.out_slot = static_cast<u16>(s.num_u64);
          s.num_u64 += 1U;
          break;
        case kF64:
        case kF64Array:
          fd.out_slot = static_cast<u16>(s.num_f64);
          s.num_f64 += Tr::arity;
          break;
        case kString:
          fd.out_slot = static_cast<u16>(s.num_str);
          s.num_str += 1U;
          break;
        case kBool:
          fd.out_slot = static_cast<u16>(s.num_bool);
          s.num_bool += 1U;
          break;
        case kU32Vec:
          fd.out_slot = 0U;
          s.has_u32vec = 1U;
          s.vec_field_idx = fi;
          break;
      }
      s.fields[fi++] = fd;
    };
    (add.template operator()<Fields>(), ...);
    s.num_fields = fi;
    return s;
  }

  static constexpr DeviceSchema schema = build();
};

// Public compile-time reflection plan for any C++ struct T.
template <class T>
struct ReflectPlan {
  using CleanT = std::remove_cvref_t<T>;
  using R = rfl::json::Reader;
  using W = rfl::json::Writer;
  using P = rfl::Processors<>;
  static constexpr bool top_ok =
      std::is_class_v<CleanT> && !rfl::internal::has_read_reflector<CleanT> &&
      !rfl::internal::metadata_owner_needs_meta_flags_v<CleanT> &&
      rfl::parsing::is_default_parser_v<R, W, CleanT, P>;

  template <class U, bool Ok>
  struct InnerHelper {
    static constexpr bool eligible = false;
    static constexpr DeviceSchema schema{};
  };
  template <class U>
  struct InnerHelper<U, true> {
    using NT = rfl::named_tuple_t<U>;
    static constexpr bool eligible = PlanFromNamedTuple<NT>::eligible;
    static constexpr DeviceSchema schema = PlanFromNamedTuple<NT>::schema;
  };

  static constexpr bool eligible = InnerHelper<CleanT, top_ok>::eligible;
  static constexpr DeviceSchema schema = InnerHelper<CleanT, top_ok>::schema;
};

// --- Host conversion helpers using V3's exact single-source-of-truth rules ---

inline bool unpack_dec_pod(const DecPod& dp, double& out) noexcept {
  if (!dp.is_fp) {
    return rfl::parsing::pull_detail::convert_integer_to_float(
        rfl::parsing::Integer{dp.sig, dp.neg != 0U && dp.sig != 0ULL}, out);
  }
  return rfl::json::internal::numconv::convert_decimal_fp(
      dp.sig, dp.exp10, dp.neg != 0U, out);
}

// Fast unescaper for pre-validated JSON strings (only called when StrSpan::flags & 1).
inline std::string materialize_string(const char* base, const StrSpan& sp) {
  const char* p = base + sp.off;
  if ((sp.flags & 1U) == 0U) {
    return std::string(p, sp.len);
  }
  std::string out;
  out.reserve(sp.len);
  const char* const end = p + sp.len;
  while (p < end) {
    const char* bs = static_cast<const char*>(
        std::memchr(p, '\\', static_cast<std::size_t>(end - p)));
    if (!bs) {
      out.append(p, static_cast<std::size_t>(end - p));
      break;
    }
    if (bs > p) out.append(p, static_cast<std::size_t>(bs - p));
    p = bs + 1;
    const char e = *p++;
    switch (e) {
      case '"': out.push_back('"'); break;
      case '\\': out.push_back('\\'); break;
      case '/': out.push_back('/'); break;
      case 'b': out.push_back('\b'); break;
      case 'f': out.push_back('\f'); break;
      case 'n': out.push_back('\n'); break;
      case 'r': out.push_back('\r'); break;
      case 't': out.push_back('\t'); break;
      case 'u': {
        u32 cp = 0;
        hex4_wire(p, static_cast<u32>(end - p), 0U, cp);
        p += 4;
        if (cp >= 0xD800U && cp <= 0xDBFFU) {
          u32 lo = 0;
          hex4_wire(p + 2, static_cast<u32>(end - (p + 2)), 0U, lo);
          p += 6;
          cp = 0x10000U + (((cp - 0xD800U) << 10) | (lo - 0xDC00U));
        }
        if (cp < 0x80U) {
          out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800U) {
          out.push_back(static_cast<char>(0xC0U | (cp >> 6)));
          out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else if (cp < 0x10000U) {
          out.push_back(static_cast<char>(0xE0U | (cp >> 12)));
          out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
          out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else {
          out.push_back(static_cast<char>(0xF0U | (cp >> 18)));
          out.push_back(static_cast<char>(0x80U | ((cp >> 12) & 0x3FU)));
          out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
          out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        }
        break;
      }
      default: break;
    }
  }
  return out;
}

// Generic reflection-driven host row builder: constructs ANY eligible struct T
// from extracted SoA columns using `rfl::from_named_tuple<T>`.
template <class FieldT, bool F64DevMode>
inline bool extract_one_field(const FieldDesc& fd, const char* raw_base,
                              const u64* u64_row, const DecPod* f64_pods,
                              const double* f64_vals, const StrSpan* str_row,
                              const u8* bool_row, const u32* vec_slice,
                              u32 vec_len, typename FieldT::Type& dst) {
  using Inner = unwrap_rename_t<typename FieldT::Type>;
  using Tr = FieldKindTrait<Inner>;
  Inner val{};
  if constexpr (Tr::kind == kU64) {
    val = u64_row[fd.out_slot];
  } else if constexpr (Tr::kind == kU32) {
    val = static_cast<std::uint32_t>(u64_row[fd.out_slot]);
  } else if constexpr (Tr::kind == kF64) {
    if constexpr (F64DevMode) {
      val = f64_vals[fd.out_slot];
    } else {
      if (!unpack_dec_pod(f64_pods[fd.out_slot], val)) return false;
    }
  } else if constexpr (Tr::kind == kBool) {
    val = bool_row[fd.out_slot] != 0U;
  } else if constexpr (Tr::kind == kString) {
    val = materialize_string(raw_base, str_row[fd.out_slot]);
  } else if constexpr (Tr::kind == kF64Array) {
    for (u32 k = 0; k < Tr::arity; ++k) {
      if constexpr (F64DevMode) {
        val[k] = f64_vals[fd.out_slot + k];
      } else {
        if (!unpack_dec_pod(f64_pods[fd.out_slot + k], val[k])) return false;
      }
    }
  } else if constexpr (Tr::kind == kU32Vec) {
    val.assign(vec_slice, vec_slice + vec_len);
  } else {
    return false;
  }
  dst = std::move(val);
  return true;
}

template <class T, bool F64DevMode, class... Fields, std::size_t... Is>
inline bool materialize_row_impl(rfl::NamedTuple<Fields...>*,
                                 std::index_sequence<Is...>,
                                 const DeviceSchema& sch, const char* raw_base,
                                 const u64* u64_row, const DecPod* f64_pods,
                                 const double* f64_vals, const StrSpan* str_row,
                                 const u8* bool_row, const u32* vec_slice,
                                 u32 vec_len, T& out) {
  bool ok = true;
  auto make_field = [&]<std::size_t I, class F>() -> F {
    typename F::Type val{};
    if (ok) {
      ok = extract_one_field<F, F64DevMode>(sch.fields[I], raw_base, u64_row,
                                            f64_pods, f64_vals, str_row,
                                            bool_row, vec_slice, vec_len, val);
    }
    return F(std::move(val));
  };
  rfl::NamedTuple<Fields...> nt(
      make_field.template operator()<Is, Fields>()...);
  if (!ok) return false;
  out = rfl::from_named_tuple<T>(std::move(nt));
  return true;
}

template <class T, bool F64DevMode>
inline bool materialize_row(const char* raw_base, const u64* u64_row,
                            const DecPod* f64_pods, const double* f64_vals,
                            const StrSpan* str_row, const u8* bool_row,
                            const u32* vec_slice, u32 vec_len, T& out) {
  using NT = rfl::named_tuple_t<T>;
  constexpr DeviceSchema sch = ReflectPlan<T>::schema;
  return materialize_row_impl<T, F64DevMode>(
      static_cast<NT*>(nullptr), std::make_index_sequence<NT::size()>{}, sch,
      raw_base, u64_row, f64_pods, f64_vals, str_row, bool_row, vec_slice,
      vec_len, out);
}

}  // namespace moon::refl
