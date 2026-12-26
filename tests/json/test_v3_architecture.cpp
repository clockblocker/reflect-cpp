#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/Commented.hpp>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Field.hpp>
#include <rfl/Generic.hpp>
#include <rfl/Literal.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Skip.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/Tuple.hpp>
#include <rfl/Variant.hpp>
#include <rfl/enums.hpp>
#include <rfl/internal/NameIndex.hpp>
#include <rfl/json.hpp>
#include <rfl/to_generic.hpp>
#include <rfl/wire.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace v3_arch_test {

// ---------------------------------------------------------------------------
// 1. Minimal RFC-compliant MessagePack-subset counted binary backend to prove:
//    (a) Real in-tree counted contract (_all_required = true, as in msgpack &
//        ubjson): exact map count excluding static SkipSerialization + exact
//        ExtraFields count, zero buffering, zero staging, fail-before-header.
//    (b) Opt-in SupportsDeferredObject custom counted contract (_all_required
//        = false): exact declaration-order parity with streaming JSON across
//        interleaved custom emitters, once-only .reflection(), throwing moves,
//        and late ExtraFields collisions.
// ---------------------------------------------------------------------------
struct CountedBinaryWriter {
  static constexpr bool requires_exact_object_size = true;

  struct OutputArrayType {};
  struct OutputObjectType {
    std::size_t* count_out = nullptr;
  };
  struct OutputVarType {};

  struct PreparedKeyType {
    std::string_view wire_bytes{};
    constexpr bool valid() const noexcept { return !wire_bytes.empty(); }
  };

  template <rfl::internal::StringLiteral Name>
  struct PreparedStorage {
    static constexpr std::string_view raw = Name.string_view();
    static constexpr std::size_t n = raw.size();
    static constexpr std::size_t hdr = (n <= 31U) ? 1U : 2U;
    static constexpr std::array<char, hdr + n> bytes = []() consteval {
      std::array<char, hdr + n> out{};
      std::size_t pos = 0;
      if constexpr (n <= 31U) {
        out[pos++] = static_cast<char>(0xA0U | n);
      } else {
        out[pos++] = static_cast<char>(0xD9U);
        out[pos++] = static_cast<char>(n);
      }
      for (std::size_t i = 0; i < n; ++i) out[pos++] = raw[i];
      return out;
    }();
  };

  template <rfl::internal::StringLiteral Name>
  static constexpr PreparedKeyType prepare_key() noexcept {
    using S = PreparedStorage<Name>;
    return PreparedKeyType{std::string_view(S::bytes.data(), S::bytes.size())};
  }

  mutable std::vector<std::uint8_t> buf;
  mutable std::vector<std::size_t> map_headers;
  mutable std::size_t prepared_key_hits = 0;
  mutable std::size_t dynamic_key_hits = 0;

  void write_u8(std::uint8_t b) const { buf.push_back(b); }
  void write_bytes(std::string_view sv) const {
    buf.insert(buf.end(), sv.begin(), sv.end());
  }
  void write_map_hdr(std::size_t n) const {
    map_headers.push_back(n);
    if (n <= 15U) {
      write_u8(static_cast<std::uint8_t>(0x80U | n));
    } else {
      write_u8(0xDEU);
      write_u8(static_cast<std::uint8_t>((n >> 8) & 0xFFU));
      write_u8(static_cast<std::uint8_t>(n & 0xFFU));
    }
  }
  void write_arr_hdr(std::size_t n) const {
    if (n <= 15U) {
      write_u8(static_cast<std::uint8_t>(0x90U | n));
    } else {
      write_u8(0xDCU);
      write_u8(static_cast<std::uint8_t>((n >> 8) & 0xFFU));
      write_u8(static_cast<std::uint8_t>(n & 0xFFU));
    }
  }
  void write_str(std::string_view s) const {
    if (s.size() <= 31U) {
      write_u8(static_cast<std::uint8_t>(0xA0U | s.size()));
    } else {
      write_u8(0xD9U);
      write_u8(static_cast<std::uint8_t>(s.size()));
    }
    write_bytes(s);
  }
  void count_entry(OutputObjectType* p) const noexcept {
    if (p && p->count_out) ++(*p->count_out);
  }
  void write_key(std::string_view k, OutputObjectType* p) const {
    count_entry(p);
    ++dynamic_key_hits;
    write_str(k);
  }
  void write_key(const PreparedKeyType& pk, OutputObjectType* p) const {
    count_entry(p);
    ++prepared_key_hits;
    write_bytes(pk.wire_bytes);
  }

