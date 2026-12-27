#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/MaxDepth.hpp>
#include <rfl/NoDuplicateKeys.hpp>
#include <rfl/always_false.hpp>
#include <rfl/env.hpp>
#include <rfl/from_generic.hpp>
#include <rfl/json.hpp>
#include <rfl/msgpack/transcode.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace test_p54_r2_raw_transcode {

namespace mp = rfl::msgpack::native;

std::vector<std::byte> bytes_of(const std::initializer_list<unsigned int> _xs) {
  std::vector<std::byte> out;
  out.reserve(_xs.size());
  for (const unsigned int x : _xs) {
    out.push_back(static_cast<std::byte>(x & 0xffU));
  }
  return out;
}

struct RecordedScalar {
  std::string key;
  std::variant<std::monostate, bool, std::int64_t, std::uint64_t, double,
               std::string>
      val;
};

struct MinimalMockReader {
  struct InputArrayType {};
  struct InputObjectType {};
  struct InputVarType {};

  template <class T>
  static constexpr bool has_custom_constructor = false;

  rfl::Result<InputVarType> get_field_from_array(
      std::size_t, const InputArrayType&) const noexcept {
    return rfl::error("unused");
  }
  rfl::Result<InputVarType> get_field_from_object(
      const std::string&, const InputObjectType&) const noexcept {
    return rfl::error("unused");
  }
  bool is_empty(const InputVarType&) const noexcept { return false; }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }
  rfl::Result<InputArrayType> to_array(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }
  rfl::Result<InputObjectType> to_object(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }
  template <class ArrayReader>
  std::optional<rfl::Error> read_array(const ArrayReader&,
                                       const InputArrayType&) const noexcept {
    return std::nullopt;
  }
  template <class ObjectReader>
  std::optional<rfl::Error> read_object(const ObjectReader&,
                                        const InputObjectType&) const noexcept {
    return std::nullopt;
  }
  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }
};

/// Models `rfl::toml::Writer`: signed-64-only (hard `static_assert` on
/// `uint64_t`), forbids scalar roots (`static_assert` in `value_as_root`), and
/// leaves `array_as_root` undefined.
struct MockTomlWriter {
  static constexpr bool kSupportsUint64 = false;
  static constexpr bool kAllowsRootScalar = false;
  static constexpr bool kAllowsRootArray = false;

  struct OutputArrayType {};
  struct OutputObjectType {};
  struct OutputVarType {};

  mutable std::vector<RecordedScalar> scalars;

  template <class T>
  OutputArrayType array_as_root(T) const;  // intentionally undefined

  OutputObjectType object_as_root(std::size_t) const { return {}; }
  OutputVarType null_as_root() const { return {}; }

  template <class T>
  OutputVarType value_as_root(const T&) const {
    static_assert(rfl::always_false_v<T>,
                  "TOML only allows tables as the root element.");
    return OutputVarType{};
  }

  OutputArrayType add_array_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputObjectType add_object_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputArrayType add_array_to_object(std::string_view, std::size_t,
                                      OutputObjectType*) const {
    return {};
  }
  OutputObjectType add_object_to_object(std::string_view, std::size_t,
                                        OutputObjectType*) const {
    return {};
  }

  template <class T>
  OutputVarType add_value_to_array(const T& _v, OutputArrayType*) const {
    using U = std::remove_cvref_t<T>;
    static_assert(!std::is_same_v<U, std::uint64_t>,
                  "::toml::value(uint64_t) does not exist");
    record("", _v);
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(std::string_view _name, const T& _v,
                                    OutputObjectType*) const {
    using U = std::remove_cvref_t<T>;
    static_assert(!std::is_same_v<U, std::uint64_t>,
                  "::toml::value(uint64_t) does not exist");
    record(_name, _v);
    return {};
  }

  OutputVarType add_null_to_array(OutputArrayType*) const {
    scalars.push_back({"", std::monostate{}});
    return {};
  }
  OutputVarType add_null_to_object(std::string_view _name,
                                   OutputObjectType*) const {
    scalars.push_back({std::string(_name), std::monostate{}});
    return {};
  }

  void end_array(OutputArrayType*) const {}
  void end_object(OutputObjectType*) const {}

 private:
  template <class T>
  void record(std::string_view _name, const T& _v) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, std::int64_t>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, double>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, std::string>) {
      scalars.push_back({std::string(_name), _v});
    }
  }
};

/// Models `rfl::bson::Writer`: signed-64-only (casts integral types to
/// `int64_t`), allows object and array roots, forbids scalar roots via
/// `static_assert`.
struct MockBsonWriter {
  static constexpr bool kSupportsUint64 = false;
  static constexpr bool kAllowsRootScalar = false;
  static constexpr bool kAllowsRootArray = true;

  struct OutputArrayType {};
  struct OutputObjectType {};
  struct OutputVarType {};

  mutable std::vector<RecordedScalar> scalars;

  OutputArrayType array_as_root(std::size_t) const { return {}; }
  OutputObjectType object_as_root(std::size_t) const { return {}; }
  OutputVarType null_as_root() const { return {}; }

  template <class T>
  OutputVarType value_as_root(const T&) const {
    static_assert(rfl::always_false_v<T>,
                  "BSON only allows arrays or objects as its root.");
    return OutputVarType{};
  }

