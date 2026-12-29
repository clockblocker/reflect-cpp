#include <gtest/gtest.h>

#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <istream>
#include <limits>
#include <memory>
#include <ostream>
#include <ratio>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <thread>
#include <vector>

namespace test_v31_reflector_wrapper {
struct CustomWrapped {
  int raw = 0;
};

struct FlattenedSkipInner {
  int id = 42;
  std::string label = "init";
};

struct SiblingSkipA {
  int a = 1;
};

using SkipInputNamedTuple =
    rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", int>>;

struct ReverseFieldOrder {
  template <class StructType, class... FieldTypes>
  static auto process(const rfl::NamedTuple<FieldTypes...>& _nt) {
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
      return rfl::make_named_tuple(
          rfl::make_field<
              rfl::internal::nth_element_t<sizeof...(FieldTypes) - 1U - I,
                                           FieldTypes...>::name_>(
              rfl::get<sizeof...(FieldTypes) - 1U - I>(_nt.values()))...);
    }(std::make_index_sequence<sizeof...(FieldTypes)>{});
  }
};

struct AppendExtraField {
  template <class StructType, class... FieldTypes>
  static auto process(const rfl::NamedTuple<FieldTypes...>& _nt) {
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
      return rfl::make_named_tuple(
          rfl::make_field<FieldTypes::name_>(rfl::get<I>(_nt.values()))...,
          rfl::make_field<"appended">(rfl::Literal<"tag">()));
    }(std::make_index_sequence<sizeof...(FieldTypes)>{});
  }
};
}  // namespace test_v31_reflector_wrapper

template <>
inline constexpr bool
    rfl::wire::skip_input<test_v31_reflector_wrapper::FlattenedSkipInner, "id"> =
        true;

template <>
inline constexpr bool
    rfl::wire::skip_input<test_v31_reflector_wrapper::SiblingSkipA, "k"> = true;

template <>
inline constexpr bool rfl::wire::skip_input<
    test_v31_reflector_wrapper::SkipInputNamedTuple, "a"> = true;

namespace rfl {
template <>
struct Reflector<rfl::Attribute<test_v31_reflector_wrapper::CustomWrapped>> {
  using ReflType = int;
  static rfl::Attribute<test_v31_reflector_wrapper::CustomWrapped> to(
      const ReflType& v) noexcept {
    return rfl::Attribute<test_v31_reflector_wrapper::CustomWrapped>(
        test_v31_reflector_wrapper::CustomWrapped{v + 100});
  }
  static ReflType from(
      const rfl::Attribute<test_v31_reflector_wrapper::CustomWrapped>& v) {
    return v.value().raw - 100;
  }
};
}  // namespace rfl

namespace test_v31_p0_regressions {

// ---------------------------------------------------------------------------
// F6: ParserTimePoint pre-epoch fractional, >9 digits, calendar & trailing checks
// ---------------------------------------------------------------------------

TEST(v31_p0_regressions, time_point_pre_epoch_fractional_roundtrip) {
  using MsTp = std::chrono::time_point<std::chrono::system_clock,
                                       std::chrono::milliseconds>;
  // -0.5s must serialize to 1969-12-31T23:59:59.5Z (NOT 1970-01-01T00:00:00.5Z)
  const MsTp minus_half{std::chrono::milliseconds{-500}};
  EXPECT_EQ(rfl::json::write(minus_half), R"("1969-12-31T23:59:59.5Z")");
  auto r_half = rfl::json::read<MsTp>(R"("1969-12-31T23:59:59.5Z")");
  ASSERT_TRUE(r_half) << r_half.error().what();
  EXPECT_EQ(*r_half, minus_half);

  const MsTp minus_1250{std::chrono::milliseconds{-1250}};
  EXPECT_EQ(rfl::json::write(minus_1250), R"("1969-12-31T23:59:58.75Z")");
  auto r_1250 = rfl::json::read<MsTp>(R"("1969-12-31T23:59:58.75Z")");
  ASSERT_TRUE(r_1250) << r_1250.error().what();
  EXPECT_EQ(*r_1250, minus_1250);

  const MsTp minus_1s{std::chrono::milliseconds{-1000}};
  EXPECT_EQ(rfl::json::write(minus_1s), R"("1969-12-31T23:59:59Z")");
  auto r_1s = rfl::json::read<MsTp>(R"("1969-12-31T23:59:59Z")");
  ASSERT_TRUE(r_1s) << r_1s.error().what();
  EXPECT_EQ(*r_1s, minus_1s);
}

TEST(v31_p0_regressions, time_point_strict_validation_and_coarse_range) {
  using SysTp = std::chrono::system_clock::time_point;

  // >9 fractional digits must parse cleanly (truncating sub-nanosecond digits)
  auto over9 = rfl::json::read<SysTp>(R"("2024-01-15T10:30:00.123456789987Z")");
  ASSERT_TRUE(over9) << over9.error().what();

  // Valid leap day accepted
  auto leap = rfl::json::read<SysTp>(R"("2024-02-29T12:00:00Z")");
  ASSERT_TRUE(leap) << leap.error().what();

  // Invalid dates, bare '.', trailing garbage, invalid tz offsets rejected
  const char* invalid_inputs[] = {
      R"("2024-02-31T00:00:00Z")",
      R"("2023-02-29T00:00:00Z")",
      R"("2024-13-01T00:00:00Z")",
      R"("2024-00-01T00:00:00Z")",
      R"("2024-01-01T24:00:00Z")",
      R"("2024-01-01T00:60:00Z")",
      R"("2024-01-01T00:00:60Z")",
      R"("2024-01-15T10:30:00.Z")",
      R"("2024-01-15T10:30:00Zfoo")",
      R"("2024-01-15T10:30:00+05:30bar")",
      R"("2024-01-15T10:30:00+25:00")",
      R"("2024-01-15T10:30:00+00:60")",
      R"("2024-01-15T10:30:00Z\u0000")",
  };
  for (const auto* bad : invalid_inputs) {
    EXPECT_FALSE(rfl::json::read<SysTp>(bad)) << "Unexpectedly accepted " << bad;
  }

  // Coarse seconds duration outside 64-bit nanosecond range ([1678, 2262])
  using SecTp = std::chrono::time_point<std::chrono::system_clock,
                                        std::chrono::seconds>;
  auto far_future = rfl::json::read<SecTp>(R"("2500-06-15T08:09:10Z")");
  ASSERT_TRUE(far_future) << far_future.error().what();
  EXPECT_EQ(rfl::json::write(*far_future), R"("2500-06-15T08:09:10Z")");

  auto far_past = rfl::json::read<SecTp>(R"("1600-02-29T01:02:03Z")");
  ASSERT_TRUE(far_past) << far_past.error().what();
  EXPECT_EQ(rfl::json::write(*far_past), R"("1600-02-29T01:02:03Z")");
}

// ---------------------------------------------------------------------------
// F6: ParserDuration 32-bit days::rep narrowing & checked overflow
// ---------------------------------------------------------------------------

TEST(v31_p0_regressions, duration_no_32bit_days_narrowing_and_overflow_check) {
  // 3,000,000,000 days exceeds 32-bit signed int (INT32_MAX = 2,147,483,647)
  // but fits cleanly into std::chrono::seconds (int64_t).
  const auto ok = rfl::json::read<std::chrono::seconds>(
      R"({"count":3000000000,"unit":"days"})");
  ASSERT_TRUE(ok) << ok.error().what();
  EXPECT_EQ(ok->count(), 3000000000LL * 86400LL);

  // Overflowing target rep (std::chrono::days uses 32-bit int on libstdc++/libc++)
  if constexpr (sizeof(std::chrono::days::rep) == 4) {
    const auto ov = rfl::json::read<std::chrono::days>(
        R"({"count":3000000000,"unit":"days"})");
    EXPECT_FALSE(ov);
  }

  // Overflowing int64_t nanoseconds when scaling huge years count
  const auto ns_ov = rfl::json::read<std::chrono::nanoseconds>(
      R"({"count":100000000000,"unit":"years"})");
  EXPECT_FALSE(ns_ov);
}

// ---------------------------------------------------------------------------
// F1: json::read(std::istream&) sentry flush, badbit & throwing streambuf
// ---------------------------------------------------------------------------

class TruncatingBadBuf : public std::streambuf {
 public:
  explicit TruncatingBadBuf(std::istream* owner) : owner_(owner) {}

 protected:
  std::streamsize xsgetn(char* s, std::streamsize n) override {
    if (emitted_) return 0;
    emitted_ = true;
    if (n > 0) {
      s[0] = '1';
      owner_->setstate(std::ios_base::badbit);
      return 1;
    }
    return 0;
  }
  int_type underflow() override {
    owner_->setstate(std::ios_base::badbit);
    return traits_type::eof();
  }

 private:
  std::istream* owner_;
  bool emitted_ = false;
};

class ThrowingBuf : public std::streambuf {
 protected:
  std::streamsize xsgetn(char*, std::streamsize) override {
    throw std::runtime_error("boom");
  }
  int_type underflow() override { throw std::runtime_error("boom"); }
};

TEST(v31_p0_regressions, json_read_istream_sentry_badbit_and_exceptions) {
  // 1. TruncatingBadBuf emits "1" and sets badbit -> MUST fail, not parse 1.
  std::istream bad_stream(nullptr);
  TruncatingBadBuf trunc_buf(&bad_stream);
  bad_stream.rdbuf(&trunc_buf);
  bad_stream.clear();
  EXPECT_FALSE(rfl::json::read<int>(bad_stream));
  EXPECT_TRUE(bad_stream.bad());

  // 2. Null streambuf sets badbit and returns error.
  std::istream null_stream(nullptr);
  EXPECT_FALSE(rfl::json::read<int>(null_stream));
  EXPECT_TRUE(null_stream.bad());

  // 3. Throwing streambuf sets badbit and returns error (does not leak raw throw).
  ThrowingBuf throw_buf;
  std::istream throw_stream(&throw_buf);
  auto r_throw = rfl::json::read<int>(throw_stream);
  EXPECT_FALSE(r_throw);
  EXPECT_TRUE(throw_stream.bad());

  // 4. Sentry flushes tied ostream before reading (verified via sync count).
  class FlushTrackingBuf : public std::streambuf {
   public:
    int sync_calls = 0;

   protected:
    int sync() override {
      ++sync_calls;
      return 0;
    }
    int_type overflow(int_type ch) override { return ch; }
  };
  FlushTrackingBuf flush_buf;
  std::ostream tied_out(&flush_buf);
  std::istringstream in("42");
  in.tie(&tied_out);
  tied_out << "pending";
  auto r_tied = rfl::json::read<int>(in);
  ASSERT_TRUE(r_tied);
  EXPECT_EQ(*r_tied, 42);
  EXPECT_GE(flush_buf.sync_calls, 1);

  // 4b. Partial-chunk streambuf (0 < xsgetn < 4096) must not truncate!
  class ChunkedBuf : public std::streambuf {
   public:
    explicit ChunkedBuf(std::string data) : data_(std::move(data)) {}

   protected:
    std::streamsize xsgetn(char* dst, std::streamsize count) override {
      if (pos_ >= data_.size() || count <= 0) return 0;
      const std::size_t take =
          std::min<std::size_t>({3U, data_.size() - pos_,
                                 static_cast<std::size_t>(count)});
      std::copy_n(data_.data() + pos_, take, dst);
      pos_ += take;
      return static_cast<std::streamsize>(take);
    }

   private:
    std::string data_;
    std::size_t pos_ = 0;
  };
  ChunkedBuf chunk_buf(R"({"a":12345,"b":"chunked"})");
  std::istream chunk_stream(&chunk_buf);
  struct ChunkRow {
    int a;
    std::string b;
  };
  auto r_chunk = rfl::json::read<ChunkRow>(chunk_stream);
  ASSERT_TRUE(r_chunk) << r_chunk.error().what();
  EXPECT_EQ(r_chunk->a, 12345);
  EXPECT_EQ(r_chunk->b, "chunked");

  // 4c. TruncatingFailBuf (failbit without badbit) must fail cleanly.
  class TruncatingFailBuf : public std::streambuf {
   public:
    explicit TruncatingFailBuf(std::istream* owner) : owner_(owner) {}

   protected:
    std::streamsize xsgetn(char* s, std::streamsize n) override {
      if (n <= 0 || emitted_) return 0;
      emitted_ = true;
      s[0] = '1';
      owner_->setstate(std::ios_base::failbit);
      return 1;
    }

   private:
    std::istream* owner_;
    bool emitted_ = false;
  };
  std::istream fail_stream(nullptr);
  TruncatingFailBuf fail_buf(&fail_stream);
  fail_stream.rdbuf(&fail_buf);
  fail_stream.clear();
  EXPECT_FALSE(rfl::json::read<int>(fail_stream));

  // 4d. stream.exceptions(badbit | failbit) must not leak ios_base::failure.
  ThrowingBuf throw_exc_buf;
  std::istream throw_exc_stream(&throw_exc_buf);
  throw_exc_stream.exceptions(std::ios_base::badbit | std::ios_base::failbit);
  EXPECT_NO_THROW({
    auto r_exc = rfl::json::read<int>(throw_exc_stream);
    EXPECT_FALSE(r_exc);
  });

  // 5. Large multi-chunk (> 8 KiB) stream read succeeds cleanly.
  const std::string big_payload = "\"" + std::string(10000, 'a') + "\"";
  std::istringstream big_in(big_payload);
  auto r_big = rfl::json::read<std::string>(big_in);
  ASSERT_TRUE(r_big);
  EXPECT_EQ(r_big->size(), 10000U);
}

// ---------------------------------------------------------------------------
// P8: rfl::Object thread-safe const find, idempotent duplicates, throwing get
// ---------------------------------------------------------------------------

struct ThrowingCopy {
  static inline bool should_throw = false;
  int v = 0;
  ThrowingCopy() = default;
  explicit ThrowingCopy(int x) : v(x) {}
  ThrowingCopy(const ThrowingCopy& o) : v(o.v) {
    if (should_throw) throw std::runtime_error("copy boom");
  }
  ThrowingCopy(ThrowingCopy&&) noexcept = default;
  ThrowingCopy& operator=(const ThrowingCopy&) = default;
  ThrowingCopy& operator=(ThrowingCopy&&) noexcept = default;
};

TEST(v31_p0_regressions, object_const_find_thread_safe_idempotent_and_throwing_get) {
  rfl::Object<int> obj;
  obj.insert(std::string("k"), 1);
  obj.insert(std::string("other"), 2);
  obj.insert(std::string("k"), 3);

  // Idempotent first-match semantics (no mutable i_ cycling between 1 and 3!)
  EXPECT_EQ(obj.get("k").value(), 1);
  EXPECT_EQ(obj.get("k").value(), 1);
  EXPECT_EQ(obj.at("k"), 1);
  EXPECT_EQ(obj.at("k"), 1);

  // Concurrent const reads must be data-race free
  std::atomic<bool> failed{false};
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&] {
      for (int i = 0; i < 2000; ++i) {
        if (obj.get("k").value() != 1 || obj.get("other").value() != 2 ||
            obj.get("missing").has_value()) {
          failed.store(true);
          break;
        }
      }
    });
  }
  for (auto& th : threads) th.join();
  EXPECT_FALSE(failed.load());

  // Object::get() is non-noexcept and propagates throwing T copy cleanly
  rfl::Object<ThrowingCopy> tobj;
  tobj.insert(std::string("x"), ThrowingCopy{7});
  ThrowingCopy::should_throw = true;
  EXPECT_THROW((void)tobj.get("x"), std::runtime_error);
  ThrowingCopy::should_throw = false;
}

// ---------------------------------------------------------------------------
// D3: DefaultExtraRow preset overwrite parity across RecordSlots & Storage::live
// ---------------------------------------------------------------------------

struct DefaultExtraRow {
  int a = 1;
  rfl::ExtraFields<int> extra = [] {
    rfl::ExtraFields<int> e;
    e["pre"] = 10;
    return e;
  }();
};

struct FlattenedExtraRow {
  rfl::Flatten<DefaultExtraRow> inner;
};

struct NonAssignableVal {
  using ReflectionType = int;
  const int v;
  explicit NonAssignableVal(int x) : v(x) {}
  NonAssignableVal(const NonAssignableVal&) = default;
  NonAssignableVal(NonAssignableVal&&) = default;
  NonAssignableVal& operator=(const NonAssignableVal&) = delete;
  NonAssignableVal& operator=(NonAssignableVal&&) = delete;
  int reflection() const { return v; }
};

struct NonAssignableExtraRow {
  int a = 1;
  rfl::ExtraFields<NonAssignableVal> extra = [] {
    rfl::ExtraFields<NonAssignableVal> e;
    e.emplace(std::string("pre"), NonAssignableVal{10});
    e.emplace(std::string("keep"), NonAssignableVal{20});
    return e;
  }();
};

TEST(v31_p0_regressions, default_extra_fields_no_duplicate_keys_across_paths) {
  // RecordSlots path
  auto r_slot =
      rfl::json::read<DefaultExtraRow, rfl::DefaultIfMissing>(R"({"pre":99})");
  ASSERT_TRUE(r_slot) << r_slot.error().what();
  EXPECT_EQ(r_slot->a, 1);
  EXPECT_EQ(r_slot->extra.size(), 1U);
  EXPECT_EQ(r_slot->extra.get("pre").value(), 99);

  // Storage::live path (transforming processor)
  auto r_camel = rfl::json::read<DefaultExtraRow, rfl::DefaultIfMissing,
                                 rfl::SnakeCaseToCamelCase>(R"({"pre":99})");
  ASSERT_TRUE(r_camel) << r_camel.error().what();
  EXPECT_EQ(r_camel->a, 1);
  EXPECT_EQ(r_camel->extra.size(), 1U);
  EXPECT_EQ(r_camel->extra.get("pre").value(), 99);

  // Storage::live path (Flatten)
  auto r_flat = rfl::json::read<FlattenedExtraRow, rfl::DefaultIfMissing>(
      R"({"pre":99})");
  ASSERT_TRUE(r_flat) << r_flat.error().what();
  EXPECT_EQ(r_flat->inner.value_.a, 1);
  EXPECT_EQ(r_flat->inner.value_.extra.size(), 1U);
  EXPECT_EQ(r_flat->inner.value_.extra.get("pre").value(), 99);

  // Non-assignable ExtraFields mapped value & O(P+M) scaling
  auto r_na = rfl::json::read<NonAssignableExtraRow, rfl::DefaultIfMissing>(
      R"({"pre":99,"fresh":30})");
  ASSERT_TRUE(r_na) << r_na.error().what();
  EXPECT_EQ(r_na->extra.size(), 3U);
  EXPECT_EQ(r_na->extra.get("pre").value().v, 99);
  EXPECT_EQ(r_na->extra.get("keep").value().v, 20);
  EXPECT_EQ(r_na->extra.get("fresh").value().v, 30);

  auto r_na_live =
      rfl::json::read<NonAssignableExtraRow, rfl::DefaultIfMissing,
                      rfl::SnakeCaseToCamelCase>(R"({"pre":99,"fresh":30})");
  ASSERT_TRUE(r_na_live) << r_na_live.error().what();
  EXPECT_EQ(r_na_live->extra.size(), 3U);
  EXPECT_EQ(r_na_live->extra.get("pre").value().v, 99);
  EXPECT_EQ(r_na_live->extra.get("keep").value().v, 20);
  EXPECT_EQ(r_na_live->extra.get("fresh").value().v, 30);

  // Scaling control: 1 preset + 2,000 fresh extra keys must remain O(P + M)
  std::string big_extra = R"({"pre":99)";
  for (int i = 0; i < 2000; ++i) {
    big_extra += ",\"k" + std::to_string(i) + "\":" + std::to_string(i);
  }
  big_extra += '}';
  auto r_scale =
      rfl::json::read<DefaultExtraRow, rfl::DefaultIfMissing,
                      rfl::SnakeCaseToCamelCase>(big_extra);
  ASSERT_TRUE(r_scale) << r_scale.error().what();
  EXPECT_EQ(r_scale->extra.size(), 2001U);
  EXPECT_EQ(r_scale->extra.get("pre").value(), 99);
  EXPECT_EQ(r_scale->extra.get("k1999").value(), 1999);
}

// ---------------------------------------------------------------------------
// SIMP-32..37: read_struct_raw<true> const+ExtraFields, Attribute<DefaultVal>
// schema, nested Rename, SkipSerialization<ExtraFields>, SkipDeserialization
// with non-default-constructible inner, and throwing-move ExtraFields cleanup
// ---------------------------------------------------------------------------

struct ConstSeedExtraRow {
  const std::string tag = "seed-tag";
  int a = 1;
  rfl::ExtraFields<int> extra = [] {
    rfl::ExtraFields<int> e;
    e.emplace(std::string("pre"), 10);
    e.emplace(std::string("keep"), 20);
    return e;
  }();
};

struct ThrowingMoveExtraVal {
  static inline int live = 0;
  static inline int throw_on_move = 0;
  using ReflectionType = int;
  int v;
  explicit ThrowingMoveExtraVal(int x) : v(x) { ++live; }
  ThrowingMoveExtraVal(const ThrowingMoveExtraVal& o) : v(o.v) { ++live; }
  ThrowingMoveExtraVal(ThrowingMoveExtraVal&& o) : v(o.v) {
    if (throw_on_move > 0 && --throw_on_move == 0) {
      throw std::runtime_error("extra move throw");
    }
    ++live;
  }
  ~ThrowingMoveExtraVal() { --live; }
  ThrowingMoveExtraVal& operator=(const ThrowingMoveExtraVal&) = delete;
  ThrowingMoveExtraVal& operator=(ThrowingMoveExtraVal&&) = delete;
  int reflection() const { return v; }
};

