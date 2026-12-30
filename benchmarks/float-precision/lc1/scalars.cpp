#include <cmath>
#include <concepts>
#include <format>
#include <iostream>
#include <limits>
#include <rfl/Generic.hpp>
#include <rfl/yaml.hpp>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#ifdef USE_LC1_WRITER
#include "lc1_writer.hpp"
#else
using SaveWriter = rfl::yaml::Writer;
#endif

bool same(double x, double y) {
  return (std::isnan(x) && std::isnan(y)) ||
         (x == y && std::signbit(x) == std::signbit(y));
}

int main() {
  using Limits = std::numeric_limits<double>;
  int failures = 0;
  for (double x : {0., -0., 42., 1.5, 1e-7, 1e20, Limits::denorm_min(),
                   Limits::infinity(), -Limits::infinity(), Limits::quiet_NaN()}) {
    // LC1 overrides array and object insertion, leaving root scalars alone.
    auto out = rfl::Ref<YAML::Emitter>::make();
    SaveWriter writer(out);
    auto array = writer.array_as_root(1);
    writer.add_value_to_array(x, &array);
    writer.end_array(&array);
    const std::string text(out->c_str());
    const auto typed = rfl::yaml::read<std::vector<double>>(text);
    const auto generic = rfl::yaml::read<std::vector<rfl::Generic>>(text);
    const bool typed_ok = typed && typed->size() == 1 && same(x, typed->front());
    const auto number = generic && generic->size() == 1
                            ? std::get_if<double>(&generic->front().get())
                            : nullptr;
    const bool generic_ok = number && same(x, *number);
    std::cout << std::format("{} -> {}  typed={}  generic={}\n", x, text,
                             typed_ok, generic_ok);
    if (!typed_ok || !generic_ok) ++failures;
  }
  std::cout << failures << " of 10 cases failed\n";
  return failures != 0;
}
