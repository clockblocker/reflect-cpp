#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <forward_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <rfl.hpp>
#include <rfl/json.hpp>

namespace test_writer_perf_parity {

struct CustomOptReflTag {
  int x = 0;
};

struct CustomOptParserTag {
  int x = 0;
};

struct CustomBatchGuardProc {
  static constexpr bool is_marker_processor = true;
};

struct ReentrantInner {
  int id = 0;
  std::string payload;
};

struct ReentrantBox {
  int id = 0;
  std::string payload;
};

struct FlagsSample {
  rfl::Rename<"a/b", std::string> path;
  rfl::Rename<"caf\xC3\xA9", std::string> utf8_val;
  std::vector<double> nums;
  std::vector<std::tuple<double, double>> pts;
};

struct KeySizes {
  rfl::Rename<"", int> k4 = 0;
  rfl::Rename<"a", bool> k5 = true;
  rfl::Rename<"abcd", bool> k8 = false;
  rfl::Rename<"abcde", std::vector<int>> k9{};
  rfl::Rename<"abcdefghijkl", std::map<std::string, int>> k16{};
  rfl::Rename<"abcdefghijklm", int> k17 = 99;
  rfl::Rename<"abcdefghijklmnopqrstuvwxyz01", int> k32 = 100;
  rfl::Rename<"abcdefghijklmnopqrstuvwxyz0123456789abcd", int> k44 = -7;
};

struct ReentrantOuter {
  std::string pad;
  ReentrantBox box;
};

struct InnerFlat {
  int f = 5;
};

struct PolicyRecord {
  int a = 1;
  std::optional<int> opt_empty{};
  std::optional<int> opt_val = 2;
  std::optional<std::optional<int>> opt_nested_null =
      std::optional<int>(std::nullopt);
  std::unique_ptr<int> uptr_null{};
  std::unique_ptr<int> uptr_val = std::make_unique<int>(3);
  std::shared_ptr<std::string> sptr_null{};
  std::shared_ptr<std::string> sptr_val = std::make_shared<std::string>("hi");
  rfl::Skip<int> skipped = 99;
  rfl::SkipSerialization<int> skip_ser = 88;
  rfl::Flatten<InnerFlat> flat{};
  rfl::ExtraFields<int> extras{};
};

struct SimpleNamed {
  int x = 10;
  std::optional<int> y = 20;
};

struct CustomOptHolder {
  std::optional<CustomOptReflTag> r_set = CustomOptReflTag{7};
  std::optional<CustomOptReflTag> r_none = std::nullopt;
  std::optional<CustomOptParserTag> p_set = CustomOptParserTag{9};
  std::optional<CustomOptParserTag> p_none = std::nullopt;
};

}  // namespace test_writer_perf_parity

namespace rfl {

template <>
struct Reflector<test_writer_perf_parity::CustomOptReflTag> {
  using ReflType = std::string;
  static ReflType from(const test_writer_perf_parity::CustomOptReflTag& _v) {
    return "refl:" + std::to_string(_v.x);
  }
  static test_writer_perf_parity::CustomOptReflTag to(const ReflType& _s) {
    return test_writer_perf_parity::CustomOptReflTag{std::stoi(_s.substr(5))};
  }
};

template <>
struct Reflector<test_writer_perf_parity::ReentrantBox> {
  using ReflType = std::string;
  static ReflType from(const test_writer_perf_parity::ReentrantBox& _v) {
    return rfl::json::write(
        test_writer_perf_parity::ReentrantInner{_v.id, _v.payload});
  }
  static test_writer_perf_parity::ReentrantBox to(const ReflType& _s) {
    return test_writer_perf_parity::ReentrantBox{0, _s};
  }
};

namespace parsing {

template <class R, class W, class ProcessorsType>
struct Parser<R, W,
              std::optional<test_writer_perf_parity::CustomOptParserTag>,
              ProcessorsType> {
  using InputVarType = typename R::InputVarType;

  static Result<std::optional<test_writer_perf_parity::CustomOptParserTag>>
  read(const R&, const InputVarType&) noexcept {
    return std::optional<test_writer_perf_parity::CustomOptParserTag>{};
  }

  template <class P>
  static void write(
      const W& _w,
      const std::optional<test_writer_perf_parity::CustomOptParserTag>& _v,
      const P& _parent) {
    const std::string tag =
        _v ? ("custom:" + std::to_string(_v->x)) : std::string("custom:empty");
    Parent<W>::add_value(_w, tag, _parent);
  }
};

template <class R, class W>
struct Parser<R, W, std::tuple<double, double>,
              Processors<test_writer_perf_parity::CustomBatchGuardProc>> {
  using InputVarType = typename R::InputVarType;

  static Result<std::tuple<double, double>> read(
      const R&, const InputVarType&) noexcept {
    return std::tuple<double, double>{0.0, 0.0};
  }

  template <class P>
  static void write(const W& _w, const std::tuple<double, double>& _v,
                    const P& _parent) {
    const std::string tag =
        "pt(" + std::to_string(static_cast<int>(std::get<0>(_v))) + "," +
        std::to_string(static_cast<int>(std::get<1>(_v))) + ")";
    Parent<W>::add_value(_w, tag, _parent);
  }
};

}  // namespace parsing
}  // namespace rfl