struct ConstThrowingExtraRow {
  const std::string tag = "seed-tag";
  rfl::ExtraFields<ThrowingMoveExtraVal> extra = [] {
    rfl::ExtraFields<ThrowingMoveExtraVal> e;
    e.emplace(std::string("pre"), ThrowingMoveExtraVal{10});
    e.emplace(std::string("keep"), ThrowingMoveExtraVal{20});
    return e;
  }();
};

TEST(v31_p0_regressions, simp32_raw_const_with_defaults_and_extra_fields) {
  // Forces read_struct_raw<true> via SnakeCaseToCamelCase (non-preserves_bindings)
  // + const member + DefaultIfMissing + ExtraFields.
  auto r = rfl::json::read<ConstSeedExtraRow, rfl::DefaultIfMissing,
                           rfl::SnakeCaseToCamelCase>(
      R"({"pre":99,"fresh":30})");
  ASSERT_TRUE(r) << r.error().what();
  EXPECT_EQ(r->tag, "seed-tag");
  EXPECT_EQ(r->a, 1);
  EXPECT_EQ(r->extra.size(), 3U);
  EXPECT_EQ(r->extra.get("pre").value(), 99);
  EXPECT_EQ(r->extra.get("keep").value(), 20);
  EXPECT_EQ(r->extra.get("fresh").value(), 30);

  // When no incoming extra arrives, seed ExtraFields must still be preserved.
  auto r_empty = rfl::json::read<ConstSeedExtraRow, rfl::DefaultIfMissing,
                                 rfl::SnakeCaseToCamelCase>(R"({"a":5})");
  ASSERT_TRUE(r_empty) << r_empty.error().what();
  EXPECT_EQ(r_empty->tag, "seed-tag");
  EXPECT_EQ(r_empty->a, 5);
  EXPECT_EQ(r_empty->extra.size(), 2U);
  EXPECT_EQ(r_empty->extra.get("pre").value(), 10);
  EXPECT_EQ(r_empty->extra.get("keep").value(), 20);

  // Sweep throw_on_move across 1..14 so we hit seed.emplace(), incoming
  // decode, AND merge_extra_fields_presets with 2 presets, verifying 0 leaks
  // on every iteration and explicit merge-path error propagation.
  bool saw_merge_throw = false;
  for (int k = 1; k <= 14; ++k) {
    ThrowingMoveExtraVal::live = 0;
    ThrowingMoveExtraVal::throw_on_move = k;
    {
      auto bad = rfl::json::read<ConstThrowingExtraRow, rfl::DefaultIfMissing,
                                 rfl::SnakeCaseToCamelCase>(
          R"({"pre":99,"fresh":30})");
      if (!bad) {
        const auto msg = bad.error().what();
        if (msg.find("extra move throw") != std::string::npos &&
            msg.find("Could not default-construct") == std::string::npos) {
          saw_merge_throw = true;
        }
      }
    }
    ThrowingMoveExtraVal::throw_on_move = 0;
    EXPECT_EQ(ThrowingMoveExtraVal::live, 0) << "leaked at k=" << k;
  }
  EXPECT_TRUE(saw_merge_throw);
}

TEST(v31_p0_regressions, simp34_35_36_37_wrappers_schema_and_skip_extra) {
  // SIMP-34: Attribute<DefaultVal<int>> preserves default & avoids bogus $ref
  struct AttrSchemaRow {
    rfl::Attribute<rfl::DefaultVal<int>> id = 7;
    rfl::Description<"outer desc", rfl::Rename<"wire_x", int>> x = 3;
  };
  const auto schema = rfl::json::to_schema<AttrSchemaRow>();
  EXPECT_EQ(schema.find("Attribute"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("default":7)"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("wire_x")"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("description":"outer desc")"), std::string::npos)
      << schema;

  // Nested Description<Rename<...>> actually renames on read & write (SIMP-37)
  auto parsed = rfl::json::read<AttrSchemaRow>(R"({"id":9,"wire_x":11})");
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->id.value().get(), 9);
  EXPECT_EQ(parsed->x.value().value(), 11);
  EXPECT_EQ(rfl::json::write(*parsed), R"({"id":9,"wire_x":11})");

  // SIMP-35: SkipDeserialization<NoDefault> compiles & preserves member init
  // under DefaultIfMissing and does not falsely claim can_initialize.
  struct NoDefault {
    int v;
    explicit NoDefault(int x) : v(x) {}
  };
  static_assert(!std::is_default_constructible_v<rfl::SkipDeserialization<NoDefault>>);
  static_assert(!std::is_default_constructible_v<
                rfl::DefaultVal<rfl::Description<"d", NoDefault>>>);
  struct SkipNoDefaultRow {
    int a = 1;
    rfl::SkipDeserialization<NoDefault> cache = NoDefault{42};
  };
  auto r_skip_nd =
      rfl::json::read<SkipNoDefaultRow, rfl::DefaultIfMissing>(R"({"a":9})");
  ASSERT_TRUE(r_skip_nd) << r_skip_nd.error().what();
  EXPECT_EQ(r_skip_nd->a, 9);
  EXPECT_EQ(r_skip_nd->cache.value().v, 42);

  // SIMP-36 / SIMP-41: SkipSerialization & SkipDeserialization on ExtraFields
  struct SkipExtraRow {
    int a = 1;
    rfl::SkipSerialization<rfl::ExtraFields<int>> extra;
  };
  SkipExtraRow ser;
  ser.extra.value().emplace(std::string("hidden"), 42);
  EXPECT_EQ(rfl::json::write(ser), R"({"a":1})");

  struct SkipDeserExtraRow {
    int a = 1;
    rfl::SkipDeserialization<rfl::ExtraFields<int>> extra;
  };
  auto r_sde =
      rfl::json::read<SkipDeserExtraRow>(R"({"a":7,"ignored_extra":99})");
  ASSERT_TRUE(r_sde) << r_sde.error().what();
  EXPECT_EQ(r_sde->a, 7);
  EXPECT_TRUE(r_sde->extra.value().empty());
}

// ---------------------------------------------------------------------------
// CP 3.1 P0/P1 & SIMP-39..42 regressions
// ---------------------------------------------------------------------------

TEST(v31_p0_regressions, cp31_p0_1_parser_array_throwing_move_no_leak) {
  // ParserArray throwing move must not terminate or leak (C-array move-only,
  // zero-copy, and partial unwind tests live in
  // tests/json_c_arrays_and_inheritance/test_c_array_const_with_default.cpp).
  for (int k = 1; k <= 8; ++k) {
    ThrowingMoveExtraVal::live = 0;
    ThrowingMoveExtraVal::throw_on_move = k;
    {
      auto bad =
          rfl::json::read<std::array<ThrowingMoveExtraVal, 3>>(R"([1,2,3])");
      (void)bad;
    }
    ThrowingMoveExtraVal::throw_on_move = 0;
    EXPECT_EQ(ThrowingMoveExtraVal::live, 0) << "std::array leak at k=" << k;
  }
}

TEST(v31_p0_regressions, cp31_p0_2_and_p1_1_extra_fields_presets_and_const) {
  // Duplicate SSO preset keys must not mutate live hash-table string_view keys
  rfl::ExtraFields<int> preset_short;
  preset_short.emplace(std::string("pre"), 10);
  preset_short.emplace(std::string("pre"), 20);
  rfl::ExtraFields<int> incoming_short;
  incoming_short.emplace(std::string("pre"), 99);
  rfl::parsing::merge_extra_fields_presets(preset_short, incoming_short);
  EXPECT_EQ(incoming_short.size(), 1U);
  EXPECT_EQ(incoming_short.get("pre").value(), 99);

  // Long (>15B) duplicate preset key with move-only value must not double-move
  const std::string long_k = "very_long_preset_key_exceeding_sso_buffer";
  rfl::ExtraFields<std::unique_ptr<int>> preset_long;
  preset_long.emplace(long_k, std::make_unique<int>(10));
  preset_long.emplace(long_k, std::make_unique<int>(20));
  rfl::ExtraFields<std::unique_ptr<int>> incoming_long;
  incoming_long.emplace(long_k, std::make_unique<int>(99));
  rfl::parsing::merge_extra_fields_presets(preset_long, incoming_long);
  EXPECT_EQ(incoming_long.size(), 1U);
  ASSERT_TRUE(incoming_long.at(long_k) != nullptr);
  EXPECT_EQ(*incoming_long.at(long_k), 99);

  // const rfl::ExtraFields<int> works cleanly on BOTH RecordSlots and
  // read_struct_raw<true> without wiping presets!
  struct ConstExtraFieldsRow {
    int a = 1;
    const rfl::ExtraFields<int> extra = [] {
      rfl::ExtraFields<int> e;
      e.emplace(std::string("pre"), 10);
      e.emplace(std::string("keep"), 20);
      return e;
    }();
  };

  auto r_raw_empty = rfl::json::read<ConstExtraFieldsRow, rfl::DefaultIfMissing,
                                     rfl::SnakeCaseToCamelCase>(R"({"a":5})");
  ASSERT_TRUE(r_raw_empty) << r_raw_empty.error().what();
  EXPECT_EQ(r_raw_empty->extra.size(), 2U);
  EXPECT_EQ(r_raw_empty->extra.get("pre").value(), 10);
  EXPECT_EQ(r_raw_empty->extra.get("keep").value(), 20);

  auto r_raw_in = rfl::json::read<ConstExtraFieldsRow, rfl::DefaultIfMissing,
                                  rfl::SnakeCaseToCamelCase>(
      R"({"pre":99,"fresh":30})");
  ASSERT_TRUE(r_raw_in) << r_raw_in.error().what();
  EXPECT_EQ(r_raw_in->extra.size(), 3U);
  EXPECT_EQ(r_raw_in->extra.get("pre").value(), 99);
  EXPECT_EQ(r_raw_in->extra.get("keep").value(), 20);
  EXPECT_EQ(r_raw_in->extra.get("fresh").value(), 30);

  auto r_slot_empty =
      rfl::json::read<ConstExtraFieldsRow, rfl::DefaultIfMissing>(R"({"a":5})");
  ASSERT_TRUE(r_slot_empty) << r_slot_empty.error().what();
  EXPECT_EQ(r_slot_empty->extra.size(), 2U);
  EXPECT_EQ(r_slot_empty->extra.get("keep").value(), 20);

  auto r_slot_in =
      rfl::json::read<ConstExtraFieldsRow, rfl::DefaultIfMissing>(
          R"({"pre":88,"fresh":40})");
  ASSERT_TRUE(r_slot_in) << r_slot_in.error().what();
  EXPECT_EQ(r_slot_in->extra.size(), 3U);
  EXPECT_EQ(r_slot_in->extra.get("pre").value(), 88);
  EXPECT_EQ(r_slot_in->extra.get("keep").value(), 20);
  EXPECT_EQ(r_slot_in->extra.get("fresh").value(), 40);
}

TEST(v31_p0_regressions, cp31_p0_3_time_point_extremes_and_non_divisor_ratios) {
  using NsTp = std::chrono::sys_time<std::chrono::nanoseconds>;
  const NsTp ns_min = NsTp::min();
  const auto s_min = rfl::json::write(ns_min);
  EXPECT_EQ(s_min, R"("1677-09-21T00:12:43.145224192Z")");
  const auto back_min = rfl::json::read<NsTp>(s_min);
  ASSERT_TRUE(back_min) << back_min.error().what();
  EXPECT_EQ(*back_min, ns_min);

  // microseconds::min() is year -290,308 -> out of 4-digit ISO-8601 range
  // (throws std::out_of_range cleanly with zero signed-int64 overflow UB)
  using UsTp = std::chrono::sys_time<std::chrono::microseconds>;
  EXPECT_THROW((void)rfl::json::write(UsTp::min()), std::out_of_range);

  using SecTp = std::chrono::sys_time<std::chrono::seconds>;
  EXPECT_THROW((void)rfl::json::write(SecTp::max()), std::out_of_range);
  EXPECT_THROW((void)rfl::json::write(SecTp::min()), std::out_of_range);

  using DayTp = std::chrono::sys_time<std::chrono::days>;
  EXPECT_THROW((void)rfl::json::write(DayTp::max()), std::out_of_range);

  using DblTp = std::chrono::sys_time<std::chrono::duration<double>>;
  EXPECT_THROW((void)rfl::json::write(DblTp{std::chrono::duration<double>{
                   std::numeric_limits<double>::quiet_NaN()}}),
               std::out_of_range);
  EXPECT_THROW((void)rfl::json::write(DblTp{std::chrono::duration<double>{
                   std::numeric_limits<double>::infinity()}}),
               std::out_of_range);
  EXPECT_THROW(
      (void)rfl::json::write(DblTp{std::chrono::duration<double>{1e20}}),
      std::out_of_range);

  EXPECT_FALSE(rfl::json::read<NsTp>(R"("2500-01-01T00:00:00Z")"));
  EXPECT_FALSE(rfl::json::read<NsTp>(R"("2262-04-11T23:47:16.999999999Z")"));

  using UnsignedNs =
      std::chrono::sys_time<std::chrono::duration<std::uint64_t, std::nano>>;
  EXPECT_FALSE(rfl::json::read<UnsignedNs>(R"("1969-12-31T23:59:59Z")"));
  EXPECT_FALSE(rfl::json::read<UnsignedNs>(R"("1969-12-31T23:59:59.5Z")"));

  // Non-divisor ratios & pre-epoch truncation toward zero (SIMP-42)
  using TripleNs = std::chrono::sys_time<
      std::chrono::duration<std::int64_t, std::ratio<3, 1000000000>>>;
  const TripleNs t{TripleNs::duration{333333334LL}};
  const auto enc_t = rfl::json::write(t);
  EXPECT_EQ(enc_t, R"("1970-01-01T00:00:01.000000002Z")");
  const auto dec_t = rfl::json::read<TripleNs>(enc_t);
  ASSERT_TRUE(dec_t) << dec_t.error().what();
  EXPECT_EQ(*dec_t, t);

  using ThreeHalvesSec = std::chrono::sys_time<
      std::chrono::duration<std::int64_t, std::ratio<3, 2>>>;
  const auto dec_15 =
      rfl::json::read<ThreeHalvesSec>(R"("1970-01-01T00:00:01.5Z")");
  ASSERT_TRUE(dec_15) << dec_15.error().what();
  EXPECT_EQ(dec_15->time_since_epoch().count(), 1LL);

  // -0.5s into sys_seconds truncates toward zero (0s)
  const auto dec_neg_half =
      rfl::json::read<SecTp>(R"("1969-12-31T23:59:59.5Z")");
  ASSERT_TRUE(dec_neg_half) << dec_neg_half.error().what();
  EXPECT_EQ(dec_neg_half->time_since_epoch().count(), 0LL);
}

TEST(v31_p0_regressions, cp31_p0_4_duration_exact_u128_and_float_bounds) {
  if constexpr (sizeof(std::chrono::days::rep) == 4) {
    const auto ok_max = rfl::json::read<std::chrono::days>(
        R"({"count":185542587100801,"unit":"seconds"})");
    ASSERT_TRUE(ok_max) << ok_max.error().what();
    EXPECT_EQ(ok_max->count(), 2147483647);

    const auto ok_min = rfl::json::read<std::chrono::days>(
        R"({"count":-185542587187201,"unit":"seconds"})");
    ASSERT_TRUE(ok_min) << ok_min.error().what();
    EXPECT_EQ(ok_min->count(), -2147483648);
  }

  using I8Sec = std::chrono::duration<std::int8_t>;
  const auto ok_i8 =
      rfl::json::read<I8Sec>(R"({"count":127999,"unit":"milliseconds"})");
  ASSERT_TRUE(ok_i8) << ok_i8.error().what();
  EXPECT_EQ(ok_i8->count(), 127);

  EXPECT_FALSE(rfl::json::read<std::chrono::milliseconds>(
      R"({"count":9223372036854776,"unit":"seconds"})"));

  using WideWeeks =
      std::chrono::duration<std::int64_t, std::chrono::weeks::period>;
  const auto ok_mw = rfl::json::read<WideWeeks>(
      R"({"count":30000000000000,"unit":"months"})");
  ASSERT_TRUE(ok_mw) << ok_mw.error().what();
  EXPECT_EQ(ok_mw->count(), 130443750000000LL);

  using FloatFemto = std::chrono::duration<float, std::femto>;
  EXPECT_FALSE(rfl::json::read<FloatFemto>(
      R"({"count":9223372036854775807,"unit":"years"})"));
}

struct InnerConstString {
  const std::string tag = "seed";
};

struct OuterNestedConst {
  InnerConstString inner;
  int a = 1;
};

TEST(v31_p0_regressions, cp31_p0_5_nested_const_and_reflector_and_nt_read) {
  // P0-5 (D8): nested const member routes to read_struct_raw<true> (no live UB
  // or static_assert compile failure)
  auto r = rfl::json::read<OuterNestedConst, rfl::DefaultIfMissing,
                           rfl::SnakeCaseToCamelCase>(
      R"({"inner":{"tag":"parsed"},"a":2})");
  ASSERT_TRUE(r) << r.error().what();
  EXPECT_EQ(r->inner.tag, "parsed");
  EXPECT_EQ(r->a, 2);

  // SIMP-41: Reflector<Attribute<CustomWrapped>> takes precedence over generic
  // is_value_wrapper_v forwarding on read & write
  struct ReflWrapRow {
    rfl::Attribute<test_v31_reflector_wrapper::CustomWrapped> w;
  };
  auto rw = rfl::json::read<ReflWrapRow>(R"({"w":7})");
  ASSERT_TRUE(rw) << rw.error().what();
  EXPECT_EQ(rw->w.value().raw, 107);
  EXPECT_EQ(rfl::json::write(*rw), R"({"w":7})");

  // SIMP-41: pointer-to-Rename resolves wire name cleanly under AllowRawPtrs
  struct PtrRenameRow {
    const rfl::Rename<"wire_p", int>* p = nullptr;
  };
  const rfl::Rename<"wire_p", int> val(55);
  EXPECT_EQ((rfl::json::write<rfl::AllowRawPtrs>(PtrRenameRow{.p = &val})),
            R"({"wire_p":55})");

  // NamedTupleParser::read catches throwing move (no std::terminate)
  using ThrowNT = rfl::NamedTuple<rfl::Field<"x", ThrowingMoveExtraVal>>;
  ThrowingMoveExtraVal::live = 0;
  ThrowingMoveExtraVal::throw_on_move = 2;
  {
    auto bad_nt = rfl::json::read<ThrowNT>(R"({"x":5})");
    EXPECT_FALSE(bad_nt);
  }
  ThrowingMoveExtraVal::throw_on_move = 0;
  EXPECT_EQ(ThrowingMoveExtraVal::live, 0);
}

// Counted writer parity test for SkipSerialization<T>* (incl. nullptr) &
// SkipSerialization<ExtraFields<T>> (F-09)
struct CountedProbeWriter {
  static constexpr bool requires_exact_object_size = true;
  struct OutputObjectType {
    std::size_t declared = 0;
    std::size_t emitted = 0;
  };
  struct OutputArrayType {};
  struct OutputVarType {};

  OutputObjectType object_as_root(const std::size_t _size) const {
    return OutputObjectType{_size, 0};
  }
  OutputArrayType array_as_root(const std::size_t) const { return {}; }
  OutputVarType null_as_root() const { return {}; }
  template <class T>
  OutputVarType value_as_root(const T&) const {
    return {};
  }
  OutputObjectType add_object_to_object(const std::string_view,
                                        const std::size_t _size,
                                        OutputObjectType* _p) const {
    ++_p->emitted;
    return OutputObjectType{_size, 0};
  }
  OutputArrayType add_array_to_object(const std::string_view, const std::size_t,
                                      OutputObjectType* _p) const {
    ++_p->emitted;
    return {};
  }
  OutputVarType add_null_to_object(const std::string_view,
                                   OutputObjectType* _p) const {
    ++_p->emitted;
    return {};
  }
  template <class T>
  OutputVarType add_value_to_object(const std::string_view, const T&,
                                    OutputObjectType* _p) const {
    ++_p->emitted;
    return {};
  }
  OutputObjectType add_object_to_array(const std::size_t _size,
                                       OutputArrayType*) const {
    return OutputObjectType{_size, 0};
  }
  OutputArrayType add_array_to_array(const std::size_t,
                                     OutputArrayType*) const {
    return {};
  }
  OutputVarType add_null_to_array(OutputArrayType*) const { return {}; }
  template <class T>
  OutputVarType add_value_to_array(const T&, OutputArrayType*) const {
    return {};
  }
  void end_array(OutputArrayType*) const {}
  void end_object(OutputObjectType* _o) const {
    last_declared = _o->declared;
    last_emitted = _o->emitted;
  }
  mutable std::size_t last_declared = 999;
  mutable std::size_t last_emitted = 888;
};

template <class NT>
struct CountedProbeParser;

template <class... Fs>
struct CountedProbeParser<rfl::NamedTuple<Fs...>> {
  using Type = rfl::parsing::NamedTupleParser<
      rfl::json::Reader, CountedProbeWriter, false, true, false,
      rfl::Processors<rfl::AllowRawPtrs>, Fs...>;
};

TEST(v31_p0_regressions, cp31_counted_writer_skip_ptr_and_skip_extra) {
  struct CountedSkipRow {
    int a = 1;
    const rfl::SkipSerialization<int>* skipped_null = nullptr;
    rfl::SkipSerialization<rfl::ExtraFields<int>> skipped_extra;
  };
  CountedSkipRow row;
  row.skipped_extra.value().emplace(std::string("k"), 7);
  CountedProbeWriter w;
  const auto view = rfl::to_view(row);
  using NTP =
      typename CountedProbeParser<std::remove_cvref_t<decltype(view)>>::Type;
  NTP::write(w, view, rfl::parsing::Parent<CountedProbeWriter>::Root{});
  EXPECT_EQ(w.last_declared, 1U);
  EXPECT_EQ(w.last_emitted, 1U);
}

// ---------------------------------------------------------------------------
// CP 3.2: D5 (ParserResult AddStructName + optional/move-only omission) &
//         D17 (Flatten<Flatten<Inner>> + wire::skip_input across Flatten)
// ---------------------------------------------------------------------------

TEST(v31_p0_regressions, cp32_d5_result_legacy_wire_symmetry) {
  using Outcome = rfl::Result<int>;
  const Outcome ok = 42;
  const Outcome fail = rfl::error("denied");

  const auto ok_bytes = rfl::json::write(ok);
  EXPECT_EQ(ok_bytes, "42");
  const auto ok_back = rfl::json::read<Outcome>(ok_bytes);
  ASSERT_TRUE(ok_back) << "bytes=" << ok_bytes
                       << " err=" << ok_back.error().what();
  ASSERT_TRUE(*ok_back);
  EXPECT_EQ(ok_back->value(), 42);

  const auto fail_bytes = rfl::json::write(fail);
  EXPECT_EQ(fail_bytes, R"({"error":"denied"})");
  const auto fail_back = rfl::json::read<Outcome>(fail_bytes);
  ASSERT_TRUE(fail_back) << "bytes=" << fail_bytes
                         << " err=" << fail_back.error().what();
  ASSERT_FALSE(*fail_back);
  EXPECT_EQ(fail_back->error().what(), "denied");

  const rfl::Result<std::optional<int>> empty_ok = std::optional<int>{};
  EXPECT_EQ(rfl::json::write(empty_ok), "null");
  EXPECT_EQ((rfl::json::write<rfl::NoOptionals>(empty_ok)), "null");

  const rfl::Result<std::unique_ptr<int>> null_ptr = std::unique_ptr<int>{};
  EXPECT_EQ(rfl::json::write(null_ptr), "null");
  const rfl::Result<std::unique_ptr<int>> live_ptr = std::make_unique<int>(7);
  EXPECT_EQ(rfl::json::write(live_ptr), "7");
}

TEST(v31_p0_regressions, cp32_d17_nested_flatten_and_skip_input_propagation) {
  struct Leaf {
    int a = 1;
    rfl::DefaultVal<int> b = 22;
  };
  struct DoubleFlat {
    rfl::Flatten<rfl::Flatten<Leaf>> nested;
    std::string tail;
  };
  static_assert(rfl::internal::has_default_val_v<DoubleFlat>);
  const DoubleFlat src{rfl::Flatten<rfl::Flatten<Leaf>>{rfl::Flatten<Leaf>{
                           Leaf{7, 88}}},
                       "ok"};
  const auto wire = rfl::json::write(src);
  EXPECT_EQ(wire, R"({"a":7,"b":88,"tail":"ok"})");

  auto dec_full = rfl::json::read<DoubleFlat>(wire);
  ASSERT_TRUE(dec_full) << dec_full.error().what();
  EXPECT_EQ(dec_full->nested.get().get().a, 7);
  EXPECT_EQ(dec_full->nested.get().get().b.get(), 88);
  EXPECT_EQ(dec_full->tail, "ok");

  // DefaultVal inside Flatten<Flatten<Leaf>> works when "b" is omitted!
  auto dec_def = rfl::json::read<DoubleFlat>(R"({"a":9,"tail":"def"})");
  ASSERT_TRUE(dec_def) << dec_def.error().what();
  EXPECT_EQ(dec_def->nested.get().get().a, 9);
  EXPECT_EQ(dec_def->nested.get().get().b.get(), 22);
  EXPECT_EQ(dec_def->tail, "def");

  // rfl::Field inside Flatten<Flatten<FieldLeaf>> compiles & round-trips
  struct FieldLeaf {
    rfl::Field<"fx", int> fx;
  };
  struct FieldDoubleFlat {
    rfl::Flatten<rfl::Flatten<FieldLeaf>> nested;
    rfl::Field<"fy", int> fy;
  };
  const FieldDoubleFlat fsrc{
      rfl::Flatten<rfl::Flatten<FieldLeaf>>{rfl::Flatten<FieldLeaf>{
          FieldLeaf{rfl::Field<"fx", int>{5}}}},
      rfl::Field<"fy", int>{6}};
  const auto fwire = rfl::json::write(fsrc);
  EXPECT_EQ(fwire, R"({"fx":5,"fy":6})");
  auto fdec = rfl::json::read<FieldDoubleFlat>(fwire);
  ASSERT_TRUE(fdec) << fdec.error().what();
  EXPECT_EQ(fdec->nested.get().get().fx.get(), 5);
  EXPECT_EQ(fdec->fy.get(), 6);

  // wire::skip_input<FlattenedSkipInner, "id"> propagates through Flatten and
  // nested Flatten in wire::Record, read, and to_schema!
  struct OuterFlatSkip {
    rfl::Flatten<rfl::Flatten<test_v31_reflector_wrapper::FlattenedSkipInner>>
        inner;
    int extra_col = 0;
  };
  using Rec = rfl::wire::Record<OuterFlatSkip>;
  static_assert(Rec::template Field<0>::skip_read);
  static_assert(!Rec::template Field<0>::required);
  static_assert(!Rec::template Field<1>::skip_read);

  auto dec_skip = rfl::json::read<OuterFlatSkip>(
      R"({"id":999,"label":"from_wire","extra_col":5})");
  ASSERT_TRUE(dec_skip) << dec_skip.error().what();
  EXPECT_EQ(dec_skip->inner.get().get().id, 42);
  EXPECT_EQ(dec_skip->inner.get().get().label, "from_wire");
  EXPECT_EQ(dec_skip->extra_col, 5);

  // Schema omits skipped "id" from properties & required
  const auto skip_schema = rfl::json::to_schema<OuterFlatSkip>();
  EXPECT_EQ(skip_schema.find(R"("id")"), std::string::npos) << skip_schema;
  EXPECT_NE(skip_schema.find(R"("label")"), std::string::npos) << skip_schema;
}

// ---------------------------------------------------------------------------
// CP 3.3: SIMP-48..52 & Research CP3.1 P1/P2 regressions
// ---------------------------------------------------------------------------

TEST(v31_p0_regressions, cp33_simp48_checked_scale_remainder_and_large_period) {
  // P1-1 / SIMP-48: kRN1 * kRN2 > UINT64_MAX must preserve division remainder!
  using CustomUs = std::chrono::duration<
      std::int64_t, std::ratio<1000000007LL, 1000000000000000LL>>;
  const auto r1 = rfl::json::read<CustomUs>(R"({"count":1,"unit":"years"})");
  ASSERT_TRUE(r1) << r1.error().what();
  EXPECT_EQ(r1->count(), 31556951779101LL);

  using CustomUs2 = std::chrono::duration<
      std::int64_t, std::ratio<1000000000039LL, 1000000000000000LL>>;
  const auto r2 = rfl::json::read<CustomUs2>(R"({"count":1,"unit":"years"})");
  ASSERT_TRUE(r2) << r2.error().what();
  EXPECT_EQ(r2->count(), 31556951998LL);

  using CustomMs = std::chrono::duration<
      std::int64_t, std::ratio<1000000000000003LL, 1000000000000000000LL>>;
  const auto r3 = rfl::json::read<CustomMs>(R"({"count":1,"unit":"minutes"})");
  ASSERT_TRUE(r3) << r3.error().what();
  EXPECT_EQ(r3->count(), 59999LL);

  // Narrow unsigned Rep duration write (no -Wconstant-conversion)
  using U8Sec = std::chrono::duration<std::uint8_t>;
  EXPECT_EQ(rfl::json::write(U8Sec{7}), R"({"count":7,"unit":"seconds"})");

  // SIMP-48: ParserTimePoint without std::ratio_divide compiles and scales
  // accurately even for Period::num > INT64_MAX / 10^9 coprime to 10^9.
  using BigPrimeTp = std::chrono::sys_time<
      std::chrono::duration<std::int64_t, std::ratio<10000000007LL, 1>>>;
  const auto tp = rfl::json::read<BigPrimeTp>(R"("2286-11-20T17:46:47Z")");
  ASSERT_TRUE(tp) << tp.error().what();
  EXPECT_EQ(tp->time_since_epoch().count(), 1LL);
  EXPECT_EQ(rfl::json::write(*tp), R"("2286-11-20T17:46:47Z")");
}

struct ThrowingMoveWrapperVal {
  static inline int live = 0;
  static inline int throw_on_move = 0;
  using ReflectionType = int;
  int v = 0;
  ThrowingMoveWrapperVal() { ++live; }
  explicit ThrowingMoveWrapperVal(int x) : v(x) { ++live; }
  ThrowingMoveWrapperVal(const ThrowingMoveWrapperVal& o) : v(o.v) { ++live; }
  ThrowingMoveWrapperVal(ThrowingMoveWrapperVal&& o) : v(o.v) {
    if (throw_on_move > 0 && --throw_on_move == 0) {
      throw std::runtime_error("wrapper move boom");
    }
    ++live;
  }
  ThrowingMoveWrapperVal& operator=(const ThrowingMoveWrapperVal&) = default;
  ThrowingMoveWrapperVal& operator=(ThrowingMoveWrapperVal&& o) {
    v = o.v;
    return *this;
  }
  ~ThrowingMoveWrapperVal() { --live; }
  int reflection() const { return v; }
};

struct ThrowingDefaultVal {
  ThrowingDefaultVal() { throw std::runtime_error("default boom"); }
  ThrowingDefaultVal(int) noexcept {}
  ThrowingDefaultVal(ThrowingDefaultVal&&) noexcept = default;
};

struct NonAssignExtraVal {
  using ReflectionType = int;
  const int v;
  explicit NonAssignExtraVal(int x) : v(x) {}
  NonAssignExtraVal(const NonAssignExtraVal&) = default;
  NonAssignExtraVal(NonAssignExtraVal&&) = default;
  NonAssignExtraVal& operator=(const NonAssignExtraVal&) = delete;
  NonAssignExtraVal& operator=(NonAssignExtraVal&&) = delete;
  int reflection() const { return v; }
};

struct AlwaysOkValidator {
  static rfl::Result<ThrowingMoveWrapperVal> validate(
      ThrowingMoveWrapperVal v) noexcept {
    return v;
  }
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{};
  }
};

