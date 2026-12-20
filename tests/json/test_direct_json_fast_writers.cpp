#if __has_include(<rfl/json/internal/DirectJsonFastWriters.hpp>)

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace test_direct_json_fast_writers {

template <class... Ps, class T>
std::string write_via_dom(const T& _obj) {
  return rfl::json::internal::write_dom_str_fallback<std::remove_cvref_t<T>,
                                                     Ps...>(_obj, 0);
}

enum class Level : std::uint8_t { Low = 1, High = 2 };

struct BoundedPoint {
  double x = 0.0;
  double y = 0.0;
};

struct BoundedTelemetry {
  std::int64_t ts = 0;
  std::uint32_t seq = 0;
  bool ok = true;
  BoundedPoint pos{};
  std::array<int, 3> dims{1, 2, 3};
  std::pair<int, double> kv{7, 3.25};
  std::tuple<bool, std::int16_t> flags{false, -9};
  rfl::Tuple<std::uint8_t, double> rfl_tup{4U, -0.5};
};

struct BoundedEnumRec {
  Level lvl = Level::High;
  int id = 1;
};

struct FlatRecord {
  rfl::Literal<"rec"> kind;
  rfl::Rename<"record_id", std::int64_t> id = 0;
  std::string name;
  std::optional<std::string> note;
  std::optional<double> score;
  rfl::Validator<int, rfl::Minimum<0>> count = 0;
};

struct FlatEscapedPair {
  std::string a;
  std::optional<std::string> b;
  std::string c;
  int tail = 42;
};

TEST(json, direct_fast_writers_bounded_and_flat_str_parity) {
  static_assert(rfl::json::internal::direct_max_serialized_bytes<
                    BoundedTelemetry, rfl::Processors<>>() > 0);
  static_assert(rfl::json::internal::direct_max_serialized_bytes<
                    BoundedEnumRec, rfl::Processors<rfl::UnderlyingEnums>>() >
                0);
  static_assert(rfl::json::internal::direct_struct_flat_str_fixed_v<
                    FlatRecord, rfl::Processors<>>() > 0);

  const BoundedTelemetry bt{
      1700000000LL,   99U,
      true,           {-122.4194, 37.7749},
      {10, 20, 30},   {5, -1.5},
      {true, -32768}, rfl::Tuple<std::uint8_t, double>{255U, 0.0}};
  EXPECT_EQ(rfl::json::write(bt), write_via_dom(bt));
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(bt),
            write_via_dom<rfl::SnakeCaseToCamelCase>(bt));

  const BoundedEnumRec er{Level::Low, 7};
  EXPECT_EQ(rfl::json::write<rfl::UnderlyingEnums>(er),
            write_via_dom<rfl::UnderlyingEnums>(er));

  // GeoJSON coordinate arrays + numeric vectors via unified bounded vector
  // loop.
  std::vector<std::array<double, 2>> coords(100, {-73.9857, 40.7484});
  EXPECT_EQ(rfl::json::write(coords), write_via_dom(coords));
  std::vector<std::pair<double, double>> pairs(100, {1.25, -2.5});
  EXPECT_EQ(rfl::json::write(pairs), write_via_dom(pairs));
  std::vector<BoundedPoint> pts(100, {10.5, -20.25});
  EXPECT_EQ(rfl::json::write(pts), write_via_dom(pts));

  // Flat-str struct parity with present/absent optionals, wrappers,
  // NoOptionals.
  const FlatRecord r_full{rfl::Literal<"rec">{}, 12, "alpha", "hello", 9.5, 3};
  const FlatRecord r_min{rfl::Literal<"rec">{}, 13,           "beta",
                         std::nullopt,          std::nullopt, 0};
  EXPECT_EQ(rfl::json::write(r_full), write_via_dom(r_full));
  EXPECT_EQ(rfl::json::write(r_min), write_via_dom(r_min));
  EXPECT_EQ(rfl::json::write<rfl::NoOptionals>(r_min),
            write_via_dom<rfl::NoOptionals>(r_min));

  // Multi-chunk escaped strings inside write_struct_flat_str: verifies rem_need
  // never underflows or leaves insufficient headroom for trailing fields.
  std::string s1(10000, 'x');
  s1[0] = '"';
  s1[5000] = '\n';
  s1[9999] = '\\';
  std::string s2(10000, 'y');
  s2[10] = '\x01';
  s2[7000] = '"';
  std::string s3(8000, 'z');
  s3[100] = '\t';
  const FlatEscapedPair esc{s1, s2, s3, 777};
  const std::string esc_js = rfl::json::write(esc);
  EXPECT_EQ(esc_js, write_via_dom(esc));
  EXPECT_EQ(rfl::json::read<FlatEscapedPair>(esc_js)->tail, 777);

  // Non-finite double inside write_bounded_raw throws cleanly.
  BoundedPoint bad{std::numeric_limits<double>::quiet_NaN(), 1.0};
  std::string err_buf(5000, 'k');
  EXPECT_THROW(rfl::json::write(bad, err_buf), std::runtime_error);
  EXPECT_TRUE(err_buf.empty());
}