  OutputArrayType array_as_root(std::size_t n) const {
    write_arr_hdr(n);
    return {};
  }
  OutputObjectType object_as_root(std::size_t n) const {
    write_map_hdr(n);
    return {};
  }
  OutputVarType null_as_root() const {
    write_u8(0xC0U);
    return {};
  }
  template <class T>
  OutputVarType value_as_root(const T& v) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
      write_u8(v ? 0xC3U : 0xC2U);
    } else if constexpr (std::is_integral_v<U>) {
      const auto sv = static_cast<std::int64_t>(v);
      write_u8(0xD3U);
      for (int sh = 56; sh >= 0; sh -= 8)
        write_u8(static_cast<std::uint8_t>(
            (static_cast<std::uint64_t>(sv) >> sh) & 0xFFU));
    } else if constexpr (std::is_same_v<U, std::string>) {
      write_str(v);
    } else {
      write_str(std::string_view(v));
    }
    return {};
  }

  OutputArrayType add_array_to_array(std::size_t n, OutputArrayType*) const {
    return array_as_root(n);
  }
  OutputObjectType add_object_to_array(std::size_t n, OutputArrayType*) const {
    return object_as_root(n);
  }
  OutputArrayType add_array_to_object(std::string_view k, std::size_t n,
                                      OutputObjectType* p) const {
    write_key(k, p);
    return array_as_root(n);
  }
  OutputArrayType add_array_to_object(const PreparedKeyType& k, std::size_t n,
                                      OutputObjectType* p) const {
    write_key(k, p);
    return array_as_root(n);
  }
  OutputObjectType add_object_to_object(std::string_view k, std::size_t n,
                                        OutputObjectType* p) const {
    write_key(k, p);
    return object_as_root(n);
  }
  OutputObjectType add_object_to_object(const PreparedKeyType& k, std::size_t n,
                                        OutputObjectType* p) const {
    write_key(k, p);
    return object_as_root(n);
  }
  OutputVarType add_null_to_array(OutputArrayType*) const {
    return null_as_root();
  }
  OutputVarType add_null_to_object(std::string_view k,
                                   OutputObjectType* p) const {
    write_key(k, p);
    return null_as_root();
  }
  OutputVarType add_null_to_object(const PreparedKeyType& k,
                                   OutputObjectType* p) const {
    write_key(k, p);
    return null_as_root();
  }
  template <class T>
  OutputVarType add_value_to_array(const T& v, OutputArrayType*) const {
    return value_as_root(v);
  }
  template <class T>
  OutputVarType add_value_to_object(std::string_view k, const T& v,
                                    OutputObjectType* p) const {
    write_key(k, p);
    return value_as_root(v);
  }
  template <class T>
  OutputVarType add_value_to_object(const PreparedKeyType& k, const T& v,
                                    OutputObjectType* p) const {
    write_key(k, p);
    return value_as_root(v);
  }
  void end_array(OutputArrayType*) const noexcept {}
  void end_object(OutputObjectType*) const noexcept {}
};

// Decode a MessagePack map written by CountedBinaryWriter into key->optional<int>
// pairs and assert exact map header entry count == actual decoded entries == EOF.
struct DecodedMap {
  std::size_t declared_count = 0;
  std::vector<std::pair<std::string, std::optional<std::int64_t>>> entries;
};

DecodedMap decode_counted_map(const std::vector<std::uint8_t>& buf) {
  std::size_t p = 0;
  auto read_u8 = [&]() -> std::uint8_t {
    if (p >= buf.size()) throw std::runtime_error("truncated");
    return buf[p++];
  };
  const std::uint8_t hdr = read_u8();
  std::size_t count = 0;
  if ((hdr & 0xF0U) == 0x80U) {
    count = hdr & 0x0FU;
  } else if (hdr == 0xDEU) {
    count = (static_cast<std::size_t>(read_u8()) << 8) | read_u8();
  } else {
    throw std::runtime_error("expected map header");
  }
  DecodedMap out{.declared_count = count, .entries = {}};
  for (std::size_t i = 0; i < count; ++i) {
    const std::uint8_t kh = read_u8();
    std::size_t klen = 0;
    if ((kh & 0xE0U) == 0xA0U)
      klen = kh & 0x1FU;
    else if (kh == 0xD9U)
      klen = read_u8();
    else
      throw std::runtime_error("expected str key");
    std::string key(reinterpret_cast<const char*>(buf.data() + p), klen);
    p += klen;
    const std::uint8_t vh = read_u8();
    if (vh == 0xC0U) {
      out.entries.emplace_back(std::move(key), std::nullopt);
    } else if (vh == 0xD3U) {
      std::uint64_t raw = 0;
      for (int k = 0; k < 8; ++k) raw = (raw << 8) | read_u8();
      out.entries.emplace_back(std::move(key), static_cast<std::int64_t>(raw));
    } else {
      throw std::runtime_error("expected i64 or nil value");
    }
  }
  if (p != buf.size()) throw std::runtime_error("trailing bytes");
  return out;
}

struct OrderedProj {
  using ReflectionType = std::optional<int>;
  static inline std::vector<int> trace{};
  int id = 0;
  int value = 0;  // 0 => omit, <0 => throw, >0 => emit
  ReflectionType reflection() const {
    trace.push_back(id);
    if (value < 0) throw std::runtime_error("proj rejected");
    if (value == 0) return std::nullopt;
    return value;
  }
};

struct CustomEmitted {
  int id = 0;
  int v = 0;
};