TEST(v31_p0_regressions, cp33_simp49_50_51_wrappers_schema_and_extras) {
  // SIMP-49: Wrapper noexcept specs
  static_assert(
      !std::is_nothrow_constructible_v<rfl::Skip<ThrowingDefaultVal>,
                                       std::optional<ThrowingDefaultVal>&&>);
  static_assert(
      std::is_nothrow_constructible_v<rfl::Commented<int>,
                                      rfl::Commented<short>&&>);
  static_assert(
      !std::is_nothrow_move_constructible_v<
          rfl::Validator<ThrowingMoveWrapperVal, AlwaysOkValidator>>);
  static_assert(
      !std::is_nothrow_move_assignable_v<
          rfl::Validator<ThrowingMoveWrapperVal, AlwaysOkValidator>>);

  // SIMP-49: ParserDefaultVal / ParserCommented / ParserSkip / generic wrapper
  // catch throwing moves cleanly without std::terminate().
  struct WrapThrowRow {
    rfl::DefaultVal<ThrowingMoveWrapperVal> d;
    rfl::Commented<ThrowingMoveWrapperVal> c;
    rfl::SkipSerialization<ThrowingMoveWrapperVal> s;
    rfl::Description<"desc", ThrowingMoveWrapperVal> desc;
  };
  int saw_ok = 0;
  for (int k = 1; k <= 30; ++k) {
    ThrowingMoveWrapperVal::live = 0;
    ThrowingMoveWrapperVal::throw_on_move = k;
    {
      auto res = rfl::json::read<WrapThrowRow>(
          R"({"d":1,"c":2,"s":3,"desc":4})");
      if (res) ++saw_ok;
    }
    ThrowingMoveWrapperVal::throw_on_move = 0;
    EXPECT_EQ(ThrowingMoveWrapperVal::live, 0) << "wrapper leak at k=" << k;
  }
  EXPECT_GT(saw_ok, 0);

  // SIMP-50 / P2-1: Reflector<Attribute<CustomWrapped>> schema matches read/write
  struct ReflWrapRow {
    rfl::Attribute<test_v31_reflector_wrapper::CustomWrapped> w;
  };
  const auto refl_schema = rfl::json::to_schema<ReflWrapRow>();
  EXPECT_EQ(refl_schema.find(R"("raw")"), std::string::npos) << refl_schema;
  EXPECT_NE(refl_schema.find(R"("type":"integer")"), std::string::npos)
      << refl_schema;

  // SIMP-50 / P2-2: const ExtraFields<NonAssignExtraVal> works on BOTH empty
  // and non-empty incoming objects!
  struct ConstNonAssignExtraRow {
    int a = 1;
    const rfl::ExtraFields<NonAssignExtraVal> extra = [] {
      rfl::ExtraFields<NonAssignExtraVal> e;
      e.emplace(std::string("pre"), NonAssignExtraVal{10});
      e.emplace(std::string("pre"), NonAssignExtraVal{99});
      return e;
    }();
  };
  auto ce_empty =
      rfl::json::read<ConstNonAssignExtraRow, rfl::DefaultIfMissing>(
          R"({"a":2})");
  ASSERT_TRUE(ce_empty) << ce_empty.error().what();
  EXPECT_EQ(ce_empty->a, 2);
  ASSERT_EQ(ce_empty->extra.size(), 1U);
  EXPECT_EQ(ce_empty->extra.get("pre")->v, 10);

  auto ce_nonempty =
      rfl::json::read<ConstNonAssignExtraRow, rfl::DefaultIfMissing>(
          R"({"a":3,"pre":42,"fresh":7})");
  ASSERT_TRUE(ce_nonempty) << ce_nonempty.error().what();
  EXPECT_EQ(ce_nonempty->a, 3);
  ASSERT_EQ(ce_nonempty->extra.size(), 2U);
  EXPECT_EQ(ce_nonempty->extra.get("pre")->v, 42);
  EXPECT_EQ(ce_nonempty->extra.get("fresh")->v, 7);

  // SIMP-50: to_std_array preserves lvalue category (does not move from lvalue)
  std::string lval_arr[2] = {"alpha", "beta"};
  auto copied_arr = rfl::internal::to_std_array(lval_arr);
  EXPECT_EQ(copied_arr[0], "alpha");
  EXPECT_EQ(copied_arr[1], "beta");
  EXPECT_EQ(lval_arr[0], "alpha");
  EXPECT_EQ(lval_arr[1], "beta");

  // SIMP-51 / P2-4: SkipDeserialization<ExtraFields<int>> enforces NoExtraFields
  // and keeps preset intact without bouncing through merge_extra_fields_presets.
  struct SkipExtraNoExtraRow {
    int a = 1;
    rfl::SkipDeserialization<rfl::ExtraFields<int>> extra = [] {
      rfl::ExtraFields<int> e;
      e.emplace(std::string("keep"), 77);
      return e;
    }();
  };
  auto bad_unk = rfl::json::read<SkipExtraNoExtraRow, rfl::NoExtraFields,
                                 rfl::DefaultIfMissing>(
      R"({"a":2,"unknown":5})");
  EXPECT_FALSE(bad_unk);
  auto ok_skip_extra =
      rfl::json::read<SkipExtraNoExtraRow, rfl::NoExtraFields,
                      rfl::DefaultIfMissing>(R"({"a":2})");
  ASSERT_TRUE(ok_skip_extra) << ok_skip_extra.error().what();
  EXPECT_EQ(ok_skip_extra->a, 2);
  EXPECT_EQ(ok_skip_extra->extra.value().get("keep").value(), 77);
  EXPECT_EQ(rfl::json::write(*ok_skip_extra), R"({"a":2,"keep":77})");

  // SIMP-46 / SIMP-52: CanEmitDefault with wrapped DefaultVal
  struct WrappedDefaultSchemaRow {
    rfl::DefaultVal<rfl::Description<"desc", int>> count = 42;
  };
  const auto wd_schema = rfl::json::to_schema<WrappedDefaultSchemaRow>();
  EXPECT_NE(wd_schema.find(R"("default":42)"), std::string::npos) << wd_schema;
}

// ---------------------------------------------------------------------------
// CP 3.4: SIMP-54..59 regressions (skipped extras literal key, D17 Flatten
// owned slots + empty + wrap_in_fields, D5 AddStructName schema & positional,
// nested Reflector<Attribute>, throwing Result/TaggedUnion/Tuple/Variant)
// ---------------------------------------------------------------------------

TEST(v31_p0_regressions, cp34_simp54_skipped_extra_literal_key_and_schema) {
  // Small struct (linear/hint path, K <= 4)
  struct SmallSkipExtra {
    int a = 1;
    rfl::SkipDeserialization<rfl::ExtraFields<int>> extra;
  };
  // Wide struct (indexed NameIndex path, K >= 8)
  struct WideSkipExtra {
    int f0 = 0;
    int f1 = 1;
    int f2 = 2;
    int f3 = 3;
    int f4 = 4;
    int f5 = 5;
    int f6 = 6;
    int f7 = 7;
    rfl::SkipDeserialization<rfl::ExtraFields<int>> extra;
  };

  // Both small (hint/linear) and wide (indexed) MUST reject literal "extra"
  // under NoExtraFields in BOTH ordered and reordered inputs!
  EXPECT_FALSE((rfl::json::read<SmallSkipExtra, rfl::NoExtraFields,
                                rfl::DefaultIfMissing>(R"({"a":1,"extra":5})")));
  EXPECT_FALSE((rfl::json::read<SmallSkipExtra, rfl::NoExtraFields,
                                rfl::DefaultIfMissing>(R"({"extra":5,"a":1})")));
  EXPECT_FALSE((rfl::json::read<WideSkipExtra, rfl::NoExtraFields,
                                rfl::DefaultIfMissing>(
      R"({"f0":0,"f1":1,"f2":2,"f3":3,"f4":4,"f5":5,"f6":6,"f7":7,"extra":5})")));
  EXPECT_FALSE((rfl::json::read<WideSkipExtra, rfl::NoExtraFields,
                                rfl::DefaultIfMissing>(
      R"({"extra":5,"f0":0,"f1":1,"f2":2,"f3":3,"f4":4,"f5":5,"f6":6,"f7":7})")));

  // Schema must NOT advertise additionalProperties for skipped ExtraFields,
  // and must emit additionalProperties:false under NoExtraFields.
  const auto s_def = rfl::json::to_schema<SmallSkipExtra>();
  EXPECT_EQ(s_def.find("additionalProperties"), std::string::npos) << s_def;
  const auto s_no = rfl::json::to_schema<SmallSkipExtra, rfl::NoExtraFields>();
  EXPECT_NE(s_no.find(R"("additionalProperties":false)"), std::string::npos)
      << s_no;
}

TEST(v31_p0_regressions, cp34_simp55_flatten_wrap_empty_const_and_owned_slots) {
  // SIMP-55(1): wrap_in_fields with Flatten<Flatten<TwoFieldLeaf>> + tail
  struct TwoFieldLeaf {
    int a = 1;
    int b = 2;
  };
  struct NestedTwoPlusTail {
    rfl::Flatten<rfl::Flatten<TwoFieldLeaf>> nested;
    std::string tail;
  };
  const NestedTwoPlusTail sample{
      rfl::Flatten<rfl::Flatten<TwoFieldLeaf>>{
          rfl::Flatten<TwoFieldLeaf>{TwoFieldLeaf{10, 20}}},
      "end"};
  const auto nt = rfl::to_named_tuple(sample);
  EXPECT_EQ(rfl::get<"a">(nt), 10);
  EXPECT_EQ(rfl::get<"b">(nt), 20);
  EXPECT_EQ(rfl::get<"tail">(nt), "end");

  // SIMP-55(2): Flatten<EmptyStruct> compiles & round-trips in both RecordSlots
  // and move_from_tuple!
  struct EmptyLeaf {};
  struct WithEmptyFlat {
    rfl::Flatten<EmptyLeaf> empty;
    int x = 0;
  };
  const auto ef_wire = rfl::json::write(WithEmptyFlat{{}, 99});
  EXPECT_EQ(ef_wire, R"({"x":99})");
  auto ef_dec = rfl::json::read<WithEmptyFlat>(ef_wire);
  ASSERT_TRUE(ef_dec) << ef_dec.error().what();
  EXPECT_EQ(ef_dec->x, 99);
  auto ef_from_tup =
      rfl::internal::move_from_tuple<WithEmptyFlat>(rfl::make_tuple(77));
  EXPECT_EQ(ef_from_tup.x, 77);

  // SIMP-55(3): RecordSlots handles Flatten with const leaf + throwing move
  // cleanly through owned leaf slots (zero raw-buffer UB, zero leaks).
  struct ThrowingFlatLeaf {
    const int id = 7;
    ThrowingMoveWrapperVal val;
  };
  struct OuterThrowingFlat {
    rfl::Flatten<rfl::Flatten<ThrowingFlatLeaf>> nested;
    int tail = 0;
  };
  int saw_ok = 0;
  int saw_fail = 0;
  for (int k = 1; k <= 20; ++k) {
    ThrowingMoveWrapperVal::live = 0;
    ThrowingMoveWrapperVal::throw_on_move = k;
    {
      auto res = rfl::json::read<OuterThrowingFlat>(
          R"({"id":12,"val":34,"tail":56})");
      if (res) {
        EXPECT_EQ(res->nested.get().get().id, 12);
        EXPECT_EQ(res->nested.get().get().val.v, 34);
        EXPECT_EQ(res->tail, 56);
        ++saw_ok;
      } else {
        ++saw_fail;
      }
    }
    ThrowingMoveWrapperVal::throw_on_move = 0;
    EXPECT_EQ(ThrowingMoveWrapperVal::live, 0) << "flatten leak at k=" << k;
  }
  EXPECT_GT(saw_fail, 0);
  EXPECT_GT(saw_ok, 0);
}

