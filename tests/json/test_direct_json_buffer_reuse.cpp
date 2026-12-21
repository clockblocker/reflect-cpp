#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "rfl/Generic.hpp"
#include "rfl/Omittable.hpp"
#include "rfl/Present.hpp"
#include "rfl/json.hpp"
#include "rfl/json/write.hpp"

namespace test_direct_json_buffer_reuse {

struct FlatRecord {
  int id = 0;
  std::string name;
  std::string note;
  bool active = true;
};

struct NestedRecord {
  int id = 0;
  std::string label;
  std::vector<int> scores;
  std::map<std::string, std::string> meta;
};

struct PatchRecord {
  rfl::Omittable<int> a0;
  rfl::Omittable<std::int64_t> a1;
  rfl::Omittable<double> a2;
  rfl::Omittable<bool> a3;
  rfl::Omittable<std::string> s0;
  rfl::Omittable<std::string> s1;
  rfl::Omittable<std::string> s2;
  rfl::Omittable<std::string> s3;
  rfl::Omittable<std::optional<double>> opt0;
  rfl::Omittable<std::optional<bool>> opt1;
  rfl::Omittable<std::vector<std::string>> tags;
};

struct ThrowingObj {
  std::vector<std::string> items;
  double bad = 0.0;
};

struct AliasHolder {
  std::string prefix;
  std::string payload;
};

// 240 required fields with ~15-char names -> kMinStructBytes > 4 KiB stack_.
#define RFL_O1_REQ_10(P)           \
  int wide_field_##P##_0 = 0;      \
  int wide_field_##P##_1 = 1;      \
  int wide_field_##P##_2 = 2;      \
  int wide_field_##P##_3 = 3;      \
  int wide_field_##P##_4 = 4;      \
  int wide_field_##P##_5 = 5;      \
  int wide_field_##P##_6 = 6;      \
  int wide_field_##P##_7 = 7;      \
  int wide_field_##P##_8 = 8;      \
  std::string wide_text_##P##_9 = "val_" #P;

struct WideRequired240 {
  RFL_O1_REQ_10(00) RFL_O1_REQ_10(01) RFL_O1_REQ_10(02) RFL_O1_REQ_10(03)
  RFL_O1_REQ_10(04) RFL_O1_REQ_10(05) RFL_O1_REQ_10(06) RFL_O1_REQ_10(07)
  RFL_O1_REQ_10(08) RFL_O1_REQ_10(09) RFL_O1_REQ_10(10) RFL_O1_REQ_10(11)
  RFL_O1_REQ_10(12) RFL_O1_REQ_10(13) RFL_O1_REQ_10(14) RFL_O1_REQ_10(15)
  RFL_O1_REQ_10(16) RFL_O1_REQ_10(17) RFL_O1_REQ_10(18) RFL_O1_REQ_10(19)
  RFL_O1_REQ_10(20) RFL_O1_REQ_10(21) RFL_O1_REQ_10(22) RFL_O1_REQ_10(23)
};

#define RFL_O1_OMIT_10(P)                \
  rfl::Omittable<int> o_##P##_0;         \
  rfl::Omittable<int> o_##P##_1;         \
  rfl::Omittable<int> o_##P##_2;         \
  rfl::Omittable<int> o_##P##_3;         \
  rfl::Omittable<int> o_##P##_4;         \
  rfl::Omittable<int> o_##P##_5;         \
  rfl::Omittable<int> o_##P##_6;         \
  rfl::Omittable<int> o_##P##_7;         \
  rfl::Omittable<int> o_##P##_8;         \
  rfl::Omittable<std::string> os_##P##_9;

struct WideOmittable160 {
  RFL_O1_OMIT_10(00) RFL_O1_OMIT_10(01) RFL_O1_OMIT_10(02) RFL_O1_OMIT_10(03)
  RFL_O1_OMIT_10(04) RFL_O1_OMIT_10(05) RFL_O1_OMIT_10(06) RFL_O1_OMIT_10(07)
  RFL_O1_OMIT_10(08) RFL_O1_OMIT_10(09) RFL_O1_OMIT_10(10) RFL_O1_OMIT_10(11)
  RFL_O1_OMIT_10(12) RFL_O1_OMIT_10(13) RFL_O1_OMIT_10(14) RFL_O1_OMIT_10(15)
};

#undef RFL_O1_REQ_10
#undef RFL_O1_OMIT_10

std::string make_key(const std::size_t _i) {
  std::string k = "k_";
  const std::string d = std::to_string(_i);
  if (d.size() < 5U) k.append(5U - d.size(), '0');
  k += d;
  return k;
}

std::string make_escaped_str(const std::size_t _len, const std::size_t _seed) {
  std::string out;
  out.reserve(_len + 32U);
  out += "seg\"\\\n\t";
  out.push_back(static_cast<char>(0x01));
  out += "\xC3\xA9\xE2\x82\xAC";
  while (out.size() < _len) {
    out.push_back(static_cast<char>('a' + ((_seed + out.size()) % 26U)));
  }
  out.resize(_len);
  return out;
}

template <class T>
std::string write_dom_reference(const T& _obj) {
  using ParentType = rfl::parsing::Parent<rfl::json::Writer>;
  auto w = rfl::json::Writer();
  rfl::json::Parser<T, rfl::Processors<>>::write(w, _obj,
                                                 typename ParentType::Root{});
  return rfl::json::internal::write_doc_to_string(w.doc(), 0U);
}

TEST(json, direct_adaptive_reserve_map_and_vector_boundaries) {
  // Exercise sample/reserve thresholds: 0, 1, 16, 17, 63, 64, 599, 600, 601.
  const std::vector<std::size_t> counts = {0U,  1U,   16U,  17U,  63U,
                                           64U, 599U, 600U, 601U};

  for (const std::size_t n : counts) {
    // 1. String map with dense PatchRecord (short + escaped strings).
    std::map<std::string, PatchRecord> dense_map;
    std::map<std::string, PatchRecord> sparse_map;
    for (std::size_t i = 0; i < n; ++i) {
      PatchRecord dense;
      dense.a0 = static_cast<int>(i);
      dense.a1 = static_cast<std::int64_t>(i * 1000U);
      dense.a2 = static_cast<double>(i) * 0.25;
      dense.a3 = (i % 2U == 0U);
      dense.s0 = (i % 7U == 0U) ? make_escaped_str(48U, i)
                                : ("short_" + std::to_string(i));
      dense.s1 = "path/to/item/" + std::to_string(i);
      dense.s2 = (i == 0U) ? "" : std::string(120U, 'x');
      dense.s3 = "tracker://example.org/announce";
      dense.opt0 =
          (i % 3U == 0U) ? std::optional<double>{std::nullopt} : 1.5;
      dense.opt1 = (i % 2U == 0U) ? std::optional<bool>{true} : std::nullopt;
      dense.tags = std::vector<std::string>{"alpha", "beta\"esc"};
      dense_map.emplace(make_key(i), std::move(dense));

      PatchRecord sparse;
      sparse.a0 = static_cast<int>(i);
      sparse_map.emplace(make_key(i), std::move(sparse));
    }

    const std::string dense_js = rfl::json::write(dense_map);
    const std::string sparse_js = rfl::json::write(sparse_map);
    if (n <= 64U) {
      EXPECT_EQ(dense_js, write_dom_reference(dense_map)) << "n=" << n;
      EXPECT_EQ(sparse_js, write_dom_reference(sparse_map)) << "n=" << n;
    } else {
      const auto dense_rt =
          rfl::json::read<std::map<std::string, PatchRecord>>(dense_js);
      ASSERT_TRUE(dense_rt.has_value()) << "n=" << n;
      EXPECT_EQ(dense_rt->size(), n);
      EXPECT_EQ(dense_rt->at(make_key(0U)).s0.value(),
                dense_map.at(make_key(0U)).s0.value());
      EXPECT_EQ(dense_rt->at(make_key(n - 1U)).a1.value(),
                dense_map.at(make_key(n - 1U)).a1.value());

      const auto sparse_rt =
          rfl::json::read<std::map<std::string, PatchRecord>>(sparse_js);
      ASSERT_TRUE(sparse_rt.has_value()) << "n=" << n;
      EXPECT_EQ(sparse_rt->size(), n);
    }

    // 2. Generic vector<NestedRecord> (takes generic vector adaptive branch).
    std::vector<NestedRecord> nested_vec;
    nested_vec.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
      nested_vec.push_back(NestedRecord{
          .id = static_cast<int>(i),
          .label = (i % 5U == 0U) ? make_escaped_str(40U, i) : "lbl",
          .scores = {static_cast<int>(i), static_cast<int>(i + 1U)},
          .meta = {{"k", i == 0U ? "" : "v\"\\n"}},
      });
    }
    const std::string nested_js = rfl::json::write(nested_vec);
    if (n <= 64U) {
      EXPECT_EQ(nested_js, write_dom_reference(nested_vec)) << "n=" << n;
    } else {
      const auto rt = rfl::json::read<std::vector<NestedRecord>>(nested_js);
      ASSERT_TRUE(rt.has_value()) << "n=" << n;
      EXPECT_EQ(rt->size(), n);
      EXPECT_EQ((*rt)[n - 1U].label, nested_vec[n - 1U].label);
    }

    // 3. Flat struct vector & string vector with short + long/escaped strings.
    std::vector<FlatRecord> flat_vec;
    std::vector<std::string> str_vec;
    flat_vec.reserve(n);
    str_vec.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
      const std::string s =
          (i == 0U) ? ""
                    : ((i % 19U == 0U) ? make_escaped_str(300U, i)
                                       : ("item_" + std::to_string(i)));
      flat_vec.push_back(FlatRecord{.id = static_cast<int>(i),
                                    .name = "n" + std::to_string(i),
                                    .note = s,
                                    .active = (i % 2U == 0U)});
      str_vec.push_back(s);
    }
    const std::string flat_js = rfl::json::write(flat_vec);
    const std::string str_js = rfl::json::write(str_vec);
    if (n <= 64U) {
      EXPECT_EQ(flat_js, write_dom_reference(flat_vec)) << "n=" << n;
      EXPECT_EQ(str_js, write_dom_reference(str_vec)) << "n=" << n;
    } else {
      const auto frt = rfl::json::read<std::vector<FlatRecord>>(flat_js);
      ASSERT_TRUE(frt.has_value()) << "n=" << n;
      EXPECT_EQ(frt->size(), n);
      EXPECT_EQ((*frt)[n - 1U].note, flat_vec[n - 1U].note);

      const auto srt = rfl::json::read<std::vector<std::string>>(str_js);
      ASSERT_TRUE(srt.has_value()) << "n=" << n;
      EXPECT_EQ(*srt, str_vec);
    }
  }
}