  OutputArrayType add_array_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputObjectType add_object_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputArrayType add_array_to_object(std::string_view, std::size_t,
                                      OutputObjectType*) const {
    return {};
  }
  OutputObjectType add_object_to_object(std::string_view, std::size_t,
                                        OutputObjectType*) const {
    return {};
  }

  template <class T>
  OutputVarType add_value_to_array(const T& _v, OutputArrayType*) const {
    record("", _v);
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(std::string_view _name, const T& _v,
                                    OutputObjectType*) const {
    record(_name, _v);
    return {};
  }

  OutputVarType add_null_to_array(OutputArrayType*) const {
    scalars.push_back({"", std::monostate{}});
    return {};
  }
  OutputVarType add_null_to_object(std::string_view _name,
                                   OutputObjectType*) const {
    scalars.push_back({std::string(_name), std::monostate{}});
    return {};
  }

  void end_array(OutputArrayType*) const {}
  void end_object(OutputObjectType*) const {}

 private:
  template <class T>
  void record(std::string_view _name, const T& _v) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_integral_v<U>) {
      scalars.push_back({std::string(_name), static_cast<std::int64_t>(_v)});
    } else if constexpr (std::is_same_v<U, double>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, std::string>) {
      scalars.push_back({std::string(_name), _v});
    }
  }
};

/// Models `ubjson::Writer` / `flexbuf::Writer` (default signed-64-only traits,
/// allows root scalars).
struct MockSigned64Writer {
  struct OutputArrayType {};
  struct OutputObjectType {};
  struct OutputVarType {};

  mutable std::vector<RecordedScalar> scalars;

  OutputArrayType array_as_root(std::size_t) const { return {}; }
  OutputObjectType object_as_root(std::size_t) const { return {}; }
  OutputVarType null_as_root() const { return {}; }

  template <class T>
  OutputVarType value_as_root(const T& _v) const {
    record("", _v);
    return {};
  }

  OutputArrayType add_array_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputObjectType add_object_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputArrayType add_array_to_object(std::string_view, std::size_t,
                                      OutputObjectType*) const {
    return {};
  }
  OutputObjectType add_object_to_object(std::string_view, std::size_t,
                                        OutputObjectType*) const {
    return {};
  }

  template <class T>
  OutputVarType add_value_to_array(const T& _v, OutputArrayType*) const {
    record("", _v);
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(std::string_view _name, const T& _v,
                                    OutputObjectType*) const {
    record(_name, _v);
    return {};
  }

  OutputVarType add_null_to_array(OutputArrayType*) const { return {}; }
  OutputVarType add_null_to_object(std::string_view, OutputObjectType*) const {
    return {};
  }
  void end_array(OutputArrayType*) const {}
  void end_object(OutputObjectType*) const {}

 private:
  template <class T>
  void record(std::string_view _name, const T& _v) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_integral_v<U>) {
      scalars.push_back({std::string(_name), static_cast<std::int64_t>(_v)});
    } else if constexpr (std::is_same_v<U, double>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, std::string>) {
      scalars.push_back({std::string(_name), _v});
    }
  }
};

/// Models `cbor::Writer` / `yaml::Writer` / `msgpack::Writer` (exact native
/// `uint64_t` capability).
struct MockUint64Writer {
  static constexpr bool kSupportsUint64 = true;

  struct OutputArrayType {};
  struct OutputObjectType {};
  struct OutputVarType {};

  mutable std::vector<RecordedScalar> scalars;

  OutputArrayType array_as_root(std::size_t) const { return {}; }
  OutputObjectType object_as_root(std::size_t) const { return {}; }
  OutputVarType null_as_root() const { return {}; }

  template <class T>
  OutputVarType value_as_root(const T& _v) const {
    record("", _v);
    return {};
  }

  OutputArrayType add_array_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputObjectType add_object_to_array(std::size_t, OutputArrayType*) const {
    return {};
  }
  OutputArrayType add_array_to_object(std::string_view, std::size_t,
                                      OutputObjectType*) const {
    return {};
  }
  OutputObjectType add_object_to_object(std::string_view, std::size_t,
                                        OutputObjectType*) const {
    return {};
  }

  template <class T>
  OutputVarType add_value_to_array(const T& _v, OutputArrayType*) const {
    record("", _v);
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(std::string_view _name, const T& _v,
                                    OutputObjectType*) const {
    record(_name, _v);
    return {};
  }

  OutputVarType add_null_to_array(OutputArrayType*) const { return {}; }
  OutputVarType add_null_to_object(std::string_view, OutputObjectType*) const {
    return {};
  }
  void end_array(OutputArrayType*) const {}
  void end_object(OutputObjectType*) const {}

 private:
  template <class T>
  void record(std::string_view _name, const T& _v) const {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, bool>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, std::uint64_t>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, std::int64_t>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, double>) {
      scalars.push_back({std::string(_name), _v});
    } else if constexpr (std::is_same_v<U, std::string>) {
      scalars.push_back({std::string(_name), _v});
    }
  }
};

