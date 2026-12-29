#pragma once
// CUDA Driver API harness for `domain.ptx` supporting both pageable and
// pinned (`cuMemHostAlloc`) staging buffers, exact per-stage timings,
// resident kernel-only timings, and peak device memory accounting.

#include "schema_wire.hpp"
#include "rfl/json/internal/numconv.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace moon::gpu {

using Clock = std::chrono::steady_clock;
inline long long ns(Clock::time_point a, Clock::time_point b) noexcept {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count();
}

using Ptr = unsigned long long;
extern "C" {
int cuInit(unsigned);
int cuDeviceGet(int*, int);
int cuDeviceGetName(char*, int, int);
int cuDriverGetVersion(int*);
int cuCtxCreate_v2(void**, unsigned, int);
int cuCtxDestroy_v2(void*);
int cuCtxSynchronize();
int cuModuleLoad(void**, const char*);
int cuModuleGetFunction(void**, void*, const char*);
int cuModuleUnload(void*);
int cuMemAlloc_v2(Ptr*, std::size_t);
int cuMemFree_v2(Ptr);
int cuMemHostAlloc(void**, std::size_t, unsigned);
int cuMemFreeHost(void*);
int cuMemcpyHtoD_v2(Ptr, const void*, std::size_t);
int cuMemcpyDtoH_v2(void*, Ptr, std::size_t);
int cuMemsetD32_v2(Ptr, unsigned, std::size_t);
int cuMemGetInfo_v2(std::size_t*, std::size_t*);
int cuLaunchKernel(void*, unsigned, unsigned, unsigned, unsigned, unsigned,
                   unsigned, unsigned, void*, void**, void**);
int cuGetErrorName(int, const char**);
}

inline void cu_check(int e, const char* call) {
  if (!e) return;
  const char* name = nullptr;
  cuGetErrorName(e, &name);
  throw std::runtime_error(std::string(call) + " failed (" + std::to_string(e) +
                           ") " + (name ? name : "unknown"));
}

struct DevBuf {
  Ptr ptr = 0;
  std::size_t cap = 0;
  void reserve(std::size_t bytes) {
    if (bytes == 0U) bytes = 16U;
    if (bytes <= cap) return;
    if (ptr) cu_check(cuMemFree_v2(ptr), "cuMemFree_v2");
    ptr = 0;
    cap = 0;
    cu_check(cuMemAlloc_v2(&ptr, bytes), "cuMemAlloc_v2");
    cap = bytes;
  }
  void release() {
    if (ptr) cuMemFree_v2(ptr);
    ptr = 0;
    cap = 0;
  }
  ~DevBuf() { release(); }
};

struct PinnedBuf {
  void* ptr = nullptr;
  std::size_t cap = 0;
  void reserve(std::size_t bytes) {
    if (bytes == 0U) bytes = 16U;
    if (bytes <= cap) return;
    if (ptr) cu_check(cuMemFreeHost(ptr), "cuMemFreeHost");
    ptr = nullptr;
    cap = 0;
    cu_check(cuMemHostAlloc(&ptr, bytes, 0U), "cuMemHostAlloc");
    cap = bytes;
  }
  ~PinnedBuf() {
    if (ptr) cuMemFreeHost(ptr);
  }
};

struct StageBreakdown {
  long long h2d = 0;
  long long kernel = 0;
  long long d2h = 0;
  long long host_remaining = 0;
  long long resident = 0;
  std::size_t peak_device_bytes = 0;
};

struct HostScratch {
  std::unique_ptr<std::byte[]> ptr;
  std::size_t cap = 0;
  template <class T>
  T* reserve_as(std::size_t count) {
    const std::size_t bytes = count * sizeof(T);
    if (bytes > cap) {
      ptr = std::make_unique_for_overwrite<std::byte[]>(bytes);
      cap = bytes;
    }
    return reinterpret_cast<T*>(ptr.get());
  }
};

struct DomainDevice {
  void* ctx = nullptr;
  void* mod = nullptr;
  void* fn_scan_blocks = nullptr;
  void* fn_scan_add = nullptr;
  void* fn_count_delim = nullptr;
  void* fn_compact_delim = nullptr;
  void* fn_rec_pod = nullptr;
  void* fn_rec_devf64 = nullptr;
  void* fn_rec_vec1 = nullptr;
  void* fn_geo_pod = nullptr;
  void* fn_geo_devf64 = nullptr;

  DevBuf d_pow10;
  DevBuf d_schema;
  DevBuf d_input;
  DevBuf d_blk_counts;
  DevBuf d_blk_offs;
  DevBuf d_blk_sums;
  DevBuf d_blk_sums_offs;
  DevBuf d_total;
  DevBuf d_pos;
  DevBuf d_u64;
  DevBuf d_f64;
  DevBuf d_str;
  DevBuf d_bool;
  DevBuf d_vcnt;
  DevBuf d_voff;
  DevBuf d_vdata;
  DevBuf d_flags;
  DevBuf d_ends;
  DevBuf d_fail;

