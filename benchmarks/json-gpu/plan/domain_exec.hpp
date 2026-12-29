#pragma once
// Shared execution engine for ALL 5 real domain workloads (`geojson`,
// `simulation`, `market`, `logs`, `ml`) executing ONE compile-time reflected
// `ReflectPlan<T>::schema` on:
//   - RTX 3070 GPU (Mode B device Eisel-Lemire, Mode A host numconv, pinned H2D)
//   - Fair CPU control (1 core & 4 physical cores, zero GPU dependency)
// Strict non-destructive decline semantics: on any unsupported layout, escaped
// key, reordered key, extra field, or malformed byte, `out` is left untouched
// and caller falls back to canonical V3 `rfl::json::read`.

#include "mc_scan.hpp"
#include "refl_plan.hpp"

#ifdef WITH_DOMAIN_GPU
#include "domain_driver.hpp"
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace moon::domain {

using namespace moon::wire;
using namespace moon::refl;

// Exact domain models matching `benchmarks/json-gpu/cpu.cpp` & `fixtures.py`.
using U64 = std::uint64_t;
using Point = std::array<double, 2>;
using Vec3 = std::array<double, 3>;

struct Properties {
  std::string name;
};
struct Geometry {
  std::string type;
  std::vector<std::vector<Point>> coordinates;
};
struct Feature {
  std::string type;
  Properties properties;
  Geometry geometry;
};
struct Collection {
  std::string type;
  std::vector<Feature> features;
};
struct Particle {
  U64 id;
  Vec3 position, velocity;
  double mass;
};
struct Trade {
  U64 ts_ns;
  std::string symbol;
  U64 price_ticks, quantity;
  bool buy;
};
struct Event {
  U64 id;
  std::string service, message;
  bool ok;
};
struct Example {
  U64 id;
  std::vector<std::uint32_t> tokens;
  std::uint32_t label;
};

static_assert(ReflectPlan<Particle>::eligible);
static_assert(ReflectPlan<Trade>::eligible);
static_assert(ReflectPlan<Event>::eligible);
static_assert(ReflectPlan<Example>::eligible);

enum class ExecMode {
  Cpu1,        // Common ReflectPlan on 1 CPU core
  Cpu4,        // Common ReflectPlan on 4 physical CPU cores
  GpuDevF64,   // Common ReflectPlan on RTX 3070 (Mode B: device Eisel-Lemire)
  GpuPod,      // Common ReflectPlan on RTX 3070 (Mode A: DecPod + host numconv)
  GpuPinned,   // Common ReflectPlan on RTX 3070 (Mode B + cuMemHostAlloc pinned)
};

struct RunStats {
  long long h2d = 0;
  long long kernel = 0;
  long long d2h = 0;
  long long host_remaining = 0;
  long long resident = 0;
  long long csr_ready_ns = 0;  // For ml: time until flat CSR is ready on host
  std::size_t peak_device_bytes = 0;
  std::size_t host_conv_fallbacks = 0;
};

#ifdef PROBE
inline std::size_t g_attempts = 0, g_committed = 0, g_declined = 0;
#endif

// Exact FNV-1a typed digest matching `benchmarks/json-gpu/cpu.cpp`.
struct DigestCheck {
  U64 hash = 14695981039346656037ULL;
  U64 rows = 0;
  void byte(unsigned char b) noexcept { hash = (hash ^ b) * 1099511628211ULL; }
  void number(U64 x) noexcept {
    for (int i = 0; i < 8; ++i, x >>= 8) byte(static_cast<unsigned char>(x));
  }
  void text(const std::string& s) noexcept {
    number(s.size());
    for (unsigned char c : s) byte(c);
  }
  void real(double x) noexcept { number(std::bit_cast<U64>(x)); }
  void add(const Point& p) noexcept {
    real(p[0]);
    real(p[1]);
    ++rows;
  }
  void add(const Collection& data) noexcept {
    text(data.type);
    number(data.features.size());
    for (const auto& f : data.features) {
      text(f.type);
      text(f.properties.name);
      text(f.geometry.type);
      number(f.geometry.coordinates.size());
      for (const auto& ring : f.geometry.coordinates) {
        number(ring.size());
        for (const auto& p : ring) add(p);
      }
    }
  }
  void add(const Particle& p) noexcept {
    number(p.id);
    for (double v : p.position) real(v);
    for (double v : p.velocity) real(v);
    real(p.mass);
    ++rows;
  }
  void add(const Trade& t) noexcept {
    number(t.ts_ns);
    text(t.symbol);
    number(t.price_ticks);
    number(t.quantity);
    byte(t.buy);
    ++rows;
  }
  void add(const Event& e) noexcept {
    number(e.id);
    text(e.service);
    text(e.message);
    byte(e.ok);
    ++rows;
  }
  void add(const Example& e) noexcept {
    number(e.id);
    number(e.tokens.size());
    for (auto v : e.tokens) number(v);
    number(e.label);
    ++rows;
  }
  template <class T>
  void add(const std::vector<T>& values) noexcept {
    for (const auto& v : values) add(v);
  }
};

// Reusable 4-physical-core pool (cores 6, 4, 2, 0 on Ryzen 5600X).
inline moon::mc::WarmPool& cpu_pool4() {
  static moon::mc::WarmPool pool(4, {6, 4, 2, 0});
  return pool;
}

// ============================================================================
// CPU Reflection-Plan Executor (1 core & 4 physical cores, zero GPU!)
// Uses the EXACT SAME `ReflectPlan<T>::schema` & `parse_record_with_schema`.
// ============================================================================

inline std::vector<u32> cpu_find_delims(std::string_view s, u32 mode) {
  std::vector<u32> pos;
  const char* p = s.data();
  const std::size_t n = s.size();
  if (mode == 0U) {
    pos.reserve(n / 80U + 16U);
    std::size_t i = 0;
    while (i < n) {
      const void* hit = std::memchr(p + i, '\n', n - i);
      if (!hit) break;
      const std::size_t idx = static_cast<const char*>(hit) - p;
      pos.push_back(static_cast<u32>(idx));
      i = idx + 1U;
    }
  } else if (mode == 1U) {
    pos.reserve(n / 120U + 16U);
    std::size_t i = 0;
    while (i < n) {
      const void* hit = std::memchr(p + i, '{', n - i);
      if (!hit) break;
      const std::size_t idx = static_cast<const char*>(hit) - p;
      pos.push_back(static_cast<u32>(idx));
      i = idx + 1U;
    }
  } else {
    pos.reserve(n / 35U + 16U);
    std::size_t i = 0;
    while (i + 1U < n) {
      const void* hit = std::memchr(p + i, '[', n - i - 1U);
      if (!hit) break;
      const std::size_t idx = static_cast<const char*>(hit) - p;
      const char nx = p[idx + 1U];
      if (nx == '-' ||
          (static_cast<unsigned>(static_cast<u8>(nx)) - '0' < 10U)) {
        pos.push_back(static_cast<u32>(idx));
      }
      i = idx + 1U;
    }
  }
  return pos;
}

template <class T>
bool cpu_extract_records(std::string_view input, bool is_json_array,
                         unsigned threads, std::vector<T>& out) {
  if constexpr (!ReflectPlan<T>::eligible) return false;
  if (input.empty() || input.size() > 0x3FFFFFFFU ||
      std::fegetround() != FE_TONEAREST) {
    return false;
  }
#ifdef PROBE
  ++g_attempts;
#endif
  constexpr DeviceSchema sch = ReflectPlan<T>::schema;
  const u32 bytes = static_cast<u32>(input.size());
  const auto pos = cpu_find_delims(input, is_json_array ? 1U : 0U);
  const std::size_t n_rows = pos.size();
  if (n_rows == 0U) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }
  if (!is_json_array && pos.back() + 1U != bytes) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }
  if (is_json_array &&
      (bytes < 4U || input[0] != '[' || pos[0] != 1U || input.back() != ']')) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }

  std::vector<T> tmp(n_rows);
  std::atomic<bool> failed{false};

  auto work = [&](std::size_t r0, std::size_t r1) {
    std::array<u64, 16> u64s{};
    std::array<DecPod, 16> pods{};
    std::array<double, 16> vals{};
    std::array<StrSpan, 16> strs{};
    std::array<u8, 16> bools{};
    std::vector<u32> vscratch;
    const u64* tbl = rfl::json::internal::numconv::kPow10SigTable;
    for (std::size_t i = r0; i < r1; ++i) {
      if (failed.load(std::memory_order_relaxed)) return;
      u32 rstart = 0, rend = 0;
      if (!is_json_array) {
        rstart = (i == 0U) ? 0U : (pos[i - 1U] + 1U);
        rend = pos[i];
      } else {
        rstart = pos[i];
        if (i + 1U < n_rows) {
          const u32 nxt = pos[i + 1U];
          if (nxt < rstart + 3U || input[nxt - 1U] != ',') {
            failed.store(true, std::memory_order_relaxed);
            return;
          }
          rend = nxt - 1U;
        } else {
          rend = bytes - 1U;
        }
      }
      u32 vcnt = 0;
      if (!parse_record_with_schema<false, 0>(
              input.data(), rstart, rend, sch, tbl, u64s.data(), pods.data(),
              vals.data(), strs.data(), bools.data(), &vcnt, nullptr)) {
        failed.store(true, std::memory_order_relaxed);
        return;
      }
      if constexpr (sch.has_u32vec != 0U) {
        vscratch.resize(vcnt);
        if (!parse_record_with_schema<false, 1>(
                input.data(), rstart, rend, sch, tbl, nullptr, nullptr, nullptr,
                nullptr, nullptr, nullptr, vscratch.data())) {
          failed.store(true, std::memory_order_relaxed);
          return;
        }
      }
      if (!materialize_row<T, false>(input.data(), u64s.data(), pods.data(),
                                     nullptr, strs.data(), bools.data(),
                                     vscratch.data(), vcnt, tmp[i])) {
        failed.store(true, std::memory_order_relaxed);
        return;
      }
    }
  };

  if (threads <= 1U || n_rows < 256U) {
    work(0, n_rows);
  } else {
    auto& pool = cpu_pool4();
    const unsigned nw = pool.size();
    pool.run([&](unsigned tid) {
      const std::size_t r0 = (n_rows * tid) / nw;
      const std::size_t r1 = (n_rows * (tid + 1U)) / nw;
      work(r0, r1);
    });
  }

  if (failed.load(std::memory_order_relaxed)) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }
  out.swap(tmp);