/// Models `msgpack::Reader::visit_json_value(var, sink, depth, max_depth)` with
/// container-only nesting depth enforcement.
struct DepthVisitMockReader {
  struct InputArrayType {};
  struct InputObjectType {};
  struct InputVarType {
    std::size_t nested_arrays = 0U;
    std::int64_t leaf = 1;
  };

  template <class T>
  static constexpr bool has_custom_constructor = false;

  rfl::Result<InputVarType> get_field_from_array(
      std::size_t, const InputArrayType&) const noexcept {
    return rfl::error("unused");
  }
  rfl::Result<InputVarType> get_field_from_object(
      const std::string&, const InputObjectType&) const noexcept {
    return rfl::error("unused");
  }
  bool is_empty(const InputVarType&) const noexcept { return false; }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }
  rfl::Result<InputArrayType> to_array(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }
  rfl::Result<InputObjectType> to_object(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }
  template <class ArrayReader>
  std::optional<rfl::Error> read_array(const ArrayReader&,
                                       const InputArrayType&) const noexcept {
    return std::nullopt;
  }
  template <class ObjectReader>
  std::optional<rfl::Error> read_object(const ObjectReader&,
                                        const InputObjectType&) const noexcept {
    return std::nullopt;
  }
  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const noexcept {
    return rfl::error("unused");
  }

  template <class Sink>
  std::optional<rfl::Error> visit_json_value(
      const InputVarType& _var, Sink& _sink, const std::size_t _depth = 0U,
      const std::size_t _max_depth = 1024U) const {
    const std::size_t effective_limit =
        (_max_depth == 0U || _max_depth > 1024U) ? 1024U : _max_depth;
    if (_var.nested_arrays == 0U) {
      return _sink.on_int64(_var.leaf);
    }
    if (_depth >= effective_limit) {
      return rfl::Error("Maximum nesting depth of " +
                        std::to_string(effective_limit) + " exceeded.");
    }
    auto arr = _sink.begin_array(1U);
    const InputVarType child{_var.nested_arrays - 1U, _var.leaf};
    if (auto err = visit_json_value(child, arr, _depth + 1U, effective_limit)) {
      return err;
    }
    return _sink.end_array(arr);
  }
};

struct RawEnvelope {
  std::string tag;
  rfl::json::Raw payload;
};

// Compile-time verification of built-in writer capability traits (SIMP-347).
static_assert(rfl::parsing::detail::writer_supports_uint64_v<rfl::json::Writer>);
static_assert(
    rfl::parsing::detail::writer_supports_uint64_v<rfl::msgpack::Writer>);
static_assert(rfl::parsing::detail::writer_supports_uint64_v<rfl::cbor::Writer>);
static_assert(rfl::parsing::detail::writer_supports_uint64_v<rfl::yaml::Writer>);
static_assert(rfl::parsing::detail::writer_supports_uint64_v<rfl::env::Writer>);
static_assert(
    !rfl::parsing::detail::writer_supports_uint64_v<rfl::bson::Writer>);
static_assert(
    !rfl::parsing::detail::writer_supports_uint64_v<rfl::toml::Writer>);
static_assert(
    !rfl::parsing::detail::writer_supports_uint64_v<rfl::ubjson::Writer>);
static_assert(
    !rfl::parsing::detail::writer_supports_uint64_v<rfl::flexbuf::Writer>);

static_assert(
    !rfl::parsing::detail::writer_allows_root_scalar_v<rfl::toml::Writer>);
static_assert(
    !rfl::parsing::detail::writer_allows_root_scalar_v<rfl::bson::Writer>);
static_assert(
    !rfl::parsing::detail::writer_allows_root_scalar_v<rfl::env::Writer>);
static_assert(
    rfl::parsing::detail::writer_allows_root_scalar_v<rfl::cbor::Writer>);
static_assert(
    !rfl::parsing::detail::writer_allows_root_array_v<rfl::toml::Writer>);
static_assert(
    rfl::parsing::detail::writer_allows_root_array_v<rfl::bson::Writer>);
static_assert(
    !rfl::parsing::detail::writer_allows_root_null_v<rfl::env::Writer>);

// Compile-time verification of SIMP-351 (`Raw::from_generic` is non-noexcept).
static_assert(!noexcept(
    rfl::json::Raw::from_generic(std::declval<const rfl::Generic&>())));

