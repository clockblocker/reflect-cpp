#include <spdlog/spdlog.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

#include "lc1/game/session/save.hpp"

using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;

int main(int argc, char** argv) {
  if (argc != 5) {
    std::cerr << "usage: replay seed-dir output-dir world|stair repetitions\n";
    return 2;
  }
  spdlog::set_level(spdlog::level::off);
  const std::filesystem::path destination(argv[2]);
  const std::string_view mode(argv[3]);
  const int count = std::stoi(argv[4]);
  if ((mode != "world" && mode != "stair") || count < 1) return 2;

  auto world = lc1::Save{argv[1]}.data();
  const auto player =
      std::ranges::find(world.characters, 1, &lc1::SerializedCharacter::keyid);
  if (player == world.characters.end()) throw std::runtime_error("no player");
  // LC1 tests/save.cpp, save_round_trip. A one-ULP loss puts the player
  // below the stair. Only the separate regression run changes this value.
  if (mode == "stair") player->y = std::nextafter(2.7F, 3.F);

  // Compare the entire typed world through a second codec outside the timer.
  // Save::read_world sorts each bag before publication. Apply that same
  // ordering only to the reference copy, keeping the timed input untouched.
  auto reference = world;
  for (auto& character : reference.characters) {
    std::ranges::sort(character.bag, {}, &lc1::SerializedResourceStack::keyid);
  }
  const auto expected = rfl::json::write(reference);
  const auto bits = [](float x) { return std::bit_cast<std::uint32_t>(x); };
  for (int i = 0; i < count; ++i) {
    const auto start = Clock::now();
    lc1::Save::write(destination, world);
    const auto written = Clock::now();
    const lc1::Save restored{destination};
    const auto loaded = Clock::now();
    const auto height = restored.characters().at(1).y;
    const auto actual = rfl::json::write(restored.data());
    std::cout << Milliseconds(written - start).count() << ' '
              << Milliseconds(loaded - written).count() << ' '
              << world.characters.size() << ' ' << world.parties.size() << ' '
              << bits(player->y) << ' ' << bits(height) << ' '
              << (expected == actual) << '\n';
  }
}