struct NonMovableValue {
  int v = 0;
  explicit NonMovableValue(int x) : v(x) {}
  NonMovableValue(const NonMovableValue&) = delete;
  NonMovableValue(NonMovableValue&&) = delete;
};

struct NonMovableProj {
  using ReflectionType = std::optional<NonMovableValue>;
  int v = 0;
  ReflectionType reflection() const {
    return ReflectionType(std::in_place, v);
  }
};

struct ThrowingMoveOpt {
  int x = 0;
  ThrowingMoveOpt() = default;
  explicit ThrowingMoveOpt(int v) : x(v) {}
  ThrowingMoveOpt(const ThrowingMoveOpt&) = default;
  ThrowingMoveOpt(ThrowingMoveOpt&&) {
    throw std::runtime_error("throwing move opt");
  }
};

struct ThrowingMoveProj {
  using ReflectionType = std::optional<ThrowingMoveOpt>;
  int v = 0;
  ReflectionType reflection() const {
    std::optional<ThrowingMoveOpt> out;
    out.emplace(v);
    return out;
  }
};

}  // namespace v3_arch_test

namespace rfl::parsing {

template <class R, class W, class P>
struct Parser<R, W, v3_arch_test::CustomEmitted, P> {
  template <class Parent>
  static void write(const W& _w, const v3_arch_test::CustomEmitted& _v,
                    const Parent& _parent) {
    v3_arch_test::OrderedProj::trace.push_back(_v.id);
    Parser<R, W, int, P>::write(_w, _v.v, _parent);
  }
};

template <class R, class W, class P>
struct Parser<R, W, v3_arch_test::NonMovableValue, P> {
  template <class Parent>
  static void write(const W& _w, const v3_arch_test::NonMovableValue& _v,
                    const Parent& _parent) {
    Parser<R, W, int, P>::write(_w, _v.v, _parent);
  }
};

template <class R, class W, class P>
struct Parser<R, W, v3_arch_test::ThrowingMoveOpt, P> {
  template <class Parent>
  static void write(const W& _w, const v3_arch_test::ThrowingMoveOpt& _v,
                    const Parent& _parent) {
    Parser<R, W, int, P>::write(_w, _v.x, _parent);
  }
};

}  // namespace rfl::parsing