TEST(json, test_p54_r2_simp347_writer_capabilities_and_uint64_boundaries) {
  using TomlParser =
      rfl::parsing::Parser<MinimalMockReader, MockTomlWriter, rfl::json::Raw,
                           rfl::Processors<>>;
  using BsonParser =
      rfl::parsing::Parser<MinimalMockReader, MockBsonWriter, rfl::json::Raw,
                           rfl::Processors<>>;
  using Signed64Parser =
      rfl::parsing::Parser<MinimalMockReader, MockSigned64Writer,
                           rfl::json::Raw, rfl::Processors<>>;
  using Uint64Parser =
      rfl::parsing::Parser<MinimalMockReader, MockUint64Writer, rfl::json::Raw,
                           rfl::Processors<>>;

  const auto valid_obj = rfl::json::Raw::from_string(
                             R"({"max":9223372036854775807,"min":-9223372036854775808,"ok":true,"f":1.5,"s":"hi","n":null})")
                             .value();

  // 1. TOML-like writer: object root compiles and emits exact int64_t values;
  //    scalar root and array root throw at runtime without failing compilation.
  {
    MockTomlWriter w;
    TomlParser::write(w, valid_obj,
                      rfl::parsing::Parent<MockTomlWriter>::Root{});
    ASSERT_EQ(w.scalars.size(), 6U);
    EXPECT_EQ(std::get<std::int64_t>(w.scalars[0].val),
              (std::numeric_limits<std::int64_t>::max)());
    EXPECT_EQ(std::get<std::int64_t>(w.scalars[1].val),
              (std::numeric_limits<std::int64_t>::min)());
    EXPECT_EQ(std::get<bool>(w.scalars[2].val), true);
    EXPECT_DOUBLE_EQ(std::get<double>(w.scalars[3].val), 1.5);
    EXPECT_EQ(std::get<std::string>(w.scalars[4].val), "hi");
    EXPECT_TRUE(std::holds_alternative<std::monostate>(w.scalars[5].val));

    const auto scalar_raw = rfl::json::Raw::from_string("42").value();
    EXPECT_THROW(
        TomlParser::write(w, scalar_raw,
                          rfl::parsing::Parent<MockTomlWriter>::Root{}),
        std::runtime_error);
    const auto arr_raw = rfl::json::Raw::from_string("[1,2]").value();
    EXPECT_THROW(TomlParser::write(w, arr_raw,
                                   rfl::parsing::Parent<MockTomlWriter>::Root{}),
                 std::runtime_error);
  }

  // 2. BSON-like writer: object and array roots compile & succeed; scalar root
  //    throws cleanly.
  {
    MockBsonWriter w;
    BsonParser::write(w, valid_obj,
                      rfl::parsing::Parent<MockBsonWriter>::Root{});
    ASSERT_EQ(w.scalars.size(), 6U);
    EXPECT_EQ(std::get<std::int64_t>(w.scalars[0].val),
              (std::numeric_limits<std::int64_t>::max)());

    const auto arr_raw =
        rfl::json::Raw::from_string("[9223372036854775807]").value();
    MockBsonWriter w_arr;
    BsonParser::write(w_arr, arr_raw,
                      rfl::parsing::Parent<MockBsonWriter>::Root{});
    ASSERT_EQ(w_arr.scalars.size(), 1U);
    EXPECT_EQ(std::get<std::int64_t>(w_arr.scalars[0].val),
              (std::numeric_limits<std::int64_t>::max)());

    const auto scalar_raw = rfl::json::Raw::from_string("42").value();
    EXPECT_THROW(
        BsonParser::write(w, scalar_raw,
                          rfl::parsing::Parent<MockBsonWriter>::Root{}),
        std::runtime_error);
  }

  // 3. Boundary probes: INT64_MAX, INT64_MAX + 1, INT64_MAX + 2, UINT64_MAX.
  //    Signed-64-only writers (TOML, BSON, UBJSON, FlexBuffers) must emit exact
  //    int64_t for INT64_MAX and throw std::runtime_error for > INT64_MAX
  //    (never wrapping to negative int64_t and never silently rounding to
  //    double).
  for (const char* overflow_json :
       {R"({"u":9223372036854775808})",   // INT64_MAX + 1
        R"({"u":9223372036854775809})",   // INT64_MAX + 2
        R"({"u":18446744073709551615})"}) // UINT64_MAX
  {
    const auto raw = rfl::json::Raw::from_string(overflow_json).value();
    MockTomlWriter tw;
    EXPECT_THROW(
        TomlParser::write(tw, raw,
                          rfl::parsing::Parent<MockTomlWriter>::Root{}),
        std::runtime_error)
        << overflow_json;
    MockBsonWriter bw;
    EXPECT_THROW(
        BsonParser::write(bw, raw,
                          rfl::parsing::Parent<MockBsonWriter>::Root{}),
        std::runtime_error)
        << overflow_json;
    MockSigned64Writer sw;
    EXPECT_THROW(
        Signed64Parser::write(sw, raw,
                              rfl::parsing::Parent<MockSigned64Writer>::Root{}),
        std::runtime_error)
        << overflow_json;
  }

  // 4. Capable uint64_t writers (CBOR, YAML, MsgPack) preserve exact uint64_t
  //    across all boundary probes with zero double rounding.
  {
    const auto boundary_raw =
        rfl::json::Raw::from_string(
            R"({"i64max":9223372036854775807,"i64p1":9223372036854775808,"i64p2":9223372036854775809,"u64max":18446744073709551615,"i64min":-9223372036854775808})")
            .value();
    MockUint64Writer uw;
    Uint64Parser::write(uw, boundary_raw,
                        rfl::parsing::Parent<MockUint64Writer>::Root{});
    ASSERT_EQ(uw.scalars.size(), 5U);
    EXPECT_EQ(std::get<std::int64_t>(uw.scalars[0].val),
              9223372036854775807LL);
    EXPECT_EQ(std::get<std::uint64_t>(uw.scalars[1].val),
              9223372036854775808ULL);
    EXPECT_EQ(std::get<std::uint64_t>(uw.scalars[2].val),
              9223372036854775809ULL);
    EXPECT_EQ(std::get<std::uint64_t>(uw.scalars[3].val),
              18446744073709551615ULL);
    EXPECT_EQ(std::get<std::int64_t>(uw.scalars[4].val),
              (std::numeric_limits<std::int64_t>::min)());
  }
}

