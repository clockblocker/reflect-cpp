#if __has_include(<rfl/json/internal/DirectGeneric.hpp>)

#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <rfl.hpp>
#include <rfl/AddTagsToVariants.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/json.hpp>
#include <rfl/to_generic.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "test_json_dom.hpp"

namespace test_direct_generic {

using test_json_dom::read_via_dom;

template <class... Ps, class T>
std::string write_via_dom(const T& _obj) {
  return rfl::json::internal::write_dom_str_fallback<std::remove_cvref_t<T>,
                                                     Ps...>(_obj, 0);
}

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
  switch (_rng() % 6U) {
    case 0:
      return 0.0;
    case 1:
      return -0.0;
    case 2:
      return static_cast<double>(static_cast<std::int32_t>(_rng() % 100000U) -
                                 50000);
    case 3:
      return (static_cast<double>(_rng() % 1000000U) - 500000.0) / 1000.0;
    default:
      for (;;) {
        const double d = std::bit_cast<double>(_rng());
        if (std::isfinite(d)) return d;
      }
  }
}

static rfl::Generic make_rand_generic(std::mt19937_64& _rng, const int _depth) {
  const std::uint64_t kind = _depth >= 3 ? (_rng() % 6U) : (_rng() % 8U);
  switch (kind) {
    case 0:
      return rfl::Generic{};
    case 1:
      return (_rng() & 1ULL) != 0ULL;
    case 2:
      return static_cast<std::int64_t>(_rng());
    case 3:
      return rand_finite_double(_rng);
    case 4:
    case 5:
      return rand_str(_rng, 3);
    case 6: {
      rfl::Generic::Array arr;
      const std::size_t n = _rng() % 5U;
      for (std::size_t i = 0; i < n; ++i) {
        arr.push_back(make_rand_generic(_rng, _depth + 1));
      }
      return arr;
    }
    default: {
      rfl::Generic::Object obj;
      const std::size_t n = _rng() % 5U;
      for (std::size_t i = 0; i < n; ++i) {
        obj["f" + std::to_string(i) + rand_str(_rng, 1)] =
            make_rand_generic(_rng, _depth + 1);
      }
      return obj;
    }
  }
}

struct ReentrantGenBox {
  rfl::Generic inner;
};

struct OuterWithReentrantGen {
  rfl::Generic first;
  ReentrantGenBox reentrant;
  rfl::Generic second;
};

struct CustomGenProc {
  static constexpr bool kMarker = true;
};

}  // namespace test_direct_generic

namespace rfl {

template <>
struct Reflector<test_direct_generic::ReentrantGenBox> {
  using ReflType = std::string;
  static test_direct_generic::ReentrantGenBox to(const std::string& _s) {
    return test_direct_generic::ReentrantGenBox{
        rfl::json::read<rfl::Generic>(_s).value()};
  }
  static std::string from(const test_direct_generic::ReentrantGenBox& _b) {
    return rfl::json::write(_b.inner);
  }
};

namespace parsing {
template <>
struct Parser<json::Reader, json::Writer, rfl::Generic,
              rfl::Processors<test_direct_generic::CustomGenProc>> {
  using InputVarType = json::Reader::InputVarType;
  static inline int read_calls = 0;
  static inline int write_calls = 0;

  static Result<rfl::Generic> read(const json::Reader& _r,
                                   const InputVarType& _var) noexcept {
    ++read_calls;
    return Parser<json::Reader, json::Writer, rfl::Generic,
                  rfl::Processors<>>::read(_r, _var);
  }

  template <class P>
  static void write(const json::Writer& _w, const rfl::Generic& _g,
                    const P& _parent) noexcept {
    ++write_calls;
    Parser<json::Reader, json::Writer, rfl::Generic, rfl::Processors<>>::write(
        _w, _g, _parent);
  }
};
}  // namespace parsing

}  // namespace rfl