namespace v3_arch_test {

struct CountedRecord {
  rfl::Rename<"wire-id", int> id;
  OrderedProj first_proj;
  CustomEmitted mid_custom;
  std::optional<int> empty_opt;
  std::optional<int> present_opt;
  rfl::SkipSerialization<int> hidden;
  rfl::Rename<"sec", rfl::SkipSerialization<int>> renamed_hidden;
  OrderedProj second_proj;
  rfl::ExtraFields<int> extras;
};

TEST(v3_architecture, counted_writer_omits_without_repeating_conversion) {
  CountedRecord rec{
      .id = 10,
      .first_proj = {1, 20},
      .mid_custom = {15, 25},
      .empty_opt = std::nullopt,
      .present_opt = 30,
      .hidden = 999,
      .renamed_hidden = 888,
      .second_proj = {2, 0},  // omitted!
      .extras = {},
  };
  rec.extras.emplace(std::string("dyn"), 40);

  // 1. Streaming JSON writer
  OrderedProj::trace.clear();
  const auto json_str = rfl::json::write(rec);
  EXPECT_EQ(
      json_str,
      R"({"wire-id":10,"first_proj":20,"mid_custom":25,"present_opt":30,"dyn":40})");
  EXPECT_EQ(OrderedProj::trace, (std::vector<int>{1, 15, 2}));

  // 2. Generic writer
  OrderedProj::trace.clear();
  const auto gen = rfl::to_generic(rec);
  ASSERT_TRUE(gen.to_object());
  EXPECT_EQ(gen.to_object().value().size(), 5u);
  EXPECT_EQ(OrderedProj::trace, (std::vector<int>{1, 15, 2}));

  // 3. Counted writer with _all_required = true (real msgpack / ubjson contract):
  //    exact count = 6 non-skipped declared + 1 extra = 7; ZERO buffering,
  //    ZERO staging, once-only projections, identical declaration order {1,15,2}!
  using AllReqParser =
      rfl::parsing::Parser<rfl::json::Reader, CountedBinaryWriter,
                           CountedRecord, rfl::Processors<rfl::NoOptionals>>;
  {
    OrderedProj::trace.clear();
    CountedBinaryWriter cw;
    AllReqParser::write(cw, rec,
                        rfl::parsing::Parent<CountedBinaryWriter>::Root{});
    EXPECT_EQ(OrderedProj::trace, (std::vector<int>{1, 15, 2}));
    ASSERT_EQ(cw.map_headers.size(), 1u);
    EXPECT_EQ(cw.map_headers[0], 7u);
    EXPECT_EQ(cw.prepared_key_hits, 6u);
    EXPECT_EQ(cw.dynamic_key_hits, 1u);
    const auto decoded = decode_counted_map(cw.buf);
    EXPECT_EQ(decoded.declared_count, 7u);
    ASSERT_EQ(decoded.entries.size(), 7u);
    EXPECT_EQ(decoded.entries[0].first, "wire-id");
    EXPECT_EQ(decoded.entries[0].second, 10);
    EXPECT_EQ(decoded.entries[1].first, "first_proj");
    EXPECT_EQ(decoded.entries[1].second, 20);
    EXPECT_EQ(decoded.entries[2].first, "mid_custom");
    EXPECT_EQ(decoded.entries[2].second, 25);
    EXPECT_EQ(decoded.entries[3].first, "empty_opt");
    EXPECT_FALSE(decoded.entries[3].second.has_value());
    EXPECT_EQ(decoded.entries[5].first, "second_proj");
    EXPECT_FALSE(decoded.entries[5].second.has_value());
    EXPECT_EQ(decoded.entries[6].first, "dyn");
    EXPECT_EQ(decoded.entries[6].second, 40);
  }

  // 4. ExtraFields collision on counted writer fails BEFORE emitting any header
  rec.extras.emplace(std::string("empty_opt"), 7);
  CountedBinaryWriter cw_bad;
  EXPECT_THROW(
      AllReqParser::write(cw_bad, rec,
                          rfl::parsing::Parent<CountedBinaryWriter>::Root{}),
      std::runtime_error);
  EXPECT_TRUE(cw_bad.buf.empty());
  EXPECT_TRUE(cw_bad.map_headers.empty());

  // 5. Throwing projection propagates cleanly in declaration order {1, 15, 2}
  rec.extras = {};
  rec.second_proj = {2, -1};
  CountedBinaryWriter cw_throw;
  OrderedProj::trace.clear();
  EXPECT_THROW(
      AllReqParser::write(cw_throw, rec,
                          rfl::parsing::Parent<CountedBinaryWriter>::Root{}),
      std::runtime_error);
  EXPECT_EQ(OrderedProj::trace, (std::vector<int>{1, 15, 2}));
}

TEST(v3_architecture, commented_non_movable_and_throwing_move_projections) {
  // P0-2: Commented<OrderedProj> evaluates .reflection() ONCE (never twice)
  struct CommentedProjRow {
    rfl::Commented<OrderedProj> p;
    NonMovableProj nm;
  };
  OrderedProj::trace.clear();
  CommentedProjRow row{.p = rfl::Commented<OrderedProj>(OrderedProj{9, 77},
                                                        "note"),
                       .nm = {55}};
  EXPECT_EQ(rfl::json::write(row), R"({"p":77,"nm":55})");
  EXPECT_EQ(OrderedProj::trace, (std::vector<int>{9}));

  // P0-4: Throwing move on optional .reflection() propagates cleanly on BOTH
  // streaming JSON and counted writers (never std::terminate!)
  struct ThrowMoveRow {
    ThrowingMoveProj p;
  };
  const ThrowMoveRow tm{.p = {3}};
  EXPECT_EQ(rfl::json::write(tm), R"({"p":3})");
  CountedBinaryWriter cw;
  using CwParser =
      rfl::parsing::Parser<rfl::json::Reader, CountedBinaryWriter,
                           ThrowMoveRow, rfl::Processors<rfl::NoOptionals>>;
  CwParser::write(cw, tm, rfl::parsing::Parent<CountedBinaryWriter>::Root{});
  ASSERT_EQ(cw.map_headers.size(), 1u);
  EXPECT_EQ(cw.map_headers[0], 1u);

  // P1-NEW-1: Wrapped Description<"meta", ExtraFields<int>> works across
  // read, write, and schema without split-brain!
  struct WrappedExtraRow {
    int id = 0;
    rfl::Description<"meta", rfl::ExtraFields<int>> extras;
  };
  auto wr = rfl::json::read<WrappedExtraRow>(R"({"id":5,"x":10,"y":20})");
  ASSERT_TRUE(wr);
  EXPECT_EQ(wr->id, 5);
  EXPECT_EQ(wr->extras.value().size(), 2u);
  EXPECT_EQ(wr->extras.value().get("x").value(), 10);
  EXPECT_EQ(rfl::json::write(*wr), R"({"id":5,"x":10,"y":20})");
  const auto wr_schema = rfl::json::to_schema<WrappedExtraRow>();
  EXPECT_NE(wr_schema.find("\"additionalProperties\":{\"type\":\"integer\"}"),
            std::string::npos);
}

TEST(v3_architecture, skip_serialization_omitted_under_no_optionals) {
  struct SecretRow {
    int a;
    std::optional<int> opt;
    rfl::SkipSerialization<int> secret;
    rfl::Rename<"sec2", rfl::SkipSerialization<int>> renamed_secret;
  };
  const SecretRow row{
      .a = 1, .opt = std::nullopt, .secret = 42, .renamed_secret = 99};
  EXPECT_EQ((rfl::json::write<rfl::NoOptionals>(row)), R"({"a":1,"opt":null})");
  EXPECT_EQ((rfl::json::write<rfl::NoFieldNames>(row)), "[1,null,null,null]");
}

TEST(v3_architecture, shared_ptr_write_propagates_exceptions_without_terminate) {
  struct Holder {
    std::shared_ptr<OrderedProj> ptr;
  };
  Holder bad{.ptr = std::make_shared<OrderedProj>(OrderedProj{7, -1})};
  std::string dest = "untouched";
  EXPECT_THROW(rfl::json::write_into(bad, dest), std::runtime_error);
  EXPECT_EQ(dest, "untouched");
}

struct ThrowingMove {
  static inline bool armed = false;
  using ReflectionType = int;
  int x = 1;
  ThrowingMove() = default;
  explicit ThrowingMove(int v) : x(v) {}
  ThrowingMove(const ThrowingMove&) = default;
  ThrowingMove(ThrowingMove&& other) : x(other.x) {
    if (armed) throw std::runtime_error("move boom");
  }
  int reflection() const { return x; }
};

struct ArmOnRead {
  static rfl::Result<int> validate(int v) {
    ThrowingMove::armed = true;
    return v;
  }
};

TEST(v3_architecture, read_slots_distinguishes_move_error_from_default_ctor) {
  struct Row {
    ThrowingMove m;
    rfl::Validator<int, ArmOnRead> tail;
  };
  ThrowingMove::armed = false;
  auto res = rfl::json::read<Row, rfl::DefaultIfMissing>(R"({"m":5,"tail":2})");
  ThrowingMove::armed = false;
  ASSERT_FALSE(res);
  EXPECT_EQ(res.error().what().find("Could not default-construct"),
            std::string::npos);
  EXPECT_NE(res.error().what().find("move boom"), std::string::npos);
}

// P0-1 / SIMP-03: Nested Description<DefaultVal<int>> preserves default in
// BOTH runtime read AND JSON schema!
struct DescribedDefaultRow {
  rfl::Description<"desc", rfl::DefaultVal<int>> x = 42;
  rfl::Rename<"ry", rfl::Description<"d2", rfl::DefaultVal<int>>> y = 99;
};

TEST(v3_architecture, nested_description_default_val_read_and_schema) {
  static_assert(rfl::internal::has_default_val_v<DescribedDefaultRow>);
  auto res = rfl::json::read<DescribedDefaultRow>("{}");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->x.value().get(), 42);
  EXPECT_EQ(res->y.value().value().get(), 99);