TEST(json, test_p54_r2_simp349_msgpackr_record_id_and_o1_ext_table) {
  const mp::TranscodeReadOptions rec_opts{.allow_msgpackr_records = true};

  // Reject malformed data0 bytes outside [0x40, 0x7f] on both 0xd4 and 0xd5.
  for (const unsigned int bad_id : {0x00U, 0x01U, 0x3fU, 0x80U, 0xc0U, 0xffU}) {
    const auto bad_d4 = bytes_of({0xd4, 0x72, bad_id, 0x91, 0xa1, 'a', 0x01});
    EXPECT_FALSE(mp::to_json_string(bad_d4, rec_opts).has_value())
        << "Expected 0xd4 rejection for data0=" << bad_id;

    const auto bad_d5 =
        bytes_of({0xd5, 0x72, bad_id, 0x01, 0x91, 0xa1, 'a', 0x01});
    EXPECT_FALSE(mp::to_json_string(bad_d5, rec_opts).has_value())
        << "Expected 0xd5 rejection for data0=" << bad_id;
  }

  // Valid boundary record IDs 0x40 (id=0) and 0x7f (id=63) succeed.
  EXPECT_EQ(
      *mp::to_json_string(
          bytes_of({0xd4, 0x72, 0x40, 0x91, 0xa1, 'a', 0x01}), rec_opts),
      R"({"a":1})");
  EXPECT_EQ(
      *mp::to_json_string(
          bytes_of({0xd4, 0x72, 0x7f, 0x91, 0xa1, 'b', 0x02}), rec_opts),
      R"({"b":2})");
  EXPECT_EQ(
      *mp::to_json_string(
          bytes_of({0x92, 0xd5, 0x72, 0x7f, 0xff, 0x91, 0xa1, 'z', 0x03, 0x7f,
                    0xff, 0x04}),
          rec_opts),
      R"([{"z":3},{"z":4}])");

  // High-cardinality O(1) extended record table: define 512 distinct (id, hi)
  // records and reference each multiple times without quadratic blowup.
  constexpr std::uint32_t kNumDefs = 512U;
  constexpr std::uint32_t kNumRefs = 1024U;
  const std::uint32_t total = kNumDefs + kNumRefs;
  std::vector<std::byte> payload;
  payload.reserve(kNumDefs * 10U + kNumRefs * 3U + 5U);
  payload.push_back(std::byte{0xdd});
  payload.push_back(static_cast<std::byte>((total >> 24U) & 0xffU));
  payload.push_back(static_cast<std::byte>((total >> 16U) & 0xffU));
  payload.push_back(static_cast<std::byte>((total >> 8U) & 0xffU));
  payload.push_back(static_cast<std::byte>(total & 0xffU));
  for (std::uint32_t i = 0; i < kNumDefs; ++i) {
    const std::uint8_t d0 = static_cast<std::uint8_t>(0x40U | (i & 0x3fU));
    const std::uint8_t hi = static_cast<std::uint8_t>(i >> 6U);
    payload.push_back(std::byte{0xd5});
    payload.push_back(std::byte{0x72});
    payload.push_back(static_cast<std::byte>(d0));
    payload.push_back(static_cast<std::byte>(hi));
    payload.push_back(std::byte{0x91});
    payload.push_back(std::byte{0xa1});
    payload.push_back(static_cast<std::byte>('a' + (i % 26U)));
    payload.push_back(static_cast<std::byte>(i & 0x3fU));
  }
  for (std::uint32_t j = 0; j < kNumRefs; ++j) {
    const std::uint32_t i = j % kNumDefs;
    const std::uint8_t d0 = static_cast<std::uint8_t>(0x40U | (i & 0x3fU));
    const std::uint8_t hi = static_cast<std::uint8_t>(i >> 6U);
    payload.push_back(static_cast<std::byte>(d0));
    payload.push_back(static_cast<std::byte>(hi));
    payload.push_back(std::byte{0x07});
  }
  const auto decoded = mp::to_json_string(payload, rec_opts);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  EXPECT_NE(decoded->find(R"({"a":0})"), std::string::npos);
  EXPECT_NE(decoded->find(R"({"a":7})"), std::string::npos);
}