#ifdef PROBE
  ++g_committed;
#endif
  return true;
}

// ============================================================================
// GPU Reflection-Plan Executor (RTX 3070 via `domain.ptx`)
// Executes the EXACT SAME `ReflectPlan<T>::schema` on GPU with zero token tape!
// ============================================================================
#ifdef WITH_DOMAIN_GPU

template <class T, bool F64DevMode, bool UsePinned>
bool gpu_extract_records(std::string_view input, bool is_json_array,
                         std::vector<T>& out, RunStats& stats) {
  if constexpr (!ReflectPlan<T>::eligible) return false;
  if (input.empty() || input.size() > 0x3FFFFFFFU ||
      std::fegetround() != FE_TONEAREST) {
    return false;
  }
#ifdef PROBE
  ++g_attempts;
#endif
  using namespace moon::gpu;
  constexpr DeviceSchema sch = ReflectPlan<T>::schema;
  u32 bytes = static_cast<u32>(input.size());
  u32 layout_mode = is_json_array ? 1U : 0U;
  auto& dev = domain_device();

  const auto t_start = Clock::now();
  dev.d_input.reserve(bytes);

  // H2D: upload input + reflection-derived DeviceSchema (348 B)
  const auto h2d_a = Clock::now();
  if constexpr (UsePinned) {
    dev.h_in_pinned.reserve(bytes);
    std::memcpy(dev.h_in_pinned.ptr, input.data(), bytes);
    cu_check(cuMemcpyHtoD_v2(dev.d_input.ptr, dev.h_in_pinned.ptr, bytes),
             "h2d pinned input");
  } else {
    cu_check(cuMemcpyHtoD_v2(dev.d_input.ptr, input.data(), bytes),
             "h2d input");
  }
  cu_check(cuMemcpyHtoD_v2(dev.d_schema.ptr, &sch, sizeof(sch)), "h2d schema");
  const auto h2d_b = Clock::now();

  // Kernel stage 1: compact delimiters ('\n' for JSONL, '{' for simulation array)
  const auto k_a = Clock::now();
  const u32 n_rows = dev.gpu_compact_delims(bytes, layout_mode);
  if (n_rows == 0U || n_rows > 1048576U) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }

  // Reserve compact SoA device buffers (zero token tape!)
  const std::size_t u64_b = std::size_t(n_rows) * sch.num_u64 * sizeof(u64);
  const std::size_t f64_b =
      std::size_t(n_rows) * sch.num_f64 *
      (F64DevMode ? sizeof(double) : sizeof(DecPod));
  const std::size_t str_b = std::size_t(n_rows) * sch.num_str * sizeof(StrSpan);
  const std::size_t bool_b = std::size_t(n_rows) * sch.num_bool * sizeof(u8);
  const std::size_t vcnt_b = sch.has_u32vec ? std::size_t(n_rows) * 4U : 0U;

  if (u64_b) dev.d_u64.reserve(u64_b);
  if (f64_b) dev.d_f64.reserve(f64_b);
  if (str_b) dev.d_str.reserve(str_b);
  if (bool_b) dev.d_bool.reserve(bool_b);
  if (vcnt_b) {
    dev.d_vcnt.reserve(vcnt_b);
    dev.d_voff.reserve(vcnt_b);
  }
  cu_check(cuMemsetD32_v2(dev.d_fail.ptr, 0, 1), "zero fail");

  // Kernel stage 2: generic schema extraction (1 thread per record)
  u32 total_vec_elems = 0;
  auto launch_pass0 = [&] {
    void* fn = F64DevMode ? dev.fn_rec_devf64 : dev.fn_rec_pod;
    void* args[] = {&dev.d_input.ptr, &bytes,
                    const_cast<u32*>(&n_rows),
                    const_cast<u32*>(&layout_mode),
                    &dev.d_pos.ptr,
                    &dev.d_schema.ptr,
                    &dev.d_pow10.ptr,
                    &dev.d_u64.ptr,
                    &dev.d_f64.ptr,
                    &dev.d_str.ptr,
                    &dev.d_bool.ptr,
                    &dev.d_vcnt.ptr,
                    &dev.d_fail.ptr};
    cu_check(cuLaunchKernel(fn, (n_rows + 255U) / 256U, 1, 1, 256, 1, 1, 0,
                            nullptr, args, nullptr),
             "extract_records");
  };
  launch_pass0();

  if constexpr (sch.has_u32vec != 0U) {
    total_vec_elems = dev.gpu_exclusive_scan(dev.d_vcnt.ptr, n_rows,
                                             dev.d_voff.ptr);
    if (total_vec_elems > 0U) {
      dev.d_vdata.reserve(std::size_t(total_vec_elems) * sizeof(u32));
      void* vargs[] = {&dev.d_input.ptr,
                       &bytes,
                       const_cast<u32*>(&n_rows),
                       const_cast<u32*>(&layout_mode),
                       &dev.d_pos.ptr,
                       &dev.d_schema.ptr,
                       &dev.d_pow10.ptr,
                       &dev.d_voff.ptr,
                       &dev.d_vdata.ptr,
                       &dev.d_fail.ptr};
      cu_check(cuLaunchKernel(dev.fn_rec_vec1, (n_rows + 255U) / 256U, 1, 1,
                              256, 1, 1, 0, nullptr, vargs, nullptr),
               "extract_records_vec_pass1");
    }
  }
  cu_check(cuCtxSynchronize(), "records sync");
  const auto k_b = Clock::now();

  // D2H: check fail flag first; if non-zero, clean decline (host untouched!).
  const auto d2h_a = Clock::now();
  u32 fail_flag = 0;
  cu_check(cuMemcpyDtoH_v2(&fail_flag, dev.d_fail.ptr, 4), "d2h fail");
  if (fail_flag != 0U) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }

  u64* h_u64 = nullptr;
  DecPod* h_pods = nullptr;
  double* h_vals = nullptr;
  StrSpan* h_str = nullptr;
  u8* h_bool = nullptr;
  u32* h_vcnt = nullptr;
  u32* h_voff = nullptr;
  u32* h_vdata = nullptr;
  if constexpr (UsePinned) {
    if (u64_b) h_u64 = DomainDevice::pin_as<u64>(dev.p_u64, u64_b / sizeof(u64));
    if (!F64DevMode && f64_b)
      h_pods = DomainDevice::pin_as<DecPod>(dev.p_f64, f64_b / sizeof(DecPod));
    if (F64DevMode && f64_b)
      h_vals = DomainDevice::pin_as<double>(dev.p_f64, f64_b / sizeof(double));
    if (str_b)
      h_str = DomainDevice::pin_as<StrSpan>(dev.p_str, str_b / sizeof(StrSpan));
    if (bool_b) h_bool = DomainDevice::pin_as<u8>(dev.p_bool, bool_b);
    if (sch.has_u32vec) {
      h_vcnt = DomainDevice::pin_as<u32>(dev.p_vcnt, n_rows);
      h_voff = DomainDevice::pin_as<u32>(dev.p_voff, n_rows);
    }
    if (total_vec_elems)
      h_vdata = DomainDevice::pin_as<u32>(dev.p_vdata, total_vec_elems);
  } else {
    if (u64_b) h_u64 = dev.h_u64.reserve_as<u64>(u64_b / sizeof(u64));
    if (!F64DevMode && f64_b)
      h_pods = dev.h_f64.reserve_as<DecPod>(f64_b / sizeof(DecPod));
    if (F64DevMode && f64_b)
      h_vals = dev.h_f64.reserve_as<double>(f64_b / sizeof(double));
    if (str_b) h_str = dev.h_str.reserve_as<StrSpan>(str_b / sizeof(StrSpan));
    if (bool_b) h_bool = dev.h_bool.reserve_as<u8>(bool_b);
    if (sch.has_u32vec) {
      h_vcnt = dev.h_vcnt.reserve_as<u32>(n_rows);
      h_voff = dev.h_voff.reserve_as<u32>(n_rows);
    }
    if (total_vec_elems)
      h_vdata = dev.h_vdata.reserve_as<u32>(total_vec_elems);
  }

  auto d2h_copy = [&](void* dst, Ptr src, std::size_t nbytes) {
    if (!nbytes) return;
    cu_check(cuMemcpyDtoH_v2(dst, src, nbytes), "d2h");
  };
  d2h_copy(h_u64, dev.d_u64.ptr, u64_b);
  if constexpr (F64DevMode) d2h_copy(h_vals, dev.d_f64.ptr, f64_b);
  else d2h_copy(h_pods, dev.d_f64.ptr, f64_b);
  d2h_copy(h_str, dev.d_str.ptr, str_b);
  d2h_copy(h_bool, dev.d_bool.ptr, bool_b);
  if constexpr (sch.has_u32vec != 0U) {
    d2h_copy(h_vcnt, dev.d_vcnt.ptr, vcnt_b);
    d2h_copy(h_voff, dev.d_voff.ptr, vcnt_b);
    d2h_copy(h_vdata, dev.d_vdata.ptr,
             std::size_t(total_vec_elems) * sizeof(u32));
  }
  const auto d2h_b = Clock::now();
  stats.csr_ready_ns = ns(t_start, d2h_b);

  // Host materialization into owned `std::vector<T>` via reflection.
  std::vector<T> tmp(n_rows);
  for (u32 i = 0; i < n_rows; ++i) {
    const u64* u64_r = sch.num_u64 ? (h_u64 + std::size_t(i) * sch.num_u64) : nullptr;
    const DecPod* pod_r = (!F64DevMode && sch.num_f64)
                              ? (h_pods + std::size_t(i) * sch.num_f64)
                              : nullptr;
    const double* val_r = (F64DevMode && sch.num_f64)
                              ? (h_vals + std::size_t(i) * sch.num_f64)
                              : nullptr;
    const StrSpan* str_r = sch.num_str ? (h_str + std::size_t(i) * sch.num_str) : nullptr;
    const u8* bool_r = sch.num_bool ? (h_bool + std::size_t(i) * sch.num_bool) : nullptr;
    const u32* vslice = (sch.has_u32vec && h_vcnt[i])
                            ? (h_vdata + h_voff[i])
                            : nullptr;
    const u32 vlen = sch.has_u32vec ? h_vcnt[i] : 0U;
    if (!materialize_row<T, F64DevMode>(input.data(), u64_r, pod_r, val_r,
                                        str_r, bool_r, vslice, vlen, tmp[i])) {
#ifdef PROBE
      ++g_declined;
#endif
      return false;
    }
  }
  const auto t_end = Clock::now();

  out.swap(tmp);
  stats.h2d = ns(h2d_a, h2d_b);
  stats.kernel = ns(k_a, k_b);
  stats.d2h = ns(d2h_a, d2h_b);
  stats.host_remaining = ns(t_start, t_end) - stats.h2d - stats.kernel - stats.d2h;
  stats.peak_device_bytes = dev.peak_bytes();
  dev.last_bytes = bytes;
  dev.last_n = n_rows;
  dev.last_layout = layout_mode;
  dev.last_total_vec = total_vec_elems;
  dev.last_is_geo = false;
  dev.last_devf64 = F64DevMode;
  dev.last_has_vec = (sch.has_u32vec != 0U);