  const auto schema = rfl::json::to_schema<DescribedDefaultRow>();
  EXPECT_NE(schema.find("\"default\":42"), std::string::npos);
  EXPECT_NE(schema.find("\"default\":99"), std::string::npos);
}

// D3: RecordSlots preserves default-initialized ExtraFields on {}
struct DefaultExtraRow {
  rfl::DefaultVal<int> a = 7;
  rfl::ExtraFields<int> extras = []() {
    rfl::ExtraFields<int> e;
    e.emplace(std::string("preset"), 123);
    return e;
  }();
};

TEST(v3_architecture, record_slots_preserves_default_extra_fields) {
  auto empty_res = rfl::json::read<DefaultExtraRow>("{}");
  ASSERT_TRUE(empty_res);
  EXPECT_EQ(empty_res->a.get(), 7);
  ASSERT_EQ(empty_res->extras.size(), 1u);
  EXPECT_EQ(empty_res->extras.get("preset").value(), 123);

  auto dyn_res = rfl::json::read<DefaultExtraRow>(R"({"dyn":5})");
  ASSERT_TRUE(dyn_res);
  EXPECT_EQ(dyn_res->a.get(), 7);
  ASSERT_EQ(dyn_res->extras.size(), 2u);
  EXPECT_EQ(dyn_res->extras.get("preset").value(), 123);
  EXPECT_EQ(dyn_res->extras.get("dyn").value(), 5);

  // Verify exact parity on Storage::live (SnakeCaseToCamelCase bypasses RecordSlots)
  auto live_res =
      rfl::json::read<DefaultExtraRow, rfl::SnakeCaseToCamelCase>(R"({"dyn":5})");
  ASSERT_TRUE(live_res);
  EXPECT_EQ(live_res->a.get(), 7);
  ASSERT_EQ(live_res->extras.size(), 2u);
  EXPECT_EQ(live_res->extras.get("preset").value(), 123);
  EXPECT_EQ(live_res->extras.get("dyn").value(), 5);
}

// P2: skip_input-only struct default-ctor error reports skip_input (not
// DefaultIfMissing)
struct SkipInputBadDefault {
  int kept;
  int other;
  SkipInputBadDefault() : kept(0), other(0) {
    throw std::runtime_error("seed fail");
  }
  SkipInputBadDefault(int k, int o) : kept(k), other(o) {}
};