TEST(json, direct_fast_writers_reuse_zero_capacity_bloat) {
  // Finding 1.2: speculative vector pre-reserves use reserve_hint() (no-op when
  // bound directly to caller std::string&), so reused-buffer writes of
  // vector<FlatRecord>, vector<BoundedPoint>, and vector<int64_t> never bloat
  // caller capacity 6x-8x.
  std::vector<FlatRecord> recs;
  recs.reserve(1000);
  for (int i = 0; i < 1000; ++i) {
    recs.push_back(FlatRecord{rfl::Literal<"rec">{}, i, "n", std::nullopt,
                              std::nullopt, i});
  }
  const std::string exp_recs = write_via_dom(recs);
  std::string rbuf;
  rfl::json::write(recs, rbuf);
  const char* const rbuf_ptr = rbuf.data();
  rfl::json::write(recs, rbuf);
  EXPECT_EQ(rbuf, exp_recs);
  EXPECT_EQ(rbuf.data(), rbuf_ptr);
  EXPECT_LT(rbuf.capacity(), exp_recs.size() * 2U);

  std::vector<BoundedPoint> bpts(2000, {0.0, 0.0});
  const std::string exp_pts = write_via_dom(bpts);
  std::string pbuf;
  rfl::json::write(bpts, pbuf);
  const char* const pbuf_ptr = pbuf.data();
  rfl::json::write(bpts, pbuf);
  EXPECT_EQ(pbuf, exp_pts);
  EXPECT_EQ(pbuf.data(), pbuf_ptr);
  EXPECT_LT(pbuf.capacity(), exp_pts.size() * 2U);

  std::vector<std::int64_t> zeros(100000, 0);
  const std::string exp_z = write_via_dom(zeros);
  std::string zbuf;
  rfl::json::write(zeros, zbuf);
  const char* const zbuf_ptr = zbuf.data();
  rfl::json::write(zeros, zbuf);
  EXPECT_EQ(zbuf, exp_z);
  EXPECT_EQ(zbuf.data(), zbuf_ptr);
  EXPECT_LT(zbuf.capacity(), exp_z.size() * 2U);

  // Growing reuse transition: 5 KiB pre-sized string growing to 200 KiB.
  std::string grow_buf(5000, 'x');
  rfl::json::write(zeros, grow_buf);
  EXPECT_EQ(grow_buf, exp_z);
  EXPECT_LT(grow_buf.capacity(), exp_z.size() * 2U);

  // Audit A Finding 1: exact-fit & near-fit multi-KiB clean and escaped
  // FlatEscapedPair reuse preserves caller buffer pointer & capacity (zero
  // spill).
  {
    const FlatEscapedPair clean_big{std::string(50000, 'a'), std::nullopt,
                                    std::string(1000, 'b'), 1};
    const std::string exp_clean = write_via_dom(clean_big);
    std::string cbuf(exp_clean.size(), ' ');
    const char* const cptr = cbuf.data();
    const std::size_t ccap = cbuf.capacity();
    rfl::json::write(clean_big, cbuf);
    EXPECT_EQ(cbuf, exp_clean);
    EXPECT_EQ(cbuf.data(), cptr);
    EXPECT_EQ(cbuf.capacity(), ccap);

    std::string ea(50000, 'x');
    ea[100] = '"';
    ea[49999] = '\n';
    std::string ec(20000, 'z');
    ec[500] = '\\';
    const FlatEscapedPair esc_big{ea, std::string(10000, 'y'), ec, 7};
    const std::string exp_esc = write_via_dom(esc_big);
    // Exact-fit buffer (avail == exact size < worst-case `need`)
    std::string ebuf(exp_esc.size(), ' ');
    const char* const eptr = ebuf.data();
    const std::size_t ecap = ebuf.capacity();
    rfl::json::write(esc_big, ebuf);
    EXPECT_EQ(ebuf, exp_esc);
    EXPECT_EQ(ebuf.data(), eptr);
    EXPECT_EQ(ebuf.capacity(), ecap);

    // Near-fit buffer: enters fast path (avail >= need before escapes),
    // then hits write_string_slow on field 0 and finishes remaining fields
    // without spilling the 50 KiB prefix.
    std::string ebuf_near(exp_esc.size() + 64U, ' ');
    const char* const enptr = ebuf_near.data();
    const std::size_t encap = ebuf_near.capacity();
    rfl::json::write(esc_big, ebuf_near);
    EXPECT_EQ(ebuf_near, exp_esc);
    EXPECT_EQ(ebuf_near.data(), enptr);
    EXPECT_EQ(ebuf_near.capacity(), encap);

    // NoOptionals exact-fit parity on per-field fallback.
    const FlatEscapedPair opt_null{std::string(5000, 'a'), std::nullopt,
                                   std::string(500, 'c'), 9};
    const std::string exp_noopt = write_via_dom<rfl::NoOptionals>(opt_null);
    std::string nbuf(exp_noopt.size(), ' ');
    const char* const nptr = nbuf.data();
    rfl::json::write<rfl::NoOptionals>(opt_null, nbuf);
    EXPECT_EQ(nbuf, exp_noopt);
    EXPECT_EQ(nbuf.data(), nptr);
  }
}

}  // namespace test_direct_json_fast_writers

#endif
