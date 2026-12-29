#pragma once
// Shared C++20 wire schema & strict RFC 8259 record/GeoJSON extractor compiled
// for BOTH x86-64 CPU (`cpu-plan`) and sm_86 NVPTX GPU (`-nocudainc`).
// Zero CUDA SDK headers, zero libc/STL dependencies so one source of truth
// runs identically across CPU and GPU.

#ifdef __CUDA_ARCH__
#define SWIRE __attribute__((device)) inline
#else
#define SWIRE inline
#endif

namespace moon::wire {

using u8 = unsigned char;
using u16 = unsigned short;
using u32 = unsigned int;
#ifdef __CUDA_ARCH__
using u64 = unsigned long long;
#else
using u64 = __UINT64_TYPE__;
#endif
using i32 = int;

enum FieldKind : u8 {
  kU64 = 0,
  kU32 = 1,
  kF64 = 2,
  kBool = 3,
  kString = 4,
  kF64Array = 5,
  kU32Vec = 6,
};

struct FieldDesc {
  u8 kind;
  u8 arity;       // For kF64Array (1..8); 1 otherwise
  u16 key_off;    // Byte offset into DeviceSchema::key_pool
  u16 key_len;    // Byte length of unescaped JSON key
  u16 out_slot;   // Starting slot index in the corresponding typed SoA column
};

struct DeviceSchema {
  u32 num_fields;
  u32 num_u64;      // U64 + U32 scalar slots per row
  u32 num_f64;      // Total F64 scalar slots per row (including F64Array elems)
  u32 num_str;      // String span slots per row
  u32 num_bool;     // Bool slots per row
  u32 has_u32vec;   // 0 or 1 (at most one variable-length U32Vec per record)
  u32 vec_field_idx;
  FieldDesc fields[16];
  char key_pool[192];
};

// Exact untruncated decimal component POD (Mode A: host converts via V3 numconv).
struct DecPod {
  u64 sig;
  i32 exp10;
  u8 neg;
  u8 is_fp;  // 0 = pure integer (must use convert_integer_to_float on host)
  u8 pad[2];
};

// Validated string slice referencing original input bytes (zero string bytes
// copied D2H). flags & 1 == has_escape.
struct StrSpan {
  u32 off;
  u32 len;
  u32 flags;
};

static_assert(sizeof(DecPod) == 16);
static_assert(sizeof(StrSpan) == 12);

// --- Low-level primitives shared between x86-64 CPU and sm_86 PTX ---

SWIRE unsigned clz64_wire(u64 x) {
#ifdef __CUDA_ARCH__
  unsigned n;
  asm("clz.b64 %0, %1;" : "=r"(n) : "l"(x));
  return n;
#else
  return static_cast<unsigned>(__builtin_clzll(x));
#endif
}

SWIRE void umul128_wire(u64 a, u64 b, u64& hi, u64& lo) {
#ifdef __CUDA_ARCH__
  lo = a * b;
  asm("mul.hi.u64 %0, %1, %2;" : "=l"(hi) : "l"(a), "l"(b));
#else
  __extension__ unsigned __int128 prod =
      static_cast<unsigned __int128>(a) * static_cast<unsigned __int128>(b);
  hi = static_cast<u64>(prod >> 64);
  lo = static_cast<u64>(prod);
#endif
}

SWIRE double bits_to_f64(u64 bits) {
#ifdef __CUDA_ARCH__
  double d;
  asm("mov.b64 %0, %1;" : "=d"(d) : "l"(bits));
  return d;
#else
  double d;
  __builtin_memcpy(&d, &bits, 8);
  return d;
#endif
}

SWIRE double pow10d_wire(i32 e) {
  switch (e) {
    case 0: return 1e0;   case 1: return 1e1;   case 2: return 1e2;
    case 3: return 1e3;   case 4: return 1e4;   case 5: return 1e5;
    case 6: return 1e6;   case 7: return 1e7;   case 8: return 1e8;
    case 9: return 1e9;   case 10: return 1e10; case 11: return 1e11;
    case 12: return 1e12; case 13: return 1e13; case 14: return 1e14;
    case 15: return 1e15; case 16: return 1e16; case 17: return 1e17;
    case 18: return 1e18; case 19: return 1e19; case 20: return 1e20;
    case 21: return 1e21; case 22: return 1e22;
    default: return 1e0;
  }
}

// Exact single-rounding Clinger fast path (mirrors V3 `numconv::clinger_fp`)
// before full-range Eisel-Lemire so exact dyadic fractions (e.g. 0.125,
// -1/1024 = -0.0009765625) convert identically on both CPU and sm_86 GPU.
SWIRE bool clinger_f64_wire(u64 sig, i32 exp10, bool neg, double& out) {
  if (sig > 9007199254740991ULL || exp10 < -22 || exp10 > 22) return false;
  double v = static_cast<double>(sig);
  if (exp10 > 0) {
    const double p = pow10d_wire(exp10);
#ifdef __CUDA_ARCH__
    asm("mul.rn.f64 %0, %1, %2;" : "=d"(v) : "d"(v), "d"(p));
#else
    v *= p;
#endif
  } else if (exp10 < 0) {
    const double p = pow10d_wire(-exp10);
#ifdef __CUDA_ARCH__
    asm("div.rn.f64 %0, %1, %2;" : "=d"(v) : "d"(v), "d"(p));
#else
    v /= p;
#endif
  }
  out = neg ? -v : v;
  return true;
}

// Exact Clinger + Eisel-Lemire decimal-to-binary64 using V3's own
// `kPow10SigTable` (668 * 2 uint64_t entries for e in [-343, +324]). Zero ULP
// divergence from `rfl::json::internal::numconv::convert_decimal_fp<double>`.
// Returns false on subnormals, overflow, or exact halfway ties (caller declines
// to canonical host converter).
SWIRE bool eisel_lemire_f64(u64 mant, i32 exp10, bool neg,
                            const u64* pow10_table, double& out) {
  if (mant == 0ULL) {
    out = bits_to_f64(neg ? (1ULL << 63) : 0ULL);
    return true;
  }
  if (clinger_f64_wire(mant, exp10, neg, out)) return true;
  if (exp10 < -342 || exp10 > 308) return false;
  const unsigned lz = clz64_wire(mant);
  mant <<= lz;
  const u32 idx = static_cast<u32>(exp10 + 343) * 2U;
  const u64 p10_hi = pow10_table[idx];
  const u64 p10_lo = pow10_table[idx + 1U];

  u64 hi = 0, lo = 0;
  umul128_wire(mant, p10_hi, hi, lo);

  constexpr u64 kAmbigMask = (1ULL << 9) - 1ULL;
  if ((hi & kAmbigMask) == kAmbigMask && (lo + mant) < lo) {
    u64 hi2 = 0, lo2 = 0;
    umul128_wire(mant, p10_lo, hi2, lo2);
    const u64 lo_sum = lo + hi2;
    if (lo_sum < lo) ++hi;
    lo = lo_sum;
    if ((hi & kAmbigMask) == kAmbigMask && (lo + 1ULL) == 0ULL &&
        (lo2 + mant) < mant) {
      return false;
    }
  }

  const u64 upperbit = hi >> 63;
  const unsigned shift = static_cast<unsigned>(upperbit) + 9U;
  u64 mantissa = hi >> shift;
  i32 power2 = ((217706 * exp10) >> 16) + 63 + 1023 - static_cast<i32>(lz) +
               static_cast<i32>(upperbit);
  if (power2 <= 0) return false;
  if (((hi & ((1ULL << shift) - 1ULL)) == 0ULL) && (lo == 0ULL) &&
      ((mantissa & 3ULL) == 1ULL)) {
    return false;
  }
  mantissa += mantissa & 1ULL;
  mantissa >>= 1;
  constexpr u64 kImplicitBit = 1ULL << 52;
  if (mantissa >= (kImplicitBit << 1)) {
    mantissa = kImplicitBit;
    ++power2;
  }
  if (power2 >= 2047) return false;
  const u64 bits = (static_cast<u64>(neg) << 63) |
                   (static_cast<u64>(power2) << 52) |
                   (mantissa & (kImplicitBit - 1ULL));
  out = bits_to_f64(bits);
  return true;
}

// --- Strict RFC 8259 token parsers ---

SWIRE bool parse_u64_wire(const char* s, u32 end, u32& p, u64& out) {
  if (p >= end) return false;
  const unsigned d0 = static_cast<unsigned>(static_cast<u8>(s[p])) - '0';
  if (d0 > 9U) return false;
  ++p;
  if (d0 == 0U) {
    if (p < end && static_cast<unsigned>(static_cast<u8>(s[p])) - '0' <= 9U) {
      return false;  // leading zero
    }
    out = 0ULL;
    return true;
  }
  u64 v = d0;
  while (p < end) {
    const unsigned d = static_cast<unsigned>(static_cast<u8>(s[p])) - '0';
    if (d > 9U) break;
    if (v > (18446744073709551615ULL - d) / 10ULL) return false;
    v = v * 10ULL + d;
    ++p;
  }
  out = v;
  return true;
}

SWIRE bool parse_u32_wire(const char* s, u32 end, u32& p, u32& out) {
  u64 v = 0;
  if (!parse_u64_wire(s, end, p, v) || v > 4294967295ULL) return false;
  out = static_cast<u32>(v);
  return true;
}

// Strict RFC 8259 decimal parser producing exact DecPod (up to 19 significant
// digits, full signed exponent, preserving -0.0 and is_fp distinction).
SWIRE bool parse_dec_wire(const char* s, u32 end, u32& p, DecPod& out) {
  if (p >= end) return false;
  const bool neg = (s[p] == '-');
  if (neg && ++p >= end) return false;
  const unsigned d0 = static_cast<unsigned>(static_cast<u8>(s[p])) - '0';
  if (d0 > 9U) return false;
  ++p;
  u64 sig = d0;
  int digits = (d0 != 0U) ? 1 : 0;
  if (d0 == 0U) {
    if (p < end && static_cast<unsigned>(static_cast<u8>(s[p])) - '0' <= 9U) {
      return false;  // leading zero
    }
  } else {
    while (p < end) {
      const unsigned d = static_cast<unsigned>(static_cast<u8>(s[p])) - '0';
      if (d > 9U) break;
      if (++digits > 19) return false;
      sig = sig * 10ULL + d;
      ++p;
    }
  }
  bool is_fp = false;
  i32 exp10 = 0;
  if (p < end && s[p] == '.') {
    is_fp = true;
    ++p;
    const u32 fs = p;
    if (sig == 0ULL) {
      while (p < end && s[p] == '0') {
        if (--exp10 < -1000) return false;
        ++p;
      }
    }
    while (p < end) {
      const unsigned d = static_cast<unsigned>(static_cast<u8>(s[p])) - '0';
      if (d > 9U) break;
      if (++digits > 19) return false;
      sig = sig * 10ULL + d;
      --exp10;
      ++p;
    }
    if (p == fs) return false;
  }
  if (p < end && (s[p] == 'e' || s[p] == 'E')) {
    is_fp = true;
    ++p;
    if (p >= end) return false;
    bool eneg = false;
    if (s[p] == '-') {
      eneg = true;
      ++p;
    } else if (s[p] == '+') {
      ++p;
    }
    const u32 es = p;
    i32 ep = 0;
    while (p < end) {
      const unsigned d = static_cast<unsigned>(static_cast<u8>(s[p])) - '0';
      if (d > 9U) break;
      if (ep < 10000) ep = ep * 10 + static_cast<i32>(d);
      ++p;
    }
    if (p == es || ep >= 10000) return false;
    exp10 += eneg ? -ep : ep;
  }
  if (sig == 0ULL) exp10 = 0;
  out = DecPod{sig, exp10, static_cast<u8>(neg), static_cast<u8>(is_fp), {0, 0}};
  return true;
}

SWIRE bool parse_bool_wire(const char* s, u32 end, u32& p, u8& out) {
  if (p + 4U <= end && s[p] == 't' && s[p + 1] == 'r' && s[p + 2] == 'u' &&
      s[p + 3] == 'e') {
    p += 4U;
    out = 1U;
    return true;
  }
  if (p + 5U <= end && s[p] == 'f' && s[p + 1] == 'a' && s[p + 2] == 'l' &&
      s[p + 3] == 's' && s[p + 4] == 'e') {
    p += 5U;
    out = 0U;
    return true;
  }
  return false;
}

SWIRE int hex4_wire(const char* s, u32 end, u32 p, u32& cp) {
  if (p + 4U > end) return 0;
  u32 v = 0;
  for (u32 i = 0; i < 4U; ++i) {
    const u8 c = static_cast<u8>(s[p + i]);
    u32 d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = c - 'a' + 10U;
    else if (c >= 'A' && c <= 'F') d = c - 'A' + 10U;
    else return 0;
    v = (v << 4) | d;
  }
  cp = v;
  return 1;
}

// Strict RFC 8259 + RFC 3629 UTF-8 string validator & span extractor.
// Validates EVERY byte inside the string (rejects < 0x20, invalid escapes,
// unpaired UTF-16 surrogates, overlong/surrogate/truncated/>U+10FFFF UTF-8).
SWIRE bool parse_string_wire(const char* s, u32 end, u32& p, StrSpan& out) {
  if (p >= end || s[p] != '"') return false;
  const u32 content_start = ++p;
  u32 flags = 0;
  while (p < end) {
    const u8 c = static_cast<u8>(s[p]);
    if (c == '"') {
      out = StrSpan{content_start, p - content_start, flags};
      ++p;
      return true;
    }
    if (c == '\\') {
      flags |= 1U;
      ++p;
      if (p >= end) return false;
      const u8 e = static_cast<u8>(s[p++]);
      if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' ||
          e == 'n' || e == 'r' || e == 't') {
        continue;
      }
      if (e == 'u') {
        u32 cp = 0;
        if (!hex4_wire(s, end, p, cp)) return false;
        p += 4U;
        if (cp >= 0xD800U && cp <= 0xDBFFU) {
          if (p + 6U > end || s[p] != '\\' || s[p + 1] != 'u') return false;
          u32 lo = 0;
          if (!hex4_wire(s, end, p + 2U, lo) || lo < 0xDC00U || lo > 0xDFFFU) {
            return false;
          }
          p += 6U;
        } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
          return false;
        }
        continue;
      }
      return false;
    }
    if (c < 0x20U) return false;
    if (c < 0x80U) {
      ++p;
      continue;
    }
    // Strict RFC 3629 multi-byte UTF-8 validation.
    if (c >= 0xC2U && c <= 0xDFU) {
      if (p + 2U > end) return false;
      const u8 c1 = static_cast<u8>(s[p + 1]);
      if ((c1 & 0xC0U) != 0x80U) return false;
      p += 2U;
    } else if (c >= 0xE0U && c <= 0xEFU) {
      if (p + 3U > end) return false;
      const u8 c1 = static_cast<u8>(s[p + 1]);
      const u8 c2 = static_cast<u8>(s[p + 2]);
      if ((c1 & 0xC0U) != 0x80U || (c2 & 0xC0U) != 0x80U) return false;
      if (c == 0xE0U && c1 < 0xA0U) return false;  // overlong
      if (c == 0xEDU && c1 >= 0xA0U) return false; // surrogate
      p += 3U;
    } else if (c >= 0xF0U && c <= 0xF4U) {
      if (p + 4U > end) return false;
      const u8 c1 = static_cast<u8>(s[p + 1]);
      const u8 c2 = static_cast<u8>(s[p + 2]);
      const u8 c3 = static_cast<u8>(s[p + 3]);
      if ((c1 & 0xC0U) != 0x80U || (c2 & 0xC0U) != 0x80U ||
          (c3 & 0xC0U) != 0x80U) {
        return false;
      }
      if (c == 0xF0U && c1 < 0x90U) return false;  // overlong
      if (c == 0xF4U && c1 >= 0x90U) return false; // > U+10FFFF
      p += 4U;
    } else {
      return false;
    }
  }
  return false;
}