TEST(v31_p0_regressions, cp34_simp56_result_schema_positional_reflector_noexcept) {
  // Legacy Queue Result<T> schema delegates to T (no #422 tag).
  EXPECT_EQ(rfl::json::to_schema<rfl::Result<int>>(),
            rfl::json::to_schema<int>());

  // SIMP-56(2): Throwing move inside Result & TaggedUnion & Tuple & Variant
  // does NOT call std::terminate() and leaks 0 objects!
  static_assert(!std::is_nothrow_move_constructible_v<
                rfl::Tuple<int, ThrowingMoveWrapperVal>>);
  static_assert(!std::is_nothrow_move_constructible_v<
                rfl::Variant<int, ThrowingMoveWrapperVal>>);
  using ThrowResult = rfl::Result<ThrowingMoveWrapperVal>;
  int res_fail = 0;
  int res_ok = 0;
  for (int k = 1; k <= 25; ++k) {
    ThrowingMoveWrapperVal::live = 0;
    ThrowingMoveWrapperVal::throw_on_move = k;
    {
      auto r = rfl::json::read<ThrowResult>("7");
      if (r) {
        ++res_ok;
      } else {
        ++res_fail;
      }
    }
    ThrowingMoveWrapperVal::throw_on_move = 0;
    EXPECT_EQ(ThrowingMoveWrapperVal::live, 0) << "Result leak at k=" << k;
  }
  EXPECT_GT(res_fail, 0);
  EXPECT_GT(res_ok, 0);

  // SIMP-56(3): Nested Reflector<Attribute<CustomWrapped>> inside Rename<"x", ...>
  struct NestedReflRow {
    rfl::Rename<"wire_w",
                rfl::Attribute<test_v31_reflector_wrapper::CustomWrapped>>
        w;
  };
  static_assert(
      std::is_same_v<
          rfl::wire::representation_t<
              rfl::Rename<"wire_w",
                          rfl::Attribute<
                              test_v31_reflector_wrapper::CustomWrapped>>,
              rfl::wire::Direction::input>,
          int>);
  const auto nr = rfl::json::read<NestedReflRow>(R"({"wire_w":5})");
  ASSERT_TRUE(nr) << nr.error().what();
  EXPECT_EQ(nr->w.value().value().raw, 105);
  EXPECT_EQ(rfl::json::write(*nr), R"({"wire_w":5})");
  const auto nr_schema = rfl::json::to_schema<NestedReflRow>();
  EXPECT_EQ(nr_schema.find(R"("raw")"), std::string::npos) << nr_schema;
  EXPECT_NE(nr_schema.find(R"("type":"integer")"), std::string::npos)
      << nr_schema;

  // Research P1-2: skip_input<SiblingSkipA, "k"> MUST NOT contaminate Outer's
  // own field "k" (exact per-leaf Flatten ancestry chain).
  struct OuterNoLeak {
    rfl::Flatten<test_v31_reflector_wrapper::SiblingSkipA> sa;
    int k = 9;
  };
  using NoLeakRec = rfl::wire::Record<OuterNoLeak>;
  static_assert(!NoLeakRec::template Field<0>::skip_read);
  static_assert(!NoLeakRec::template Field<1>::skip_read);
  static_assert(NoLeakRec::template Field<1>::required);
  const auto nl_dec = rfl::json::read<OuterNoLeak>(R"({"a":5,"k":100})");
  ASSERT_TRUE(nl_dec) << nl_dec.error().what();
  EXPECT_EQ(nl_dec->sa.get().a, 5);
  EXPECT_EQ(nl_dec->k, 100);
  const auto nl_schema = rfl::json::to_schema<OuterNoLeak>();
  EXPECT_NE(nl_schema.find(R"("k")"), std::string::npos) << nl_schema;

  // Research P2-3a: has_fields handles Flatten<NamedTuple<...>> cleanly.
  struct FlattenNtRow {
    rfl::Flatten<rfl::NamedTuple<rfl::Field<"a", int>>> nt;
    rfl::Field<"b", int> b;
  };
  static_assert(rfl::internal::has_fields<FlattenNtRow>());
}

// ---------------------------------------------------------------------------
// CP 4.1 (SIMP-60..66 & Research CP3.4.1 P1-1 / P2-1..2)
// ---------------------------------------------------------------------------

struct HeapThrowOnMove61 {
  static inline int live = 0;
  static inline int throw_on_move = 0;
  static inline int throw_on_copy_assign = 0;
  std::string payload;

  explicit HeapThrowOnMove61(
      std::string s = "heap_allocated_string_payload_0123456789")
      : payload(std::move(s)) {
    ++live;
  }
  HeapThrowOnMove61(const HeapThrowOnMove61& o) : payload(o.payload) { ++live; }
  HeapThrowOnMove61(HeapThrowOnMove61&& o) : payload(std::move(o.payload)) {
    if (throw_on_move > 0 && --throw_on_move == 0) {
      throw std::runtime_error("boom on move");
    }
    ++live;
  }
  HeapThrowOnMove61& operator=(const HeapThrowOnMove61& o) {
    if (throw_on_copy_assign > 0 && --throw_on_copy_assign == 0) {
      throw std::runtime_error("boom on copy assign");
    }
    payload = o.payload;
    return *this;
  }
  HeapThrowOnMove61& operator=(HeapThrowOnMove61&& o) {
    if (throw_on_move > 0 && --throw_on_move == 0) {
      throw std::runtime_error("boom on move assign");
    }
    payload = std::move(o.payload);
    return *this;
  }
  ~HeapThrowOnMove61() { --live; }
  bool operator==(const HeapThrowOnMove61& o) const {
    return payload == o.payload;
  }
};

TEST(v31_p0_regressions, cp41_simp61_tuple_variant_tagged_union_exception_safety) {
  // 1. Tuple copy-assign and move-assign throwing mid-way: no double-free,
  //    recoverable exception, usable & destructible afterwards, live == 0.
  HeapThrowOnMove61::live = 0;
  HeapThrowOnMove61::throw_on_move = 0;
  HeapThrowOnMove61::throw_on_copy_assign = 0;
  {
    rfl::Tuple<HeapThrowOnMove61, HeapThrowOnMove61> dst(
        HeapThrowOnMove61("dst0"), HeapThrowOnMove61("dst1"));
    rfl::Tuple<HeapThrowOnMove61, HeapThrowOnMove61> src(
        HeapThrowOnMove61("src0"), HeapThrowOnMove61("src1"));

    HeapThrowOnMove61::throw_on_copy_assign = 2;
    EXPECT_THROW(dst = src, std::runtime_error);
    HeapThrowOnMove61::throw_on_copy_assign = 0;
    EXPECT_EQ(rfl::get<0>(dst).payload, "src0");
    EXPECT_EQ(rfl::get<1>(dst).payload, "dst1");

    // Move-assign throws on element 2: dst stays live, usable, destructible.
    HeapThrowOnMove61::throw_on_move = 2;
    EXPECT_THROW(dst = std::move(src), std::runtime_error);
    HeapThrowOnMove61::throw_on_move = 0;
    dst = rfl::Tuple<HeapThrowOnMove61, HeapThrowOnMove61>(
        HeapThrowOnMove61("rec0"), HeapThrowOnMove61("rec1"));
    EXPECT_EQ(rfl::get<0>(dst).payload, "rec0");
    EXPECT_EQ(rfl::get<1>(dst).payload, "rec1");
  }
  EXPECT_EQ(HeapThrowOnMove61::live, 0);

  // 2. Variant emplace / operator=(T&&) / operator=(const Variant&) / swap /
  //    valueless_by_exception operations & recovery (including TaggedUnion).
  using V = rfl::Variant<int, HeapThrowOnMove61>;
  static_assert(!noexcept(std::declval<V&>() = std::declval<V&&>()));
  static_assert(!noexcept(std::declval<V&>().swap(std::declval<V&>())));
  {
    V v(42);
    // Throwing emplace when switching int -> HeapThrowOnMove61 leaves v
    // valueless_by_exception, safely destructible, get_if == nullptr,
    // holds_alternative == false, visit throws std::bad_variant_access.
    HeapThrowOnMove61::throw_on_move = 1;
    EXPECT_THROW(v.emplace<HeapThrowOnMove61>("will_throw_on_move"),
                 std::runtime_error);
    HeapThrowOnMove61::throw_on_move = 0;
    EXPECT_TRUE(v.valueless_by_exception());
    EXPECT_EQ(rfl::get_if<int>(&v), nullptr);
    EXPECT_EQ(rfl::get_if<HeapThrowOnMove61>(&v), nullptr);
    EXPECT_FALSE(rfl::holds_alternative<int>(v));
    EXPECT_FALSE(rfl::holds_alternative<HeapThrowOnMove61>(v));
    EXPECT_THROW(v.visit([](const auto&) { return 1; }),
                 std::bad_variant_access);

    // Copy/move from valueless source stays valueless (index NOT reset to 0).
    V copy_of_empty(v);
    EXPECT_TRUE(copy_of_empty.valueless_by_exception());
    V move_of_empty(std::move(copy_of_empty));
    EXPECT_TRUE(move_of_empty.valueless_by_exception());

    // Swap with a live variant transfers value & valueless state cleanly.
    V other(HeapThrowOnMove61("live_other"));
    v.swap(other);
    EXPECT_FALSE(v.valueless_by_exception());
    EXPECT_TRUE(other.valueless_by_exception());
    ASSERT_NE(rfl::get_if<HeapThrowOnMove61>(&v), nullptr);
    EXPECT_EQ(rfl::get<HeapThrowOnMove61>(v).payload, "live_other");

    // Recovery by reassignment onto valueless `other`.
    other = 99;
    EXPECT_FALSE(other.valueless_by_exception());
    EXPECT_EQ(rfl::get<int>(other), 99);

    // Live-to-live swap does not leak moved-from alternative.
    V a(HeapThrowOnMove61("alpha_heap_payload_0123456789"));
    V b(HeapThrowOnMove61("beta_heap_payload_0123456789"));
    std::swap(a, b);
    EXPECT_EQ(rfl::get<HeapThrowOnMove61>(a).payload,
              "beta_heap_payload_0123456789");
    EXPECT_EQ(rfl::get<HeapThrowOnMove61>(b).payload,
              "alpha_heap_payload_0123456789");
  }
  EXPECT_EQ(HeapThrowOnMove61::live, 0);

  // 3. TaggedUnion throwing replacement & recovery.
  struct TuAlpha {
    int a = 1;
    bool operator==(const TuAlpha&) const = default;
  };
  struct TuBeta {
    HeapThrowOnMove61 h;
    bool operator==(const TuBeta&) const = default;
  };
  using TU = rfl::TaggedUnion<"kind", TuAlpha, TuBeta>;
  {
    TU tu = TuAlpha{7};
    TuBeta src{HeapThrowOnMove61("tu_payload_0123456789")};
    // SIMP-85 staging: throwing on first move preserves strong guarantee.
    HeapThrowOnMove61::throw_on_move = 1;
    EXPECT_THROW(tu = std::move(src), std::runtime_error);
    HeapThrowOnMove61::throw_on_move = 0;
    EXPECT_FALSE(tu.variant().valueless_by_exception());
    ASSERT_NE(rfl::get_if<TuAlpha>(&tu.variant()), nullptr);
    EXPECT_EQ(rfl::get<TuAlpha>(tu.variant()).a, 7);

    // Throwing on second move (post-destroy) leaves clean valueless state.
    TuBeta src2{HeapThrowOnMove61("tu_payload_second_move")};
    HeapThrowOnMove61::throw_on_move = 2;
    EXPECT_THROW(tu = std::move(src2), std::runtime_error);
    HeapThrowOnMove61::throw_on_move = 0;
    EXPECT_TRUE(tu.variant().valueless_by_exception());
    EXPECT_EQ(tu.variant().index(), -1);
    EXPECT_TRUE(tu == tu);
    EXPECT_FALSE(tu == TU(TuAlpha{11}));
    tu = TuAlpha{11};
    EXPECT_FALSE(tu.variant().valueless_by_exception());
    ASSERT_NE(rfl::get_if<TuAlpha>(&tu.variant()), nullptr);
    EXPECT_EQ(rfl::get<TuAlpha>(tu.variant()).a, 11);
  }
  EXPECT_EQ(HeapThrowOnMove61::live, 0);
}

TEST(v31_p0_regressions, cp41_simp60_tagged_union_add_struct_name_and_positional) {
  struct Circle {
    double radius = 2.5;
  };
  struct Square {
    double side = 4.0;
  };
  using Shape = rfl::TaggedUnion<"shape_type", Circle, Square>;

  // SIMP-60(1): write, read, ParserTaggedUnion::to_schema, and codec-free
  // rfl::json::to_schema must ALL agree on the wrapper struct name under
  // rfl::AddStructName<"kind">.
  const Shape s = Circle{3.5};
  const auto wire = rfl::json::write<rfl::AddStructName<"kind">>(s);
  const auto decoded = rfl::json::read<Shape, rfl::AddStructName<"kind">>(wire);
  ASSERT_TRUE(decoded) << "wire=" << wire << " err=" << decoded.error().what();
  ASSERT_NE(rfl::get_if<Circle>(&decoded->variant()), nullptr);
  EXPECT_DOUBLE_EQ(rfl::get<Circle>(decoded->variant()).radius, 3.5);

  const auto kpos = wire.find(R"("kind":")");
  ASSERT_NE(kpos, std::string::npos) << wire;
  const auto kend = wire.find('"', kpos + 8);
  ASSERT_NE(kend, std::string::npos) << wire;
  const std::string emitted_kind = wire.substr(kpos + 8, kend - (kpos + 8));

  const auto schema = rfl::json::to_schema<Shape, rfl::AddStructName<"kind">>();
  EXPECT_NE(schema.find(emitted_kind), std::string::npos)
      << "emitted_kind=" << emitted_kind << "\nschema=" << schema;
  EXPECT_EQ(schema.find("true>"), std::string::npos) << schema;

  // SIMP-60(2): AddStructName + SnakeCaseToCamelCase + NoFieldNames positional
  // discriminator round-trip.
  const auto pos_wire =
      rfl::json::write<rfl::AddStructName<"kind">, rfl::SnakeCaseToCamelCase,
                       rfl::NoFieldNames>(s);
  const auto pos_dec =
      rfl::json::read<Shape, rfl::AddStructName<"kind">,
                      rfl::SnakeCaseToCamelCase, rfl::NoFieldNames>(pos_wire);
  ASSERT_TRUE(pos_dec) << "pos_wire=" << pos_wire
                       << " err=" << pos_dec.error().what();
  ASSERT_NE(rfl::get_if<Circle>(&pos_dec->variant()), nullptr);
  EXPECT_DOUBLE_EQ(rfl::get<Circle>(pos_dec->variant()).radius, 3.5);
}

TEST(v31_p0_regressions, cp41_simp62_63_64_flatten_slots_and_skip_input) {
  // SIMP-62 & SIMP-63: Owned-slot Flatten works under renaming processors AND
  // AddStructName (zero raw-buffer UB!).
  struct FlatInner {
    int first_val = 10;
    const int const_val = 20;
  };
  struct FlatOuter {
    rfl::Flatten<FlatInner> inner;
    std::string user_name = "def";
  };
  static_assert(
      rfl::parsing::RecordSlots<FlatOuter,
                                rfl::Processors<rfl::SnakeCaseToCamelCase>>::supported);
  static_assert(
      rfl::parsing::RecordSlots<
          FlatOuter,
          rfl::Processors<rfl::AddStructName<"kind">,
                          rfl::SnakeCaseToCamelCase>>::supported);

  const auto dec_camel = rfl::json::read<FlatOuter, rfl::SnakeCaseToCamelCase>(
      R"({"firstVal":1,"constVal":2,"userName":"ada"})");
  ASSERT_TRUE(dec_camel) << dec_camel.error().what();
  EXPECT_EQ(dec_camel->inner.get().first_val, 1);
  EXPECT_EQ(dec_camel->inner.get().const_val, 2);
  EXPECT_EQ(dec_camel->user_name, "ada");

  const auto wire_asn =
      rfl::json::write<rfl::AddStructName<"kind">, rfl::SnakeCaseToCamelCase>(
          *dec_camel);
  const auto dec_asn =
      rfl::json::read<FlatOuter, rfl::AddStructName<"kind">,
                      rfl::SnakeCaseToCamelCase>(wire_asn);
  ASSERT_TRUE(dec_asn) << dec_asn.error().what();
  EXPECT_EQ(dec_asn->inner.get().const_val, 2);
  EXPECT_EQ(dec_asn->user_name, "ada");

  // SIMP-62 compile-bug guards: Flatten<NamedTuple<CopyOnly>> and
  // Flatten<NonAggregate> must cleanly report supported == false without hard
  // compile errors.
  struct CopyOnly {
    int x = 0;
    CopyOnly() = default;
    CopyOnly(const CopyOnly&) = default;
    CopyOnly(CopyOnly&&) = delete;
  };
  struct FlatCopyOnlyNt {
    rfl::Flatten<rfl::NamedTuple<rfl::Field<"c", CopyOnly>>> nt;
  };
  static_assert(
      !rfl::parsing::RecordSlots<FlatCopyOnlyNt, rfl::Processors<>>::supported);

  struct NonAgg {
    int x = 0;
    NonAgg() = default;
    explicit NonAgg(int v) : x(v) {}
  };
  static_assert(!std::is_aggregate_v<NonAgg>);
  static_assert(
      !rfl::parsing::RecordSlots<NonAgg, rfl::Processors<>>::supported);

  // P2-1 / SIMP-64: Flatten<NamedTuple<...>> propagates wire::skip_input<NT>.
  struct OuterFlatSkipNt {
    rfl::Flatten<test_v31_reflector_wrapper::SkipInputNamedTuple> nt{
        test_v31_reflector_wrapper::SkipInputNamedTuple(
            rfl::make_field<"a">(77), rfl::make_field<"b">(88))};
    rfl::Field<"c", int> c{99};
  };
  using FlatSkipNtRec = rfl::wire::Record<OuterFlatSkipNt>;
  static_assert(FlatSkipNtRec::template Field<0>::skip_read);
  static_assert(!FlatSkipNtRec::template Field<1>::skip_read);
  static_assert(!FlatSkipNtRec::template Field<2>::skip_read);
  const auto fnt_dec =
      rfl::json::read<OuterFlatSkipNt>(R"({"a":1,"b":2,"c":3})");
  ASSERT_TRUE(fnt_dec) << fnt_dec.error().what();
  EXPECT_EQ(rfl::get<"a">(fnt_dec->nt.get()), 77);
  EXPECT_EQ(rfl::get<"b">(fnt_dec->nt.get()), 2);
  EXPECT_EQ(fnt_dec->c.value(), 3);

  // SIMP-64: Custom reordering (Reverse) and appending processors preserve
  // exact per-leaf Flatten wire::skip_input without misalignment!
  struct OuterCustomProc {
    rfl::Flatten<test_v31_reflector_wrapper::FlattenedSkipInner> inner;
    int tail = 5;
  };
  using RevRec = rfl::wire::Record<
      OuterCustomProc, test_v31_reflector_wrapper::ReverseFieldOrder>;
  // Reversed order: [0]="tail", [1]="label", [2]="id" (skip_read == true!).
  static_assert(!RevRec::template Field<0>::skip_read);
  static_assert(!RevRec::template Field<1>::skip_read);
  static_assert(RevRec::template Field<2>::skip_read);

  using AppRec = rfl::wire::Record<
      OuterCustomProc, test_v31_reflector_wrapper::AppendExtraField>;
  // Appended order: [0]="id" (skip_read == true!), [1]="label", [2]="tail", [3]="appended".
  static_assert(AppRec::template Field<0>::skip_read);
  static_assert(!AppRec::template Field<1>::skip_read);
  static_assert(!AppRec::template Field<2>::skip_read);
  static_assert(!AppRec::template Field<3>::skip_read);

  // SIMP-73(2): Nested Processors<Processors<NonPreserving>> MUST NOT flip
  // preserves_bindings to true!
  static_assert(
      !rfl::Processors<rfl::Processors<
          test_v31_reflector_wrapper::ReverseFieldOrder>>::preserves_bindings);
  static_assert(
      rfl::Processors<
          rfl::Processors<rfl::AddStructName<"kind">>>::preserves_bindings);

  // SIMP-78 + SIMP-85: Variant::index() returns -1 when valueless_by_exception(),
  // Variant::emplace<0> perfect-forwards lvalues, and aliased self-member
  // copy/move assignment (including throwing cases) has zero UAF / zero leaks.
  {
    rfl::Variant<int, HeapThrowOnMove61> v(7);
    int lval = 123;
    EXPECT_EQ(v.emplace<0>(lval), 123);
    EXPECT_EQ(lval, 123);
    HeapThrowOnMove61::throw_on_move = 1;
    HeapThrowOnMove61 src1("staging_strong_guarantee");
    EXPECT_THROW(v = std::move(src1), std::runtime_error);
    HeapThrowOnMove61::throw_on_move = 0;
    EXPECT_FALSE(v.valueless_by_exception());
    EXPECT_EQ(rfl::get<int>(v), 123);

    HeapThrowOnMove61::throw_on_move = 2;
    HeapThrowOnMove61 src2("post_destroy_valueless");
    EXPECT_THROW(v = std::move(src2), std::runtime_error);
    HeapThrowOnMove61::throw_on_move = 0;
    EXPECT_TRUE(v.valueless_by_exception());
    EXPECT_EQ(v.index(), -1);
  }
  EXPECT_EQ(HeapThrowOnMove61::live, 0);

  // SIMP-85: Aliased Variant self-member copy & move assignment (non-throwing
  // and throwing under ASan+UBSan+LSan).
  struct AliasHolder {
    std::string s;
    HeapThrowOnMove61 h;
  };
  {
    using AV = rfl::Variant<AliasHolder, std::string>;
    AV v1(AliasHolder{"aliased_copy_payload_0123456789_long_string",
                      HeapThrowOnMove61("h1")});
    v1 = rfl::get<AliasHolder>(v1).s;
    ASSERT_NE(rfl::get_if<std::string>(&v1), nullptr);
    EXPECT_EQ(rfl::get<std::string>(v1),
              "aliased_copy_payload_0123456789_long_string");

    AV v2(AliasHolder{"aliased_move_payload_0123456789_long_string",
                      HeapThrowOnMove61("h2")});
    v2 = std::move(rfl::get<AliasHolder>(v2).s);
    ASSERT_NE(rfl::get_if<std::string>(&v2), nullptr);
    EXPECT_EQ(rfl::get<std::string>(v2),
              "aliased_move_payload_0123456789_long_string");

    // Throwing aliased move from subobject `h` into Variant<AliasHolder, HeapThrowOnMove61>.
    using AHV = rfl::Variant<AliasHolder, HeapThrowOnMove61>;
    AHV v3(AliasHolder{"keep_alive", HeapThrowOnMove61("sub_heap_payload")});
    HeapThrowOnMove61::throw_on_move = 1;
    EXPECT_THROW(v3 = std::move(rfl::get<AliasHolder>(v3).h),
                 std::runtime_error);
    HeapThrowOnMove61::throw_on_move = 0;
    // Strong guarantee: AliasHolder stayed alive and valid!
    ASSERT_NE(rfl::get_if<AliasHolder>(&v3), nullptr);
    EXPECT_EQ(rfl::get<AliasHolder>(v3).s, "keep_alive");

    // Successful aliased move of non-nothrow-movable subobject `h`.
    AHV v4(AliasHolder{"keep_alive", HeapThrowOnMove61("sub_heap_payload")});
    v4 = std::move(rfl::get<AliasHolder>(v4).h);
    ASSERT_NE(rfl::get_if<HeapThrowOnMove61>(&v4), nullptr);
    EXPECT_EQ(rfl::get<HeapThrowOnMove61>(v4).payload, "sub_heap_payload");
  }
  EXPECT_EQ(HeapThrowOnMove61::live, 0);
}