TEST(json, test_p54_r2_simp350_no_duplicate_keys_and_max_depth) {
  // 1. rfl::NoDuplicateKeys enforced on root Raw, nested objects, objects in
  //    arrays, escaped equivalent keys, and struct Raw fields.
  EXPECT_FALSE(
      (rfl::json::read<rfl::json::Raw, rfl::NoDuplicateKeys>(
           R"({"role":"user","role":"admin"})"))
          .has_value());
  EXPECT_FALSE(
      (rfl::json::read<rfl::json::Raw, rfl::NoDuplicateKeys>(
           R"({"outer":{"k":1,"k":2}})"))
          .has_value());
  EXPECT_FALSE(
      (rfl::json::read<rfl::json::Raw, rfl::NoDuplicateKeys>(
           R"([{"k":1,"k":2}])"))
          .has_value());
  EXPECT_FALSE(
      (rfl::json::read<rfl::json::Raw, rfl::NoDuplicateKeys>(
           R"({"a":1,"\u0061":2})"))
          .has_value());
  EXPECT_FALSE(
      (rfl::json::read<RawEnvelope, rfl::NoDuplicateKeys>(
           R"({"tag":"t","payload":{"x":1,"x":2}})"))
          .has_value());

  // Unique keys (including sibling objects and nested shadowed keys) pass.
  const auto unique_ok =
      rfl::json::read<rfl::json::Raw, rfl::NoDuplicateKeys>(
          R"({"a":{"a":1},"b":[{"x":1},{"x":2}]})");
  ASSERT_TRUE(unique_ok.has_value()) << unique_ok.error().what();
  EXPECT_EQ(unique_ok->str(), R"({"a":{"a":1},"b":[{"x":1},{"x":2}]})");

  // Default read (without NoDuplicateKeys) retains backwards compatibility.
  EXPECT_TRUE(
      rfl::json::read<rfl::json::Raw>(R"({"role":"user","role":"admin"})")
          .has_value());

  // 2. rfl::MaxDepth<N> enforced on from_generic<Raw> (container-only depth).
  auto make_nested_generic = [](const int _depth) {
    rfl::Generic g(std::int64_t{42});
    for (int i = 0; i < _depth; ++i) {
      rfl::Generic::Array a;
      a.push_back(std::move(g));
      g = std::move(a);
    }
    return g;
  };
  const auto g_d0 = make_nested_generic(0);
  const auto g_d2 = make_nested_generic(2);
  const auto g_d3 = make_nested_generic(3);
  EXPECT_TRUE((rfl::from_generic<rfl::json::Raw, rfl::MaxDepth<2>>(g_d0))
                  .has_value());
  const auto g_ok = rfl::from_generic<rfl::json::Raw, rfl::MaxDepth<2>>(g_d2);
  ASSERT_TRUE(g_ok.has_value()) << g_ok.error().what();
  EXPECT_EQ(g_ok->str(), "[[42]]");
  const auto g_fail = rfl::from_generic<rfl::json::Raw, rfl::MaxDepth<2>>(g_d3);
  EXPECT_FALSE(g_fail.has_value());
  EXPECT_NE(g_fail.error().what().find("Maximum nesting depth of 2 exceeded"),
            std::string::npos);

  // Nested Raw field inside struct accounts for current_parse_depth().
  {
    rfl::Generic::Object ok_obj;
    ok_obj["tag"] = std::string("ok");
    rfl::Generic::Array inner1;
    inner1.push_back(rfl::Generic(std::int64_t{7}));
    ok_obj["payload"] = std::move(inner1);
    const auto env_ok =
        rfl::from_generic<RawEnvelope, rfl::MaxDepth<2>>(rfl::Generic(ok_obj));
    ASSERT_TRUE(env_ok.has_value()) << env_ok.error().what();
    EXPECT_EQ(env_ok->payload.str(), "[7]");

    rfl::Generic::Object bad_obj;
    bad_obj["tag"] = std::string("bad");
    bad_obj["payload"] = make_nested_generic(2);  // 1 (env) + 2 (raw) = 3 > 2
    const auto env_fail =
        rfl::from_generic<RawEnvelope, rfl::MaxDepth<2>>(rfl::Generic(bad_obj));
    EXPECT_FALSE(env_fail.has_value());
  }

  // 3. Depth-aware visit_json_value (modeling msgpack::Reader) enforces
  //    rfl::MaxDepth<N> on containers only (leaf scalar at depth N succeeds).
  {
    using DepthParser =
        rfl::parsing::Parser<DepthVisitMockReader, rfl::json::Writer,
                             rfl::json::Raw, rfl::Processors<rfl::MaxDepth<2>>>;
    const DepthVisitMockReader reader{};
    const auto d2_res =
        DepthParser::read(reader, DepthVisitMockReader::InputVarType{2U, 99});
    ASSERT_TRUE(d2_res.has_value()) << d2_res.error().what();
    EXPECT_EQ(d2_res->str(), "[[99]]");

    const auto d3_res =
        DepthParser::read(reader, DepthVisitMockReader::InputVarType{3U, 99});
    EXPECT_FALSE(d3_res.has_value());
    EXPECT_NE(d3_res.error().what().find("Maximum nesting depth of 2 exceeded"),
              std::string::npos);
  }
}

