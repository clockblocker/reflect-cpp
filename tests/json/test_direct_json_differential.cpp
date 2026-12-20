#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

#include "test_json_dom.hpp"

namespace test_direct_json_differential {

// Use the same strict flags for the direct reader and the tree reader.
using test_json_dom::read_via_dom;

template <class... Ps, class T>
static std::string write_via_dom(const T& _obj) {
  auto w = rfl::json::Writer();
  rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                       std::remove_cvref_t<T>, rfl::Processors<Ps...>>::
      write(w, _obj, typename rfl::parsing::Parent<rfl::json::Writer>::Root{});
  return rfl::json::internal::write_doc_to_string(w.doc(), 0);
}

enum class DiffMode { Alpha = 0, Beta = 1, Gamma = 2 };

struct DiffLeafA {
  int x = 0;
  std::string tag;
};
struct DiffLeafB {
  double val = 0.0;
  bool flag = false;
};

using DiffTU = rfl::TaggedUnion<"kind", DiffLeafA, DiffLeafB>;

struct DiffRichStruct {
  std::int64_t i64 = 0;
  std::uint64_t u64 = 0;
  double dbl = 0.0;
  bool active = false;
  std::string text;
  DiffMode mode = DiffMode::Alpha;
  std::optional<int> opt_int;
  std::optional<std::string> opt_str;
  std::vector<int> nums;
  std::vector<std::array<double, 2>> coords;
  std::map<std::string, int> kv;
  std::variant<int, std::string, DiffLeafA> var{0};
  DiffTU tu{DiffLeafA{1, "a"}};
};

static std::string rand_str(std::mt19937_64& _rng, const std::size_t _max_len) {
  static constexpr const char* kPool[] = {
      "a",           "bc",           "hello_world",     "quote\"here",
      "back\\slash", "line\nbreak",  "tab\tval",        "\x01\x1F",
      "\xC3\xA9",    "\xE4\xB8\xAD", "\xF0\x9F\x98\x80"};
  const std::size_t parts = _rng() % (_max_len + 1U);
  std::string out;
  for (std::size_t i = 0; i < parts; ++i) {
    out += kPool[_rng() % (sizeof(kPool) / sizeof(kPool[0]))];
  }
  return out;
}

static double rand_finite_double(std::mt19937_64& _rng) {
  switch (_rng() % 8U) {
    case 0:
      return 0.0;
    case 1:
      return -0.0;
    case 2:
      return static_cast<double>(static_cast<std::int32_t>(_rng() % 100000U) -
                                 50000);
    case 3:
      return (static_cast<double>(_rng() % 1000000U) - 500000.0) / 1000.0;
    case 4:
      return std::pow(10.0, static_cast<int>(_rng() % 40U) - 20) *
             (1.0 + static_cast<double>(_rng() % 100000U) / 100000.0);
    default: {
      for (;;) {
        const double d = std::bit_cast<double>(_rng());
        if (std::isfinite(d)) return d;
      }
    }
  }
}

static DiffRichStruct make_rand_struct(std::mt19937_64& _rng) {
  DiffRichStruct s{};
  s.i64 = static_cast<std::int64_t>(_rng());
  s.u64 = _rng();
  s.dbl = rand_finite_double(_rng);
  s.active = (_rng() & 1ULL) != 0ULL;
  s.text = rand_str(_rng, 4);
  s.mode = static_cast<DiffMode>(_rng() % 3U);
  if (_rng() & 1ULL) s.opt_int = static_cast<int>(_rng() % 1000U) - 500;
  if (_rng() & 1ULL) s.opt_str = rand_str(_rng, 3);
  const std::size_t n_nums = _rng() % 6U;
  for (std::size_t i = 0; i < n_nums; ++i) {
    s.nums.push_back(static_cast<int>(_rng() % 200000U) - 100000);
  }
  const std::size_t n_coords = _rng() % 4U;
  for (std::size_t i = 0; i < n_coords; ++i) {
    s.coords.push_back({rand_finite_double(_rng), rand_finite_double(_rng)});
  }
  const std::size_t n_kv = _rng() % 5U;
  for (std::size_t i = 0; i < n_kv; ++i) {
    s.kv["k" + std::to_string(_rng() % 12U)] = static_cast<int>(_rng() % 100U);
  }
  switch (_rng() % 3U) {
    case 0:
      s.var = static_cast<int>(_rng() % 500U);
      break;
    case 1:
      s.var = rand_str(_rng, 2);
      break;
    default:
      s.var = DiffLeafA{static_cast<int>(_rng() % 500U), rand_str(_rng, 2)};
      break;
  }
  if (_rng() & 1ULL) {
    s.tu = DiffLeafA{static_cast<int>(_rng() % 100U), rand_str(_rng, 2)};
  } else {
    s.tu = DiffLeafB{rand_finite_double(_rng), (_rng() & 1ULL) != 0ULL};
  }
  return s;
}

TEST(json, direct_differential_rich_structs_vs_dom) {
  std::mt19937_64 rng(0xC0FFEE1234567890ULL);
  for (int iter = 0; iter < 400; ++iter) {
    const DiffRichStruct orig = make_rand_struct(rng);

    const std::string direct_json = rfl::json::write(orig);
    const std::string dom_json = write_via_dom(orig);
    ASSERT_EQ(direct_json, dom_json) << "iter=" << iter;

    auto r_dir = rfl::json::read<DiffRichStruct>(direct_json);
    auto r_yy = read_via_dom<DiffRichStruct>(direct_json);
    ASSERT_TRUE(r_dir.has_value())
        << "iter=" << iter << " err=" << r_dir.error().what();
    ASSERT_TRUE(r_yy.has_value()) << "iter=" << iter;
    EXPECT_EQ(rfl::json::write(*r_dir), rfl::json::write(*r_yy))
        << "compact read mismatch iter=" << iter;

    const std::string pretty_json = rfl::json::write(orig, rfl::json::pretty);
    auto rp_dir = rfl::json::read<DiffRichStruct>(pretty_json);
    ASSERT_TRUE(rp_dir.has_value()) << "pretty iter=" << iter;
    EXPECT_EQ(rfl::json::write(*rp_dir), direct_json);

    // Shuffled key order + injected unknown fields parity.
    std::vector<std::string> members;
    std::size_t pos = 1;
    while (pos < direct_json.size() && direct_json[pos] != '}') {
      const std::size_t start = pos;
      int depth = 0;
      bool in_str = false;
      bool esc = false;
      while (pos < direct_json.size()) {
        const char ch = direct_json[pos];
        if (in_str) {
          if (esc)
            esc = false;
          else if (ch == '\\')
            esc = true;
          else if (ch == '"')
            in_str = false;
        } else {
          if (ch == '"')
            in_str = true;
          else if (ch == '{' || ch == '[')
            ++depth;
          else if (ch == '}' || ch == ']') {
            if (depth == 0) break;
            --depth;
          } else if (ch == ',' && depth == 0) {
            break;
          }
        }
        ++pos;
      }
      members.push_back(direct_json.substr(start, pos - start));
      if (pos < direct_json.size() && direct_json[pos] == ',') ++pos;
    }
    members.push_back("\"__ignored_extra\":" + std::to_string(iter));
    std::shuffle(members.begin(), members.end(), rng);
    std::string shuf_json = "{";
    for (std::size_t m = 0; m < members.size(); ++m) {
      if (m > 0) shuf_json.push_back(',');
      shuf_json += members[m];
    }
    shuf_json.push_back('}');
    auto rs_dir = rfl::json::read<DiffRichStruct>(shuf_json);
    auto rs_yy = read_via_dom<DiffRichStruct>(shuf_json);
    ASSERT_TRUE(rs_dir.has_value() && rs_yy.has_value())
        << "shuf iter=" << iter;
    EXPECT_EQ(rfl::json::write(*rs_dir), rfl::json::write(*rs_yy));
  }
}

TEST(json, direct_differential_floats_neg_zero_and_bom_vs_dom) {
  std::mt19937_64 rng(0xFEEDFACE87654321ULL);

  for (int i = 0; i < 2000; ++i) {
    const double d = rand_finite_double(rng);
    ASSERT_EQ(rfl::json::write(d), write_via_dom(d)) << "double i=" << i;
  }
  for (int i = 0; i < 500; ++i) {
    const float f = std::bit_cast<float>(static_cast<std::uint32_t>(rng()));
    if (!std::isfinite(f)) continue;
    ASSERT_EQ(rfl::json::write(f), write_via_dom(f)) << "float i=" << i;
  }

  // Exact yyjson 0.12.0 signbit parity on bare "-0" vs "-0.0" / "-0e0" /
  // "-0E0".
  for (const char* tok : {"-0", "-0.0", "-0e0", "-0E0", "-0.00"}) {
    const auto d_dir = rfl::json::read<double>(tok);
    const auto d_yy = read_via_dom<double>(tok);
    ASSERT_TRUE(d_dir.has_value() && d_yy.has_value()) << tok;
    EXPECT_EQ(std::signbit(*d_dir), std::signbit(*d_yy)) << "double " << tok;
    EXPECT_EQ(rfl::json::write(*d_dir), write_via_dom(*d_yy)) << tok;

    const auto f_dir = rfl::json::read<float>(tok);
    const auto f_yy = read_via_dom<float>(tok);
    ASSERT_TRUE(f_dir.has_value() && f_yy.has_value()) << tok;
    EXPECT_EQ(std::signbit(*f_dir), std::signbit(*f_yy)) << "float " << tok;

    using VNum = std::variant<std::uint64_t, double>;
    const auto v_dir = rfl::json::read<VNum>(tok);
    const auto v_yy = read_via_dom<VNum>(tok);
    ASSERT_TRUE(v_dir.has_value() && v_yy.has_value()) << tok;
    EXPECT_EQ(v_dir->index(), v_yy->index()) << tok;
    EXPECT_EQ(std::signbit(std::get<double>(*v_dir)),
              std::signbit(std::get<double>(*v_yy)))
        << "variant " << tok;
    EXPECT_EQ(rfl::json::write(*v_dir), write_via_dom(*v_yy)) << tok;
  }

  // UTF-8 BOM rejection parity at default flag == 0.
  const std::string bom_obj = "\xEF\xBB\xBF{\"x\":1,\"tag\":\"a\"}";
  EXPECT_FALSE(rfl::json::read<DiffLeafA>(bom_obj).has_value());
  EXPECT_FALSE(read_via_dom<DiffLeafA>(bom_obj).has_value());
}

TEST(json, direct_differential_malformed_fuzz_vs_dom) {
  std::mt19937_64 rng(0xBADF00D000012345ULL);
  const DiffRichStruct seed = make_rand_struct(rng);
  const std::string base_json = rfl::json::write(seed);

  for (int iter = 0; iter < 500; ++iter) {
    std::string mutated = base_json;
    const std::uint64_t op = rng() % 5U;
    if (op == 0 && !mutated.empty()) {
      mutated.resize(rng() % mutated.size());
    } else if (op == 1 && !mutated.empty()) {
      const std::size_t flips = 1U + (rng() % 3U);
      for (std::size_t f = 0; f < flips; ++f) {
        mutated[rng() % mutated.size()] = static_cast<char>(rng() & 0xFFU);
      }
    } else if (op == 2 && !mutated.empty()) {
      static constexpr const char* kTokens[] = {
          "\\uD800", "1e9999", "\"",   "{",    "]",
          ",",       "null",   "true", "\x80", "99999999999999999999999"};
      mutated.insert(rng() % mutated.size(),
                     kTokens[rng() % (sizeof(kTokens) / sizeof(kTokens[0]))]);
    } else if (op == 3) {
      mutated += (rng() & 1ULL) ? " trailing" : ",{}";
    } else {
      mutated.resize(1U + (rng() % 48U));
      for (char& c : mutated) {
        static constexpr char kChars[] =
            "{}[]\":,0123456789-.eE\\utrnfa \x01\x80";
        c = kChars[rng() % (sizeof(kChars) - 1U)];
      }
    }

    const auto s_dir = rfl::json::read<DiffRichStruct>(mutated);
    const auto s_yy = read_via_dom<DiffRichStruct>(mutated);
    EXPECT_EQ(s_dir.has_value(), s_yy.has_value())
        << "struct fuzz iter=" << iter;

    const auto s_nef_dir =
        rfl::json::read<DiffRichStruct, rfl::NoExtraFields>(mutated);
    const auto s_nef_yy =
        read_via_dom<DiffRichStruct, rfl::NoExtraFields>(mutated);
    EXPECT_EQ(s_nef_dir.has_value(), s_nef_yy.has_value())
        << "NoExtraFields fuzz iter=" << iter;
  }
}

}  // namespace test_direct_json_differential