struct ReentrantWriteInner34 {
  std::string payload;
  struct ReflectionType {
    std::string nested;
  };
  ReflectionType reflection() const {
    // Reentrant serialization producing > 8 KiB while outer Writer is also
    // spilled > 8 KiB — exercises ScratchSlot::in_use private malloc fallback.
    std::vector<std::string> inner_vec(200, payload);
    return ReflectionType{rfl::json::write(inner_vec)};
  }
};

struct ReentrantWriteOuter34 {
  std::string head;
  ReentrantWriteInner34 mid;
  std::string tail;
};

struct ThrowingHook34 {
  static inline int calls = 0;
  int v = 0;
  using ReflectionType = int;
  static ThrowingHook34 from_reflection(const int x) {
    ++calls;
    return ThrowingHook34{x};
  }
  int reflection() const {
    ++calls;
    if (v < 0) throw std::runtime_error("hook-boom-34");
    return v;
  }
};

struct AliasWriteDto34 {
  std::string_view borrowed;
  std::string big_pad;
  ThrowingHook34 hook;
};

struct HookHolder34 {
  ThrowingHook34 h;
};

TEST(v31_p0_regressions, v34_scanner_and_writer_boundaries) {
  // 1. SIMP-111 / F-2: BoundaryBuf non-copyable/non-movable & reuse across
  // failure->success, success->success, and inline->spill->small matches fresh.
  {
    using BB = rfl::json::detail::BoundaryBuf;
    static_assert(!std::is_copy_constructible_v<BB>);
    static_assert(!std::is_copy_assignable_v<BB>);
    static_assert(!std::is_move_constructible_v<BB>);
    static_assert(!std::is_move_assignable_v<BB>);

    BB reused;
    auto bad = rfl::json::detail::scan("[[1]]x", reused);
    EXPECT_FALSE(bad.has_value());
    auto ok1 = rfl::json::detail::scan("[[]]", reused);
    ASSERT_TRUE(ok1) << ok1.error().what();
    rfl::json::detail::ArrayCursor c1(*ok1);
    EXPECT_EQ(c1.size(), 1U);
    rfl::json::detail::Token inner1;
    ASSERT_TRUE(c1.next(inner1));
    EXPECT_EQ(inner1.count, 0U);  // NOT stale 1 from failed "[[1]]x"!

    // success->success reuse
    auto ok2 = rfl::json::detail::scan("[[1,2,3]]", reused);
    ASSERT_TRUE(ok2);
    auto ok3 = rfl::json::detail::scan("[[]]", reused);
    ASSERT_TRUE(ok3);
    rfl::json::detail::ArrayCursor c3(*ok3);
    rfl::json::detail::Token inner3;
    ASSERT_TRUE(c3.next(inner3));
    EXPECT_EQ(inner3.count, 0U);

    // inline->spill (40 nested arrays)->small (1 nested array) vs fresh
    std::string big_arr = "[";
    for (int i = 0; i < 40; ++i) {
      if (i > 0) big_arr += ',';
      big_arr += "[1,2]";
    }
    big_arr += "]";
    auto sp = rfl::json::detail::scan(big_arr, reused);
    ASSERT_TRUE(sp) << sp.error().what();
    EXPECT_TRUE(reused.using_heap);
    EXPECT_EQ(reused.size(), 40U);

    auto sm = rfl::json::detail::scan("[[7]]", reused);
    ASSERT_TRUE(sm) << sm.error().what();
    EXPECT_FALSE(reused.using_heap);
    EXPECT_EQ(reused.size(), 1U);
    rfl::json::detail::ArrayCursor csm(*sm);
    rfl::json::detail::Token ism;
    ASSERT_TRUE(csm.next(ism));
    EXPECT_EQ(ism.count, 1U);

    // F-1: 33 nested empty arrays + 600 KiB string (raw hint 9375 > 4096)
    // must genuinely exercise the kMaxInitialReserve == 4096 clamp.
    std::string capped_doc = "[";
    for (int i = 0; i < 33; ++i) capped_doc += "[],";
    capped_doc += '"';
    capped_doc.append(600000U, 'a');
    capped_doc += "\"]";
    BB capped_bb;
    auto cap_tok = rfl::json::detail::scan(capped_doc, capped_bb);
    ASSERT_TRUE(cap_tok) << cap_tok.error().what();
    EXPECT_TRUE(capped_bb.using_heap);
    EXPECT_LE(capped_bb.heap_buf.capacity(), 4096U);
  }

  // 2. R-1: 32B/48B ASCII boundaries, UTF-8/escape at 31/32/33, 64/256 depth,
  // 18/19/20-digit ints, malformed tail before hooks across ReadFlags.
  {
    for (const std::size_t len : {0U, 1U, 31U, 32U, 33U, 47U, 48U, 49U, 64U, 5000U}) {
      const std::string s(len, 'x');
      const auto wire = rfl::json::write(s);
      const auto back = rfl::json::read<std::string>(wire);
      ASSERT_TRUE(back) << "len=" << len << " err=" << back.error().what();
      EXPECT_EQ(*back, s);
    }
    for (const std::size_t ofs : {30U, 31U, 32U, 33U, 47U, 48U, 49U}) {
      std::string utf8_s(ofs, 'a');
      utf8_s += "\xF0\x9F\x98\x80";  // 😀
      utf8_s += "tail";
      const auto wire = rfl::json::write(utf8_s);
      const auto back = rfl::json::read<std::string>(wire);
      ASSERT_TRUE(back) << back.error().what();
      EXPECT_EQ(*back, utf8_s);

      std::string esc_s(ofs, 'b');
      esc_s += "\"\\\n\t";
      esc_s += "end";
      const auto ewire = rfl::json::write(esc_s);
      const auto eback = rfl::json::read<std::string>(ewire);
      ASSERT_TRUE(eback) << eback.error().what();
      EXPECT_EQ(*eback, esc_s);
    }

    // Iterative stack depth boundaries: default 1024 (63/64/65/255/256/1024 OK,
    // 1025 fails) AND explicit 256 limit (256 OK, 257 fails)!
    auto make_nested_arr = [](std::size_t depth) {
      std::string s(depth, '[');
      s += '1';
      s.append(depth, ']');
      return s;
    };
    for (const std::size_t d : {63U, 64U, 65U, 255U, 256U, 1024U}) {
      rfl::json::detail::BoundaryBuf bb;
      auto tok = rfl::json::detail::scan(make_nested_arr(d), bb);
      EXPECT_TRUE(tok.has_value()) << "depth=" << d;
    }
    {
      rfl::json::detail::BoundaryBuf bb;
      auto tok = rfl::json::detail::scan(make_nested_arr(1025U), bb);
      EXPECT_FALSE(tok.has_value());
    }
    {
      rfl::json::detail::BoundaryBuf bb;
      auto tok_ok = rfl::json::detail::scan(
          make_nested_arr(256U), bb, rfl::json::read_default, 256U);
      EXPECT_TRUE(tok_ok.has_value());
      auto tok_fail = rfl::json::detail::scan(
          make_nested_arr(257U), bb, rfl::json::read_default, 256U);
      EXPECT_FALSE(tok_fail.has_value());
    }

    // 18/19/20-digit integer boundaries (both root AND nested inside arrays
    // so ArrayCursor TokenKind::Int exercises 18-digit accumulation + 19/20-digit fallback).
    EXPECT_EQ(rfl::json::read<std::uint64_t>("999999999999999999").value(),
              999999999999999999ULL);
    EXPECT_EQ(rfl::json::read<std::int64_t>("9223372036854775807").value(),
              9223372036854775807LL);
    EXPECT_EQ(rfl::json::read<std::int64_t>("-9223372036854775808").value(),
              (-9223372036854775807LL - 1LL));
    EXPECT_EQ(rfl::json::read<std::uint64_t>("18446744073709551615").value(),
              18446744073709551615ULL);
    EXPECT_FALSE(
        rfl::json::read<std::uint64_t>("18446744073709551616").has_value());
    {
      const auto nested_u = rfl::json::read<std::vector<std::uint64_t>>(
          "[999999999999999999,1000000000000000000,18446744073709551615]");
      ASSERT_TRUE(nested_u) << nested_u.error().what();
      ASSERT_EQ(nested_u->size(), 3U);
      EXPECT_EQ((*nested_u)[0], 999999999999999999ULL);
      EXPECT_EQ((*nested_u)[1], 1000000000000000000ULL);
      EXPECT_EQ((*nested_u)[2], 18446744073709551615ULL);
      EXPECT_FALSE(
          rfl::json::read<std::vector<std::uint64_t>>("[18446744073709551616]")
              .has_value());
      const auto nested_i = rfl::json::read<std::vector<std::int64_t>>(
          "[-999999999999999999,9223372036854775807,-9223372036854775808]");
      ASSERT_TRUE(nested_i) << nested_i.error().what();
      ASSERT_EQ(nested_i->size(), 3U);
      EXPECT_EQ((*nested_i)[0], -999999999999999999LL);
      EXPECT_EQ((*nested_i)[1], 9223372036854775807LL);
      EXPECT_EQ((*nested_i)[2], (-9223372036854775807LL - 1LL));
    }

    // Malformed tail before hooks under ReadFlags (+ positive control proving
    // from_reflection IS invoked on valid input!).
    const auto all_flags = rfl::json::allow_comments |
                           rfl::json::allow_trailing_commas |
                           rfl::json::allow_bom | rfl::json::allow_inf_and_nan;
    ThrowingHook34::calls = 0;
    const auto ok_hook = rfl::json::read<HookHolder34>(
        "\xEF\xBB\xBF/*ok*/{\"h\":7,}", all_flags);
    ASSERT_TRUE(ok_hook) << ok_hook.error().what();
    EXPECT_EQ(ok_hook->h.v, 7);
    EXPECT_EQ(ThrowingHook34::calls, 1);

    ThrowingHook34::calls = 0;
    const auto bad_tail = rfl::json::read<HookHolder34>(
        "\xEF\xBB\xBF/*ok*/{\"h\":1,} trailing", all_flags);
    EXPECT_FALSE(bad_tail.has_value());
    EXPECT_EQ(ThrowingHook34::calls, 0);
  }

  // 3. Slice 2 WriteBuf invariants: write_into self-aliasing + strong exception
  // safety past 4 KiB spill + reentrancy + multi-threaded TLS + Bytestring +
  // ostream + zero-copy string_view.
  {
    std::string dest;
    dest.reserve(8192U);
    dest = "aliased-value-123";
    const AliasWriteDto34 ok_dto{dest, std::string(5000U, 'p'),
                                 ThrowingHook34{42}};
    rfl::json::write_into(ok_dto, dest);
    EXPECT_NE(dest.find(R"("borrowed":"aliased-value-123")"),
              std::string::npos);
    EXPECT_NE(dest.find(R"("hook":42)"), std::string::npos);

    // Strong exception safety even AFTER spilling past 4 KiB stack buffer!
    const std::string saved = dest;
    const AliasWriteDto34 bad_dto{dest, std::string(5000U, 'q'),
                                  ThrowingHook34{-1}};
    EXPECT_THROW(rfl::json::write_into(bad_dto, dest), std::runtime_error);
    EXPECT_EQ(dest, saved);

    // Reentrant serialization (> 8 KiB outer AND > 8 KiB inner)
    const ReentrantWriteOuter34 re_outer{
        std::string(5000U, 'H'),
        ReentrantWriteInner34{std::string(60U, 'M')},
        std::string(5000U, 'T'),
    };
    const std::string re_json = rfl::json::write(re_outer);
    EXPECT_GT(re_json.size(), 20000U);
    EXPECT_TRUE(rfl::json::read<rfl::Generic>(re_json).has_value());

    // Direct Bytestring Base64 with '/' under write_default AND escape_slashes
    const rfl::Bytestring ff3{std::byte{0xFF}, std::byte{0xFF},
                              std::byte{0xFF}};
    EXPECT_EQ(rfl::json::write(ff3), R"("////")");
    EXPECT_EQ(rfl::json::write(ff3, rfl::json::escape_slashes),
              R"("\/\/\/\/")");
    rfl::Bytestring big_bytes(5000U, std::byte{0xAB});
    const auto big_b64 = rfl::json::write(big_bytes);
    const auto big_back = rfl::json::read<rfl::Bytestring>(big_b64);
    ASSERT_TRUE(big_back) << big_back.error().what();
    EXPECT_EQ(*big_back, big_bytes);

    // Direct ostream streaming (> 8 KiB + newline_at_end)
    std::ostringstream oss;
    rfl::json::write(re_outer, oss, rfl::json::newline_at_end);
    EXPECT_EQ(oss.str(), re_json + "\n");

    // Multi-threaded > 8 KiB TLS scratch stress (ASan+LSan+TSan)
    std::vector<std::thread> threads;
    std::atomic<int> passed{0};
    for (int t = 0; t < 4; ++t) {
      threads.emplace_back([t, &passed]() {
        std::string out;
        out.reserve(16384U);
        for (int iter = 0; iter < 12; ++iter) {
          std::vector<std::string> v(200U, std::string(40U, static_cast<char>('a' + t)));
          rfl::json::write_into(v, out);
          if (out.size() > 8000U && out.front() == '[' && out.back() == ']') {
            passed.fetch_add(1, std::memory_order_relaxed);
          }
        }
      });
    }
    for (auto& th : threads) th.join();
    EXPECT_EQ(passed.load(), 48);
  }
}

struct EmptyKeyRow34 {
  rfl::Rename<"", int> empty_k = 1;
  int second = 2;
};

struct BadUtf8KeyRow34 {
  rfl::Rename<"\xFF", int> bad = 1;
};

TEST(v31_p0_regressions, v34_tls_destructor_and_cross_thread_writer_safety) {
  // F-V34-1 / SIMP-119: thread_local destructor constructed BEFORE first >4 KiB
  // write runs AFTER ~ScratchSlotHolder() — must fall back cleanly to private
  // malloc with zero UAF and zero leaks under ASan+LSan+TSan.
  std::atomic<std::size_t> dtor_written{0};
  std::thread([&dtor_written]() {
    struct FlushOnThreadExit {
      std::atomic<std::size_t>* out;
      ~FlushOnThreadExit() {
        const std::string payload(5000U, 'z');
        const std::string wire = rfl::json::write(payload);
        out->store(wire.size(), std::memory_order_relaxed);
      }
    };
    thread_local FlushOnThreadExit flusher{&dtor_written};
    (void)flusher;

    const std::string first = rfl::json::write(std::string(5000U, 'a'));
    ASSERT_EQ(first.size(), 5002U);
  }).join();
  EXPECT_EQ(dtor_written.load(std::memory_order_relaxed), 5002U);

  // G-V34-1(2): Writer spills >4 KiB on Thread A, destroyed on Thread B both
  // after Thread A exits (refs 2->1->0) and concurrently with Thread A reuse.
  for (int round = 0; round < 16; ++round) {
    std::unique_ptr<rfl::json::Writer> w_ptr;
    std::atomic<bool> ready{false};
    std::thread thread_a([&]() {
      auto w = std::make_unique<rfl::json::Writer>();
      auto arr = w->array_as_root(1);
      w->add_value_to_array(std::string(6000U, 'A'), &arr);
      w->end_array(&arr);
      w_ptr = std::move(w);
      ready.store(true, std::memory_order_release);
      for (int i = 0; i < 4; ++i) {
        const auto s = rfl::json::write(std::string(6000U, 'B'));
        EXPECT_EQ(s.size(), 6002U);
      }
    });
    while (!ready.load(std::memory_order_acquire)) {
    }
    if (round % 2 == 0) {
      thread_a.join();
      const std::string out = std::move(*w_ptr).finish();
      EXPECT_EQ(out.size(), 6004U);
      w_ptr.reset();
    } else {
      const std::string out = std::move(*w_ptr).finish();
      EXPECT_EQ(out.size(), 6004U);
      w_ptr.reset();
      thread_a.join();
    }
  }
}

TEST(v31_p0_regressions, v34_scratch_caps_quote_retry_bytestring_and_stream) {
  // G-V34-1(3): soft cap (> 256 KiB + 10 small > 4 KiB spills -> trim) and
  // hard cap (> 4 MiB -> immediate free) under ASan+LSan.
  {
    const std::string mid(300U * 1024U, 'm');
    EXPECT_EQ(rfl::json::write(mid).size(), mid.size() + 2U);
    const std::string small_spill(8192U, 's');
    for (int i = 0; i < 10; ++i) {
      EXPECT_EQ(rfl::json::write(small_spill).size(), small_spill.size() + 2U);
    }
    const std::string huge(5U * 1024U * 1024U, 'h');
    EXPECT_EQ(rfl::json::write(huge).size(), huge.size() + 2U);
    EXPECT_EQ(rfl::json::write(small_spill).size(), small_spill.size() + 2U);
  }

  // G-V34-1(4a): Writer::quote exact 4096-byte stack boundary (end_-ptr_ == 3
  // before 6-byte control escape \u0001 -> src_consumed == 0 -> grow(64) retry).
  {
    std::vector<std::string> v;
    v.push_back(std::string(4089U, 'a'));
    v.push_back(std::string("\x01", 1U));
    const std::string wire = rfl::json::write(v);
    auto back = rfl::json::read<std::vector<std::string>>(wire);
    ASSERT_TRUE(back) << back.error().what();
    EXPECT_EQ(*back, v);
  }

  // G-V34-1(4b): Invalid UTF-8 at exact offsets 0, 47, 48, 49, >4096.
  for (const std::size_t ofs : {0U, 47U, 48U, 49U, 5000U}) {
    std::string bad(ofs, 'a');
    bad.push_back(static_cast<char>(0xFF));
    EXPECT_THROW((void)rfl::json::write(bad), std::runtime_error)
        << "ofs=" << ofs;
  }

  // G-V34-1(4c) / SIMP-130(1): Large all-0xFF Bytestring (rem = 0,1,2 and
  // > 3072 chunk) under escape_slashes verified against exact independently
  // constructed wire string including 1-byte (`\/w==`) and 2-byte (`\/\/8=`)
  // tails.
  for (const std::size_t len : {0U, 1U, 2U, 3U, 3000U, 3001U, 3002U, 4096U}) {
    const rfl::Bytestring bs(len, std::byte{0xFF});
    const std::string wire = rfl::json::write(bs, rfl::json::escape_slashes);
    std::string expected = "\"";
    const std::size_t triplets = len / 3U;
    expected.reserve(triplets * 8U + 16U);
    for (std::size_t t = 0; t < triplets; ++t) {
      expected.append("\\/\\/\\/\\/");
    }
    if (len % 3U == 1U) {
      expected.append("\\/w==");
    } else if (len % 3U == 2U) {
      expected.append("\\/\\/8=");
    }
    expected.push_back('"');
    EXPECT_EQ(wire, expected) << "len=" << len;
    auto back = rfl::json::read<rfl::Bytestring>(wire);
    ASSERT_TRUE(back) << "len=" << len << " err=" << back.error().what();
    EXPECT_EQ(*back, bs);
  }

  // G-V34-1(4d): PreparedKeyType empty key "" and invalid UTF-8 compile-time key.
  EXPECT_EQ(rfl::json::write(EmptyKeyRow34{}), R"({"":1,"second":2})");
  EXPECT_EQ(rfl::json::write(EmptyKeyRow34{}, rfl::json::pretty_two_spaces),
            "{\n  \"\": 1,\n  \"second\": 2\n}");
  EXPECT_THROW((void)rfl::json::write(BadUtf8KeyRow34{}), std::runtime_error);

  // G-V34-1(4e) / SIMP-130(2): finish_stream with BOTH throwing AND
  // non-throwing failed ostream after >4 KiB spill leaves subsequent large
  // writes working cleanly without leaking or corrupting writer state.
  {
    struct FailBuf : std::streambuf {
      int_type overflow(int_type) override { return traits_type::eof(); }
    } fb;
    std::ostream os_throw(&fb);
    os_throw.exceptions(std::ios::badbit | std::ios::failbit);
    EXPECT_THROW(rfl::json::write(std::string(8192U, 'x'), os_throw),
                 std::ios_base::failure);
    EXPECT_EQ(rfl::json::write(std::string(8192U, 'y')).size(), 8194U);

    std::ostream os_nothrow(&fb);
    EXPECT_NO_THROW(rfl::json::write(std::string(8192U, 'z'), os_nothrow));
    EXPECT_FALSE(static_cast<bool>(os_nothrow));
    EXPECT_EQ(rfl::json::write(std::string(8192U, 'w')).size(), 8194U);
  }
}

// ---------------------------------------------------------------------------
// V3.4 Investigation A: Unpadded 0..129B ASan tail safety, 64B SIMD
// differential parity (Scalar/SSSE3/AVX2), and Clinger FP bit-exactness
// ---------------------------------------------------------------------------

TEST(v31_p0_regressions, v34_invA_unpadded_tail_safety_0_to_129) {
  using rfl::json::detail::BoundaryBuf;
  using rfl::json::detail::ScannerIsa;

  const auto active = rfl::json::detail::active_scanner_isa();
  std::vector<ScannerIsa> isas{ScannerIsa::Scalar};
  if (static_cast<std::uint8_t>(active) >=
      static_cast<std::uint8_t>(ScannerIsa::Ssse3)) {
    isas.push_back(ScannerIsa::Ssse3);
  }
  if (static_cast<std::uint8_t>(active) >=
      static_cast<std::uint8_t>(ScannerIsa::Avx2)) {
    isas.push_back(ScannerIsa::Avx2);
  }

  // Exact-size heap allocation places ASan redzones immediately before [0] and
  // immediately after [n-1], proving 0 out-of-bounds reads across 0..129 B.
  auto check_exact = [&](const std::string& src, const bool expect_ok) {
    const std::size_t n = src.size();
    std::unique_ptr<char[]> exact(n > 0U ? new char[n] : nullptr);
    if (n > 0U) {
      std::memcpy(exact.get(), src.data(), n);
    }
    const std::string_view sv(n > 0U ? exact.get() : "", n);
    for (const auto isa : isas) {
      BoundaryBuf bb;
      auto res = rfl::json::detail::scan_with_isa(sv, bb, isa);
      EXPECT_EQ(res.has_value(), expect_ok)
          << "n=" << n << " isa=" << static_cast<int>(isa) << " src=" << src;
    }
    BoundaryBuf bb_def;
    auto res_def = rfl::json::detail::scan(sv, bb_def);
    EXPECT_EQ(res_def.has_value(), expect_ok) << "n=" << n << " src=" << src;
  };

  for (std::size_t n = 0; n <= 129U; ++n) {
    if (n == 0U) {
      check_exact("", false);
      continue;
    }
    // Whitespace-only (invalid)
    check_exact(std::string(n, ' '), false);
    // Single valid integer of length n (no leading zero unless n == 1)
    if (n == 1U) {
      check_exact("0", true);
    } else {
      check_exact("1" + std::string(n - 1U, '2'), true);
    }
    // Valid JSON string of total length n >= 2
    if (n >= 2U) {
      check_exact("\"" + std::string(n - 2U, 'a') + "\"", true);
      // Unclosed string of length n
      check_exact("\"" + std::string(n - 1U, 'a'), false);
    }
    // Valid JSON object {"k":"..."} of exact length n >= 8
    if (n >= 8U) {
      check_exact(std::string(R"({"k":")") + std::string(n - 8U, 'v') + "\"}",
                  true);
      // Truncated object missing closing '}'
      check_exact(std::string(R"({"k":")") + std::string(n - 7U, 'v') + "\"",
                  false);
    }
    // Truncated escape at exact end of buffer
    if (n >= 3U) {
      check_exact("\"" + std::string(n - 2U, 'x') + "\\", false);
    }
    // Truncated UTF-8 lead byte at exact end of buffer
    if (n >= 4U) {
      std::string bad_u = "\"" + std::string(n - 3U, 'x');
      bad_u.push_back(static_cast<char>(0xC3));
      bad_u.push_back('"');
      check_exact(bad_u, false);
    }
  }
}

TEST(v31_p0_regressions, v34_invA_simd_differential_parity_and_boundaries) {
  using rfl::json::detail::BoundaryBuf;
  using rfl::json::detail::ScannerIsa;

  const auto active = rfl::json::detail::active_scanner_isa();
  std::vector<ScannerIsa> isas{ScannerIsa::Scalar};
  if (static_cast<std::uint8_t>(active) >=
      static_cast<std::uint8_t>(ScannerIsa::Ssse3)) {
    isas.push_back(ScannerIsa::Ssse3);
  }
  if (static_cast<std::uint8_t>(active) >=
      static_cast<std::uint8_t>(ScannerIsa::Avx2)) {
    isas.push_back(ScannerIsa::Avx2);
  }

  auto check_all_isas = [&](const std::string& doc, const bool expect_ok) {
    for (const auto isa : isas) {
      BoundaryBuf bb;
      auto res = rfl::json::detail::scan_with_isa(doc, bb, isa);
      EXPECT_EQ(res.has_value(), expect_ok)
          << "isa=" << static_cast<int>(isa) << " len=" << doc.size();
    }
  };

  // 1. Real FANUC RMI packets & small_rpc end-to-end decode + differential scan
  const std::string fanuc_cart =
      R"({"Command":"FRC_ReadCartesianPosition","ErrorID":0,"TimeTag":123456,)"
      R"("Configuration":{"UToolNumber":1,"UFrameNumber":2,"Front":1,"Up":1,"Left":0,"Flip":0,"Turn4":0,"Turn5":0,"Turn6":0},)"
      R"("Position":{"X":450.25,"Y":-120.5,"Z":300.75,"W":179.5,"P":0.25,"R":-45.0,"Ext1":0.0,"Ext2":0.0,"Ext3":0.0},"Group":1})";
  const std::string small_rpc =
      R"({"jsonrpc":"2.0","id":9007199254740991,"method":"scene.item.setTransform",)"
      R"("params":{"method_target":"main-canvas-overlay","request_seq":42198,)"
      R"("priority":true,"tenant":"studio-east-04","flags":[1,2,4,8,16,32]}})";
  check_all_isas(fanuc_cart, true);
  check_all_isas(small_rpc, true);
  ASSERT_TRUE(rfl::json::read<rfl::Generic>(fanuc_cart).has_value());
  ASSERT_TRUE(rfl::json::read<rfl::Generic>(small_rpc).has_value());

  // 2. Backslash runs of length 1..67 crossing 64B boundary (even vs odd)
  for (std::size_t bs_count = 1; bs_count <= 67U; ++bs_count) {
    const std::string pad(60U - (bs_count % 7U), 'a');
    if (bs_count % 2U == 0U) {
      const std::string valid_doc =
          "\"" + pad + std::string(bs_count, '\\') + "\"";
      check_all_isas(valid_doc, true);
      auto decoded = rfl::json::read<std::string>(valid_doc);
      ASSERT_TRUE(decoded) << "bs_count=" << bs_count;
      EXPECT_EQ(*decoded, pad + std::string(bs_count / 2U, '\\'));
    } else {
      // Odd backslash run escapes closing '"' -> unclosed string!
      const std::string unclosed =
          "\"" + pad + std::string(bs_count, '\\') + "\"";
      check_all_isas(unclosed, false);
      // Adding another '"' after the escaped '"' closes it cleanly.
      const std::string closed = unclosed + "\"";
      check_all_isas(closed, true);
      auto decoded = rfl::json::read<std::string>(closed);
      ASSERT_TRUE(decoded) << "bs_count=" << bs_count;
      EXPECT_EQ(*decoded, pad + std::string(bs_count / 2U, '\\') + "\"");
    }
  }

  // 3. Surrogate pair \uD800\uDC00 & UTF-8 2/3/4B crossing offsets 52..65
  for (std::size_t ofs = 52U; ofs <= 65U; ++ofs) {
    const std::string surr_ok =
        "{\"k\":\"" + std::string(ofs, 'a') + "\\uD83D\\uDE80tail\"}";
    check_all_isas(surr_ok, true);
    auto g = rfl::json::read<std::map<std::string, std::string>>(surr_ok);
    ASSERT_TRUE(g) << "ofs=" << ofs;
    EXPECT_EQ(g->at("k"), std::string(ofs, 'a') + "\xF0\x9F\x9A\x80" + "tail");

    // Bad surrogate pairs crossing 64B boundary
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\\uD800tail\"}",
                   false);
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\\uDC00tail\"}",
                   false);
    check_all_isas(
        "{\"k\":\"" + std::string(ofs, 'a') + "\\uD800\\u0041tail\"}", false);

    // Valid & truncated multi-byte UTF-8 crossing 64B boundary
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\xC3\xA9" + "z\"}",
                   true);
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\xE2\x82\xAC" + "z\"}",
                   true);
    check_all_isas(
        "{\"k\":\"" + std::string(ofs, 'a') + "\xF0\x9F\x98\x80" + "z\"}",
        true);
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\xC3" + "\"}", false);
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\xE2\x82" + "\"}",
                   false);
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\xF0\x9F\x98" + "\"}",
                   false);
    check_all_isas("{\"k\":\"" + std::string(ofs, 'a') + "\x80" + "z\"}",
                   false);
  }

  // 4. Empty string "" split right across byte 63/64 (root, key, value)
  {
    const std::string root_empty = std::string(63U, ' ') + "\"\"";
    check_all_isas(root_empty, true);
    auto s = rfl::json::read<std::string>(root_empty);
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->empty());

    const std::string obj_empty =
        "{" + std::string(62U, ' ') + "\"\":\"\"" + "}";
    check_all_isas(obj_empty, true);
    auto m = rfl::json::read<std::map<std::string, std::string>>(obj_empty);
    ASSERT_TRUE(m);
    EXPECT_EQ(m->at(""), "");
  }

  // 5. Numbers & literals split across byte 60..65 + bad trailing chars
  for (std::size_t pad_len = 58U; pad_len <= 65U; ++pad_len) {
    const std::string p(pad_len, ' ');
    check_all_isas("[" + p + "123456," + "-120.5," + "true," + "false," +
                       "null]",
                   true);
    check_all_isas("[" + p + "123abc]", false);
    check_all_isas("[" + p + "trueX]", false);
    check_all_isas("[" + p + "01]", false);
    check_all_isas("[" + p + "1.]", false);
    check_all_isas("[" + p + "1e]", false);
  }

  // 6. Adversarial backslash/control/non-ASCII outside strings & escaped keys
  check_all_isas(std::string(62U, ' ') + R"({"a":"ok"\"b":1})", false);
  check_all_isas(std::string(62U, ' ') + R"({"a":\"b"})", false);
  check_all_isas(std::string(63U, ' ') + "\x80", false);
  check_all_isas("{\"a\":\"" + std::string(60U, 'x') + std::string("\x01", 1) +
                     "\"}",
                 false);
  check_all_isas("{\"a\":1}" + std::string(64U, ' ') + "trailing", false);

  // Escaped keys + ObjectCursor copy independence (EscScratch)
  {
    const std::string esc_key_doc =
        std::string(60U, ' ') + R"({"wire\u002did":42,"a\"b\\c":99})";
    check_all_isas(esc_key_doc, true);
    BoundaryBuf bb;
    auto tok = rfl::json::detail::scan(esc_key_doc, bb);
    ASSERT_TRUE(tok);
    rfl::json::detail::ObjectCursor c1(*tok);
    std::string_view k1;
    rfl::json::detail::Token v1;
    ASSERT_TRUE(c1.next(k1, v1));
    EXPECT_EQ(k1, "wire-id");
    EXPECT_EQ(v1.integer().value().magnitude, 42U);
    // Copy cursor AFTER escaped key allocated EscScratch -> independent!
    rfl::json::detail::ObjectCursor c2(c1);
    std::string_view k2a, k2b;
    rfl::json::detail::Token v2a, v2b;
    ASSERT_TRUE(c1.next(k2a, v2a));
    ASSERT_TRUE(c2.next(k2b, v2b));
    EXPECT_EQ(k2a, "a\"b\\c");
    EXPECT_EQ(k2b, "a\"b\\c");
    EXPECT_EQ(v2a.integer().value().magnitude, 99U);
    EXPECT_EQ(v2b.integer().value().magnitude, 99U);
  }

  // Exact error message parity across all ISAs
  {
    const std::string faulty =
        R"({"firstName":"Homer";"lastName":"Simpson";"birthday":"1987-04-19"})";
    for (const auto isa : isas) {
      BoundaryBuf bb;
      auto res = rfl::json::detail::scan_with_isa(faulty, bb, isa);
      ASSERT_FALSE(res.has_value());
      EXPECT_EQ(
          res.error().what(),
          "Could not parse document: unexpected character, expected ',' or '}'");
    }
  }

  // Depth limit 255/256 OK, 257 FAIL across all ISAs
  {
    auto make_arr = [](std::size_t d) {
      std::string s(d, '[');
      s += '1';
      s.append(d, ']');
      return s;
    };
    check_all_isas(make_arr(255U), true);
    check_all_isas(make_arr(256U), true);
    check_all_isas(make_arr(257U), true);
    check_all_isas(make_arr(1024U), true);
    check_all_isas(make_arr(1025U), false);
    for (const auto isa : isas) {
      BoundaryBuf bb;
      EXPECT_TRUE(rfl::json::detail::scan_with_isa(
                      make_arr(256U), bb, isa, rfl::json::read_default, nullptr,
                      256U)
                      .has_value());
      EXPECT_FALSE(rfl::json::detail::scan_with_isa(
                       make_arr(257U), bb, isa, rfl::json::read_default,
                       nullptr, 256U)
                       .has_value());
    }
  }

  // Zero user hooks on >64B document with malformed tail
  {
    const std::string bad_tail_big =
        std::string(64U, ' ') + R"({"h":7} trailing_garbage)";
    ThrowingHook34::calls = 0;
    EXPECT_FALSE(rfl::json::read<HookHolder34>(bad_tail_big).has_value());
    EXPECT_EQ(ThrowingHook34::calls, 0);
  }
}