namespace test_writer_perf_parity {

TEST(writer_perf_parity, rfc8259_escaping_and_offset_sweep) {
  // All 32 control characters, quote, backslash, slash, 0x20, 0x7F.
  {
    std::string all_ctrl;
    for (int c = 0; c < 0x20; ++c) {
      all_ctrl.push_back(static_cast<char>(c));
    }
    all_ctrl.push_back('"');
    all_ctrl.push_back('\\');
    all_ctrl.push_back('a');
    all_ctrl.push_back('/');
    all_ctrl.push_back(static_cast<char>(0x20));
    all_ctrl.push_back(static_cast<char>(0x7F));

    const std::string js = rfl::json::write(all_ctrl);
    EXPECT_NE(js.find("\\b"), std::string::npos);
    EXPECT_NE(js.find("\\t"), std::string::npos);
    EXPECT_NE(js.find("\\n"), std::string::npos);
    EXPECT_NE(js.find("\\f"), std::string::npos);
    EXPECT_NE(js.find("\\r"), std::string::npos);
    EXPECT_NE(js.find("\\u0000"), std::string::npos);
    EXPECT_NE(js.find("\\u001F"), std::string::npos);
    EXPECT_NE(js.find("\\\""), std::string::npos);
    EXPECT_NE(js.find("\\\\"), std::string::npos);
    EXPECT_EQ(js.find("\\/"), std::string::npos);

    const auto rt = rfl::json::read<std::string>(js);
    ASSERT_TRUE(rt) << rt.error().what();
    EXPECT_EQ(*rt, all_ctrl);

    const std::string js_slash =
        rfl::json::write(all_ctrl, rfl::json::escape_slashes);
    EXPECT_NE(js_slash.find("\\/"), std::string::npos);
    const auto rt_slash = rfl::json::read<std::string>(js_slash);
    ASSERT_TRUE(rt_slash) << rt_slash.error().what();
    EXPECT_EQ(*rt_slash, all_ctrl);
  }

  // Sweep lengths covering <=16B inline, SWAR 8B, SSE2 16B, and AVX2 32B paths,
  // placing special bytes and multibyte UTF-8 at every offset.
  const std::array<std::size_t, 12> lengths = {0,  1,  7,  8,  15, 16,
                                               17, 31, 32, 33, 64, 97};
  const std::array<std::string, 5> specials = {"\"", "\\", "\n", "\x01",
                                               "\xF0\x9F\x98\x80"};
  for (const std::size_t len : lengths) {
    const std::string clean(len, 'a');
    const std::string js_clean = rfl::json::write(clean);
    EXPECT_EQ(js_clean, "\"" + clean + "\"");
    for (const auto& sp : specials) {
      for (std::size_t pos = 0; pos <= len; pos += (len > 33 ? 7 : 1)) {
        std::string s = clean;
        s.insert(pos, sp);
        const std::string js = rfl::json::write(s);
        const auto rt = rfl::json::read<std::string>(js);
        ASSERT_TRUE(rt) << "len=" << len << " pos=" << pos << " err="
                        << rt.error().what();
        EXPECT_EQ(*rt, s);
      }
    }
  }

  // Expansion across 4 KiB stack-to-heap boundary mid-escape.
  {
    const std::string heavy(1000, '\x01');
    const std::string js = rfl::json::write(heavy);
    EXPECT_EQ(js.size(), 2U + 1000U * 6U);
    const auto rt = rfl::json::read<std::string>(js);
    ASSERT_TRUE(rt) << rt.error().what();
    EXPECT_EQ(*rt, heavy);
  }

  // Strict RFC 3629 UTF-8 rejection across short (<16B) and long (>=16B) tails.
  const std::array<std::string, 9> bad_utf8 = {
      std::string("\x80", 1),
      std::string("\xC0\x80", 2),
      std::string("\xC1\xBF", 2),
      std::string("\xE0\x9F\x80", 3),
      std::string("\xED\xA0\x80", 3),
      std::string("\xED\xBF\xBF", 3),
      std::string("\xF0\x8F\x80\x80", 4),
      std::string("\xF4\x90\x80\x80", 4),
      std::string("\xE2\x82", 2),
  };
  const std::array<std::size_t, 5> prefixes = {0, 1, 8, 16, 33};
  const std::array<std::size_t, 2> suffixes = {0, 20};
  for (const auto& bad : bad_utf8) {
    for (const std::size_t pre : prefixes) {
      for (const std::size_t suf : suffixes) {
        const std::string s =
            std::string(pre, 'x') + bad + std::string(suf, 'y');
        EXPECT_THROW((void)rfl::json::write(s), std::runtime_error);
      }
    }
  }
}

TEST(writer_perf_parity, write_flags_precedence_and_containers) {
  const FlagsSample s{
      .path = std::string("x/y"),
      .utf8_val = std::string("\xE2\x82\xAC\xF0\x9F\x98\x80"),
      .nums = {1.5, 2.25},
      .pts = {std::make_tuple(1.0, 2.0), std::make_tuple(3.0, 4.0)},
  };

  // Pretty vs pretty_two_spaces precedence in both flag orders.
  const std::string p4 = rfl::json::write(s, rfl::json::pretty);
  const std::string p2 = rfl::json::write(s, rfl::json::pretty_two_spaces);
  const std::string p_both_a =
      rfl::json::write(s, rfl::json::pretty | rfl::json::pretty_two_spaces);
  const std::string p_both_b =
      rfl::json::write(s, rfl::json::pretty_two_spaces | rfl::json::pretty);
  EXPECT_NE(p4, p2);
  EXPECT_EQ(p2, p_both_a);
  EXPECT_EQ(p2, p_both_b);
  EXPECT_NE(p2.find("\n  \"a/b\": \"x/y\""), std::string::npos);
  // Batched numeric/pair vectors must still pretty-print when spaces != 0.
  EXPECT_NE(p2.find("[\n      1.0,\n      2.0\n    ]"), std::string::npos);

  // escape_unicode + escape_slashes + newline_at_end.
  const std::string esc = rfl::json::write(
      s, rfl::json::escape_unicode | rfl::json::escape_slashes |
             rfl::json::newline_at_end);
  EXPECT_EQ(esc.back(), '\n');
  EXPECT_NE(esc.find("\"a\\/b\":\"x\\/y\""), std::string::npos);
  EXPECT_NE(esc.find("\"caf\\u00E9\":\"\\u20AC\\uD83D\\uDE00\""),
            std::string::npos);
  const auto rt = rfl::json::read<FlagsSample>(esc);
  ASSERT_TRUE(rt) << rt.error().what();
  EXPECT_EQ(rt->path.value(), s.path.value());
  EXPECT_EQ(rt->utf8_val.value(), s.utf8_val.value());
  EXPECT_EQ(rt->pts, s.pts);

  // Invalid flag bit throws std::invalid_argument.
  EXPECT_THROW((void)rfl::json::write(1, rfl::json::WriteFlags{1U << 30}),
               std::invalid_argument);
}

TEST(writer_perf_parity, schubfach_and_batched_numeric_arrays) {
  const std::vector<double> boundary_doubles = {
      0.0,
      -0.0,
      std::numeric_limits<double>::denorm_min(),
      std::numeric_limits<double>::min(),
      std::numeric_limits<double>::max(),
      1.0,
      -1.0,
      static_cast<double>((1ULL << 53) - 1ULL),
      -static_cast<double>((1ULL << 53) - 1ULL),
      static_cast<double>(1ULL << 53),
      static_cast<double>(1ULL << 53) + 2.0,
      1e-6,
      9.999999999999999e-7,
      1e-7,
      1e20,
      1e21,
      0.1,
      0.3,
      -141.002975,
      53.123456789012345,
  };

  {
    const std::string js = rfl::json::write(boundary_doubles);
    const auto rt = rfl::json::read<std::vector<double>>(js);
    ASSERT_TRUE(rt) << rt.error().what();
    ASSERT_EQ(rt->size(), boundary_doubles.size());
    for (std::size_t i = 0; i < boundary_doubles.size(); ++i) {
      EXPECT_EQ(std::bit_cast<std::uint64_t>((*rt)[i]),
                std::bit_cast<std::uint64_t>(boundary_doubles[i]))
          << "index=" << i;
    }
  }

  // Batched float array round-trip.
  {
    const std::vector<float> vf = {0.0f, -0.0f, 1.5f, -3.25f,
                                   std::numeric_limits<float>::denorm_min(),
                                   std::numeric_limits<float>::max()};
    const std::string js = rfl::json::write(vf);
    const auto rt = rfl::json::read<std::vector<float>>(js);
    ASSERT_TRUE(rt) << rt.error().what();
    ASSERT_EQ(rt->size(), vf.size());
    for (std::size_t i = 0; i < vf.size(); ++i) {
      EXPECT_EQ(std::bit_cast<std::uint32_t>((*rt)[i]),
                std::bit_cast<std::uint32_t>(vf[i]));
    }
  }

  // Batched double-pair containers across 64-pair chunk boundary.
  for (const std::size_t n : {0U, 1U, 2U, 15U, 16U, 63U, 64U, 65U, 130U}) {
    std::vector<std::tuple<double, double>> vt;
    std::vector<std::pair<double, double>> vp;
    std::vector<std::array<double, 2>> va;
    vt.reserve(n);
    vp.reserve(n);
    va.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
      const double a = boundary_doubles[i % boundary_doubles.size()];
      const double b = boundary_doubles[(i + 7U) % boundary_doubles.size()];
      vt.emplace_back(a, b);
      vp.emplace_back(a, b);
      va.push_back({a, b});
    }
    const std::string jt = rfl::json::write(vt);
    const std::string jp = rfl::json::write(vp);
    const std::string ja = rfl::json::write(va);
    EXPECT_EQ(jt, jp);
    EXPECT_EQ(jt, ja);
    const auto rt = rfl::json::read<std::vector<std::tuple<double, double>>>(jt);
    ASSERT_TRUE(rt) << rt.error().what();
    ASSERT_EQ(rt->size(), n);
    for (std::size_t i = 0; i < n; ++i) {
      EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<0>((*rt)[i])),
                std::bit_cast<std::uint64_t>(std::get<0>(vt[i])));
      EXPECT_EQ(std::bit_cast<std::uint64_t>(std::get<1>((*rt)[i])),
                std::bit_cast<std::uint64_t>(std::get<1>(vt[i])));
    }
  }

  // Non-finite policies in batched arrays and pairs (precedence check too).
  const double qnan = std::numeric_limits<double>::quiet_NaN();
  const double pinf = std::numeric_limits<double>::infinity();
  const double ninf = -std::numeric_limits<double>::infinity();
  const std::vector<double> nf_vec = {qnan, pinf, ninf, 1.5};
  const std::vector<std::tuple<double, double>> nf_pairs = {
      std::make_tuple(qnan, pinf), std::make_tuple(ninf, 2.5)};
  EXPECT_THROW((void)rfl::json::write(nf_vec), std::runtime_error);
  EXPECT_THROW((void)rfl::json::write(nf_pairs), std::runtime_error);
  EXPECT_EQ(rfl::json::write(nf_vec, rfl::json::allow_inf_and_nan),
            "[NaN,Infinity,-Infinity,1.5]");
  EXPECT_EQ(rfl::json::write(nf_pairs, rfl::json::allow_inf_and_nan),
            "[[NaN,Infinity],[-Infinity,2.5]]");
  EXPECT_EQ(rfl::json::write(nf_vec, rfl::json::inf_and_nan_as_null),
            "[null,null,null,1.5]");
  EXPECT_EQ(rfl::json::write(nf_pairs, rfl::json::inf_and_nan_as_null),
            "[[null,null],[null,2.5]]");
  EXPECT_EQ(rfl::json::write(
                nf_pairs,
                rfl::json::allow_inf_and_nan | rfl::json::inf_and_nan_as_null),
            "[[null,null],[null,2.5]]");
  EXPECT_EQ(rfl::json::write(
                nf_pairs,
                rfl::json::inf_and_nan_as_null | rfl::json::allow_inf_and_nan),
            "[[null,null],[null,2.5]]");
}

