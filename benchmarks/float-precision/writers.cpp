#include <rfl/xml.hpp>
#include <rfl/yaml.hpp>

#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

namespace {
struct Samples {
  std::vector<double> values;
};

void measure(const char* label, const auto& write) {
  const auto start = std::chrono::steady_clock::now();
  const auto text = write();
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto ms = std::chrono::duration<double, std::milli>(elapsed).count();
  std::printf("%s %.3f %zu\n", label, ms, text.size());
}
}  // namespace

int main() {
  std::mt19937_64 gen(814);
  Samples samples;
  samples.values.reserve(200'000);
  for (int i = 0; i < 200'000; ++i) {
    samples.values.push_back(i * 0.25);
  }
  measure("yaml-simple", [&] { return rfl::yaml::write(samples); });
  measure("xml-simple", [&] { return rfl::xml::write(samples); });

  for (auto& value : samples.values) {
    value = 2000 * std::generate_canonical<double, 53>(gen) - 1000;
  }
  measure("yaml-full", [&] { return rfl::yaml::write(samples); });
  measure("xml-full", [&] { return rfl::xml::write(samples); });
}