// Match exact literal `"<key>":` from DeviceSchema::key_pool.
SWIRE bool match_key_colon(const char* s, u32 end, u32& p,
                           const DeviceSchema& sch, const FieldDesc& f) {
  if (p + f.key_len + 3U > end) return false;
  if (s[p] != '"') return false;
  for (u32 i = 0; i < f.key_len; ++i) {
    if (s[p + 1U + i] != sch.key_pool[f.key_off + i]) return false;
  }
  if (s[p + 1U + f.key_len] != '"' || s[p + 2U + f.key_len] != ':') {
    return false;
  }
  p += f.key_len + 3U;
  return true;
}

// Generic reflection-driven record parser executing `DeviceSchema` on one JSON
// object `[start, end)`. Exhaustively validates EVERY byte from `{` through
// `}` and requires `p == end` (zero unverified bytes!).
// - `f64_dev_mode`:
//     false (Mode A): writes `DecPod` into `f64_pods` (host runs V3 numconv).
//     true  (Mode B): converts `is_fp` decimals on device via shared
//                     `eisel_lemire_f64` into `f64_vals`; declines pure
//                     integers (`!is_fp`) or ties/subnormals cleanly so host
//                     policy remains single source of truth!
// - `vec_pass`:
//     0 = count elements of U32Vec into `*vec_count_out` (also extracts scalars)
//     1 = write elements of U32Vec into `vec_dst[0..]`
template <bool F64DevMode, int VecPass>
SWIRE bool parse_record_with_schema(
    const char* s, u32 start, u32 end, const DeviceSchema& sch,
    const u64* pow10_table, u64* u64_row, DecPod* f64_pods, double* f64_vals,
    StrSpan* str_row, u8* bool_row, u32* vec_count_out, u32* vec_dst) {
  u32 p = start;
  if (p >= end || s[p++] != '{') return false;
  for (u32 fi = 0; fi < sch.num_fields; ++fi) {
    if (fi > 0U) {
      if (p >= end || s[p++] != ',') return false;
    }
    const FieldDesc& f = sch.fields[fi];
    if (!match_key_colon(s, end, p, sch, f)) return false;
    switch (f.kind) {
      case kU64: {
        u64 v = 0;
        if (!parse_u64_wire(s, end, p, v)) return false;
        if constexpr (VecPass == 0) u64_row[f.out_slot] = v;
        break;
      }
      case kU32: {
        u32 v = 0;
        if (!parse_u32_wire(s, end, p, v)) return false;
        if constexpr (VecPass == 0) u64_row[f.out_slot] = v;
        break;
      }
      case kF64: {
        DecPod dp{};
        if (!parse_dec_wire(s, end, p, dp)) return false;
        if constexpr (VecPass == 0) {
          if constexpr (F64DevMode) {
            if (!dp.is_fp) return false;  // defer pure integer policy to host
            double d = 0.0;
            if (!eisel_lemire_f64(dp.sig, dp.exp10, dp.neg != 0U, pow10_table,
                                  d)) {
              return false;
            }
            f64_vals[f.out_slot] = d;
          } else {
            f64_pods[f.out_slot] = dp;
          }
        }
        break;
      }
      case kBool: {
        u8 b = 0;
        if (!parse_bool_wire(s, end, p, b)) return false;
        if constexpr (VecPass == 0) bool_row[f.out_slot] = b;
        break;
      }
      case kString: {
        StrSpan sp{};
        if (!parse_string_wire(s, end, p, sp)) return false;
        if constexpr (VecPass == 0) str_row[f.out_slot] = sp;
        break;
      }
      case kF64Array: {
        if (p >= end || s[p++] != '[') return false;
        for (u32 k = 0; k < f.arity; ++k) {
          if (k > 0U) {
            if (p >= end || s[p++] != ',') return false;
          }
          DecPod dp{};
          if (!parse_dec_wire(s, end, p, dp)) return false;
          if constexpr (VecPass == 0) {
            if constexpr (F64DevMode) {
              if (!dp.is_fp) return false;
              double d = 0.0;
              if (!eisel_lemire_f64(dp.sig, dp.exp10, dp.neg != 0U, pow10_table,
                                    d)) {
                return false;
              }
              f64_vals[f.out_slot + k] = d;
            } else {
              f64_pods[f.out_slot + k] = dp;
            }
          }
        }
        if (p >= end || s[p++] != ']') return false;
        break;
      }
      case kU32Vec: {
        if (p >= end || s[p++] != '[') return false;
        u32 cnt = 0;
        if (p < end && s[p] == ']') {
          ++p;
        } else {
          for (;;) {
            u32 v = 0;
            if (!parse_u32_wire(s, end, p, v)) return false;
            if constexpr (VecPass == 1) vec_dst[cnt] = v;
            ++cnt;
            if (p >= end) return false;
            if (s[p] == ',') {
              ++p;
              continue;
            }
            if (s[p] == ']') {
              ++p;
              break;
            }
            return false;
          }
        }
        if constexpr (VecPass == 0) *vec_count_out = cnt;
        break;
      }
      default:
        return false;
    }
  }
  return p + 1U == end && s[p] == '}';
}