TEST(writer_perf_parity, small_ints_bools_prepared_keys_and_vector_bool) {
  // Exact small-int [0..105] + boundary formatting across signed & unsigned.
  for (int v = -2; v <= 105; ++v) {
    EXPECT_EQ(rfl::json::write(static_cast<std::int64_t>(v)),
              std::to_string(v));
    if (v >= 0) {
      EXPECT_EQ(rfl::json::write(static_cast<std::uint64_t>(v)),
                std::to_string(v));
    }
  }
  const std::vector<std::int64_t> vi64 = {
      (std::numeric_limits<std::int64_t>::min)(), -1, 0, 9, 10, 99, 100,
      (std::numeric_limits<std::int64_t>::max)()};
  const std::vector<std::uint64_t> vu64 = {
      0ULL, 9ULL, 10ULL, 99ULL, 100ULL,
      (std::numeric_limits<std::uint64_t>::max)()};
  const std::vector<std::int32_t> vi32 = {
      (std::numeric_limits<std::int32_t>::min)(), -1, 0, 42,
      (std::numeric_limits<std::int32_t>::max)()};
  const std::vector<std::uint32_t> vu32 = {
      0U, 7U, 99U, 100U, (std::numeric_limits<std::uint32_t>::max)()};
  EXPECT_EQ(rfl::json::read<std::vector<std::int64_t>>(rfl::json::write(vi64))
                .value(),
            vi64);
  EXPECT_EQ(rfl::json::read<std::vector<std::uint64_t>>(rfl::json::write(vu64))
                .value(),
            vu64);
  EXPECT_EQ(rfl::json::read<std::vector<std::int32_t>>(rfl::json::write(vi32))
                .value(),
            vi32);
  EXPECT_EQ(rfl::json::read<std::vector<std::uint32_t>>(rfl::json::write(vu32))
                .value(),
            vu32);

  // std::vector<bool> proxy reference compatibility.
  const std::vector<bool> vb = {true, false, true, true, false};
  EXPECT_EQ(rfl::json::write(vb), "[true,false,true,true,false]");

  // PreparedKey copy_len coverage: 4, 5, 8, 9, 16, 17, 32, 44.
  const KeySizes ks{};
  const std::string js = rfl::json::write(ks);
  EXPECT_EQ(
      js,
      "{\"\":0,\"a\":true,\"abcd\":false,\"abcde\":[],\"abcdefghijkl\":{},"
      "\"abcdefghijklm\":99,\"abcdefghijklmnopqrstuvwxyz01\":100,"
      "\"abcdefghijklmnopqrstuvwxyz0123456789abcd\":-7}");
}