TEST(v31_p0_regressions, v34_invA_clinger_fp_bit_exact_parity) {
  const char* const samples[] = {
      "0.0",
      "-0.0",
      "450.25",
      "-120.5",
      "300.75",
      "179.5",
      "0.25",
      "-45.0",
      "10.5",
      "-25.25",
      "45.0",
      "-60.5",
      "90.0",
      "0.1",
      "0.2",
      "0.3",
      "37.781157",
      "-122.40061283",
      "16777215.0",
      "16777216.0",
      "16777217.0",
      "1.5e-10",
      "1.5e10",
      "1.5e-11",
      "1.5e11",
      "9007199254740991.0",
      "9007199254740992.0",
      "9007199254740993.0",
      "1.23456789012345e-22",
      "1.23456789012345e22",
      "1.23456789012345e-23",
      "1.23456789012345e23",
      "0.0000000000000000000001e+20",
      "0.0000000000000000000000001e+25",
      "1.0000000596046448",
      "7.038531e-26",
      "7.006492321624086e-46",
      "3.4028235e38",
  };

  for (const char* const s : samples) {
    const std::string_view sv(s);
    // Test both root and nested inside JSON array (TokenKind::Float path!)
    const std::string arr = std::string("[") + s + "]";

    float ref_f = 0.0F;
    const auto [pf, ecf] = std::from_chars(sv.data(), sv.data() + sv.size(), ref_f);
    if (ecf == std::errc{} && pf == sv.data() + sv.size()) {
      auto r_root = rfl::json::read<float>(sv);
      ASSERT_TRUE(r_root) << "float root " << s;
      EXPECT_EQ(std::bit_cast<std::uint32_t>(*r_root),
                std::bit_cast<std::uint32_t>(ref_f))
          << "float root mismatch for " << s;
      auto r_arr = rfl::json::read<std::vector<float>>(arr);
      ASSERT_TRUE(r_arr) << "float arr " << s;
      EXPECT_EQ(std::bit_cast<std::uint32_t>((*r_arr)[0]),
                std::bit_cast<std::uint32_t>(ref_f))
          << "float arr mismatch for " << s;
    }

    double ref_d = 0.0;
    const auto [pd, ecd] = std::from_chars(sv.data(), sv.data() + sv.size(), ref_d);
    if (ecd == std::errc{} && pd == sv.data() + sv.size()) {
      auto r_root = rfl::json::read<double>(sv);
      ASSERT_TRUE(r_root) << "double root " << s;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(*r_root),
                std::bit_cast<std::uint64_t>(ref_d))
          << "double root mismatch for " << s;
      auto r_arr = rfl::json::read<std::vector<double>>(arr);
      ASSERT_TRUE(r_arr) << "double arr " << s;
      EXPECT_EQ(std::bit_cast<std::uint64_t>((*r_arr)[0]),
                std::bit_cast<std::uint64_t>(ref_d))
          << "double arr mismatch for " << s;
    }
  }
}

namespace invb_b1_fixtures {
struct OptPresetLiveDto {
  int a = 1;
  std::optional<int> opt_preset = 5;
  std::optional<std::string> opt_str;
};

struct NestedPod {
  float x = 0.0f;
  float y = 0.0f;
  int z = 0;
};

struct OuterDirectLive {
  std::string label;
  NestedPod pod;
  std::optional<NestedPod> opt_pod;
  bool flag = false;
};

struct OuterWithAllocNsdmi {
  std::string cmd = "FRC_LongAllocatingDefaultMemberInitializer";
  int err_id;
  NestedPod pod;
};

struct DescWrappedDto {
  rfl::Description<"u64 opt", std::optional<std::uint64_t>> a;
  rfl::Description<"bool opt", std::optional<bool>> b;
  rfl::Description<"renamed str", rfl::Rename<"wire_s", std::string>> s;
  rfl::Description<"defaulted", rfl::DefaultVal<int>> d = 77;
};

struct WideExtraDto {
  int id;
  rfl::ExtraFields<int> extras;
};

struct EmptyDto {};

struct MultiLenKeys {
  int a;
  int ab;
  int abc;
  int abcd;
  int abcde;
  int abcdefg;
  int abcdefgh;
  int abcdefghi;
  int abcdefghijklmno;
  int abcdefghijklmnop;
  int abcdefghijklmnopq;
};

struct MentionWithStdArray {
  std::int64_t id{};
  std::array<std::int64_t, 2> indices{};
  std::string screen_name;
};

struct EntitiesWithStdArray {
  std::vector<MentionWithStdArray> user_mentions;
};

struct Simp130CustomStrProc {
  template <class StructType, class NamedTupleType>
  static auto process(NamedTupleType&& _nt) {
    return std::forward<NamedTupleType>(_nt);
  }
};
}  // namespace invb_b1_fixtures

}  // namespace test_v31_p0_regressions

namespace rfl::parsing {
template <class R, class W>
struct Parser<R, W, std::string,
              Processors<test_v31_p0_regressions::invb_b1_fixtures::
                             Simp130CustomStrProc>> {
  using InputVarType = typename R::InputVarType;
  static Result<std::string> read(const R& _r, const InputVarType& _var) {
    return _r.template to_basic_type<std::string>(_var);
  }
  template <class P>
  static void write(const W& _w, const std::string& _str, const P& _parent) {
    const std::string tagged = "CUSTOM:" + _str;
    Parent<W>::add_value(_w, tagged, _parent);
  }
};
}  // namespace rfl::parsing