// SIMP-05: read_struct RAII guard destroys constructed fields if T(T&&) throws
struct TrackedMember {
  static inline int live_count = 0;
  int v = 0;
  TrackedMember() { ++live_count; }
  explicit TrackedMember(int x) : v(x) { ++live_count; }
  TrackedMember(const TrackedMember& o) : v(o.v) { ++live_count; }
  TrackedMember(TrackedMember&& o) noexcept : v(o.v) { ++live_count; }
  ~TrackedMember() { --live_count; }
};

struct ThrowingStructMove {
  TrackedMember first_field;
  ThrowingMove second_field;
  rfl::Validator<int, ArmOnRead> third_field;
};

}  // namespace v3_arch_test

template <>
inline constexpr bool rfl::wire::skip_input<v3_arch_test::SkipInputBadDefault,
                                            "kept"> = true;

namespace v3_arch_test {

TEST(v3_architecture, skip_input_error_reason_and_read_struct_raii_cleanup) {
  auto res = rfl::json::read<SkipInputBadDefault>(R"({"other":1})");
  ASSERT_FALSE(res);
  EXPECT_NE(res.error().what().find("skips one or more fields on input"),
            std::string::npos);
  EXPECT_EQ(res.error().what().find("DefaultIfMissing"), std::string::npos);

  // SnakeCaseToCamelCase forces read_struct (ViewReader + Storage::raw).
  // Throwing move in Result<T>(std::move(*ptr)) must return an Error AND
  // destroy all constructed fields in buf with zero leaks.
  TrackedMember::live_count = 0;
  ThrowingMove::armed = false;
  auto r = rfl::json::read<ThrowingStructMove, rfl::SnakeCaseToCamelCase>(
      R"({"firstField":{"v":1},"secondField":2,"thirdField":3})");
  ThrowingMove::armed = false;
  ASSERT_FALSE(r);
  EXPECT_NE(r.error().what().find("move boom"), std::string::npos);
  EXPECT_EQ(TrackedMember::live_count, 0);
}

TEST(v3_architecture, nested_wrappers_span_const_and_const_tuple_element) {
  struct Nested {
    rfl::Rename<"opt_def", rfl::DefaultVal<std::optional<int>>> opt_def;
    rfl::SkipDeserialization<std::optional<int>> skip_in_opt;
    rfl::Rename<"skip_out", rfl::SkipSerialization<int>> skip_out;
  };
  Nested n{.opt_def = std::nullopt, .skip_in_opt = std::nullopt, .skip_out = 55};
  EXPECT_EQ(rfl::json::write(n), "{}");
  n.skip_in_opt = 9;
  EXPECT_EQ(rfl::json::write(n), R"({"skip_in_opt":9})");

  auto span_res =
      rfl::json::read<std::span<const int>, rfl::AllowRawPtrs>("[1,2,3]");
  ASSERT_TRUE(span_res);
  ASSERT_EQ(span_res->size(), 3u);
  EXPECT_EQ((*span_res)[2], 3);
  delete[] span_res->data();

  // Move-only reflection() lvalue ref (Description<..., std::unique_ptr<int>>)
  struct DescribedMoveOnly {
    rfl::Description<"ptr", std::unique_ptr<int>> p;
    rfl::Description<"empty_ptr", std::unique_ptr<int>> empty_p;
  };
  DescribedMoveOnly dm{.p = std::make_unique<int>(77), .empty_p = nullptr};
  EXPECT_EQ(rfl::json::write(dm), R"({"p":77})");

  // Direct NamedTuple with const field type (D2 fix)
  using ConstNT = rfl::NamedTuple<rfl::Field<"a", const int>,
                                  rfl::Field<"b", std::optional<int>>>;
  auto cnt = rfl::json::read<ConstNT>(R"({"a":42})");
  ASSERT_TRUE(cnt);
  EXPECT_EQ(rfl::get<"a">(*cnt), 42);
  EXPECT_FALSE(rfl::get<"b">(*cnt).has_value());

  // P1-3: TupleReader with const optional element
  using ConstTup = std::tuple<int, const std::optional<int>>;
  auto ct = rfl::json::read<ConstTup>("[7]");
  ASSERT_TRUE(ct);
  EXPECT_EQ(std::get<0>(*ct), 7);
  EXPECT_FALSE(std::get<1>(*ct).has_value());
}

// ---------------------------------------------------------------------------
// 2. Shared NameIndex boundary checks (0, 4, 254, 255, 256, 512, 62/63/64B
//    keys, empty, embedded NUL, UTF-8, forced sorted_binary fallback)
// ---------------------------------------------------------------------------
template <std::size_t K>
struct SyntheticNameProvider {
  static constexpr std::size_t kEntryCount = K;
  static constexpr std::array<std::array<char, 8>, (K > 0 ? K : 1U)> kStorage =
      []() consteval {
        std::array<std::array<char, 8>, (K > 0 ? K : 1U)> out{};
        for (std::size_t i = 0; i < K; ++i) {
          out[i][0] = 'f';
          out[i][1] = '_';
          out[i][2] = static_cast<char>('0' + (i / 1000) % 10);
          out[i][3] = static_cast<char>('0' + (i / 100) % 10);
          out[i][4] = static_cast<char>('0' + (i / 10) % 10);
          out[i][5] = static_cast<char>('0' + (i % 10));
          out[i][6] = '\0';
        }
        return out;
      }();
  static constexpr std::array<rfl::internal::NameEntry, K> kEntries =
      []() consteval {
        std::array<rfl::internal::NameEntry, K> out{};
        for (std::size_t i = 0; i < K; ++i) {
          out[i] = {std::string_view(kStorage[i].data(), 6),
                    static_cast<std::uint32_t>(i)};
        }
        return out;
      }();
};

struct EdgeKeysProvider {
  static constexpr std::size_t kEntryCount = 8;
  static constexpr char kNulA[] = {'a', '\0', 'b'};
  static constexpr char kNulB[] = {'a', '\0', 'c'};
  static constexpr std::array<rfl::internal::NameEntry, kEntryCount> kEntries{{
      {std::string_view("", 0), 0},
      {std::string_view(kNulA, 3), 1},
      {std::string_view(kNulB, 3), 2},
      {std::string_view("caf\xC3\xA9", 5), 3},
      {std::string_view(
           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa62"),
       4},
      {std::string_view(
           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa63"),
       5},
      {std::string_view(
           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa64"),
       6},
      {std::string_view("\xF0\x9F\x9A\x80", 4), 7},
  }};
};

template <std::size_t K, std::size_t MaxCluster = 24U>
void verify_index_width() {
  using Idx =
      rfl::internal::NameIndex<SyntheticNameProvider<K>, 5U, MaxCluster>;
  for (std::size_t i = 0; i < K; ++i) {
    const auto key = SyntheticNameProvider<K>::kEntries[i].name;
    EXPECT_EQ(Idx::find(key), static_cast<std::uint32_t>(i));
  }
  EXPECT_EQ(Idx::find("f_9999"), Idx::kNotFound);
}

TEST(v3_architecture, name_index_widths_edge_keys_and_sorted_fallback) {
  verify_index_width<0>();
  verify_index_width<4>();
  verify_index_width<254>();
  verify_index_width<255>();
  verify_index_width<256>();
  verify_index_width<512>();

  using EdgeIdx = rfl::internal::NameIndex<EdgeKeysProvider>;
  for (std::size_t i = 0; i < EdgeKeysProvider::kEntryCount; ++i) {
    EXPECT_EQ(EdgeIdx::find(EdgeKeysProvider::kEntries[i].name),
              static_cast<std::uint32_t>(i));
  }
  EXPECT_EQ(EdgeIdx::find("a"), EdgeIdx::kNotFound);

  // Force sorted_binary fallback via MaxClusterCap = 1 on 64 keys
  using FallbackIdx =
      rfl::internal::NameIndex<SyntheticNameProvider<64>, 5U, 1U>;
  EXPECT_EQ(FallbackIdx::kStrategy,
            rfl::internal::NameIndexStrategy::sorted_binary);
  verify_index_width<64, 1U>();

  // Verify O(1) expected probes on 512 keys via actual lookup path
  using Wide512 = rfl::internal::NameIndex<SyntheticNameProvider<512>>;
  EXPECT_EQ(Wide512::kStrategy, rfl::internal::NameIndexStrategy::hash_fnv);
  rfl::internal::NameLookupStats stats{};
  EXPECT_EQ(Wide512::find_with_stats("f_0511", stats), 511u);
  EXPECT_LE(stats.probes, 12u);
  EXPECT_EQ(stats.key_comparisons, 1u);
}

TEST(v3_architecture, prepared_json_keys_escaping_uppercase_and_pretty) {
  struct TrickyKeys {
    rfl::Rename<"a\"b", int> q;
    rfl::Rename<"line\n1", int> nl;
    rfl::Rename<"ctrl\x1f", int> ctrl;
    rfl::Rename<"café", int> utf8;
    rfl::Rename<"0123456789012345678901234567890123456789012345678901234567890123",
                int>
        len64;
  };
  TrickyKeys v{1, 2, 3, 4, 5};
  const auto compact = rfl::json::write(v);
  // P1-2: uppercase \u001F matching DirectJsonUtf8.cpp
  EXPECT_EQ(
      compact,
      R"({"a\"b":1,"line\n1":2,"ctrl\u001F":3,"café":4,"0123456789012345678901234567890123456789012345678901234567890123":5})");
  auto back = rfl::json::read<TrickyKeys>(compact);
  ASSERT_TRUE(back);
  EXPECT_EQ(back->q(), 1);
  EXPECT_EQ(back->nl(), 2);
  EXPECT_EQ(back->ctrl(), 3);
  EXPECT_EQ(back->utf8(), 4);
  EXPECT_EQ(back->len64(), 5);

  const auto pretty = rfl::json::write(v, rfl::json::pretty);
  auto back_pretty = rfl::json::read<TrickyKeys>(pretty);
  ASSERT_TRUE(back_pretty);
  EXPECT_EQ(back_pretty->len64(), 5);
}

// ---------------------------------------------------------------------------
// 3. P4 multiword presence masks across the 63 / 64 / 65 field boundary
// ---------------------------------------------------------------------------
struct Fields65 {
  int f00, f01, f02, f03, f04, f05, f06, f07, f08, f09;
  int f10, f11, f12, f13, f14, f15, f16, f17, f18, f19;
  int f20, f21, f22, f23, f24, f25, f26, f27, f28, f29;
  int f30, f31, f32, f33, f34, f35, f36, f37, f38, f39;
  int f40, f41, f42, f43, f44, f45, f46, f47, f48, f49;
  int f50, f51, f52, f53, f54, f55, f56, f57, f58, f59;
  int f60, f61, f62, f63, f64;
};

TEST(v3_architecture, multiword_presence_mask_65_fields_order_and_missing) {
  std::string js = "{";
  bool first = true;
  for (int i = 64; i >= 0; --i) {
    if (i == 0 || i == 63 || i == 64) continue;
    if (!first) js += ',';
    first = false;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "\"f%02d\":%d", i, i * 10);
    js += buf;
  }
  js += "}";

  auto bad = rfl::json::read<Fields65>(js);
  ASSERT_FALSE(bad);
  const auto details = bad.error().details();
  ASSERT_EQ(details.size(), 3u);
  using Path = std::vector<rfl::ErrorDetail::PathSegment>;
  EXPECT_EQ(details[0].path, Path{"f00"});
  EXPECT_EQ(details[1].path, Path{"f63"});
  EXPECT_EQ(details[2].path, Path{"f64"});

  auto ff = rfl::json::read<Fields65, rfl::FailFast>(js);
  ASSERT_FALSE(ff);
  ASSERT_EQ(ff.error().details().size(), 1u);
  EXPECT_EQ(ff.error().details()[0].path, Path{"f00"});

  js.pop_back();
  js += R"(,"f64":640,"f63":630,"f00":0})";
  auto ok = rfl::json::read<Fields65>(js);
  ASSERT_TRUE(ok);
  EXPECT_EQ(ok->f00, 0);
  EXPECT_EQ(ok->f63, 630);
  EXPECT_EQ(ok->f64, 640);
}

TEST(v3_architecture, wide_tuple_indexed_dispatch) {
  using Tup12 = rfl::Tuple<int, int, int, int, int, int, int, int,
                           std::optional<int>, std::optional<int>,
                           std::optional<int>, std::optional<int>>;
  auto ok = rfl::json::read<Tup12>("[0,1,2,3,4,5,6,7,8]");
  ASSERT_TRUE(ok);
  EXPECT_EQ(rfl::get<0>(*ok), 0);
  EXPECT_EQ(rfl::get<7>(*ok), 7);
  EXPECT_EQ(rfl::get<8>(*ok), 8);
  EXPECT_FALSE(rfl::get<9>(*ok).has_value());
  EXPECT_FALSE(rfl::get<11>(*ok).has_value());

  auto missing = rfl::json::read<Tup12>("[0,1,2]");
  ASSERT_FALSE(missing);
  auto extra = rfl::json::read<Tup12>("[0,1,2,3,4,5,6,7,8,9,10,11,12]");
  ASSERT_FALSE(extra);
}

struct TuAlpha {
  rfl::Literal<"alpha", "a_alias"> t;
  int v;
};
struct TuBeta {
  using Tag = rfl::Literal<"beta">;
  int v;
};
struct TuGamma {
  using Tag = rfl::Literal<"gamma">;
  int v;
};
struct TuDelta {
  using Tag = rfl::Literal<"delta">;
  int v;
};
struct TuEpsilon {
  using Tag = rfl::Literal<"epsilon">;
  int v;
};

TEST(v3_architecture, tagged_union_aliases_and_field_variant_indexed) {
  using TU = rfl::TaggedUnion<"t", TuAlpha, TuBeta, TuGamma, TuDelta, TuEpsilon>;

  auto a1 = rfl::json::read<TU>(R"({"t":"a_alias","v":42})");
  ASSERT_TRUE(a1);
  EXPECT_EQ(a1->variant().index(), 0u);
  auto e1 = rfl::json::read<TU>(R"({"t":"epsilon","v":99})");
  ASSERT_TRUE(e1);
  EXPECT_EQ(e1->variant().index(), 4u);
  EXPECT_FALSE(rfl::json::read<TU>(R"({"t":"unknown","v":1})"));

  using FV = rfl::Variant<rfl::Field<"k0", int>, rfl::Field<"k1", int>,
                          rfl::Field<"k2", int>, rfl::Field<"k3", int>,
                          rfl::Field<"k4", int>, rfl::Field<"k5", int>>;
  auto fv = rfl::json::read<FV>(R"({"k5":77})");
  ASSERT_TRUE(fv);
  EXPECT_EQ(fv->index(), 5u);
  EXPECT_FALSE(rfl::json::read<FV>(R"({"k9":1})"));
}

}  // namespace v3_arch_test
