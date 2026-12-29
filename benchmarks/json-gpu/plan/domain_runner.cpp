// External runner implementing the `benchmarks/json-gpu/run.py` contract across
// ALL FIVE real domain workloads (`geojson`, `simulation`, `market`, `logs`,
// `ml`) using our reflection-driven `ReflectPlan<T>` executor on:
//   - `gpu-refl`   (RTX 3070, Mode B device Eisel-Lemire + host fallback)
//   - `gpu-pod`    (RTX 3070, Mode A DecPod + host V3 numconv)
//   - `gpu-pinned` (RTX 3070, Mode B + pinned staging buffers)
//   - `cpu-plan-1` (common ReflectPlan on 1 CPU core, zero GPU)
//   - `cpu-plan-4` (common ReflectPlan on 4 physical CPU cores, zero GPU)
// Strictly no silent CPU fallback for GPU labels: if the GPU declines on valid
// JSON it exits 77 with reason; on malformed JSON it exits 2.

#include "domain_exec.hpp"

#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace moon::domain;
namespace jd = rfl::json::detail;
using Clock = std::chrono::steady_clock;

namespace {

unsigned parse_count(std::string_view s, unsigned lo, unsigned hi) {
  unsigned n = 0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
  if (ec != std::errc{} || p != s.data() + s.size() || n < lo || n > hi) {
    throw std::runtime_error("invalid count");
  }
  return n;
}

// Strict validator for exit code distinction on decline (2 = malformed, 77 = valid unsupported).
bool is_valid_json_or_jsonl(std::string_view input, bool is_jsonl) {
  if (!is_jsonl) {
    jd::ScanErrorInfo err{};
    return jd::scan_syntax_only(input, rfl::json::read_default, err);
  }
  if (input.empty()) return false;
  while (!input.empty()) {
    const auto nl = input.find('\n');
    const auto line = input.substr(0, nl);
    jd::ScanErrorInfo err{};
    if (!jd::scan_syntax_only(line, rfl::json::read_default, err)) return false;
    if (nl == input.npos) break;
    input.remove_prefix(nl + 1U);
  }
  return true;
}

template <class ResultT, class RunFn>
int run_case(std::string_view case_name, std::string_view input, bool is_jsonl,
             unsigned warmups, unsigned rounds, bool record_gpu_stages,
             RunFn&& run_once) {
  std::vector<long long> samples;
  std::map<std::string, std::vector<long long>> stages;
  DigestCheck expected;
  std::size_t peak_dev = 0;
  std::size_t last_host_fallbacks = 0;

  for (unsigned i = 0; i < warmups + rounds; ++i) {
    ResultT out{};
    RunStats st{};
    const auto a = Clock::now();
    const bool ok = run_once(out, st);
    const auto b = Clock::now();
    if (!ok) {
      if (!is_valid_json_or_jsonl(input, is_jsonl)) {
        std::cerr << "malformed JSON input\n";
        return 2;
      }
      std::cerr << "valid JSON outside reflection-plan fast layout\n";
      return 77;
    }
    DigestCheck cur;
    cur.add(out);
    if (i > 0U && (cur.hash != expected.hash || cur.rows != expected.rows)) {
      throw std::runtime_error("unstable digest across rounds");
    }
    expected = cur;
    peak_dev = st.peak_device_bytes;
    last_host_fallbacks = st.host_conv_fallbacks;
    if (i < warmups) continue;
    const long long elapsed =
        std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count();
    samples.push_back(elapsed);
    if (record_gpu_stages) {
      stages["h2d"].push_back(st.h2d);
      stages["kernel"].push_back(st.kernel);
      stages["d2h"].push_back(st.d2h);
      stages["host_remaining"].push_back(
          std::max<long long>(0, elapsed - st.h2d - st.kernel - st.d2h));
      if (st.csr_ready_ns > 0) stages["csr_ready"].push_back(st.csr_ready_ns);
    }
  }
#ifdef WITH_DOMAIN_GPU
  if (record_gpu_stages) {
    auto& dev = moon::gpu::domain_device();
    for (unsigned i = 0; i < rounds; ++i) {
      stages["resident"].push_back(dev.measure_last_resident_ns());
    }
  }
#endif
  if (last_host_fallbacks > 0) {
    std::cerr << "host_conv_fallbacks=" << last_host_fallbacks << '\n';
  }
  auto print_vec = [](const auto& v) {
    std::cout << '[';
    for (std::size_t i = 0; i < v.size(); ++i)
      std::cout << (i ? "," : "") << v[i];
    std::cout << ']';
  };
  std::cout << R"({"case":")" << case_name << R"(","rows":)" << expected.rows
            << R"(,"digest":")" << std::hex << std::setfill('0')
            << std::setw(16) << expected.hash << std::dec
            << R"(","peak_device_bytes":)" << peak_dev << R"(,"samples_ns":)";
  print_vec(samples);
  if (!stages.empty()) {
    std::cout << R"(,"stages_ns":{)";
    bool first = true;
    for (const auto& [k, v] : stages) {
      std::cout << (first ? "" : ",") << '"' << k << "\":";
      print_vec(v);
      first = false;
    }
    std::cout << '}';
  }
  std::cout << "}\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc != 5) {
    throw std::runtime_error("usage: RUNNER CASE INPUT_PATH WARMUPS ROUNDS");
  }
  const std::string_view case_name = argv[1];
  const unsigned warmups = parse_count(argv[3], 0, 1000);
  const unsigned rounds = parse_count(argv[4], 1, 10000);

  std::ifstream file(argv[2], std::ios::binary | std::ios::ate);
  if (!file || file.tellg() <= 0) {
    throw std::runtime_error("missing or empty input");
  }
  std::string input(static_cast<std::size_t>(file.tellg()), '\0');
  if (!file.seekg(0).read(input.data(), input.size())) {
    throw std::runtime_error("short read");
  }

  const std::string exe = std::filesystem::path(argv[0]).filename().string();
  ExecMode mode = ExecMode::Cpu1;