namespace test_direct_generic {

TEST(json, direct_generic_differential_and_edge_cases) {
  std::mt19937_64 rng(0xFEEDFACECAFE1234ULL);
  for (int i = 0; i < 400; ++i) {
    const rfl::Generic orig = make_rand_generic(rng, 0);
    const std::string js_dir = rfl::json::write(orig);
    const std::string js_yy = write_via_dom(orig);
    ASSERT_EQ(js_dir, js_yy) << "iter=" << i;

    std::ostringstream oss;
    rfl::json::write(orig, oss);
    EXPECT_EQ(oss.str(), js_dir) << "iter=" << i;

    const auto r_dir = rfl::json::read<rfl::Generic>(js_dir);
    const auto r_yy = read_via_dom<rfl::Generic>(js_dir);
    ASSERT_EQ(r_dir.has_value(), r_yy.has_value()) << "iter=" << i;
    if (r_dir) {
      EXPECT_EQ(rfl::json::write(*r_dir), write_via_dom(*r_yy)) << "iter=" << i;
    }
  }

  // Exact integer/float/negative-zero parity vs yyjson.
  for (const char* num :
       {"0", "-0", "-0.0", "9223372036854775807", "-9223372036854775808",
        "9223372036854775808", "1e308", "1e-308"}) {
    const auto gd = rfl::json::read<rfl::Generic>(num);
    const auto gy = read_via_dom<rfl::Generic>(num);
    ASSERT_EQ(gd.has_value(), gy.has_value()) << num;
    if (gd) {
      EXPECT_EQ(gd->get().index(), gy->get().index()) << num;
      EXPECT_EQ(rfl::json::write(*gd), write_via_dom(*gy)) << num;
    }
  }

  // > 4096 keys + re-entrant Generic read inside Reflector.
  std::string big_obj = "{";
  for (int i = 0; i < 5000; ++i) {
    if (i > 0) big_obj.push_back(',');
    big_obj += "\"k" + std::to_string(i) + "\":" + std::to_string(i);
  }
  big_obj.push_back('}');
  auto g = rfl::json::read<rfl::Generic>(big_obj);
  ASSERT_TRUE(g.has_value());
  EXPECT_EQ(g->to_object().value().size(), 5000u);

  const std::string re_json =
      R"({"first":{"a":1,"b":[2,3]},"reentrant":"{\"inner_k\":[10,20,30]}","second":{"c":4}})";
  auto re = rfl::json::read<OuterWithReentrantGen>(re_json);
  ASSERT_TRUE(re.has_value());
  EXPECT_EQ(re->reentrant.inner.to_object()
                .value()
                .get("inner_k")
                .value()
                .to_array()
                .value()
                .size(),
            3u);
  EXPECT_EQ(re->second.to_object().value().get("c").value().to_int().value(),
            4);

  // Root custom Parser<Generic, CustomGenProc> is NOT bypassed.
  using CP = rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                                  rfl::Generic, rfl::Processors<CustomGenProc>>;
  CP::read_calls = 0;
  CP::write_calls = 0;
  auto cg = rfl::json::read<rfl::Generic, CustomGenProc>(R"({"x":1})");
  ASSERT_TRUE(cg.has_value());
  EXPECT_EQ(CP::read_calls, 1);
  (void)rfl::json::write<CustomGenProc>(*cg);
  EXPECT_EQ(CP::write_calls, 1);
}