#ifdef PROBE
  ++g_committed;
#endif
  return true;
}

#endif  // WITH_DOMAIN_GPU

// ============================================================================
// Massive GeoJSON (`Collection`) Batched Whole-Document Extractor (GPU & CPU)
// Verifies EVERY outer FeatureCollection/Feature/Properties/Geometry byte
// strictly on host while consuming GPU- or CPU-parallel-extracted coordinate
// pairs across ALL rings in ONE pass (zero per-ring kernel launches!).
// ============================================================================

inline void skip_ws(const char* s, u32 bytes, u32& p) noexcept {
  while (p < bytes &&
         (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) {
    ++p;
  }
}

inline bool expect_char(const char* s, u32 bytes, u32& p, char c) noexcept {
  skip_ws(s, bytes, p);
  if (p >= bytes || s[p] != c) return false;
  ++p;
  return true;
}

inline bool expect_key(const char* s, u32 bytes, u32& p,
                       std::string_view key) noexcept {
  skip_ws(s, bytes, p);
  StrSpan sp{};
  if (!parse_string_wire(s, bytes, p, sp)) return false;
  if (sp.flags & 1U) {
    const std::string dec = materialize_string(s, sp);
    if (dec != key) return false;
  } else {
    if (std::string_view(s + sp.off, sp.len) != key) return false;
  }
  return expect_char(s, bytes, p, ':');
}

inline bool parse_str_value(const char* s, u32 bytes, u32& p,
                            std::string& out) {
  skip_ws(s, bytes, p);
  StrSpan sp{};
  if (!parse_string_wire(s, bytes, p, sp)) return false;
  out = materialize_string(s, sp);
  return true;
}

// Host canonical fallback for the rare (0.04%) pure-integer or tie coordinates
// flagged with bit `0x80` in Mode B (`F64DevMode = true`).
inline bool host_convert_pair_slice(const char* s, u32 start, u32 end,
                                    Point& out) noexcept {
  u32 p = start;
  if (p >= end || s[p++] != '[') return false;
  DecPod d0{}, d1{};
  if (!parse_dec_wire(s, end, p, d0) || p >= end || s[p++] != ',' ||
      !parse_dec_wire(s, end, p, d1) || p >= end || s[p++] != ']' ||
      p != end) {
    return false;
  }
  return unpack_dec_pod(d0, out[0]) && unpack_dec_pod(d1, out[1]);
}

template <bool F64DevMode>
bool assemble_geojson_from_pairs(std::string_view input, const u32* pos,
                                 std::size_t n_cand, const DecPod* pods,
                                 const double* vals, const u8* flags,
                                 const u32* ends, Collection& out,
                                 std::size_t& host_conv_fallbacks) {
  const char* s = input.data();
  const u32 bytes = static_cast<u32>(input.size());
  u32 p = 0;
  Collection tmp;
  if (!expect_char(s, bytes, p, '{')) return false;
  if (!expect_key(s, bytes, p, "type")) return false;
  if (!parse_str_value(s, bytes, p, tmp.type)) return false;
  if (!expect_char(s, bytes, p, ',')) return false;
  if (!expect_key(s, bytes, p, "features")) return false;
  if (!expect_char(s, bytes, p, '[')) return false;

  std::size_t cand_cursor = 0;
  skip_ws(s, bytes, p);
  if (p < bytes && s[p] != ']') {
    for (;;) {
      Feature feat;
      if (!expect_char(s, bytes, p, '{')) return false;
      if (!expect_key(s, bytes, p, "type")) return false;
      if (!parse_str_value(s, bytes, p, feat.type)) return false;
      if (!expect_char(s, bytes, p, ',')) return false;
      if (!expect_key(s, bytes, p, "properties")) return false;
      if (!expect_char(s, bytes, p, '{')) return false;
      if (!expect_key(s, bytes, p, "name")) return false;
      if (!parse_str_value(s, bytes, p, feat.properties.name)) return false;
      if (!expect_char(s, bytes, p, '}')) return false;
      if (!expect_char(s, bytes, p, ',')) return false;
      if (!expect_key(s, bytes, p, "geometry")) return false;
      if (!expect_char(s, bytes, p, '{')) return false;
      if (!expect_key(s, bytes, p, "type")) return false;
      if (!parse_str_value(s, bytes, p, feat.geometry.type)) return false;
      if (!expect_char(s, bytes, p, ',')) return false;
      if (!expect_key(s, bytes, p, "coordinates")) return false;
      skip_ws(s, bytes, p);
      if (p + 3U > bytes || s[p] != '[' || s[p + 1] != '[' || s[p + 2] != '[') {
        return false;
      }
      const u32 first_pair_off = p + 2U;
      while (cand_cursor < n_cand && pos[cand_cursor] < first_pair_off) {
        ++cand_cursor;
      }
      if (cand_cursor >= n_cand || pos[cand_cursor] != first_pair_off) {
        return false;
      }

      std::size_t ring_start = cand_cursor;
      bool done_coords = false;
      for (std::size_t k = cand_cursor; k < n_cand; ++k) {
        const u8 f = flags[k] & 0x7FU;
        if (f == 0U) return false;
        if (f == 2U || f == 3U) {
          const std::size_t rlen = k - ring_start + 1U;
          std::vector<Point> ring(rlen);
          if constexpr (F64DevMode) {
            std::memcpy(ring.data(), vals + ring_start * 2U,
                        rlen * sizeof(Point));
            for (std::size_t j = 0; j < rlen; ++j) {
              if (flags[ring_start + j] & 0x80U) [[unlikely]] {
                ++host_conv_fallbacks;
                const std::size_t idx = ring_start + j;
                const u32 pe =
                    (flags[idx] & 0x7FU) == 3U ? (ends[idx] - 2U) : ends[idx];
                if (!host_convert_pair_slice(s, pos[idx], pe, ring[j])) {
                  return false;
                }
              }
            }
          } else {
            for (std::size_t j = 0; j < rlen; ++j) {
              const std::size_t idx = ring_start + j;
              if (!unpack_dec_pod(pods[idx * 2U], ring[j][0]) ||
                  !unpack_dec_pod(pods[idx * 2U + 1U], ring[j][1])) {
                return false;
              }
            }
          }
          feat.geometry.coordinates.emplace_back(std::move(ring));
          ring_start = k + 1U;
          if (f == 3U) {
            p = ends[k];
            cand_cursor = k + 1U;
            done_coords = true;
            break;
          }
        }
      }
      if (!done_coords) return false;

      if (!expect_char(s, bytes, p, '}')) return false;
      if (!expect_char(s, bytes, p, '}')) return false;
      tmp.features.emplace_back(std::move(feat));
      skip_ws(s, bytes, p);
      if (p < bytes && s[p] == ',') {
        ++p;
        continue;
      }
      break;
    }
  }
  if (!expect_char(s, bytes, p, ']')) return false;
  if (!expect_char(s, bytes, p, '}')) return false;
  skip_ws(s, bytes, p);
  if (p != bytes) return false;
  out = std::move(tmp);
  return true;
}

inline bool cpu_extract_geojson(std::string_view input, unsigned threads,
                                Collection& out) {
  if (input.empty() || input.size() > 0x3FFFFFFFU ||
      std::fegetround() != FE_TONEAREST) {
    return false;
  }
#ifdef PROBE
  ++g_attempts;
#endif
  const auto pos = cpu_find_delims(input, 2U);
  const std::size_t n_cand = pos.size();
  if (n_cand == 0U) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }
  const char* s = input.data();
  const u32 bytes = static_cast<u32>(input.size());
  std::vector<double> vals(n_cand * 2U);
  std::vector<u8> flags(n_cand);
  std::vector<u32> ends(n_cand);
  const u64* tbl = rfl::json::internal::numconv::kPow10SigTable;

  auto work = [&](std::size_t i0, std::size_t i1) {
    for (std::size_t i = i0; i < i1; ++i) {
      u32 p = pos[i];
      DecPod d0{}, d1{};
      if (p >= bytes || s[p++] != '[' || !parse_dec_wire(s, bytes, p, d0) ||
          p >= bytes || s[p++] != ',' || !parse_dec_wire(s, bytes, p, d1) ||
          p >= bytes || s[p++] != ']') {
        flags[i] = 0U;
        ends[i] = 0U;
        continue;
      }
      u8 hbit = 0U;
      if (!d0.is_fp || !d1.is_fp ||
          !eisel_lemire_f64(d0.sig, d0.exp10, d0.neg != 0U, tbl, vals[i * 2U]) ||
          !eisel_lemire_f64(d1.sig, d1.exp10, d1.neg != 0U, tbl,
                            vals[i * 2U + 1U])) {
        hbit = 0x80U;
      }
      ends[i] = p;
      if (p < bytes && s[p] == ',') {
        flags[i] = (i + 1U < n_cand && p + 1U == pos[i + 1U]) ? (1U | hbit) : 0U;
      } else if (p + 1U < bytes && s[p] == ']') {
        if (p + 3U < bytes && s[p + 1U] == ',' && s[p + 2U] == '[') {
          flags[i] =
              (i + 1U < n_cand && p + 3U == pos[i + 1U]) ? (2U | hbit) : 0U;
        } else if (s[p + 1U] == ']') {
          flags[i] = 3U | hbit;
          ends[i] = p + 2U;
        } else {
          flags[i] = 0U;
        }
      } else {
        flags[i] = 0U;
      }
    }
  };

  if (threads <= 1U || n_cand < 512U) {
    work(0, n_cand);
  } else {
    auto& pool = cpu_pool4();
    const unsigned nw = pool.size();
    pool.run([&](unsigned tid) {
      work((n_cand * tid) / nw, (n_cand * (tid + 1U)) / nw);
    });
  }

  std::size_t fallbacks = 0;
  const bool ok = assemble_geojson_from_pairs<true>(
      input, pos.data(), n_cand, nullptr, vals.data(), flags.data(),
      ends.data(), out, fallbacks);
#ifdef PROBE
  if (ok) ++g_committed;
  else ++g_declined;
#endif
  return ok;
}

