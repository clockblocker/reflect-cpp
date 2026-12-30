// Compile once per candidate against its own reflect-cpp headers.
#ifdef LC1_FORMAT
#include <format>
#else
#include <rfl/internal/float_to_string.hpp>
#endif

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {
// Select the same conversion for both the timed loop and the bit check.
template <class T>
std::string convert(T value) {
#ifdef LC1_FORMAT
  return std::format("{}", value);
#elif defined(COMPACT_YAML)
  return rfl::internal::float_to_string<T, false>(value);
#else
  return rfl::internal::float_to_string(value);
#endif
}

template <class T, class UInt>
bool check(std::mt19937_64& gen) {
  std::size_t finite = 0, wrong = 0, subnormals = 0, normal_errors = 0;
  for (int i = 0; i < 1'000'000; ++i) {
    const auto x = std::bit_cast<T>(static_cast<UInt>(gen()));
    if (!std::isfinite(x)) continue;
    ++finite;
    if (std::fpclassify(x) == FP_SUBNORMAL) ++subnormals;
    const auto text = convert(x);
    char* end = nullptr;
    T result;
    if constexpr (std::is_same_v<T, float>) {
      result = std::strtof(text.c_str(), &end);
    } else {
      result = std::strtod(text.c_str(), &end);
    }
    if (end == text.c_str() || end != text.c_str() + text.size() ||
        std::bit_cast<UInt>(x) != std::bit_cast<UInt>(result)) {
      if (++wrong <= 2) {
        std::printf("failure %.17g -> %s\n", static_cast<double>(x), text.c_str());
      }
      if (std::isnormal(x)) ++normal_errors;
    }
  }
  std::printf("bits %zu finite %zu subnormals %zu wrong %zu normal_errors %zu\n",
              sizeof(T) * 8, finite, subnormals, wrong, normal_errors);
  return wrong == 0;
}

void measure(const char* label, const auto& generate) {
  std::vector<double> data;
  data.reserve(200'000);
  for (int i = 0; i < 200'000; ++i) data.push_back(generate(i));
  const auto start = std::chrono::steady_clock::now();
  std::size_t bytes = 0;
  for (const double x : data) bytes += convert(x).size();
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto ms = std::chrono::duration<double, std::milli>(elapsed).count();
  std::printf("%s %.3f %zu\n", label, ms, bytes);
}
}  // namespace

int main(int argc, char** argv) {
  std::mt19937_64 gen(814);
  if (argc == 2 && std::string_view(argv[1]) == "--check") {
    const bool floats = check<float, std::uint32_t>(gen);
    const bool doubles = check<double, std::uint64_t>(gen);
    return floats && doubles ? 0 : 1;
  }
  if (argc != 1) {
    std::fprintf(stderr, "Usage: %s [--check]\n", argv[0]);
    return 2;
  }
  auto random = [&] { return std::generate_canonical<double, 53>(gen); };
  measure("simple", [](int i) { return i * 0.25; });
  measure("full", [&](int) { return 2000 * random() - 1000; });
  measure("tiny", [&](int) { return std::pow(10., -300. + 293. * random()); });
  measure("huge", [&](int) { return std::pow(10., 100. + 200. * random()); });
}