TEST(json, direct_adaptive_reserve_5000_entry_map_and_long_strings) {
  // Mirrors 5,000-entry struct maps (e.g. MainDataResponse::torrents) and
  // heterogeneous maps with tiny early entries followed by long/escaped values.
  std::map<std::string, PatchRecord> big_map;
  for (std::size_t i = 0; i < 5000U; ++i) {
    PatchRecord rec;
    rec.a0 = static_cast<int>(i);
    rec.a1 = static_cast<std::int64_t>(i * 4096U);
    rec.a2 = 0.75;
    rec.a3 = (i % 2U == 0U);
    rec.s0 = "torrent_name_" + std::to_string(i);
    rec.s1 = "/downloads/completed/item_" + std::to_string(i);
    rec.s2 = (i % 250U == 0U) ? make_escaped_str(256U, i) : "clean_ascii_note";
    rec.s3 = "https://tracker.example.test/announce?id=" + std::to_string(i);
    rec.opt0 = 2.0;
    rec.opt1 = false;
    big_map.emplace(make_key(i), std::move(rec));
  }

  const std::string js = rfl::json::write(big_map);
  ASSERT_GT(js.size(), 1000000U);

  // Pre-reserved empty std::string fits in-place with zero reallocation.
  std::string reused;
  reused.reserve(js.size() + 4096U);
  const char* const ptr_keep = reused.data();
  const std::size_t cap_keep = reused.capacity();
  rfl::json::write(big_map, reused);
  EXPECT_EQ(reused, js);
  EXPECT_EQ(reused.data(), ptr_keep);
  EXPECT_EQ(reused.capacity(), cap_keep);

  // clear() + reserve() reuse also stays in-place with exact parity.
  reused.clear();
  rfl::json::write(big_map, reused);
  EXPECT_EQ(reused, js);
  EXPECT_EQ(reused.data(), ptr_keep);
  EXPECT_EQ(reused.capacity(), cap_keep);

  // Early-tiny, late-huge map with > 2 KiB escaped strings.
  std::map<std::string, std::string> hetero;
  for (std::size_t i = 0; i < 80U; ++i) {
    hetero.emplace(make_key(i),
                   i < 4U ? std::string{} : make_escaped_str(2400U, i));
  }
  const std::string hetero_js = rfl::json::write(hetero);
  EXPECT_EQ(hetero_js, write_dom_reference(hetero));
}