#ifdef WITH_DOMAIN_GPU

template <bool F64DevMode, bool UsePinned>
bool gpu_extract_geojson(std::string_view input, Collection& out,
                         RunStats& stats) {
  if (input.empty() || input.size() > 0x3FFFFFFFU ||
      std::fegetround() != FE_TONEAREST) {
    return false;
  }
#ifdef PROBE
  ++g_attempts;
#endif
  using namespace moon::gpu;
  u32 bytes = static_cast<u32>(input.size());
  auto& dev = domain_device();

  const auto t_start = Clock::now();
  dev.d_input.reserve(bytes);

  const auto h2d_a = Clock::now();
  if constexpr (UsePinned) {
    dev.h_in_pinned.reserve(bytes);
    std::memcpy(dev.h_in_pinned.ptr, input.data(), bytes);
    cu_check(cuMemcpyHtoD_v2(dev.d_input.ptr, dev.h_in_pinned.ptr, bytes),
             "geo h2d pinned");
  } else {
    cu_check(cuMemcpyHtoD_v2(dev.d_input.ptr, input.data(), bytes), "geo h2d");
  }
  const auto h2d_b = Clock::now();

  const auto k_a = Clock::now();
  const u32 n_cand = dev.gpu_compact_delims(bytes, 2U);
  if (n_cand == 0U) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }
  const std::size_t f64_b =
      std::size_t(n_cand) * 2U * (F64DevMode ? sizeof(double) : sizeof(DecPod));
  const std::size_t flg_b = std::size_t(n_cand);
  const std::size_t end_b = std::size_t(n_cand) * sizeof(u32);
  dev.d_f64.reserve(f64_b);
  dev.d_flags.reserve(flg_b);
  dev.d_ends.reserve(end_b);

  auto launch_geo = [&] {
    void* fn = F64DevMode ? dev.fn_geo_devf64 : dev.fn_geo_pod;
    void* args[] = {&dev.d_input.ptr,
                    &bytes,
                    const_cast<u32*>(&n_cand),
                    &dev.d_pos.ptr,
                    &dev.d_pow10.ptr,
                    &dev.d_f64.ptr,
                    &dev.d_flags.ptr,
                    &dev.d_ends.ptr};
    cu_check(cuLaunchKernel(fn, (n_cand + 255U) / 256U, 1, 1, 256, 1, 1, 0,
                            nullptr, args, nullptr),
             "extract_geo_pairs");
  };
  launch_geo();
  cu_check(cuCtxSynchronize(), "geo sync");
  const auto k_b = Clock::now();

  const auto d2h_a = Clock::now();
  u32* h_pos = nullptr;
  DecPod* h_pods = nullptr;
  double* h_vals = nullptr;
  u8* h_flags = nullptr;
  u32* h_ends = nullptr;
  if constexpr (UsePinned) {
    h_pos = DomainDevice::pin_as<u32>(dev.p_pos, n_cand);
    if constexpr (F64DevMode)
      h_vals = DomainDevice::pin_as<double>(dev.p_f64, std::size_t(n_cand) * 2U);
    else
      h_pods = DomainDevice::pin_as<DecPod>(dev.p_f64, std::size_t(n_cand) * 2U);
    h_flags = DomainDevice::pin_as<u8>(dev.p_flags, n_cand);
    h_ends = DomainDevice::pin_as<u32>(dev.p_ends, n_cand);
  } else {
    h_pos = dev.h_pos.reserve_as<u32>(n_cand);
    if constexpr (F64DevMode)
      h_vals = dev.h_f64.reserve_as<double>(std::size_t(n_cand) * 2U);
    else
      h_pods = dev.h_f64.reserve_as<DecPod>(std::size_t(n_cand) * 2U);
    h_flags = dev.h_flags.reserve_as<u8>(n_cand);
    h_ends = dev.h_ends.reserve_as<u32>(n_cand);
  }

  auto d2h_copy = [&](void* dst, Ptr src, std::size_t nbytes) {
    if (!nbytes) return;
    cu_check(cuMemcpyDtoH_v2(dst, src, nbytes), "geo d2h");
  };
  d2h_copy(h_pos, dev.d_pos.ptr, std::size_t(n_cand) * sizeof(u32));
  if constexpr (F64DevMode) d2h_copy(h_vals, dev.d_f64.ptr, f64_b);
  else d2h_copy(h_pods, dev.d_f64.ptr, f64_b);
  d2h_copy(h_flags, dev.d_flags.ptr, flg_b);
  d2h_copy(h_ends, dev.d_ends.ptr, end_b);
  const auto d2h_b = Clock::now();

  std::size_t fallbacks = 0;
  const bool ok = assemble_geojson_from_pairs<F64DevMode>(
      input, h_pos, n_cand, h_pods, h_vals, h_flags, h_ends, out, fallbacks);
  const auto t_end = Clock::now();
  if (!ok) {
#ifdef PROBE
    ++g_declined;
#endif
    return false;
  }

  stats.h2d = ns(h2d_a, h2d_b);
  stats.kernel = ns(k_a, k_b);
  stats.d2h = ns(d2h_a, d2h_b);
  stats.host_remaining =
      ns(t_start, t_end) - stats.h2d - stats.kernel - stats.d2h;
  stats.peak_device_bytes = dev.peak_bytes();
  stats.host_conv_fallbacks = fallbacks;
  dev.last_bytes = bytes;
  dev.last_n = n_cand;
  dev.last_is_geo = true;
  dev.last_devf64 = F64DevMode;
  dev.last_has_vec = false;
#ifdef PROBE
  ++g_committed;
#endif
  return true;
}

#endif  // WITH_DOMAIN_GPU

}  // namespace moon::domain