  PinnedBuf h_in_pinned;
  PinnedBuf p_pos, p_u64, p_f64, p_str, p_bool, p_vcnt, p_voff, p_vdata,
      p_flags, p_ends;
  HostScratch h_pos, h_u64, h_f64, h_str, h_bool, h_vcnt, h_voff, h_vdata,
      h_flags, h_ends;
  template <class T>
  static T* pin_as(PinnedBuf& b, std::size_t count) {
    b.reserve(count * sizeof(T));
    return reinterpret_cast<T*>(b.ptr);
  }
  // Saved last launch params for separate resident kernel-only measurement.
  moon::wire::u32 last_bytes = 0, last_n = 0, last_layout = 0,
                  last_total_vec = 0;
  bool last_is_geo = false, last_devf64 = false, last_has_vec = false;
  long long setup_ns = 0;

  DomainDevice() {
    const auto t0 = Clock::now();
    int id = 0, ver = 0;
    cu_check(cuInit(0), "cuInit");
    cu_check(cuDeviceGet(&id, 0), "cuDeviceGet");
    cu_check(cuDriverGetVersion(&ver), "cuDriverGetVersion");
    char name[192]{};
    cu_check(cuDeviceGetName(name, sizeof(name), id), "cuDeviceGetName");
    cu_check(cuCtxCreate_v2(&ctx, 0, id), "cuCtxCreate_v2");

    const auto ptx =
        std::filesystem::canonical("/proc/self/exe").parent_path() /
        "domain.ptx";
    cu_check(cuModuleLoad(&mod, ptx.c_str()), "cuModuleLoad(domain.ptx)");
    auto load = [&](void*& fn, const char* sym) {
      cu_check(cuModuleGetFunction(&fn, mod, sym), sym);
    };
    load(fn_scan_blocks, "scan_1024_blocks");
    load(fn_scan_add, "scan_1024_add");
    load(fn_count_delim, "count_delim_4k");
    load(fn_compact_delim, "compact_delim_4k");
    load(fn_rec_pod, "extract_records_pod");
    load(fn_rec_devf64, "extract_records_devf64");
    load(fn_rec_vec1, "extract_records_vec_pass1");
    load(fn_geo_pod, "extract_geo_pairs_pod");
    load(fn_geo_devf64, "extract_geo_pairs_devf64");

    // Upload V3's own single-source-of-truth kPow10SigTable (10.4 KiB) once.
    constexpr std::size_t kTblBytes =
        sizeof(rfl::json::internal::numconv::kPow10SigTable);
    d_pow10.reserve(kTblBytes);
    cu_check(cuMemcpyHtoD_v2(
                 d_pow10.ptr, rfl::json::internal::numconv::kPow10SigTable,
                 kTblBytes),
             "upload kPow10SigTable");
    d_schema.reserve(sizeof(moon::wire::DeviceSchema));
    d_fail.reserve(4);
    d_total.reserve(16);

    std::size_t free_b = 0, tot_b = 0;
    cu_check(cuMemGetInfo_v2(&free_b, &tot_b), "cuMemGetInfo_v2");
    setup_ns = ns(t0, Clock::now());
    std::cerr << name << " driver=" << ver << " total=" << tot_b
              << " free=" << free_b << " setup_ns=" << setup_ns << '\n';
  }

  ~DomainDevice() {
    d_pow10.release();
    d_schema.release();
    d_input.release();
    d_blk_counts.release();
    d_blk_offs.release();
    d_blk_sums.release();
    d_blk_sums_offs.release();
    d_total.release();
    d_pos.release();
    d_u64.release();
    d_f64.release();
    d_str.release();
    d_bool.release();
    d_vcnt.release();
    d_voff.release();
    d_vdata.release();
    d_flags.release();
    d_ends.release();
    d_fail.release();
    if (mod) cuModuleUnload(mod);
    if (ctx) cuCtxDestroy_v2(ctx);
  }

  std::size_t peak_bytes() const noexcept {
    return d_pow10.cap + d_schema.cap + d_input.cap + d_blk_counts.cap +
           d_blk_offs.cap + d_blk_sums.cap + d_blk_sums_offs.cap + d_total.cap +
           d_pos.cap + d_u64.cap + d_f64.cap + d_str.cap + d_bool.cap +
           d_vcnt.cap + d_voff.cap + d_vdata.cap + d_flags.cap + d_ends.cap +
           d_fail.cap;
  }