TEST(json, direct_write_into_capacity_aware_fits_spills_and_overwrites) {
  std::vector<NestedRecord> obj;
  obj.reserve(120U);
  for (std::size_t i = 0; i < 120U; ++i) {
    obj.push_back(NestedRecord{
        .id = static_cast<int>(i),
        .label = (i % 11U == 0U) ? make_escaped_str(128U, i)
                                 : std::string(96U, 'q'),
        .scores = {1, 2, 3, 4},
        .meta = {{"alpha", "beta"}, {"gamma", "delta\"esc"}},
    });
  }
  const std::string expected = rfl::json::write(obj);
  ASSERT_GT(expected.size(), 20000U);

  // 1. Default-constructed empty output string.
  {
    std::string out;
    rfl::json::write(obj, out);
    EXPECT_EQ(out, expected);
  }

  // 2. clear() + reserve(N) where N >= expected.size(): zero reallocation!
  {
    std::string out = "stale_garbage";
    out.clear();
    out.reserve(expected.size() + 4096U);
    const char* const ptr_before = out.data();
    const std::size_t cap_before = out.capacity();
    rfl::json::write(obj, out);
    EXPECT_EQ(out, expected);
    EXPECT_EQ(out.data(), ptr_before);
    EXPECT_EQ(out.capacity(), cap_before);

    // Repeat clear() + write into same capacity.
    out.clear();
    rfl::json::write(obj, out);
    EXPECT_EQ(out, expected);
    EXPECT_EQ(out.data(), ptr_before);
    EXPECT_EQ(out.capacity(), cap_before);
  }

  // 3. Exact-fit reserve(expected.size()) stays in-place.
  {
    std::string out;
    out.reserve(expected.size());
    const char* const ptr_before = out.data();
    const std::size_t cap_before = out.capacity();
    rfl::json::write(obj, out);
    EXPECT_EQ(out, expected);
    EXPECT_EQ(out.data(), ptr_before);
    EXPECT_EQ(out.capacity(), cap_before);
  }

  // 4. Off-by-1 and small pre-reserved empty string spills cleanly.
  for (const std::size_t cap_req :
       {std::size_t{4096U}, std::size_t{5000U}, expected.size() - 1U}) {
    std::string out;
    out.reserve(cap_req);
    ASSERT_TRUE(out.empty());
    rfl::json::write(obj, out);
    EXPECT_EQ(out, expected) << "cap_req=" << cap_req;
  }

  // 5. Flat-string struct > 4 KiB into clear() + reserve() (clean & escaped)
  //    unlocks slack in-place with zero reallocation.
  {
    const FlatRecord clean_flat{.id = 7,
                                .name = std::string(3000U, 'a'),
                                .note = std::string(3000U, 'b'),
                                .active = true};
    const std::string exp_clean = rfl::json::write(clean_flat);
    std::string out;
    out.reserve(exp_clean.size() + 4096U);
    const char* const p0 = out.data();
    const std::size_t c0 = out.capacity();
    rfl::json::write(clean_flat, out);
    EXPECT_EQ(out, exp_clean);
    EXPECT_EQ(out.data(), p0);
    EXPECT_EQ(out.capacity(), c0);

    const FlatRecord esc_flat{.id = 9,
                              .name = make_escaped_str(3000U, 1U),
                              .note = make_escaped_str(3000U, 2U),
                              .active = false};
    const std::string exp_esc = rfl::json::write(esc_flat);
    out.clear();
    out.reserve(exp_esc.size() + 4096U);
    const char* const p1 = out.data();
    const std::size_t c1 = out.capacity();
    rfl::json::write(esc_flat, out);
    EXPECT_EQ(out, exp_esc);
    EXPECT_EQ(out.data(), p1);
    EXPECT_EQ(out.capacity(), c1);

    // Exact-fit spill edge on escaped flat-string struct.
    std::string small_cap;
    small_cap.reserve(4500U);
    rfl::json::write(esc_flat, small_cap);
    EXPECT_EQ(small_cap, exp_esc);
  }

  // 6. Overwriting non-empty buffer (shrink to tiny payload, grow within cap,
  //    and spill past cap).
  {
    std::string out(expected.size() + 8192U, 'Z');
    const char* const p0 = out.data();
    const std::size_t c0 = out.capacity();
    const FlatRecord tiny{.id = 1, .name = "x", .note = "y", .active = true};
    const std::string exp_tiny = rfl::json::write(tiny);
    rfl::json::write(tiny, out);
    EXPECT_EQ(out, exp_tiny);
    EXPECT_EQ(out.data(), p0);
    EXPECT_EQ(out.capacity(), c0);

    // Grow back up within reserved capacity from tiny size.
    rfl::json::write(obj, out);
    EXPECT_EQ(out, expected);
    EXPECT_EQ(out.data(), p0);
    EXPECT_EQ(out.capacity(), c0);
  }
}