TEST(writer_perf_parity, containers_buffer_growth_tls_finish_into_and_reentry) {
  // Empty, small (<16), adaptive (>=16, >=64), and large (>4KiB, >256KiB)
  // containers including std::forward_list and std::map.
  EXPECT_EQ(rfl::json::write(std::forward_list<int>{}), "[]");
  EXPECT_EQ(rfl::json::write(std::forward_list<int>{1, 2, 3}), "[1,2,3]");
  EXPECT_EQ(rfl::json::write(std::map<std::string, std::string>{}), "{}");

  std::map<std::string, std::string> smap;
  for (int i = 0; i < 120; ++i) {
    smap["key_" + std::to_string(i)] = "val_" + std::to_string(i);
  }
  const std::string smap_js = rfl::json::write(smap);
  const auto smap_rt = rfl::json::read<std::map<std::string, std::string>>(smap_js);
  ASSERT_TRUE(smap_rt);
  EXPECT_EQ(*smap_rt, smap);

  // Exercise TLS spill (>4 KiB), >256 KiB soft cap, repeated small spills, and
  // >4 MiB hard cap drop + subsequent recovery write.
  std::vector<std::string> big(2000, std::string(150, 'z'));
  const std::string big_js = rfl::json::write(big);
  EXPECT_GT(big_js.size(), 300000U);
  for (int i = 0; i < 10; ++i) {
    std::vector<int> medium(3000, i);
    const std::string mjs = rfl::json::write(medium);
    EXPECT_GT(mjs.size(), 4096U);
  }
  {
    std::vector<std::string> huge(4500, std::string(1000, 'h'));
    const std::string huge_js = rfl::json::write(huge);
    EXPECT_GT(huge_js.size(), 4U * 1024U * 1024U);
  }
  // Post-hard-cap recovery + write_into reuse + finish_stream parity.
  std::string reused;
  rfl::json::write_into(smap, reused);
  EXPECT_EQ(reused, smap_js);
  const std::size_t cap_after = reused.capacity();
  rfl::json::write_into(smap, reused);
  EXPECT_EQ(reused, smap_js);
  EXPECT_EQ(reused.capacity(), cap_after);

  std::ostringstream oss;
  rfl::json::write(smap, oss);
  EXPECT_EQ(oss.str(), smap_js);

  // Reentrant serialization (both >4 KiB outer and inner payloads).
  const ReentrantOuter o{.pad = std::string(6000, 'p'),
                         .box = ReentrantBox{42, std::string(6000, 'q')}};
  const std::string outer_js = rfl::json::write(o);
  EXPECT_NE(outer_js.find("\\\"id\\\":42"), std::string::npos);
}