TEST(json, direct_generic_depth_bailout_tls_and_write_into_reuse) {
  // The two-engine reader falls back beyond 256 levels. The native reader
  // handles the same inputs directly. Both must round-trip every depth.
  for (int depth : {255, 256, 257, 511, 512, 513}) {
    std::string nested(static_cast<std::size_t>(depth), '[');
    nested += "42";
    nested.append(static_cast<std::size_t>(depth), ']');
    rfl::Generic direct_out;
    const bool direct_ok =
        rfl::json::internal::try_read_generic_direct(nested, direct_out);
#ifdef RFL_JSON_FLAGS_HPP_
    EXPECT_TRUE(direct_ok) << "depth=" << depth;
#else
    EXPECT_EQ(direct_ok, depth <= 256) << "depth=" << depth;
#endif
    EXPECT_FALSE(rfl::json::internal::direct_reader_bailout_flag())
        << "bailout flag leaked at depth=" << depth;
    auto g = rfl::json::read<rfl::Generic>(nested);
    ASSERT_TRUE(g.has_value()) << "depth=" << depth;
    EXPECT_EQ(rfl::json::write(*g), nested);
  }

  // Post-TLS-teardown DirectGeneric read safety (under ASan/TSan).
  bool tls_dtor_ok = false;
  std::thread th([&tls_dtor_ok]() {
    struct TeardownReader {
      bool* ok_out = nullptr;
      ~TeardownReader() {
        auto r = rfl::json::read<rfl::Generic>(
            R"({"after_tls_teardown":[1,2,3],"nested":{"k":"v"}})");
        if (ok_out && r.has_value()) {
          auto obj = r->to_object();
          *ok_out = obj.has_value() && obj->count("after_tls_teardown") == 1;
        }
      }
    };
    thread_local TeardownReader guard;
    guard.ok_out = &tls_dtor_ok;
    auto init = rfl::json::read<rfl::Generic>(R"({"warmup":true})");
    ASSERT_TRUE(init.has_value());
  });
  th.join();
  EXPECT_TRUE(tls_dtor_ok);

  // Unequal-size write_generic_direct_into reuse: shrink (10 KiB -> 10 B),
  // grow (5 KiB -> 200 KiB), steady-state reuse, and direct subobject aliasing.
  rfl::Generic::Object big_map;
  for (int i = 0; i < 250; ++i) {
    big_map["field_" + std::to_string(i)] = std::string(40, 'A');
  }
  const rfl::Generic g_big(std::move(big_map));
  const std::string exp_big = write_via_dom(g_big);
  ASSERT_GT(exp_big.size(), 10000u);

  const rfl::Generic g_tiny(std::int64_t{12345});
  const std::string exp_tiny = "12345";

  rfl::Generic::Array huge_arr;
  for (int i = 0; i < 3000; ++i) {
    huge_arr.push_back(std::string(64, 'Z'));
  }
  const rfl::Generic g_huge(std::move(huge_arr));
  const std::string exp_huge = write_via_dom(g_huge);
  ASSERT_GT(exp_huge.size(), 190000u);

  std::string buf;
  rfl::json::write(g_big, buf);
  EXPECT_EQ(buf, exp_big);
  const char* const p_big = buf.data();
  const std::size_t cap_big = buf.capacity();
  // Steady-state reuse (zero realloc).
  rfl::json::write(g_big, buf);
  EXPECT_EQ(buf, exp_big);
  EXPECT_EQ(buf.data(), p_big);
  EXPECT_EQ(buf.capacity(), cap_big);
  // Shrink from >10 KiB to 5 bytes (in-place erase, no dangling tail).
  rfl::json::write(g_tiny, buf);
  EXPECT_EQ(buf, exp_tiny);
  // Grow from 5 KiB direct-bound to >190 KiB (multi-grow spill + commit).
  buf.assign(5000, 'q');
  rfl::json::write(g_huge, buf);
  EXPECT_EQ(buf, exp_huge);

  // Direct subobject aliasing: Generic holding std::string written into itself.
  rfl::Generic g_self(std::string(5000, 's'));
  const std::string exp_self = write_via_dom(g_self);
  auto& inner_str = std::get<std::string>(g_self.get());
  rfl::json::write(g_self, inner_str);
  EXPECT_EQ(inner_str, exp_self);

  // W4-1: Non-direct processors (AddTagsToVariants /
  // AddNamespacedTagsToVariants) on root rfl::Generic must NOT enter
  // DirectGeneric and must route through the DOM path on read and all write
  // overloads, matching yyjson.
  {
    static_assert(!rfl::json::internal::use_direct_generic_writer_v<
                  rfl::Generic, rfl::AddTagsToVariants>);
    static_assert(!rfl::json::internal::use_direct_generic_writer_v<
                  rfl::Generic, rfl::AddNamespacedTagsToVariants>);
    static_assert(!rfl::internal::direct::is_direct_processor_pack_v<
                  rfl::Processors<rfl::AddTagsToVariants>>);

    rfl::Generic::Object obj;
    obj["k"] = std::int64_t{7};
    const rfl::Generic g_root(std::move(obj));

    using Proc = rfl::AddNamespacedTagsToVariants;
    const std::string exp = write_via_dom<Proc>(g_root);
    // Confirm AddNamespacedTagsToVariants actually wrapped Generic in tags
    // (would silently fail if DirectGeneric bypassed DOM).
    EXPECT_NE(exp, R"({"k":7})");
    EXPECT_EQ(rfl::json::write<Proc>(g_root), exp);

    std::string out_s(5000, 'x');
    rfl::json::write<Proc>(g_root, out_s);
    EXPECT_EQ(out_s, exp);

    std::ostringstream oss;
    rfl::json::write<Proc>(g_root, oss);
    EXPECT_EQ(oss.str(), exp);

    auto rd_dir = rfl::json::read<rfl::Generic, Proc>(exp);
    auto rd_yy = read_via_dom<rfl::Generic, Proc>(exp);
    ASSERT_TRUE(rd_dir.has_value());
    ASSERT_TRUE(rd_yy.has_value());
    EXPECT_EQ(write_via_dom(*rd_dir), write_via_dom(*rd_yy));

    const std::string pretty_s =
        rfl::json::write<Proc>(g_root, rfl::json::pretty);
    auto rp_dir = rfl::json::read<rfl::Generic, Proc>(pretty_s);
    auto rp_yy = read_via_dom<rfl::Generic, Proc>(pretty_s);
    ASSERT_EQ(rp_dir.has_value(), rp_yy.has_value());
  }

  // R4: valueless_by_exception() Generic throws std::bad_variant_access on
  // both shallow (recursive) and deep (>256, iterative) writes, matching DOM.
  // (libstdc++'s __never_valueless optimization keeps the old alternative when
  // all variant types are nothrow-movable; libc++ and MSVC enter valueless.)
  {
    auto make_valueless = []() {
      rfl::Generic g(std::int64_t{1});
      try {
        g.get().emplace<std::string>(std::string::npos, 'x');
      } catch (const std::exception&) {
      }
      return g;
    };
    const rfl::Generic g_bad = make_valueless();
#if defined(_LIBCPP_VERSION) || defined(_MSC_VER)
    ASSERT_TRUE(g_bad.get().valueless_by_exception());
#endif
    if (g_bad.get().valueless_by_exception()) {
      EXPECT_THROW((void)rfl::json::write(g_bad), std::bad_variant_access);
      EXPECT_THROW((void)write_via_dom(g_bad), std::bad_variant_access);

      rfl::Generic deep_bad = make_valueless();
      for (int d = 0; d < 260; ++d) {
        rfl::Generic::Array arr;
        arr.push_back(std::move(deep_bad));
        deep_bad = rfl::Generic(std::move(arr));
      }
      EXPECT_THROW((void)rfl::json::write(deep_bad), std::bad_variant_access);
    }
  }
}

}  // namespace test_direct_generic

#endif
