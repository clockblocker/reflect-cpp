// Optional adapter for the moonshot CUDA classifier. Both sides return the
// same three raw bitmaps. Neither side parses or validates JSON in this test.
#include "driver.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>

#ifdef __AVX2__
#include <immintrin.h>
#endif

using MaskBuffer = std::vector<Masks>;

Masks scalar(std::string_view word) {
  Masks m{};
  for (unsigned i = 0; i < word.size(); ++i) {
    switch (word[i]) {
    case '[':
    case ']':
    case '{':
    case '}':
    case ',':
    case ':':
      m.punctuation |= 1U << i;
      break;
    case '"':
      m.quotes |= 1U << i;
      break;
    case '\\':
      m.slashes |= 1U << i;
      break;
    }
  }
  return m;
}

void classify(std::string_view text, MaskBuffer &out) {
  std::size_t i = 0;
#ifdef __AVX2__
  for (; i + 32 <= text.size(); i += 32) {
    const auto bytes =
        _mm256_loadu_si256(reinterpret_cast<const __m256i *>(text.data() + i));
    auto match = [&](char ch) {
      return static_cast<unsigned>(
          _mm256_movemask_epi8(_mm256_cmpeq_epi8(bytes, _mm256_set1_epi8(ch))));
    };
    out[i / 32] = {match('[') | match(']') | match('{') | match('}') |
                       match(',') | match(':'),
                   match('"'), match('\\')};
  }
#endif
  for (; i < text.size(); i += 32)
    out[i / 32] = scalar(text.substr(i, 32));
}

int main(int argc, char **argv) try {
  if (argc != 4)
    throw std::runtime_error("usage: masks PATH WARMUPS ROUNDS");
  std::ifstream file(argv[1], std::ios::binary | std::ios::ate);
  if (!file || file.tellg() <= 0 ||
      file.tellg() > std::numeric_limits<unsigned>::max() - 255u)
    throw std::runtime_error(
        "expected a nonempty file below the 32-bit launch limit");
  std::string input(static_cast<std::size_t>(file.tellg()), '\0');
  if (!file.seekg(0).read(input.data(), input.size()))
    throw std::runtime_error("short read");

  const int warmups = std::stoi(argv[2]), rounds = std::stoi(argv[3]);
  auto &gpu = device();
  unsigned n = static_cast<unsigned>(input.size());
  auto size = Device::output(true, n);
  gpu.reserve(n, size);
  MaskBuffer reference(size / sizeof(Masks)), cpu(reference.size());
  for (std::size_t i = 0; i < n; i += 32)
    reference[i / 32] = scalar(std::string_view(input).substr(i, 32));

  for (int i = -warmups; i < rounds; ++i) {
    long long cpu_ns, gpu_ns;
    auto run_cpu = [&] {
      const auto t = Clock::now();
      classify(input, cpu);
      cpu_ns = ns(t, Clock::now());
    };
    auto run_gpu = [&] {
      const auto t = Clock::now();
      gpu.run(input, true, n);
      gpu_ns = ns(t, Clock::now());
    };
    if (i % 2) {
      run_cpu();
      run_gpu();
    } else {
      run_gpu();
      run_cpu();
    }
    if (std::memcmp(cpu.data(), reference.data(), size) ||
        std::memcmp(gpu.host.get(), reference.data(), size))
      throw std::runtime_error("classification mismatch");
    if (i < 0)
      continue;
#ifdef __AVX2__
    constexpr auto isa = "avx2";
#else
    constexpr auto isa = "scalar";
#endif
    std::cout << R"({"cpu":")" << isa << R"(","cpu_ns":)" << cpu_ns
              << R"(,"gpu_ns":)" << gpu_ns << R"(,"h2d_ns":)" << gpu.h2d
              << R"(,"kernel_ns":)" << gpu.kernel << R"(,"d2h_ns":)" << gpu.d2h
              << R"(,"mask_bytes":)" << size << R"(,"device_buffer_bytes":)"
              << gpu.peak << "}\n";
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