#ifdef WITH_DOMAIN_GPU
  if (exe == "gpu-pod") mode = ExecMode::GpuPod;
  else if (exe == "gpu-pinned") mode = ExecMode::GpuPinned;
  else mode = ExecMode::GpuDevF64;
  (void)moon::gpu::domain_device();
  const bool gpu_stages = true;
#else
  mode = (exe == "cpu-plan-4") ? ExecMode::Cpu4 : ExecMode::Cpu1;
  if (mode == ExecMode::Cpu1) moon::mc::WarmPool::pin_current(6);
  else (void)cpu_pool4();
  const bool gpu_stages = false;
#endif

  auto dispatch_records = [&]<class T>(bool is_array) -> int {
    return run_case<std::vector<T>>(
        case_name, input, !is_array, warmups, rounds, gpu_stages,
        [&](std::vector<T>& out, RunStats& st) -> bool {
#ifdef WITH_DOMAIN_GPU
          if (mode == ExecMode::GpuPod) {
            return gpu_extract_records<T, false, false>(input, is_array, out, st);
          }
          if (mode == ExecMode::GpuPinned) {
            return gpu_extract_records<T, true, true>(input, is_array, out, st);
          }
          return gpu_extract_records<T, true, false>(input, is_array, out, st);
#else
          (void)st;
          return cpu_extract_records<T>(input, is_array,
                                        mode == ExecMode::Cpu4 ? 4U : 1U, out);
#endif
        });
  };

  if (case_name == "geojson") {
    return run_case<Collection>(
        case_name, input, false, warmups, rounds, gpu_stages,
        [&](Collection& out, RunStats& st) -> bool {
#ifdef WITH_DOMAIN_GPU
          if (mode == ExecMode::GpuPod) {
            return gpu_extract_geojson<false, false>(input, out, st);
          }
          if (mode == ExecMode::GpuPinned) {
            return gpu_extract_geojson<true, true>(input, out, st);
          }
          return gpu_extract_geojson<true, false>(input, out, st);
#else
          (void)st;
          return cpu_extract_geojson(input, mode == ExecMode::Cpu4 ? 4U : 1U,
                                     out);
#endif
        });
  }
  if (case_name == "simulation") return dispatch_records.operator()<Particle>(true);
  if (case_name == "market") return dispatch_records.operator()<Trade>(false);
  if (case_name == "logs") return dispatch_records.operator()<Event>(false);
  if (case_name == "ml") return dispatch_records.operator()<Example>(false);

  std::cerr << "case " << case_name
            << " handled by dedicated fixed-width pairs runner\n";
  return 77;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 2;
}