TEST(json, test_p54_r2_const_raw_parser_and_type_any_schema) {
  // A-P2-1: direct read<const rfl::json::Raw> across JSON and Generic.
  const auto cr = rfl::json::read<const rfl::json::Raw>(R"({"k":42})");
  ASSERT_TRUE(cr.has_value()) << cr.error().what();
  EXPECT_EQ(cr->str(), R"({"k":42})");
  static_assert(
      std::is_same_v<decltype(cr), const rfl::Result<const rfl::json::Raw>>);

  EXPECT_FALSE(
      (rfl::json::read<const rfl::json::Raw, rfl::NoDuplicateKeys>(
           R"({"k":1,"k":2})"))
          .has_value());

  const auto cg = rfl::from_generic<const rfl::json::Raw>(rfl::Generic(std::int64_t{123}));
  ASSERT_TRUE(cg.has_value()) << cg.error().what();
  EXPECT_EQ(cg->str(), "123");

  rfl::Generic deep(std::int64_t{1});
  for (int i = 0; i < 3; ++i) {
    rfl::Generic::Array a;
    a.push_back(std::move(deep));
    deep = std::move(a);
  }
  EXPECT_FALSE(
      (rfl::from_generic<const rfl::json::Raw, rfl::MaxDepth<2>>(deep))
          .has_value());

  // Schema parity for const rfl::json::Raw and direct Type::Any emission.
  const auto s_mut = rfl::json::to_schema<rfl::json::Raw>();
  const auto s_const = rfl::json::to_schema<const rfl::json::Raw>();
  EXPECT_EQ(s_const, s_mut);
  EXPECT_EQ(
      s_mut,
      R"({"$schema":"https://json-schema.org/draft/2020-12/schema","$defs":{}})");
}

// Compile-time verification of writer_requires_nul_terminated_keys_v:
// ONLY flexbuf::Writer (and custom opt-in writers) pay NUL scan/copy overhead;
// length-aware writers default to false.
static_assert(
    rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::flexbuf::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::cbor::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::msgpack::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::yaml::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::bson::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::ubjson::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::toml::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::env::Writer>);
static_assert(
    !rfl::parsing::detail::writer_requires_nul_terminated_keys_v<
        rfl::json::Writer>);

// Compile-time verification of SIMP-363 writer_forbids_embedded_nul_keys_v:
// flexbuf, bson, and env reject embedded NUL keys (only flexbuf needs key_buf
// copy); length-aware writers pay zero scan/copy overhead.
static_assert(
    rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::flexbuf::Writer>);
static_assert(
    rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::bson::Writer>);
static_assert(
    rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::env::Writer>);
static_assert(
    !rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::cbor::Writer>);
static_assert(
    !rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::msgpack::Writer>);
static_assert(
    !rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::yaml::Writer>);
static_assert(
    !rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::ubjson::Writer>);
static_assert(
    !rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::toml::Writer>);
static_assert(
    !rfl::parsing::detail::writer_forbids_embedded_nul_keys_v<
        rfl::json::Writer>);

struct MockForbidsNulNoCopyWriter : MockSigned64Writer {
  static constexpr bool kForbidsEmbeddedNulKeys = true;
  mutable std::vector<std::string> recorded_keys;

  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const size_t _size,
                                        OutputObjectType* _parent) const {
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockSigned64Writer::add_object_to_object(_name, _size, _parent);
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var,
                                    OutputObjectType* _parent) const {
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockSigned64Writer::add_value_to_object(_name, _var, _parent);
  }
};

struct MockNulTerminatedKeyWriter : MockSigned64Writer {
  static constexpr bool kRequiresNulTerminatedKeys = true;
  mutable std::vector<std::string> recorded_keys;
  mutable bool all_keys_nul_terminated = true;

  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const size_t _size,
                                        OutputObjectType* _parent) const {
    all_keys_nul_terminated =
        all_keys_nul_terminated && (_name.data()[_name.size()] == '\0');
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockSigned64Writer::add_object_to_object(_name, _size, _parent);
  }

  OutputArrayType add_array_to_object(const std::string_view& _name,
                                      const size_t _size,
                                      OutputObjectType* _parent) const {
    all_keys_nul_terminated =
        all_keys_nul_terminated && (_name.data()[_name.size()] == '\0');
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockSigned64Writer::add_array_to_object(_name, _size, _parent);
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var,
                                    OutputObjectType* _parent) const {
    all_keys_nul_terminated =
        all_keys_nul_terminated && (_name.data()[_name.size()] == '\0');
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockSigned64Writer::add_value_to_object(_name, _var, _parent);
  }

  OutputVarType add_null_to_object(const std::string_view& _name,
                                   OutputObjectType* _parent) const {
    all_keys_nul_terminated =
        all_keys_nul_terminated && (_name.data()[_name.size()] == '\0');
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockSigned64Writer::add_null_to_object(_name, _parent);
  }
};

struct MockLengthAwareKeyWriter : MockUint64Writer {
  mutable std::vector<std::string> recorded_keys;

  OutputObjectType add_object_to_object(const std::string_view& _name,
                                        const size_t _size,
                                        OutputObjectType* _parent) const {
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockUint64Writer::add_object_to_object(_name, _size, _parent);
  }

  template <class T>
  OutputVarType add_value_to_object(const std::string_view& _name,
                                    const T& _var,
                                    OutputObjectType* _parent) const {
    recorded_keys.emplace_back(_name.data(), _name.size());
    return MockUint64Writer::add_value_to_object(_name, _var, _parent);
  }
};