// Strict GeoJSON coordinate pair `[<f64>,<f64>]` parser returning end byte
// right after `]`.
template <bool F64DevMode>
SWIRE bool parse_geo_pair_wire(const char* s, u32 bytes, u32 start,
                               const u64* pow10_table, DecPod* out_pods,
                               double* out_vals, u32& end_out) {
  u32 p = start;
  if (p >= bytes || s[p++] != '[') return false;
  DecPod d0{}, d1{};
  if (!parse_dec_wire(s, bytes, p, d0)) return false;
  if (p >= bytes || s[p++] != ',') return false;
  if (!parse_dec_wire(s, bytes, p, d1)) return false;
  if (p >= bytes || s[p++] != ']') return false;
  if constexpr (F64DevMode) {
    if (!d0.is_fp || !d1.is_fp) return false;
    if (!eisel_lemire_f64(d0.sig, d0.exp10, d0.neg != 0U, pow10_table,
                          out_vals[0]) ||
        !eisel_lemire_f64(d1.sig, d1.exp10, d1.neg != 0U, pow10_table,
                          out_vals[1])) {
      return false;
    }
  } else {
    out_pods[0] = d0;
    out_pods[1] = d1;
  }
  end_out = p;
  return true;
}

}  // namespace moon::wire

#undef SWIRE
