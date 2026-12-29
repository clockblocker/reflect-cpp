// One host-to-host read. Output checks and destruction are outside the clock.
#include <rfl/json/read.hpp>

#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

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

// Match the independently generated Python oracle. No object padding or
// pointers.
struct Check {
  U64 hash = 14695981039346656037ULL;
  U64 rows = 0;
  void byte(unsigned char b) { hash = (hash ^ b) * 1099511628211ULL; }
  void number(U64 x) {
    for (int i = 0; i < 8; ++i, x >>= 8)
      byte(static_cast<unsigned char>(x));
  }
  void text(const std::string &s) {
    number(s.size());
    for (unsigned char c : s)
      byte(c);
  }
  void real(double x) { number(std::bit_cast<U64>(x)); }
  void add(const Point &p) {
    real(p[0]);
    real(p[1]);
    ++rows;
  }
  void add(const Collection &data) {
    text(data.type);
    number(data.features.size());
    for (const auto &f : data.features) {
      text(f.type);
      text(f.properties.name);
      text(f.geometry.type);
      number(f.geometry.coordinates.size());
      for (const auto &ring : f.geometry.coordinates) {
        number(ring.size());
        for (const auto &p : ring)
          add(p);
      }
    }
  }
  void add(const Particle &p) {
    number(p.id);
    for (double v : p.position)
      real(v);
    for (double v : p.velocity)
      real(v);
    real(p.mass);
    ++rows;
  }
  void add(const Trade &t) {
    number(t.ts_ns);
    text(t.symbol);
    number(t.price_ticks);
    number(t.quantity);
    byte(t.buy);
    ++rows;
  }
  void add(const Event &e) {
    number(e.id);
    text(e.service);
    text(e.message);
    byte(e.ok);
    ++rows;
  }
  void add(const Example &e) {
    number(e.id);
    number(e.tokens.size());
    for (auto v : e.tokens)
      number(v);
    number(e.label);
    ++rows;
  }
  template <class T> void add(const std::vector<T> &values) {
    for (const auto &value : values)
      add(value);
  }
};

template <class T> T decode(std::string_view input) {
  auto result = rfl::json::read<T>(input);
  if (!result)
    throw std::runtime_error(result.error().what());
  return std::move(*result);
}

template <class T> std::vector<T> lines(std::string_view input) {
  std::vector<T> out;
  while (!input.empty()) {
    const auto end = input.find('\n');
    out.emplace_back(decode<T>(input.substr(0, end)));
    if (end == input.npos)
      break;
    input.remove_prefix(end + 1);
  }
  return out;
}

// A partition owns each line whose first byte lies inside it. The timed result
// is an ordered set of owning shards, with no second copy to flatten them.
template <class T>
std::vector<std::vector<T>> shards(std::string_view bytes, unsigned workers) {
  if (bytes.empty())
    throw std::runtime_error("empty JSONL");
  std::vector<std::vector<T>> out;
  if (workers == 1) {
    out.push_back(lines<T>(bytes));
    return out;
  }
  std::vector<std::future<std::vector<T>>> jobs;
  std::size_t start = 0;
  for (unsigned i = 1; i <= workers && start < bytes.size(); ++i) {
    auto cut = bytes.size() * i / workers;
    if (cut <= start)
      continue;
    if (bytes[cut - 1] != '\n') {
      const auto nl = bytes.find('\n', cut);
      cut = nl == bytes.npos ? bytes.size() : nl + 1;
    }
    jobs.push_back(std::async(std::launch::async, lines<T>,
                              bytes.substr(start, cut - start)));
    start = cut;
  }
  for (auto &job : jobs)
    out.push_back(job.get());
  return out;
}

unsigned count(std::string_view arg, unsigned min, unsigned max) {
  unsigned n = 0;
  const auto [p, ec] = std::from_chars(arg.data(), arg.data() + arg.size(), n);
  if (ec != std::errc{} || p != arg.data() + arg.size() || n < min || n > max)
    throw std::runtime_error("invalid count");
  return n;
}

int main(int argc, char **argv) try {
  if (argc != 5)
    throw std::runtime_error("usage: cpu CASE PATH WARMUPS ROUNDS");
  const std::string_view name = argv[1];
  const unsigned warmups = count(argv[3], 0, 1000),
                 rounds = count(argv[4], 1, 10000);
  const char *env = std::getenv("JSON_GPU_THREADS");
  const unsigned workers = env ? count(env, 1, 256) : 1;
  std::ifstream file(argv[2], std::ios::binary | std::ios::ate);
  if (!file || file.tellg() <= 0)
    throw std::runtime_error("missing or empty input");
  std::string bytes(static_cast<std::size_t>(file.tellg()), '\0');
  if (!file.seekg(0).read(bytes.data(), bytes.size()))
    throw std::runtime_error("short read");

  auto measure = [&](auto read) {
    using Clock = std::chrono::steady_clock;
    std::vector<std::int64_t> times;
    Check expected;
    for (unsigned i = 0; i < warmups + rounds; ++i) {
      const auto start = Clock::now();
      auto result = read();
      const auto end = Clock::now();
      Check current;
      current.add(result);
      if (i && (expected.hash != current.hash || expected.rows != current.rows))
        throw std::runtime_error("inconsistent results");
      expected = current;
      if (i >= warmups)
        times.push_back(
            std::chrono::duration_cast<std::chrono::nanoseconds>(end - start)
                .count());
    }
    std::cout << R"({"case":")" << name << R"(","rows":)" << expected.rows
              << R"(,"digest":")" << std::hex << std::setfill('0')
              << std::setw(16) << expected.hash << std::dec
              << R"(","samples_ns":[)";
    for (unsigned i = 0; i < rounds; ++i)
      std::cout << (i ? "," : "") << times[i];
    std::cout << "]}\n";
  };
  if (name == "geojson")
    measure([&] { return decode<Collection>(bytes); });
  else if (name == "pairs")
    measure([&] { return decode<std::vector<Point>>(bytes); });
  else if (name == "simulation")
    measure([&] { return decode<std::vector<Particle>>(bytes); });
  else if (name == "market")
    measure([&] { return shards<Trade>(bytes, workers); });
  else if (name == "logs")
    measure([&] { return shards<Event>(bytes, workers); });
  else if (name == "ml")
    measure([&] { return shards<Example>(bytes, workers); });
  else
    throw std::runtime_error("unknown case");
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 2;
}