namespace test_v31_p0_regressions {

TEST(v31_p0_regressions, v34_invB1_shared_d3_hotpath_invariants) {
  using namespace invb_b1_fixtures;

  // 1. Direct-live omitted std::optional with non-empty NSDMI MUST reset to
  // std::nullopt unless DefaultIfMissing is active.
  {
    auto r = rfl::json::read<OptPresetLiveDto>(R"({"a":9})");
    ASSERT_TRUE(r) << r.error().what();
    EXPECT_EQ(r->a, 9);
    EXPECT_FALSE(r->opt_preset.has_value());
    EXPECT_FALSE(r->opt_str.has_value());

    auto r_def =
        rfl::json::read<OptPresetLiveDto, rfl::DefaultIfMissing>(R"({"a":9})");
    ASSERT_TRUE(r_def) << r_def.error().what();
    EXPECT_EQ(r_def->a, 9);
    ASSERT_TRUE(r_def->opt_preset.has_value());
    EXPECT_EQ(*r_def->opt_preset, 5);
  }

  // 2. Nested direct-live read_into + first-duplicate-wins + exact error path.
  {
    auto ok = rfl::json::read<OuterDirectLive>(
        R"({"label":"ok","pod":{"x":1.5,"y":-2.25,"z":7,"z":999},)"
        R"("opt_pod":{"x":3.0,"y":4.0,"z":5},"flag":true,"flag":false})");
    ASSERT_TRUE(ok) << ok.error().what();
    EXPECT_EQ(ok->label, "ok");
    EXPECT_FLOAT_EQ(ok->pod.x, 1.5f);
    EXPECT_FLOAT_EQ(ok->pod.y, -2.25f);
    EXPECT_EQ(ok->pod.z, 7);
    ASSERT_TRUE(ok->opt_pod.has_value());
    EXPECT_EQ(ok->opt_pod->z, 5);
    EXPECT_TRUE(ok->flag);

    auto bad = rfl::json::read<OuterDirectLive>(
        R"({"label":"ok","pod":{"x":1.5,"y":"nope","z":7},"flag":true})");
    ASSERT_FALSE(bad);
    ASSERT_FALSE(bad.error().details().empty());
    const std::vector<rfl::ErrorDetail::PathSegment> expected_path{
        std::string("pod"), std::string("y")};
    EXPECT_EQ(bad.error().details()[0].path, expected_path);
  }

  // 3. RawSlotTuple path for structs with non-nothrow NSDMIs (e.g. FANUC).
  {
    auto ok = rfl::json::read<OuterWithAllocNsdmi>(
        R"({"cmd":"FRC_Connect","err_id":0,"pod":{"x":1.0,"y":2.0,"z":3}})");
    ASSERT_TRUE(ok) << ok.error().what();
    EXPECT_EQ(ok->cmd, "FRC_Connect");
    EXPECT_EQ(ok->err_id, 0);
    EXPECT_EQ(ok->pod.z, 3);
  }

  // 4. Transparent Description/Rename wrapper peeling + DefaultVal preservation.
  {
    auto ok = rfl::json::read<DescWrappedDto>(
        R"({"a":42,"b":null,"wire_s":"hello"})");
    ASSERT_TRUE(ok) << ok.error().what();
    ASSERT_TRUE(ok->a.value().has_value());
    EXPECT_EQ(*ok->a.value(), 42U);
    EXPECT_FALSE(ok->b.value().has_value());
    EXPECT_EQ(ok->s.value().value(), "hello");
    EXPECT_EQ(ok->d.value().value(), 77);
  }

  // 5. PullReader inline integer/float/string/Bytestring/Vectorstring boundaries.
  {
    auto neg_zero_u64 = rfl::json::read<std::uint64_t>("-0");
    ASSERT_TRUE(neg_zero_u64) << neg_zero_u64.error().what();
    EXPECT_EQ(*neg_zero_u64, 0U);

    auto neg_one_u64 = rfl::json::read<std::uint64_t>("-1");
    EXPECT_FALSE(neg_one_u64);

    auto i64_max = rfl::json::read<std::int64_t>("9223372036854775807");
    ASSERT_TRUE(i64_max) << i64_max.error().what();
    EXPECT_EQ(*i64_max, (std::numeric_limits<std::int64_t>::max)());

    auto i64_min = rfl::json::read<std::int64_t>("-9223372036854775808");
    ASSERT_TRUE(i64_min) << i64_min.error().what();
    EXPECT_EQ(*i64_min, (std::numeric_limits<std::int64_t>::min)());

    auto i64_ovf = rfl::json::read<std::int64_t>("9223372036854775808");
    EXPECT_FALSE(i64_ovf);

    auto u64_max = rfl::json::read<std::uint64_t>("18446744073709551615");
    ASSERT_TRUE(u64_max) << u64_max.error().what();
    EXPECT_EQ(*u64_max, (std::numeric_limits<std::uint64_t>::max)());

    auto u8_ovf = rfl::json::read<std::uint8_t>("256");
    EXPECT_FALSE(u8_ovf);

    auto f_loss = rfl::json::read<float>("16777217");
    EXPECT_FALSE(f_loss);

    auto d_loss = rfl::json::read<double>("9007199254740993");
    EXPECT_FALSE(d_loss);

    auto d_exact = rfl::json::read<double>("9007199254740992");
    ASSERT_TRUE(d_exact) << d_exact.error().what();
    EXPECT_DOUBLE_EQ(*d_exact, 9007199254740992.0);

    auto bs = rfl::json::read<rfl::Bytestring>(R"("SGVsbG8=")");
    ASSERT_TRUE(bs) << bs.error().what();
    EXPECT_EQ(bs->size(), 5U);

    auto vs = rfl::json::read<rfl::Vectorstring>(R"("abc123")");
    ASSERT_TRUE(vs) << vs.error().what();
    EXPECT_EQ(vs->size(), 6U);
  }

  // 6. Flat ExtraKeyTracker rehash (> 8 -> 32 AND > 16 -> 64) +
  //    first-duplicate-wins.
  {
    std::string js = R"({"id":1)";
    for (int i = 0; i < 20; ++i) {
      js += ",\"k" + std::to_string(i) + "\":" + std::to_string(i);
    }
    // Duplicate earlier extra keys and declared key "id"
    js += R"(,"k3":999,"k12":888,"k19":777,"id":777})";
    auto r = rfl::json::read<WideExtraDto>(js);
    ASSERT_TRUE(r) << r.error().what();
    EXPECT_EQ(r->id, 1);
    EXPECT_EQ(r->extras.size(), 20U);
    EXPECT_EQ(r->extras.get("k3").value(), 3);
    EXPECT_EQ(r->extras.get("k12").value(), 12);
    EXPECT_EQ(r->extras.get("k19").value(), 19);
    EXPECT_FALSE(r->extras.get("id").has_value());
  }

  // 7. Empty struct & multi-length key_eq / word-hash coverage (1..17 bytes)
  // in both ordered and reversed key order.
  {
    auto emp = rfl::json::read<EmptyDto>("{}");
    ASSERT_TRUE(emp) << emp.error().what();

    const std::string rev =
        R"({"abcdefghijklmnopq":11,"abcdefghijklmnop":10,"abcdefghijklmno":9,)"
        R"("abcdefghi":8,"abcdefgh":7,"abcdefg":6,"abcde":5,"abcd":4,)"
        R"("abc":3,"ab":2,"a":1})";
    auto r = rfl::json::read<MultiLenKeys>(rev);
    ASSERT_TRUE(r) << r.error().what();
    EXPECT_EQ(r->a, 1);
    EXPECT_EQ(r->ab, 2);
    EXPECT_EQ(r->abc, 3);
    EXPECT_EQ(r->abcd, 4);
    EXPECT_EQ(r->abcde, 5);
    EXPECT_EQ(r->abcdefg, 6);
    EXPECT_EQ(r->abcdefgh, 7);
    EXPECT_EQ(r->abcdefghi, 8);
    EXPECT_EQ(r->abcdefghijklmno, 9);
    EXPECT_EQ(r->abcdefghijklmnop, 10);
    EXPECT_EQ(r->abcdefghijklmnopq, 11);
  }

  // 8. std::array<int64_t, 2> inside a plain aggregate struct must NOT match
  //    is_plain_aggregate_record() / RecordSlots::read_live_into (Twitter
  //    UserMentionEntity::indices regression).
  {
    auto ent = rfl::json::read<EntitiesWithStdArray>(
        R"({"user_mentions":[{"id":42,"indices":[3,14],"screen_name":"rfl"}]})");
    ASSERT_TRUE(ent) << ent.error().what();
    ASSERT_EQ(ent->user_mentions.size(), 1U);
    EXPECT_EQ(ent->user_mentions[0].id, 42);
    EXPECT_EQ(ent->user_mentions[0].indices[0], 3);
    EXPECT_EQ(ent->user_mentions[0].indices[1], 14);
    EXPECT_EQ(ent->user_mentions[0].screen_name, "rfl");
  }

  // 9. SIMP-130(3): Nonempty-pack custom Parser<..., std::string, P> is
  //    invoked when serializing std::string_view (SIMP-125 permanent control).
  {
    const std::string_view sv = "hello";
    EXPECT_EQ(rfl::json::write<Simp130CustomStrProc>(sv), R"("CUSTOM:hello")");
    EXPECT_EQ(rfl::json::write(sv), R"("hello")");
  }
}

namespace v34_review_repro_fixtures {

// B1-P0-1: Non-reflectable aggregates (bitfield, raw C-array, union) with
// custom Parser specializations nested inside a plain aggregate.
struct BitfieldFlags {
  unsigned mode : 4 = 0;
  unsigned level : 4 = 0;
};

struct RawBytes4 {
  char data[4]{};
};

union SmallUnion {
  int i;
  float f;
};

struct CustomNestedPacket {
  int id = 0;
  BitfieldFlags flags{};
  RawBytes4 tag{};
  SmallUnion payload{.i = 0};
};

// B1-P1-2: Wrong-kind input must NOT run noexcept NSDMIs on direct-live types;
// nested wire::skip_input must NOT double-construct the inner struct.
inline int g_nsdmi_runs = 0;
inline int g_nested_skip_runs = 0;

struct CountingNsdmiLive {
  int x = ([]() noexcept { return ++g_nsdmi_runs; })();
  int y = 0;
};

struct NestedSkipInner {
  int a = 0;
  int hidden = ([]() noexcept { return ++g_nested_skip_runs; })();
};

struct NestedSkipOuter {
  int id = 0;
  NestedSkipInner inner{};
};

// SIMP-142: Nested optional + Storage::raw wrong-kind must NOT run child NSDMI;
// single-pass reader must invoke to_object/to_array at most once.
struct LiveWithOptChild142 {
  int id = 0;
  std::optional<CountingNsdmiLive> child;
};

struct RawWithChild142 {
  const int tag = 0;
  CountingNsdmiLive child{};
  std::optional<CountingNsdmiLive> opt_child;
};

// SIMP-144: std::optional<const NestedPod> must compile & read cleanly.
struct OptConstInner144 {
  std::optional<const invb_b1_fixtures::NestedPod> opt_pod;
};

// Non-PullReader single-pass counting wrapper (no read_object_value /
// read_array_value) verifying RecordSlots::read invokes to_object/to_array
// strictly ONCE (SIMP-142).
struct CountingSinglePassReader {
  using Base = rfl::generic::Reader;
  using InputArrayType = typename Base::InputArrayType;
  using InputObjectType = typename Base::InputObjectType;
  using InputVarType = typename Base::InputVarType;

  template <class T>
  static constexpr bool has_custom_constructor = false;

  Base base{};
  mutable int to_object_calls = 0;
  mutable int to_array_calls = 0;

  rfl::Result<InputVarType> get_field_from_array(
      const std::size_t _idx, const InputArrayType& _arr) const noexcept {
    return base.get_field_from_array(_idx, _arr);
  }
  rfl::Result<InputVarType> get_field_from_object(
      const std::string& _name, const InputObjectType& _obj) const noexcept {
    return base.get_field_from_object(_name, _obj);
  }
  bool is_empty(const InputVarType& _var) const noexcept {
    return base.is_empty(_var);
  }
  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const noexcept {
    return base.template to_basic_type<T>(_var);
  }
  rfl::Result<InputArrayType> to_array(const InputVarType& _var) const {
    ++to_array_calls;
    if (to_array_calls > 1) return rfl::error("Duplicate to_array call!");
    return base.to_array(_var);
  }
  rfl::Result<InputObjectType> to_object(const InputVarType& _var) const {
    ++to_object_calls;
    if (to_object_calls > 1) return rfl::error("Duplicate to_object call!");
    return base.to_object(_var);
  }
  template <class ArrayReader>
  std::optional<rfl::Error> read_array(const ArrayReader& _ar,
                                       const InputArrayType& _arr) const {
    return base.read_array(_ar, _arr);
  }
  template <class ObjectReader>
  std::optional<rfl::Error> read_object(const ObjectReader& _or,
                                        const InputObjectType& _obj) const {
    return base.read_object(_or, _obj);
  }
  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const {
    return rfl::error("No custom constructor.");
  }
};

}  // namespace v34_review_repro_fixtures

}  // namespace test_v31_p0_regressions

template <>
inline constexpr bool rfl::wire::skip_input<
    test_v31_p0_regressions::v34_review_repro_fixtures::NestedSkipInner,
    "hidden"> = true;

namespace rfl::parsing {

template <class R, class W, class P>
struct Parser<R, W,
              test_v31_p0_regressions::v34_review_repro_fixtures::BitfieldFlags,
              P> {
  using T = test_v31_p0_regressions::v34_review_repro_fixtures::BitfieldFlags;
  using InputVarType = typename R::InputVarType;
  static Result<T> read(const R& _r, const InputVarType& _var) {
    auto v = _r.template to_basic_type<int>(_var);
    if (!v) return error(std::move(v).error());
    T out{};
    out.mode = static_cast<unsigned>(*v) & 0xFU;
    out.level = (static_cast<unsigned>(*v) >> 4) & 0xFU;
    return out;
  }
  template <class Parent>
  static void write(const W& _w, const T& _v, const Parent& _p) {
    Parent::add_value(_w, static_cast<int>((_v.level << 4) | _v.mode), _p);
  }
};

template <class R, class W, class P>
struct Parser<R, W,
              test_v31_p0_regressions::v34_review_repro_fixtures::RawBytes4,
              P> {
  using T = test_v31_p0_regressions::v34_review_repro_fixtures::RawBytes4;
  using InputVarType = typename R::InputVarType;
  static Result<T> read(const R& _r, const InputVarType& _var) {
    auto s = _r.template to_basic_type<std::string>(_var);
    if (!s) return error(std::move(s).error());
    T out{};
    for (std::size_t i = 0; i < 4U && i < s->size(); ++i) out.data[i] = (*s)[i];
    return out;
  }
  template <class Parent>
  static void write(const W& _w, const T& _v, const Parent& _p) {
    Parent::add_value(_w, std::string(_v.data, 4U), _p);
  }
};

template <class R, class W, class P>
struct Parser<R, W,
              test_v31_p0_regressions::v34_review_repro_fixtures::SmallUnion,
              P> {
  using T = test_v31_p0_regressions::v34_review_repro_fixtures::SmallUnion;
  using InputVarType = typename R::InputVarType;
  static Result<T> read(const R& _r, const InputVarType& _var) {
    auto v = _r.template to_basic_type<int>(_var);
    if (!v) return error(std::move(v).error());
    T out{};
    out.i = *v;
    return out;
  }
  template <class Parent>
  static void write(const W& _w, const T& _v, const Parent& _p) {
    Parent::add_value(_w, _v.i, _p);
  }
};

}  // namespace rfl::parsing

