#pragma once
#include "wire.hpp"
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
using Clock = std::chrono::steady_clock;
inline long long ns(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count();
}
using Ptr = unsigned long long;
extern "C" {
int cuInit(unsigned);
int cuDeviceGet(int *, int);
int cuDeviceGetName(char *, int, int);
int cuDriverGetVersion(int *);
int cuCtxCreate_v2(void **, unsigned, int);
int cuCtxDestroy_v2(void *);
int cuCtxSynchronize();
int cuModuleLoad(void **, const char *);
int cuModuleGetFunction(void **, void *, const char *);
int cuModuleUnload(void *);
int cuMemAlloc_v2(Ptr *, std::size_t);
int cuMemFree_v2(Ptr);
int cuMemcpyHtoD_v2(Ptr, const void *, std::size_t);
int cuMemcpyDtoH_v2(void *, Ptr, std::size_t);
int cuMemsetD32_v2(Ptr, unsigned, std::size_t);
int cuMemGetInfo_v2(std::size_t *, std::size_t *);
int cuLaunchKernel(void *, unsigned, unsigned, unsigned, unsigned, unsigned,
                   unsigned, unsigned, void *, void **, void **);
int cuGetErrorName(int, const char **);
}
inline void check(int e, const char *call) {
  if (!e)
    return;
  const char *name = nullptr;
  cuGetErrorName(e, &name);
  throw std::runtime_error(std::string(call) + " failed (" + std::to_string(e) +
                           ") " + (name ? name : "unknown"));
}
#define CU(x) check((x), #x)
struct Device {
  void *ctx{}, *mod{}, *pairs{}, *index{};
  Ptr input{}, result{};
  std::unique_ptr<std::byte[]> host;
  std::size_t icap{}, ocap{}, peak{};
  long long h2d{}, kernel{}, d2h{}, issue{}, sync{};
  Device() {
    auto t = Clock::now();
    int id, ver;
    CU(cuInit(0));
    CU(cuDeviceGet(&id, 0));
    CU(cuDriverGetVersion(&ver));
    char name[192]{};
    CU(cuDeviceGetName(name, sizeof name, id));
    CU(cuCtxCreate_v2(&ctx, 0, id));
    auto path = std::filesystem::canonical("/proc/self/exe").parent_path() /
                "device.ptx";
    CU(cuModuleLoad(&mod, path.c_str()));
    CU(cuModuleGetFunction(&pairs, mod, "extract"));
    CU(cuModuleGetFunction(&index, mod, "index_json"));
    std::size_t free, total;
    CU(cuMemGetInfo_v2(&free, &total));
    std::cerr << name << " driver=" << ver << " total=" << total
              << " free=" << free << " setup_ns=" << ns(t, Clock::now())
              << "\n";
  }
  Device(const Device &) = delete;
  ~Device() {
    if (input)
      cuMemFree_v2(input);
    if (result)
      cuMemFree_v2(result);
    cuModuleUnload(mod);
    cuCtxDestroy_v2(ctx);
  }
  static std::size_t output(bool ix, unsigned count) {
    return ix ? sizeof(Masks) * ((count + 31) / 32) : sizeof(Micro) * count + 4;
  }
  void reserve(std::size_t bytes, std::size_t out) {
    if (bytes > icap) {
      if (input)
        CU(cuMemFree_v2(input));
      input = 0;
      CU(cuMemAlloc_v2(&input, bytes));
      icap = bytes;
    }
    if (out > ocap) {
      if (result)
        CU(cuMemFree_v2(result));
      result = 0;
      CU(cuMemAlloc_v2(&result, out));
      host = std::make_unique_for_overwrite<std::byte[]>(out);
      ocap = out;
    }
    peak = icap + ocap;
  }
  void launch(bool ix, unsigned count) {
    if (!ix)
      CU(cuMemsetD32_v2(result + sizeof(Micro) * count, 0, 1));
    void *args[] = {&input, &count, &result};
    CU(cuLaunchKernel(ix ? index : pairs, (count + 255) / 256, 1, 1, 256, 1, 1,
                      0, nullptr, args, nullptr));
  }
  void run(std::string_view s, bool ix, unsigned count) {
    auto out = output(ix, count);
    reserve(s.size(), out);
    auto a = Clock::now();
    CU(cuMemcpyHtoD_v2(input, s.data(), s.size()));
    auto b = Clock::now();
    launch(ix, count);
    auto c = Clock::now();
    CU(cuCtxSynchronize());
    auto d = Clock::now();
    CU(cuMemcpyDtoH_v2(host.get(), result, out));
    auto e = Clock::now();
    h2d = ns(a, b);
    issue = ns(b, c);
    sync = ns(c, d);
    kernel = ns(b, d);
    d2h = ns(d, e);
  }
};
inline Device &device() {
  static Device d;
  return d;
}
#undef CU