TEST(json, direct_write_into_self_aliasing_and_exception_safety) {
  // Self-aliasing on both small (<4 KiB) and large (>=4 KiB) buffers,
  // including extra reserved capacity beyond size().
  for (const std::size_t sz : {std::size_t{64U}, std::size_t{6000U}}) {
    std::string self_s = make_escaped_str(sz, 3U);
    self_s.reserve(sz + 8192U);
    const std::string exp_self = rfl::json::write(self_s);
    rfl::json::write(self_s, self_s);
    EXPECT_EQ(self_s, exp_self);

    std::string sv_buf(sz, 'v');
    sv_buf.reserve(sz + 8192U);
    const std::string exp_sv = rfl::json::write(std::string_view(sv_buf));
    rfl::json::write(std::string_view(sv_buf), sv_buf);
    EXPECT_EQ(sv_buf, exp_sv);

    AliasHolder holder{.prefix = "pre", .payload = make_escaped_str(sz, 5U)};
    holder.payload.reserve(sz + 8192U);
    const std::string exp_holder = rfl::json::write(holder);
    rfl::json::write(holder, holder.payload);
    EXPECT_EQ(holder.payload, exp_holder);

    std::string cref_buf(sz, 'r');
    cref_buf.reserve(sz + 8192U);
    const std::string exp_cref = rfl::json::write(std::cref(cref_buf));
    rfl::json::write(std::cref(cref_buf), cref_buf);
    EXPECT_EQ(cref_buf, exp_cref);

    std::string sp_buf(sz, 'c');
    sp_buf.reserve(sz + 8192U);
    const std::string exp_sp =
        rfl::json::write(std::span<const char>(sp_buf.data(), sp_buf.size()));
    rfl::json::write(std::span<const char>(sp_buf.data(), sp_buf.size()),
                     sp_buf);
    EXPECT_EQ(sp_buf, exp_sp);
  }

  // Capacity-aware direct_output_may_alias detects pointers inside reserved
  // empty string storage.
  {
    std::string reserved;
    reserved.reserve(8192U);
    ASSERT_TRUE(reserved.empty());
    const char* const inside = reserved.data() + 128U;
    EXPECT_TRUE(rfl::internal::direct::direct_output_may_alias(inside,
                                                               reserved));
  }

  // Exception safety on pre-reserved empty string (fits-before-throw AND
  // spills-before-throw) — exercises C++23 noexcept resize_and_overwrite guard
  // and C++20 bind_output cleanup.
  {
    ThrowingObj nan_small;
    nan_small.items.assign(50U, std::string(64U, 'a'));
    nan_small.bad = std::numeric_limits<double>::quiet_NaN();

    std::string out;
    out.reserve(16384U);
    const std::size_t cap0 = out.capacity();
    EXPECT_THROW(rfl::json::write(nan_small, out), std::runtime_error);
    EXPECT_TRUE(out.empty());
    EXPECT_GE(out.capacity(), cap0);

    // Spill past reserved capacity before hitting NaN.
    ThrowingObj nan_spill;
    nan_spill.items.assign(400U, std::string(64U, 'b'));
    nan_spill.bad = std::numeric_limits<double>::infinity();
    std::string out_spill;
    out_spill.reserve(5000U);
    const std::size_t cap1 = out_spill.capacity();
    EXPECT_THROW(rfl::json::write(nan_spill, out_spill), std::runtime_error);
    EXPECT_TRUE(out_spill.empty());
    EXPECT_GE(out_spill.capacity(), cap1);

    // Invalid UTF-8 throws cleanly without UB on pre-reserved empty buffer.
    const std::string bad_utf8 = std::string(5000U, 'x') + "\xFF\xFE";
    std::string out_utf8;
    out_utf8.reserve(16384U);
    const std::size_t cap2 = out_utf8.capacity();
    EXPECT_THROW(rfl::json::write(bad_utf8, out_utf8), std::runtime_error);
    EXPECT_TRUE(out_utf8.empty());
    EXPECT_GE(out_utf8.capacity(), cap2);
  }
}

