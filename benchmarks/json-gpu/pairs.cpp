// Matched controls for only the generator's fixed-width coordinate layout.
// The CPU and GPU both return exact decimal significands to the same converter.
#include "cuda/wire.hpp"
#include <array>
#include <bit>
#include <cfenv>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <rfl/json/internal/numconv.hpp>
#include <stdexcept>
#include <vector>
using Point = std::array<double, 2>;
using Rows = std::vector<Point>;
#ifdef WITH_GPU
#include "cuda/driver.hpp"
#else
#include <immintrin.h>
// Check every byte (including separators). The two overlapping 16-byte
// loads stay inside a single 24-byte row even on the last iteration.
template <int offset, bool last>
inline __m128i digit_block(const char *p, bool &ok) {
  constexpr auto tables = [] {
    std::array<unsigned char, 32> a{};
    for (int i = 0; i < 16; ++i) {
      auto c = last && offset + i == 23 ? ']' : pattern(offset + i);
      a[i] = c == 'd' ? '0' : c;
      a[i + 16] = c == 'd' ? 9 : 0;
    }
    return a;
  }();
  auto read = [](const void *q) {
    return _mm_loadu_si128(static_cast<const __m128i *>(q));
  };
  auto digits = _mm_sub_epi8(read(p + offset), read(tables.data()));
  auto bad = _mm_subs_epu8(digits, read(tables.data() + 16));
  ok &= _mm_testz_si128(bad, bad);
  return digits;
}
template <bool last> inline bool simd_decode(const char *p, Micro &out) {
  bool ok = p[2] != '0' && p[13] != '0';
  auto lo = digit_block<0, false>(p, ok);
  auto hi = digit_block<8, last>(p, ok);
  auto x = _mm_shuffle_epi8(lo, _mm_setr_epi8(3, 4, 6, 7, 8, 9, 10, 11, -1, -1,
                                              -1, -1, -1, -1, -1, -1));
  auto y = _mm_shuffle_epi8(hi, _mm_setr_epi8(5, 6, 8, 9, 10, 11, 12, 13, -1,
                                              -1, -1, -1, -1, -1, -1, -1));
  auto pairs =
      _mm_maddubs_epi16(_mm_unpacklo_epi64(x, y), _mm_set1_epi16(0x010a));
  auto quads = _mm_madd_epi16(pairs, _mm_set1_epi32(0x00010064));
  auto tens = _mm_mullo_epi32(quads, _mm_set1_epi32(10000));
  auto eight = _mm_add_epi32(tens, _mm_srli_si128(quads, 4));
  out = {unsigned(p[2] - '0') * 100000000u + unsigned(_mm_cvtsi128_si32(eight)),
         unsigned(_mm_extract_epi32(eight, 2))};
  return ok;
}

#endif

void materialize(Micro v, Rows &dst) {
  Point pair;
  using rfl::json::internal::numconv::clinger_fp;
  if (!clinger_fp(v.x, -6, true, pair[0]) ||
      !clinger_fp(v.y, -6, false, pair[1]))
    throw std::runtime_error("unexpected conversion failure");
  dst.push_back(pair);
}

bool extract(std::string_view s, Rows &dst) {
  if (s.size() < stride + 1 || (s.size() - 1) % stride || s[0] != '[')
    return false;
  const unsigned n = (s.size() - 1) / stride;
  dst.reserve(n);
#ifdef WITH_GPU
  auto &d = device();
  d.run(s, false, n);
  unsigned bad;
  std::memcpy(&bad, d.host.get() + sizeof(Micro) * n, 4);
  if (bad)
    return false;
  for (unsigned i = 0; i < n; ++i) {
    Micro v;
    std::memcpy(&v, d.host.get() + i * sizeof v, sizeof v);
    materialize(v, dst);
  }
#else
  const char *p = s.data() + 1;
  for (unsigned i = 1; i < n; ++i, p += stride) {
    Micro v;
    if (!simd_decode<false>(p, v))
      return false;
    materialize(v, dst);
  }
  Micro last;
  if (!simd_decode<true>(p, last))
    return false;
  materialize(last, dst);
#endif
  return true;
}

int main(int argc, char **argv) try {
  if (argc != 5)
    throw std::runtime_error("usage: pairs CASE PATH WARMUPS ROUNDS");
  if (std::string_view(argv[1]) != "pairs" ||
      std::fegetround() != FE_TONEAREST) {
    std::cerr << "requires compact pairs and round-to-nearest\n";
    return 77;
  }
  const int warmups = std::stoi(argv[3]), rounds = std::stoi(argv[4]);
  std::ifstream file(argv[2], std::ios::binary | std::ios::ate);
  if (!file || file.tellg() <= 0)
    throw std::runtime_error("missing or empty input");
  if (file.tellg() > 0x3fffffff) {
    std::cerr << "fixed-layout control requires <1 GiB\n";
    return 77;
  }
  std::string input(static_cast<std::size_t>(file.tellg()), '\0');
  if (!file.seekg(0).read(input.data(), input.size()))
    throw std::runtime_error("short read");

  std::vector<long long> samples;
  std::map<std::string, std::vector<long long>> stages;
  std::uint64_t digest = 0;
  std::size_t rows = 0, peak = 0;
  using Timer = std::chrono::steady_clock;
#ifdef WITH_GPU
  auto &gpu = device();
  gpu.reserve(input.size(), Device::output(false, (input.size() - 1) / stride));
#endif
  for (int i = -warmups; i < rounds; ++i) {
    const auto start = Timer::now();
    Rows out;
    if (!extract(input, out)) {
      std::cerr << "invalid compact pair data\n";
      return 2;
    }
    const auto end = Timer::now();
    std::uint64_t h = 14695981039346656037ULL;
    for (const auto &row : out)
      for (double v : row) {
        auto bits = std::bit_cast<std::uint64_t>(v);
        for (int k = 0; k < 8; ++k, bits >>= 8)
          h = (h ^ (bits & 255)) * 1099511628211ULL;
      }
    if (i != -warmups && (h != digest || rows != out.size()))
      throw std::runtime_error("unstable output");
    digest = h;
    rows = out.size();
    if (i < 0)
      continue;
    samples.push_back(
        std::chrono::duration_cast<std::chrono::nanoseconds>(end - start)
            .count());
#ifdef WITH_GPU
    peak = gpu.peak;
    stages["h2d"].push_back(gpu.h2d);
    stages["kernel"].push_back(gpu.kernel);
    stages["d2h"].push_back(gpu.d2h);
    stages["host_remaining"].push_back(samples.back() - gpu.h2d - gpu.kernel -
                                       gpu.d2h);
#endif
  }
  auto print = [](const auto &v) {
    std::cout << '[';
    for (std::size_t i = 0; i < v.size(); ++i)
      std::cout << (i ? "," : "") << v[i];
    std::cout << ']';
  };
  std::cout << R"({"case":"pairs","rows":)" << rows << R"(,"digest":")"
            << std::hex << std::setfill('0') << std::setw(16) << digest
            << std::dec << R"(","peak_device_bytes":)" << peak
            << R"(,"samples_ns":)";
  print(samples);
  std::cout << R"(,"stages_ns":{)";
  bool first = true;
  for (auto &[key, v] : stages) {
    std::cout << (first ? "" : ",") << '"' << key << "\":";
    print(v);
    first = false;
  }
  std::cout << "}}\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