  // Exclusive scan on GPU over `n` u32 elements (`n <= 1,048,576`).
  // Returns total sum (1 u32 readback).
  moon::wire::u32 gpu_exclusive_scan(Ptr d_in, moon::wire::u32 n, Ptr d_out) {
    using moon::wire::u32;
    if (n == 0U) return 0U;
    u32 nb = (n + 1023U) / 1024U;
    if (nb > 1024U) throw std::runtime_error("scan exceeds 1,048,576 elements");
    d_blk_sums.reserve(std::size_t(nb) * 4U);
    d_blk_sums_offs.reserve(std::size_t(nb) * 4U);
    void* a1[] = {&d_in, &n, &d_out, &d_blk_sums.ptr};
    cu_check(cuLaunchKernel(fn_scan_blocks, nb, 1, 1, 256, 1, 1, 0, nullptr, a1,
                            nullptr),
             "scan_1024_blocks");
    void* a2[] = {&d_blk_sums.ptr, &nb, &d_blk_sums_offs.ptr, &d_total.ptr};
    cu_check(cuLaunchKernel(fn_scan_blocks, 1, 1, 1, 256, 1, 1, 0, nullptr, a2,
                            nullptr),
             "scan_1024_blocks_lvl2");
    if (nb > 1U) {
      void* a3[] = {&d_out, &n, &d_blk_sums_offs.ptr};
      cu_check(cuLaunchKernel(fn_scan_add, nb, 1, 1, 256, 1, 1, 0, nullptr, a3,
                              nullptr),
               "scan_1024_add");
    }
    cu_check(cuCtxSynchronize(), "scan sync");
    u32 total = 0;
    cu_check(cuMemcpyDtoH_v2(&total, d_total.ptr, 4), "scan total d2h");
    return total;
  }

  // Compact all byte positions matching `mode` (0='\n', 1='{', 2=GeoJSON `[`).
  // Assumes `d_input` already holds `bytes` input bytes.
  moon::wire::u32 gpu_compact_delims(moon::wire::u32 bytes,
                                     moon::wire::u32 mode) {
    using moon::wire::u32;
    const u32 nb = (bytes + 4095U) / 4096U;
    d_blk_counts.reserve(std::size_t(nb) * 4U);
    d_blk_offs.reserve(std::size_t(nb) * 4U);
    void* cargs[] = {&d_input.ptr, &bytes, &mode, &d_blk_counts.ptr};
    cu_check(cuLaunchKernel(fn_count_delim, nb, 1, 1, 256, 1, 1, 0, nullptr,
                            cargs, nullptr),
             "count_delim_4k");
    const u32 total = gpu_exclusive_scan(d_blk_counts.ptr, nb, d_blk_offs.ptr);
    if (total == 0U) return 0U;
    d_pos.reserve(std::size_t(total) * 4U);
    void* kargs[] = {&d_input.ptr, &bytes, &mode, &d_blk_offs.ptr, &d_pos.ptr};
    cu_check(cuLaunchKernel(fn_compact_delim, nb, 1, 1, 256, 1, 1, 0, nullptr,
                            kargs, nullptr),
             "compact_delim_4k");
    return total;
  }

  // Separate GPU-resident kernel-only timing (called OUTSIDE timed end-to-end
  // loop on the already-uploaded input & schema buffers).
  long long measure_last_resident_ns() {
    using moon::wire::u32;
    const auto a = Clock::now();
    if (last_is_geo) {
      void* fn = last_devf64 ? fn_geo_devf64 : fn_geo_pod;
      void* args[] = {&d_input.ptr,  &last_bytes, &last_n,      &d_pos.ptr,
                      &d_pow10.ptr,  &d_f64.ptr,  &d_flags.ptr, &d_ends.ptr};
      cu_check(cuLaunchKernel(fn, (last_n + 255U) / 256U, 1, 1, 256, 1, 1, 0,
                              nullptr, args, nullptr),
               "resident geo");
    } else {
      cu_check(cuMemsetD32_v2(d_fail.ptr, 0, 1), "resident zero");
      void* fn = last_devf64 ? fn_rec_devf64 : fn_rec_pod;
      void* args[] = {&d_input.ptr,  &last_bytes,  &last_n,   &last_layout,
                      &d_pos.ptr,    &d_schema.ptr,&d_pow10.ptr,
                      &d_u64.ptr,    &d_f64.ptr,   &d_str.ptr,&d_bool.ptr,
                      &d_vcnt.ptr,   &d_fail.ptr};
      cu_check(cuLaunchKernel(fn, (last_n + 255U) / 256U, 1, 1, 256, 1, 1, 0,
                              nullptr, args, nullptr),
               "resident rec");
      if (last_has_vec && last_total_vec > 0U) {
        void* vargs[] = {&d_input.ptr, &last_bytes,  &last_n,
                         &last_layout, &d_pos.ptr,   &d_schema.ptr,
                         &d_pow10.ptr, &d_voff.ptr,  &d_vdata.ptr,
                         &d_fail.ptr};
        cu_check(cuLaunchKernel(fn_rec_vec1, (last_n + 255U) / 256U, 1, 1, 256,
                                1, 1, 0, nullptr, vargs, nullptr),
                 "resident vec1");
      }
    }
    cu_check(cuCtxSynchronize(), "resident sync");
    return ns(a, Clock::now());
  }
};

inline DomainDevice& domain_device() {
  static DomainDevice dev;
  return dev;
}

}  // namespace moon::gpu