TEST(json, direct_generic_and_wide_struct_buffer_reuse) {
  // Generic write(g, out) with clear() + reserve() (fits, spills, throws).
  {
    rfl::Generic::Object root;
    for (int i = 0; i < 200; ++i) {
      root["key_" + std::to_string(i)] = std::string(40U, 'g');
    }
    const rfl::Generic g(std::move(root));
    const std::string exp = rfl::json::write(g);
    ASSERT_GT(exp.size(), 9000U);

    std::string out;
    out.reserve(exp.size() + 4096U);
    const char* const p0 = out.data();
    const std::size_t c0 = out.capacity();
    rfl::json::write(g, out);
    EXPECT_EQ(out, exp);
    EXPECT_EQ(out.data(), p0);
    EXPECT_EQ(out.capacity(), c0);

    std::string spill;
    spill.reserve(4500U);
    rfl::json::write(g, spill);
    EXPECT_EQ(spill, exp);

    rfl::Generic::Object bad_root;
    bad_root["ok"] = std::string(5000U, 'k');
    bad_root["bad"] = std::numeric_limits<double>::quiet_NaN();
    const rfl::Generic bad_g(std::move(bad_root));
    std::string err_out;
    err_out.reserve(16384U);
    const std::size_t cap_err = err_out.capacity();
    EXPECT_THROW(rfl::json::write(bad_g, err_out), std::runtime_error);
    EXPECT_TRUE(err_out.empty());
    EXPECT_GE(err_out.capacity(), cap_err);
  }

  // Wide 240-field required struct (guaranteed-spill hint > 4 KiB) and
  // 160-field all-Omittable sparse struct (stays on stack).
  {
    WideRequired240 wide{};
    wide.wide_text_00_9 = make_escaped_str(64U, 11U);
    wide.wide_text_23_9 = make_escaped_str(64U, 12U);
    const std::string exp_wide = rfl::json::write(wide);
    ASSERT_GT(exp_wide.size(), 4500U);
    EXPECT_EQ(exp_wide, write_dom_reference(wide));

    std::string out;
    out.reserve(exp_wide.size() + 4096U);
    const char* const p0 = out.data();
    const std::size_t c0 = out.capacity();
    rfl::json::write(wide, out);
    EXPECT_EQ(out, exp_wide);
    EXPECT_EQ(out.data(), p0);
    EXPECT_EQ(out.capacity(), c0);

    WideOmittable160 sparse{};
    sparse.o_00_0 = 42;
    sparse.os_15_9 = "only_two";
    const std::string exp_sparse = rfl::json::write(sparse);
    EXPECT_EQ(exp_sparse, "{\"o_00_0\":42,\"os_15_9\":\"only_two\"}");

    out.clear();
    rfl::json::write(sparse, out);
    EXPECT_EQ(out, exp_sparse);
    EXPECT_EQ(out.data(), p0);
    EXPECT_EQ(out.capacity(), c0);
  }
}

}  // namespace test_direct_json_buffer_reuse