namespace test_v31_p0_regressions {

TEST(v31_p0_regressions, v34_review_b1_p0_1_p1_and_a1_avx2shift_utf8) {
  using namespace v34_review_repro_fixtures;

  // Verify direct-live / supports_read_into engagement via static_assert.
  union UnspecializedUnion {
    int a;
    float b;
  };
  static_assert(rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                                     invb_b1_fixtures::NestedPod,
                                     rfl::Processors<>>::supports_read_into());
  static_assert(!rfl::parsing::field_storage_detail::has_direct_read_into<
                rfl::json::Reader, rfl::json::Writer, SmallUnion,
                rfl::Processors<>>());
  static_assert(!rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                                      UnspecializedUnion,
                                      rfl::Processors<>>::supports_read_into());
  static_assert(!rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                                      NestedSkipInner,
                                      rfl::Processors<>>::supports_read_into());

  // B1-P0-1: Plain aggregate nesting custom-Parser bitfield, C-array, union.
  {
    auto pkt = rfl::json::read<CustomNestedPacket>(
        R"({"id":7,"flags":35,"tag":"ABCD","payload":99})");
    ASSERT_TRUE(pkt) << pkt.error().what();
    EXPECT_EQ(pkt->id, 7);
    EXPECT_EQ(pkt->flags.mode, 3U);
    EXPECT_EQ(pkt->flags.level, 2U);
    EXPECT_EQ(std::string_view(pkt->tag.data, 4U), "ABCD");
    EXPECT_EQ(pkt->payload.i, 99);
  }

  // B1-P1-2(a): Wrong-kind JSON input AND fully supplied plain objects
  // (ordered & out-of-order) must NOT run field NSDMI (Queue 157bc519
  // contract); explicit rfl::DefaultIfMissing omission runs NSDMI once;
  // malformed tail triggers zero effects.
  {
    g_nsdmi_runs = 0;
    auto bad_int = rfl::json::read<CountingNsdmiLive>("123");
    EXPECT_FALSE(bad_int);
    EXPECT_EQ(g_nsdmi_runs, 0);

    auto bad_arr = rfl::json::read<CountingNsdmiLive>("[1,2]");
    EXPECT_FALSE(bad_arr);
    EXPECT_EQ(g_nsdmi_runs, 0);

    using VarT = std::variant<CountingNsdmiLive, int>;
    auto ok_var = rfl::json::read<VarT>("42");
    ASSERT_TRUE(ok_var) << ok_var.error().what();
    EXPECT_EQ(std::get<int>(*ok_var), 42);
    EXPECT_EQ(g_nsdmi_runs, 0);

    auto ok_obj = rfl::json::read<CountingNsdmiLive>(R"({"x":10,"y":20})");
    ASSERT_TRUE(ok_obj) << ok_obj.error().what();
    EXPECT_EQ(ok_obj->x, 10);
    EXPECT_EQ(ok_obj->y, 20);
    EXPECT_EQ(g_nsdmi_runs, 0);

    g_nsdmi_runs = 0;
    auto ok_obj_reordered =
        rfl::json::read<CountingNsdmiLive>(R"({"y":20,"x":10})");
    ASSERT_TRUE(ok_obj_reordered) << ok_obj_reordered.error().what();
    EXPECT_EQ(ok_obj_reordered->x, 10);
    EXPECT_EQ(ok_obj_reordered->y, 20);
    EXPECT_EQ(g_nsdmi_runs, 0);

    g_nsdmi_runs = 0;
    auto ok_obj_cmt = rfl::json::read<CountingNsdmiLive>(
        R"(/*c*/{"x":10,/*c*/"y":20})", rfl::json::allow_comments);
    ASSERT_TRUE(ok_obj_cmt) << ok_obj_cmt.error().what();
    EXPECT_EQ(ok_obj_cmt->x, 10);
    EXPECT_EQ(ok_obj_cmt->y, 20);
    EXPECT_EQ(g_nsdmi_runs, 0);

    g_nsdmi_runs = 0;
    auto ok_omitted = rfl::json::read<CountingNsdmiLive, rfl::DefaultIfMissing>(
        R"({"y":20})");
    ASSERT_TRUE(ok_omitted) << ok_omitted.error().what();
    EXPECT_EQ(ok_omitted->x, 1);
    EXPECT_EQ(ok_omitted->y, 20);
    EXPECT_EQ(g_nsdmi_runs, 1);

    g_nsdmi_runs = 0;
    auto ok_omitted_cmt =
        rfl::json::read<CountingNsdmiLive, rfl::DefaultIfMissing>(
            R"(/*c*/{"y":20})", rfl::json::allow_comments);
    ASSERT_TRUE(ok_omitted_cmt) << ok_omitted_cmt.error().what();
    EXPECT_EQ(ok_omitted_cmt->x, 1);
    EXPECT_EQ(ok_omitted_cmt->y, 20);
    EXPECT_EQ(g_nsdmi_runs, 1);

    g_nsdmi_runs = 0;
    auto bad_tail = rfl::json::read<CountingNsdmiLive, rfl::DefaultIfMissing>(
        R"({"y":20} GARBAGE)");
    EXPECT_FALSE(bad_tail);
    EXPECT_EQ(g_nsdmi_runs, 0);
  }

  // B1-P1-2(b): Nested wire::skip_input constructs inner struct exactly once
  // (and ignores supplied "hidden":999).
  {
    g_nested_skip_runs = 0;
    auto r = rfl::json::read<NestedSkipOuter>(
        R"({"id":5,"inner":{"a":9,"hidden":999}})");
    ASSERT_TRUE(r) << r.error().what();
    EXPECT_EQ(r->id, 5);
    EXPECT_EQ(r->inner.a, 9);
    EXPECT_EQ(r->inner.hidden, 1);
    EXPECT_EQ(g_nested_skip_runs, 1);
  }

  // SIMP-142: Nested optional + Storage::raw direct reads must NOT execute
  // child NSDMI on wrong-kind input, AND non-PullReader must call
  // to_object/to_array strictly ONCE (no discarded probe).
  {
    g_nsdmi_runs = 0;
    auto bad_opt = rfl::json::read<LiveWithOptChild142>(R"({"id":1,"child":42})");
    EXPECT_FALSE(bad_opt);
    EXPECT_EQ(g_nsdmi_runs, 0);

    auto bad_raw_child =
        rfl::json::read<RawWithChild142>(R"({"tag":1,"child":42})");
    EXPECT_FALSE(bad_raw_child);
    EXPECT_EQ(g_nsdmi_runs, 0);

    auto bad_raw_opt = rfl::json::read<RawWithChild142>(
        R"({"tag":1,"child":{"x":3,"y":4},"opt_child":[1,2]})");
    EXPECT_FALSE(bad_raw_opt);
    EXPECT_EQ(g_nsdmi_runs, 0);

    g_nsdmi_runs = 0;
    auto bad_raw_opt_cmt = rfl::json::read<RawWithChild142>(
        R"(/*c*/{"tag":1,"child":{"x":3,"y":4},"opt_child":[1,2]})",
        rfl::json::allow_comments);
    EXPECT_FALSE(bad_raw_opt_cmt);
    EXPECT_EQ(g_nsdmi_runs, 0);

    // Queue 157bc519 parent-first DefaultIfMissing contract on nested
    // RawWithChild142 across ALL 4 (child.x supplied/omitted x opt_child
    // null/omitted) cells on BOTH default and allow_comments, plus malformed
    // tail == 0.
    for (const bool with_cmt : {false, true}) {
      const auto flags =
          with_cmt ? rfl::json::allow_comments : rfl::json::read_default;
      const std::string cmt = with_cmt ? "/*c*/" : "";

      g_nsdmi_runs = 0;
      auto s_null = rfl::json::read<RawWithChild142, rfl::DefaultIfMissing>(
          cmt + R"({"tag":1,"child":{"x":3,"y":4},"opt_child":null})", flags);
      ASSERT_TRUE(s_null) << s_null.error().what();
      EXPECT_EQ(s_null->tag, 1);
      EXPECT_EQ(s_null->child.x, 3);
      EXPECT_EQ(s_null->child.y, 4);
      EXPECT_FALSE(s_null->opt_child.has_value());
      EXPECT_EQ(g_nsdmi_runs, 2);

      g_nsdmi_runs = 0;
      auto s_omit = rfl::json::read<RawWithChild142, rfl::DefaultIfMissing>(
          cmt + R"({"tag":1,"child":{"x":3,"y":4}})", flags);
      ASSERT_TRUE(s_omit) << s_omit.error().what();
      EXPECT_EQ(s_omit->tag, 1);
      EXPECT_EQ(s_omit->child.x, 3);
      EXPECT_EQ(s_omit->child.y, 4);
      EXPECT_FALSE(s_omit->opt_child.has_value());
      EXPECT_EQ(g_nsdmi_runs, 2);

      g_nsdmi_runs = 0;
      auto o_null = rfl::json::read<RawWithChild142, rfl::DefaultIfMissing>(
          cmt + R"({"tag":1,"child":{"y":4},"opt_child":null})", flags);
      ASSERT_TRUE(o_null) << o_null.error().what();
      EXPECT_EQ(o_null->tag, 1);
      EXPECT_EQ(o_null->child.x, 2);
      EXPECT_EQ(o_null->child.y, 4);
      EXPECT_FALSE(o_null->opt_child.has_value());
      EXPECT_EQ(g_nsdmi_runs, 2);

      g_nsdmi_runs = 0;
      auto o_omit = rfl::json::read<RawWithChild142, rfl::DefaultIfMissing>(
          cmt + R"({"tag":1,"child":{"y":4}})", flags);
      ASSERT_TRUE(o_omit) << o_omit.error().what();
      EXPECT_EQ(o_omit->tag, 1);
      EXPECT_EQ(o_omit->child.x, 2);
      EXPECT_EQ(o_omit->child.y, 4);
      EXPECT_FALSE(o_omit->opt_child.has_value());
      EXPECT_EQ(g_nsdmi_runs, 2);

      g_nsdmi_runs = 0;
      auto bad_tail = rfl::json::read<RawWithChild142, rfl::DefaultIfMissing>(
          cmt + R"({"tag":1,"child":{"y":4}} GARBAGE)", flags);
      EXPECT_FALSE(bad_tail);
      EXPECT_EQ(g_nsdmi_runs, 0);
    }

    // Single-pass non-PullReader counting reader (object + positional array).
    CountingSinglePassReader r_obj;
    rfl::Generic::Object gobj;
    gobj["x"] = 1.5;
    gobj["y"] = 2.5;
    gobj["z"] = 11;
    const rfl::Generic gobj_val(gobj);
    auto res_obj = rfl::parsing::Parser<
        CountingSinglePassReader, rfl::generic::Writer,
        invb_b1_fixtures::NestedPod, rfl::Processors<>>::read(r_obj,
                                                              {&gobj_val});
    ASSERT_TRUE(res_obj) << res_obj.error().what();
    EXPECT_EQ(r_obj.to_object_calls, 1);
    EXPECT_FLOAT_EQ(res_obj->x, 1.5f);
    EXPECT_FLOAT_EQ(res_obj->y, 2.5f);
    EXPECT_EQ(res_obj->z, 11);

    CountingSinglePassReader r_arr;
    rfl::Generic::Array garr;
    garr.emplace_back(3.5);
    garr.emplace_back(4.5);
    garr.emplace_back(22);
    const rfl::Generic garr_val(garr);
    auto res_arr = rfl::parsing::Parser<
        CountingSinglePassReader, rfl::generic::Writer,
        invb_b1_fixtures::NestedPod,
        rfl::Processors<rfl::NoFieldNames>>::read(r_arr, {&garr_val});
    ASSERT_TRUE(res_arr) << res_arr.error().what();
    EXPECT_EQ(r_arr.to_array_calls, 1);
    EXPECT_FLOAT_EQ(res_arr->x, 3.5f);
    EXPECT_FLOAT_EQ(res_arr->y, 4.5f);
    EXPECT_EQ(res_arr->z, 22);
  }

  // SIMP-144: std::optional<const NestedPod> compiles and reads cleanly.
  {
    auto ok_oc = rfl::json::read<OptConstInner144>(
        R"({"opt_pod":{"x":1.0,"y":2.0,"z":8}})");
    ASSERT_TRUE(ok_oc) << ok_oc.error().what();
    ASSERT_TRUE(ok_oc->opt_pod.has_value());
    EXPECT_FLOAT_EQ(ok_oc->opt_pod->x, 1.0f);
    EXPECT_FLOAT_EQ(ok_oc->opt_pod->y, 2.0f);
    EXPECT_EQ(ok_oc->opt_pod->z, 8);

    auto null_oc = rfl::json::read<OptConstInner144>(R"({"opt_pod":null})");
    ASSERT_TRUE(null_oc) << null_oc.error().what();
    EXPECT_FALSE(null_oc->opt_pod.has_value());
  }

  // SIMP-143: Exact 16B / 32B / 64B / 128B document-offset UTF-8 boundary
  // splits (valid, invalid, and truncated sequences) across all available ISAs
  // with verified executed-kernel reporting.
  {
    using rfl::json::detail::BoundaryBuf;
    using rfl::json::detail::ScannerIsa;
    const ScannerIsa host_isa = rfl::json::detail::active_scanner_isa();
    const std::string prefix = "{\"k\":\"";  // 6 bytes
    const std::vector<std::string> valid_utf8_seqs = {
        "\xC3\xA9",          // 2-byte U+00E9
        "\xE2\x82\xAC",      // 3-byte U+20AC
        "\xF0\x9F\x98\x80",  // 4-byte U+1F600
    };
    const std::vector<std::string> bad_utf8_seqs = {
        "\xC0\xAF",          // overlong 2-byte
        "\xE0\x80\xAF",      // overlong 3-byte
        "\xED\xA0\x80",      // UTF-16 high surrogate U+D800
        "\xF4\x90\x80\x80",  // > U+10FFFF
        "\xE2\x82",          // truncated 3-byte before ASCII tail
        "\xF0\x9F\x98",      // truncated 4-byte before ASCII tail
    };
    for (const std::size_t boundary : {16U, 32U, 64U, 128U}) {
      for (const auto& seq : valid_utf8_seqs) {
        for (std::size_t split = 1U; split < seq.size(); ++split) {
          const std::size_t pad = boundary - prefix.size() - split;
          const std::string doc =
              prefix + std::string(pad, 'a') + seq + std::string(64U, 'b') +
              "\"}";
          // Verify the sequence genuinely straddles `boundary`.
          ASSERT_LT(prefix.size() + pad, boundary);
          ASSERT_GT(prefix.size() + pad + seq.size(), boundary);
          for (const ScannerIsa isa :
               {ScannerIsa::Scalar, ScannerIsa::Ssse3, ScannerIsa::Avx2Shift,
                ScannerIsa::Avx2}) {
            BoundaryBuf bb;
            ScannerIsa actual = ScannerIsa::Scalar;
            auto ok = rfl::json::detail::scan_with_isa(
                doc, bb, isa, rfl::json::read_default, &actual);
            if (isa == ScannerIsa::Scalar) {
              EXPECT_EQ(actual, ScannerIsa::Scalar);
            }
            if (isa == ScannerIsa::Ssse3 && host_isa >= ScannerIsa::Ssse3) {
              EXPECT_EQ(actual, ScannerIsa::Ssse3);
            }
            if (isa == ScannerIsa::Avx2Shift && host_isa >= ScannerIsa::Avx2) {
              EXPECT_EQ(actual, ScannerIsa::Avx2Shift);
            }
            if (isa == ScannerIsa::Avx2 && host_isa >= ScannerIsa::Avx2) {
              EXPECT_EQ(actual, host_isa);
            }
            ASSERT_TRUE(ok) << "boundary=" << boundary << " split=" << split
                            << " isa=" << static_cast<int>(isa) << " "
                            << ok.error().what();
          }
        }
      }
      for (const auto& bad_seq : bad_utf8_seqs) {
        for (std::size_t split = 1U; split < bad_seq.size(); ++split) {
          const std::size_t pad = boundary - prefix.size() - split;
          const std::string doc = prefix + std::string(pad, 'a') + bad_seq +
                                  std::string(64U, 'b') + "\"}";
          ASSERT_LT(prefix.size() + pad, boundary);
          ASSERT_GT(prefix.size() + pad + bad_seq.size(), boundary);
          for (const ScannerIsa isa :
               {ScannerIsa::Scalar, ScannerIsa::Ssse3, ScannerIsa::Avx2Shift,
                ScannerIsa::Avx2}) {
            BoundaryBuf bb;
            auto res = rfl::json::detail::scan_with_isa(doc, bb, isa);
            EXPECT_FALSE(res.has_value())
                << "boundary=" << boundary << " split=" << split
                << " isa=" << static_cast<int>(isa);
          }
        }
      }
    }
  }
}

TEST(v31_p0_regressions, v34_wb_writer_fast_paths_swar_and_growth_parity) {
  // 1. write_u64_fast / write_i64_fast exact decimal parity across boundaries.
  {
    const std::uint64_t uvals[] = {
        0ULL, 1ULL, 9ULL, 10ULL, 11ULL, 99ULL, 100ULL, 101ULL, 999ULL,
        1000ULL, 9999ULL, 10000ULL, 999999999ULL, 1000000000ULL,
        (std::numeric_limits<std::uint32_t>::max)(),
        static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()),
        static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()) +
            1ULL,
        (std::numeric_limits<std::uint64_t>::max)(),
    };
    for (const std::uint64_t v : uvals) {
      EXPECT_EQ(rfl::json::write(v), std::to_string(v));
    }
    const std::int64_t ivals[] = {
        (std::numeric_limits<std::int64_t>::min)(),
        (std::numeric_limits<std::int64_t>::min)() + 1,
        -1000000000000LL, -1000LL, -100LL, -99LL, -10LL, -9LL, -1LL,
        0LL, 1LL, 9LL, 10LL, 99LL, 100LL, 1000LL, 1000000000000LL,
        (std::numeric_limits<std::int64_t>::max)(),
    };
    for (const std::int64_t v : ivals) {
      EXPECT_EQ(rfl::json::write(v), std::to_string(v));
    }
    // Narrow signed/unsigned types.
    EXPECT_EQ(rfl::json::write(static_cast<std::int8_t>(-128)), "-128");
    EXPECT_EQ(rfl::json::write(static_cast<std::uint8_t>(255)), "255");
    EXPECT_EQ(rfl::json::write(static_cast<std::int16_t>(-32768)), "-32768");
    EXPECT_EQ(rfl::json::write(static_cast<std::uint16_t>(65535)), "65535");
  }

  // 2. write_f64_inline exact formatting & bit-exact round-trip parity + WriteFlags.
  {
    const std::pair<double, const char*> exact_cases[] = {
        {0.0, "0.0"},
        {-0.0, "-0.0"},
        {1.0, "1.0"},
        {-1.0, "-1.0"},
        {42.0, "42.0"},
        {-42.0, "-42.0"},
        {1000.0, "1000.0"},
        {-999999.0, "-999999.0"},
        {1e12, "1000000000000.0"},
        {-1e12, "-1000000000000.0"},
        {1e15, "1000000000000000.0"},
        {-1e15, "-1000000000000000.0"},
        {9007199254740991.0, "9007199254740991.0"},    // +(2^53 - 1)
        {-9007199254740991.0, "-9007199254740991.0"},  // -(2^53 - 1)
        {9007199254740992.0, "9007199254740992.0"},    // +2^53 (Schubfach)
        {-9007199254740992.0, "-9007199254740992.0"},  // -2^53 (Schubfach)
    };
    for (const auto& [d, expected] : exact_cases) {
      const std::string got = rfl::json::write(d);
      EXPECT_EQ(got, expected) << "d=" << d;
      auto rt = rfl::json::read<double>(got);
      ASSERT_TRUE(rt) << got;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(*rt),
                std::bit_cast<std::uint64_t>(d))
          << "round-trip bit mismatch for " << got;
    }
    for (const double d : {1e16, -1e16, 1e20, 1e21, 1e22, 0.5, -0.125,
                           3.141592653589793, 1e-308,
                           (std::numeric_limits<double>::denorm_min)()}) {
      const std::string got = rfl::json::write(d);
      auto rt = rfl::json::read<double>(got);
      ASSERT_TRUE(rt) << got;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(*rt),
                std::bit_cast<std::uint64_t>(d))
          << "round-trip bit mismatch for " << got;
    }
    const double qnan = std::numeric_limits<double>::quiet_NaN();
    const double pinf = std::numeric_limits<double>::infinity();
    const double ninf = -std::numeric_limits<double>::infinity();
    EXPECT_THROW((void)rfl::json::write(qnan), std::runtime_error);
    EXPECT_THROW((void)rfl::json::write(pinf), std::runtime_error);
    EXPECT_EQ(rfl::json::write(qnan, rfl::json::allow_inf_and_nan), "NaN");
    EXPECT_EQ(rfl::json::write(pinf, rfl::json::allow_inf_and_nan), "Infinity");
    EXPECT_EQ(rfl::json::write(ninf, rfl::json::allow_inf_and_nan),
              "-Infinity");
    EXPECT_EQ(rfl::json::write(qnan, rfl::json::inf_and_nan_as_null), "null");
    EXPECT_EQ(rfl::json::write(pinf, rfl::json::inf_and_nan_as_null), "null");
  }

  // 3. SWAR clean-ASCII + escape + UTF-8 + nullptr/empty across lengths 0..72.
  {
    // Empty string_view with nullptr data must not UB.
    const std::string_view null_sv(nullptr, 0U);
    EXPECT_EQ(rfl::json::write(null_sv), "\"\"");

    // Exhaustive single-byte check across all 256 byte values in every 8B lane.
    for (int lane = 0; lane < 8; ++lane) {
      for (unsigned b = 0U; b < 256U; ++b) {
        std::uint8_t bytes[8] = {'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h'};
        bytes[lane] = static_cast<std::uint8_t>(b);
        std::uint64_t w = 0;
        std::memcpy(&w, bytes, 8U);
        const bool expected_clean =
            (b >= 0x20U && b < 0x80U && b != '"' && b != '\\');
        EXPECT_EQ(rfl::json::detail::swar_word_clean_ascii_json(w),
                  expected_clean)
            << "lane=" << lane << " byte=" << b;
      }
    }

    // Multi-byte adjacent-lane borrow pairs across critical SWAR thresholds.
    const std::uint8_t crit[] = {0x00U, 0x01U, 0x1FU, 0x20U, 0x21U,
                                 0x22U, 0x23U, 0x2FU, 0x5BU, 0x5CU,
                                 0x5DU, 0x7EU, 0x7FU, 0x80U, 0xFFU};
    for (const std::uint8_t b0 : crit) {
      for (const std::uint8_t b1 : crit) {
        std::uint8_t bytes[8] = {'a', 'b', b0, b1, 'e', 'f', 'g', 'h'};
        std::uint64_t w = 0;
        std::memcpy(&w, bytes, 8U);
        const auto is_clean = [](std::uint8_t b) {
          return b >= 0x20U && b < 0x80U && b != '"' && b != '\\';
        };
        EXPECT_EQ(rfl::json::detail::swar_word_clean_ascii_json(w),
                  is_clean(b0) && is_clean(b1))
            << "b0=" << int(b0) << " b1=" << int(b1);
      }
    }

    // SIMP-148: Direct wire-string assertions for individual WriteFlags on
    // both 1st and 2nd keys (!p->empty comma path + quote_tail_slow).
    {
      std::map<std::string, std::string> two;
      two["01234567_a/b"] = "val/1";
      two["01234567_€😀"] = "val_€😀";
      const std::string j_slash =
          rfl::json::write(two, rfl::json::escape_slashes);
      EXPECT_NE(j_slash.find(R"("01234567_a\/b":"val\/1")"), std::string::npos)
          << j_slash;
      EXPECT_EQ(j_slash.find('\n'), std::string::npos);

      const std::string j_uni =
          rfl::json::write(two, rfl::json::escape_unicode);
      EXPECT_NE(
          j_uni.find(R"(,"01234567_\u20AC\uD83D\uDE00":"val_\u20AC\uD83D\uDE00")"),
          std::string::npos)
          << j_uni;
      EXPECT_EQ(j_uni.find('\n'), std::string::npos);

      const std::string j_pretty = rfl::json::write(two, rfl::json::pretty);
      EXPECT_NE(j_pretty.find("\n    \"01234567_a/b\": \"val/1\","),
                std::string::npos)
          << j_pretty;

      // Vectorstring + write_into self-aliasing + float/fractional edges.
      const rfl::Vectorstring vs{'h', 'i', '"', '!'};
      EXPECT_EQ(rfl::json::write(vs), R"("hi\"!")");
      std::string out = "self_alias_0123456789";
      rfl::json::write_into(std::string_view(out), out);
      EXPECT_EQ(out, R"("self_alias_0123456789")");
      EXPECT_EQ(rfl::json::write(4503599627370495.5), "4503599627370495.5");
      EXPECT_EQ(rfl::json::write(1.5f), "1.5");
      const double neg_dmin = -(std::numeric_limits<double>::denorm_min)();
      auto rt_dmin = rfl::json::read<double>(rfl::json::write(neg_dmin));
      ASSERT_TRUE(rt_dmin);
      EXPECT_EQ(std::bit_cast<std::uint64_t>(*rt_dmin),
                std::bit_cast<std::uint64_t>(neg_dmin));
    }

    // Dynamic keys + string values at every length 0..72 with escapes & UTF-8.
    for (std::size_t len = 0U; len <= 72U; ++len) {
      const std::string clean(len, 'x');
      std::map<std::string, std::string> m;
      m[clean] = clean;
      const std::string j = rfl::json::write(m);
      auto rt = rfl::json::read<std::map<std::string, std::string>>(j);
      ASSERT_TRUE(rt) << "len=" << len << " " << rt.error().what();
      EXPECT_EQ((*rt)[clean], clean);

      // Escape/UTF-8 inserted right at the end after `len` clean bytes on 2nd key.
      for (const std::string& tail :
           {std::string("\""), std::string("\\"), std::string("\n"),
            std::string("\x01", 1U), std::string("a/b"), std::string("€😀")}) {
        const std::string s = clean + tail + "z";
        std::map<std::string, std::string> m2;
        m2["00_first"] = "ok";
        m2[s] = s;
        const std::string j_compact = rfl::json::write(m2);
        auto rt2 = rfl::json::read<std::map<std::string, std::string>>(j_compact);
        ASSERT_TRUE(rt2) << "len=" << len << " " << rt2.error().what();
        EXPECT_EQ((*rt2)[s], s);
      }
    }

    // Invalid UTF-8 after SWAR clean prefix must still throw cleanly.
    for (const std::size_t prefix : {0U, 7U, 8U, 9U, 15U, 16U, 48U, 65U}) {
      const std::string bad = std::string(prefix, 'a') + "\xFF" + "tail";
      EXPECT_THROW((void)rfl::json::write(bad), std::runtime_error)
          << "prefix=" << prefix;
      std::map<std::string, int> bad_key_map{{bad, 1}};
      EXPECT_THROW((void)rfl::json::write(bad_key_map), std::runtime_error)
          << "prefix=" << prefix;
    }
  }

  // 4. SIMP-146/147: Repeated 2.5 MiB TLS-retained writes + >12 MiB 2x growth.
  {
    const std::string payload_2_5m(2500000U, 'p');
    for (int iter = 0; iter < 3; ++iter) {
      const std::string j2 = rfl::json::write(payload_2_5m);
      EXPECT_EQ(j2.size(), payload_2_5m.size() + 2U);
    }

    // > 12.5 MiB object genuinely crosses 4 MiB -> 8 MiB -> 16 MiB (2x cap).
    std::map<std::string, std::string> big;
    const std::string val(512U, 'q');
    for (int i = 0; i < 24000; ++i) {
      big["k_" + std::to_string(i)] = val;
    }
    const std::string jbig = rfl::json::write(big);
    EXPECT_GT(jbig.size(), 12U * 1024U * 1024U);
    auto rtbig = rfl::json::read<std::map<std::string, std::string>>(jbig);
    ASSERT_TRUE(rtbig) << rtbig.error().what();
    EXPECT_EQ(rtbig->size(), big.size());
    EXPECT_EQ((*rtbig)["k_0"], val);
    EXPECT_EQ((*rtbig)["k_23999"], val);
  }
}

}  // namespace test_v31_p0_regressions