TEST(json, test_p54_r3_embedded_nul_key_rejection_and_length_aware_parity) {
  using NulKeyParser =
      rfl::parsing::Parser<MinimalMockReader, MockNulTerminatedKeyWriter,
                           rfl::json::Raw, rfl::Processors<>>;
  using LenAwareParser =
      rfl::parsing::Parser<MinimalMockReader, MockLengthAwareKeyWriter,
                           rfl::json::Raw, rfl::Processors<>>;

  // 1. C-string-key writers reject single, colliding, nested, and array-nested
  //    decoded keys containing embedded NUL bytes.
  for (const char* bad_json : {
           R"({"a\u0000b":2})",
           R"({"a":1,"a\u0000b":2})",
           R"({"outer":{"a":1,"a\u0000b":2}})",
           R"({"arr":[{"a\u0000b":2}]})",
       }) {
    const auto raw = rfl::json::Raw::from_string(bad_json).value();
    MockNulTerminatedKeyWriter w;
    EXPECT_THROW(
        NulKeyParser::write(
            w, raw, rfl::parsing::Parent<MockNulTerminatedKeyWriter>::Root{}),
        std::runtime_error)
        << "Expected embedded NUL key rejection for: " << bad_json;
  }

  // 2. Ordinary keys, empty keys, non-NUL escapes, and literal "\\u0000" text
  //    succeed and are NUL-terminated.
  {
    const auto raw =
        rfl::json::Raw::from_string(
            R"({"alpha":1,"":2,"esc\nkey":3,"a\\u0000b":4,"nested":{"ok":5}})")
            .value();
    MockNulTerminatedKeyWriter w;
    NulKeyParser::write(
        w, raw, rfl::parsing::Parent<MockNulTerminatedKeyWriter>::Root{});
    EXPECT_TRUE(w.all_keys_nul_terminated);
    ASSERT_EQ(w.recorded_keys.size(), 6U);
    EXPECT_EQ(w.recorded_keys[0], "alpha");
    EXPECT_EQ(w.recorded_keys[1], "");
    EXPECT_EQ(w.recorded_keys[2], "esc\nkey");
    EXPECT_EQ(w.recorded_keys[3], "a\\u0000b");
    EXPECT_EQ(w.recorded_keys[4], "nested");
    EXPECT_EQ(w.recorded_keys[5], "ok");
  }

  // 3. Length-aware writers preserve embedded NUL keys verbatim without scan
  //    or truncation.
  {
    const auto raw =
        rfl::json::Raw::from_string(
            R"({"a":1,"a\u0000b":2,"nested":{"x\u0000y":3}})")
            .value();
    MockLengthAwareKeyWriter w;
    LenAwareParser::write(
        w, raw, rfl::parsing::Parent<MockLengthAwareKeyWriter>::Root{});
    ASSERT_EQ(w.recorded_keys.size(), 4U);
    EXPECT_EQ(w.recorded_keys[0], "a");
    EXPECT_EQ(w.recorded_keys[1], std::string("a\0b", 3));
    EXPECT_EQ(w.recorded_keys[2], "nested");
    EXPECT_EQ(w.recorded_keys[3], std::string("x\0y", 3));
  }

  // 4. SIMP-363: no-copy NUL-forbidding writers (e.g. bson/env/custom
  //    kForbidsEmbeddedNulKeys) reject embedded NUL keys and preserve valid
  //    keys without key_buf copying.
  {
    using ForbidsParser =
        rfl::parsing::Parser<MinimalMockReader, MockForbidsNulNoCopyWriter,
                             rfl::json::Raw, rfl::Processors<>>;
    for (const char* bad_json : {
             R"({"a\u0000b":2})",
             R"({"a":1,"a\u0000b":2})",
             R"({"outer":{"a\u0000b":2}})",
         }) {
      const auto raw = rfl::json::Raw::from_string(bad_json).value();
      MockForbidsNulNoCopyWriter w;
      EXPECT_THROW(
          ForbidsParser::write(
              w, raw,
              rfl::parsing::Parent<MockForbidsNulNoCopyWriter>::Root{}),
          std::runtime_error);
    }

    const auto ok_raw =
        rfl::json::Raw::from_string(R"({"alpha":1,"a\\u0000b":2})").value();
    MockForbidsNulNoCopyWriter w;
    ForbidsParser::write(
        w, ok_raw, rfl::parsing::Parent<MockForbidsNulNoCopyWriter>::Root{});
    ASSERT_EQ(w.recorded_keys.size(), 2U);
    EXPECT_EQ(w.recorded_keys[0], "alpha");
    EXPECT_EQ(w.recorded_keys[1], "a\\u0000b");
  }

  // 5. SIMP-363 live rfl::env::write check with isolated sentinel:
  //    embedded NUL key throws and leaves pre-set truncated sentinel untouched.
#ifndef _WIN32
  {
    struct EnvGuard {
      const char* name;
      ~EnvGuard() { unsetenv(name); }
    } guard{"RFL_P54_R4_NUL_SENTINEL"};
    ASSERT_EQ(setenv("RFL_P54_R4_NUL_SENTINEL", "ORIGINAL_KEEP", 1), 0);

    const auto bad_env =
        rfl::json::Raw::from_string(
            R"({"RFL_P54_R4_NUL_SENTINEL\u0000SUFFIX":"CORRUPTED"})")
            .value();
    EXPECT_THROW(rfl::env::write(bad_env), std::runtime_error);

    const char* after = std::getenv("RFL_P54_R4_NUL_SENTINEL");
    ASSERT_NE(after, nullptr);
    EXPECT_EQ(std::string(after), "ORIGINAL_KEEP");
  }
#endif
}

}  // namespace test_p54_r2_raw_transcode