TEST(writer_perf_parity, d3_omission_processors_and_custom_hooks) {
  PolicyRecord rec{};
  rec.extras["z"] = 7;
  const std::string js = rfl::json::write(rec);
  EXPECT_EQ(js,
            "{\"a\":1,\"opt_val\":2,\"opt_nested_null\":null,\"uptr_val\":3,"
            "\"sptr_val\":\"hi\",\"f\":5,\"z\":7}");

  // NoOptionals emits nulls for empty optional / unique_ptr / shared_ptr.
  const std::string js_noopt = rfl::json::write<rfl::NoOptionals>(rec);
  EXPECT_NE(js_noopt.find("\"opt_empty\":null"), std::string::npos);
  EXPECT_NE(js_noopt.find("\"uptr_null\":null"), std::string::npos);
  EXPECT_NE(js_noopt.find("\"sptr_null\":null"), std::string::npos);

  // ExtraFields key collision must still throw.
  PolicyRecord bad_rec{};
  bad_rec.extras["a"] = 9;
  EXPECT_THROW((void)rfl::json::write(bad_rec), std::runtime_error);

  // NoFieldNames & AddStructName & DefaultIfMissing.
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(SimpleNamed{10, std::nullopt}),
            "[10,null]");
  EXPECT_EQ(rfl::json::write<rfl::AddStructName<"kind">>(SimpleNamed{10, 20}),
            "{\"kind\":\"SimpleNamed\",\"x\":10,\"y\":20}");
  EXPECT_EQ(
      rfl::json::write<rfl::DefaultIfMissing>(SimpleNamed{10, std::nullopt}),
      "{\"x\":10}");

  EXPECT_EQ(rfl::json::write(CustomOptHolder{}),
            "{\"r_set\":\"refl:7\","
            "\"p_set\":\"custom:9\",\"p_none\":\"custom:empty\"}");

  // Custom Parser on std::tuple<double, double> must NEVER be bypassed by W5.
  const std::vector<std::tuple<double, double>> pts = {
      std::make_tuple(1.0, 2.0), std::make_tuple(3.0, 4.0)};
  EXPECT_EQ(rfl::json::write<CustomBatchGuardProc>(pts),
            "[\"pt(1,2)\",\"pt(3,4)\"]");
}

}  // namespace test_writer_perf_parity
