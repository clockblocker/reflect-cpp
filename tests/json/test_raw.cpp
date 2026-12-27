#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace test_raw {

template <class... Ps, class T>
void write_and_read(const T& _val, const std::string& _expected) {
  const auto serialized1 = rfl::json::write<Ps...>(_val);
  EXPECT_EQ(serialized1, _expected)
      << "Test failed on write. Expected:\n"
      << _expected << "\nGot:\n"
      << serialized1 << "\n";
  const auto res = rfl::json::read<T, Ps...>(serialized1);
  EXPECT_TRUE(res && true)
      << "Test failed on read. Error: " << res.error().what();
  if (!res) return;
  const auto serialized2 = rfl::json::write<Ps...>(*res);
  EXPECT_EQ(serialized2, _expected)
      << "Test failed on re-write. Expected:\n"
      << _expected << "\nGot:\n"
      << serialized2 << "\n";
}

struct Envelope {
  std::string type;
  rfl::json::Raw payload;
};

struct OptionalEnvelope {
  int id;
  std::optional<rfl::json::Raw> payload;
};

TEST(json, test_raw_factories_and_accessors) {
  const rfl::json::Raw def;
  EXPECT_EQ(def.str(), "null");
  EXPECT_EQ(def.value(), "null");
  EXPECT_EQ(def.get(), "null");
  EXPECT_EQ(*def, "null");
  EXPECT_EQ(def(), "null");
  EXPECT_STREQ(def.c_str(), "null");

  // Unchecked string constructors must remain private; callers go through
  // from_string() (validated) or from_trusted_string() (explicit opt-in).
  static_assert(!std::is_constructible_v<rfl::json::Raw, std::string>);
  static_assert(!std::is_constructible_v<rfl::json::Raw, std::string_view>);
  static_assert(!std::is_constructible_v<rfl::json::Raw, const char*>);

  const auto from_cstr = rfl::json::Raw::from_trusted_string(R"({"a":1})");
  const auto from_sv =
      rfl::json::Raw::from_trusted_string(std::string_view{R"({"a":1})"});
  const auto from_str =
      rfl::json::Raw::from_trusted_string(std::string{R"({"a":1})"});
  EXPECT_EQ(from_cstr, from_sv);
  EXPECT_EQ(from_sv, from_str);
  EXPECT_NE(from_cstr, def);

  const auto empty_raw = rfl::json::Raw::from_trusted_string("");
  EXPECT_EQ(empty_raw.str(), "null");
  EXPECT_EQ(empty_raw, def);
  EXPECT_EQ(rfl::json::write(empty_raw), "null");
  EXPECT_EQ(rfl::json::write(def), "null");
  EXPECT_EQ(rfl::json::write(std::vector<rfl::json::Raw>{empty_raw, def}),
            "[null,null]");
  EXPECT_EQ(rfl::json::write(Envelope{.type = "empty", .payload = empty_raw}),
            R"({"type":"empty","payload":null})");

  // Validating factory enforces strict RFC 8259 JSON and preserves valid JSON verbatim.
  const auto valid = rfl::json::Raw::from_string(R"({ "k" : [1, 2] })");
  ASSERT_TRUE(valid.has_value());
  EXPECT_EQ(valid->str(), R"({ "k" : [1, 2] })");
  for (const std::string_view bad_input :
       {std::string_view{""}, std::string_view{"{not json"},
        std::string_view{"1 2"}, std::string_view{"123 garbage"},
        std::string_view{"// comment\n1"}, std::string_view{"/* comment */1"},
        std::string_view{"\xEF\xBB\xBF{}"}, std::string_view{"[1,2,]"},
        std::string_view{"{a:'b'}"}, std::string_view{"NaN"},
        std::string_view{"Infinity"}}) {
    EXPECT_FALSE(rfl::json::Raw::from_string(bad_input).has_value())
        << "Expected rejection for: " << bad_input;
  }

  // Moved-from Raw::to_generic() degrades gracefully to null Generic.
  auto movable =
      rfl::json::Raw::from_string(
          R"({"long_key_to_avoid_small_string_optimization":1234567890})")
          .value();
  auto moved_to = std::move(movable);
  EXPECT_EQ(moved_to.get(),
            R"({"long_key_to_avoid_small_string_optimization":1234567890})");
  const auto moved_from_generic = movable.to_generic();
  ASSERT_TRUE(moved_from_generic.has_value());
  EXPECT_TRUE(moved_from_generic->is_null());
}

TEST(json, test_raw_root_values) {
  for (const char* sample :
       {R"({"a":1,"b":[true,false,null,"hi"]})", R"([1,2,3])", R"("hello")",
        "42", "3.5", "true", "false", "null"}) {
    write_and_read(rfl::json::Raw::from_string(sample).value(), sample);
  }
  const auto bad =
      rfl::json::Raw::from_json_obj(rfl::json::Reader::InputVarType{});
  EXPECT_FALSE(bad.has_value());

  // Non-standard NaN rejected by native Raw serialization with descriptive message.
  const auto nan_read =
      rfl::json::read<rfl::json::Raw>("NaN", rfl::json::allow_inf_and_nan);
  EXPECT_FALSE(nan_read.has_value());
  EXPECT_NE(nan_read.error().what().find("Could not serialize JSON value"),
            std::string::npos);
}

TEST(json, test_raw_struct_field) {
  const Envelope env{
      .type = "event",
      .payload =
          rfl::json::Raw::from_string(R"({"nested":{"k":[1,"two",true,null]}})")
              .value()};
  write_and_read(
      env,
      R"({"type":"event","payload":{"nested":{"k":[1,"two",true,null]}}})");

  const auto null_field =
      rfl::json::read<Envelope>(R"({"type":"nil","payload":null})");
  ASSERT_TRUE(null_field.has_value());
  EXPECT_EQ(null_field->payload, rfl::json::Raw::from_string("null").value());

  const auto missing = rfl::json::read<Envelope>(R"({"type":"missing"})");
  EXPECT_FALSE(missing.has_value());
}

TEST(json, test_raw_optional_field) {
  const auto missing = rfl::json::read<OptionalEnvelope>(R"({"id":1})");
  ASSERT_TRUE(missing.has_value());
  EXPECT_FALSE(missing->payload.has_value());
  EXPECT_EQ(rfl::json::write(*missing), R"({"id":1})");

  const auto explicit_null =
      rfl::json::read<OptionalEnvelope>(R"({"id":2,"payload":null})");
  ASSERT_TRUE(explicit_null.has_value());
  EXPECT_FALSE(explicit_null->payload.has_value());

  const auto present =
      rfl::json::read<OptionalEnvelope>(R"({"id":3,"payload":{"x":[1,2]}})");
  ASSERT_TRUE(present.has_value());
  ASSERT_TRUE(present->payload.has_value());
  EXPECT_EQ(*present->payload,
            rfl::json::Raw::from_string(R"({"x":[1,2]})").value());
  EXPECT_EQ(rfl::json::write(*present), R"({"id":3,"payload":{"x":[1,2]}})");
}

TEST(json, test_raw_containers) {
  const std::vector<rfl::json::Raw> vec{
      rfl::json::Raw::from_string("1").value(),
      rfl::json::Raw::from_string(R"("two")").value(),
      rfl::json::Raw::from_string(R"({"three":3})").value(),
      rfl::json::Raw::from_string("[4,5]").value(),
      rfl::json::Raw::from_string("true").value(),
      rfl::json::Raw::from_string("null").value(),
  };
  write_and_read(vec, R"([1,"two",{"three":3},[4,5],true,null])");

  const std::map<std::string, rfl::json::Raw> mp{
      {"a", rfl::json::Raw::from_string("123").value()},
      {"b", rfl::json::Raw::from_string(R"({"nested":true})").value()},
      {"c", rfl::json::Raw::from_string(R"(["x","y"])").value()},
  };
  write_and_read(mp, R"({"a":123,"b":{"nested":true},"c":["x","y"]})");
}

TEST(json, test_raw_passthrough_and_pretty) {
  // Non-canonical whitespace and key order must pass through untouched on compact write.
  const std::string unformatted = R"({  "z" : 2, "a" : [ 1, 2 ] })";
  const Envelope env{
      .type = "pass",
      .payload = rfl::json::Raw::from_string(unformatted).value()};
  EXPECT_EQ(rfl::json::write(env),
            R"({"type":"pass","payload":)" + unformatted + "}");
  EXPECT_EQ(
      rfl::json::write(rfl::json::Raw::from_string(unformatted).value()),
      unformatted);

  const auto pretty_out = rfl::json::write(env, rfl::json::pretty);
  EXPECT_NE(pretty_out.find('\n'), std::string::npos);
  const auto z_pos = pretty_out.find("\"z\"");
  const auto a_pos = pretty_out.find("\"a\"");
  ASSERT_NE(z_pos, std::string::npos);
  ASSERT_NE(a_pos, std::string::npos);
  EXPECT_LT(z_pos, a_pos);

  const auto reparsed = rfl::json::read<Envelope>(pretty_out);
  ASSERT_TRUE(reparsed.has_value());
  EXPECT_EQ(reparsed->type, "pass");
  EXPECT_EQ(reparsed->payload,
            rfl::json::Raw::from_string(R"({"z":2,"a":[1,2]})").value());

  // Escape flags re-encode raw JSON strings without losing structure.
  const auto slash_env = Envelope{
      .type = "esc",
      .payload =
          rfl::json::Raw::from_string(R"({"url":"a/b","txt":"café"})").value()};
  const auto esc_out = rfl::json::write(
      slash_env, rfl::json::escape_slashes | rfl::json::escape_unicode);
  EXPECT_NE(esc_out.find(R"("a\/b")"), std::string::npos);
  EXPECT_NE(esc_out.find(R"("caf\u00E9")"), std::string::npos);
}

struct DefaultValEnvelope {
  int id = 0;
  rfl::DefaultVal<rfl::json::Raw> payload =
      rfl::json::Raw::from_trusted_string(R"({"a":1})");
};

TEST(json, test_raw_default_val_and_schema) {
  const auto defaulted = rfl::json::read<DefaultValEnvelope>(R"({"id":7})");
  ASSERT_TRUE(defaulted.has_value());
  EXPECT_EQ(defaulted->id, 7);
  EXPECT_EQ(defaulted->payload.value(),
            rfl::json::Raw::from_string(R"({"a":1})").value());

  const auto schema = rfl::json::to_schema<DefaultValEnvelope>();
  EXPECT_NE(schema.find(R"("default":{"a":1})"), std::string::npos);
  EXPECT_NE(schema.find(R"("required":["id"])"), std::string::npos);

  const auto gen = rfl::to_generic(*defaulted);
  const auto round_tripped = rfl::from_generic<DefaultValEnvelope>(gen);
  ASSERT_TRUE(round_tripped.has_value());
  EXPECT_EQ(round_tripped->payload.value(),
            rfl::json::Raw::from_string(R"({"a":1})").value());
}

struct DescribedRawEnvelope {
  rfl::Description<"Opaque JSON payload", rfl::json::Raw> payload;
};

template <class SchemaType>
constexpr bool has_schema_type_any() {
  return requires { typename SchemaType::Any; };
}

TEST(json, test_raw_to_schema) {
  const auto schema = rfl::json::to_schema<OptionalEnvelope>();
  EXPECT_EQ(schema.find("rfl__Generic"), std::string::npos);
  EXPECT_NE(schema.find(R"("required":["id"])"), std::string::npos);

  const auto req_schema = rfl::json::to_schema<Envelope>();
  EXPECT_EQ(req_schema.find("rfl__Generic"), std::string::npos);
  EXPECT_NE(req_schema.find(R"("required":["type","payload"])"),
            std::string::npos);

  const auto desc_schema = rfl::json::to_schema<DescribedRawEnvelope>();
  EXPECT_EQ(desc_schema.find("rfl__Generic"), std::string::npos);
  EXPECT_NE(desc_schema.find(R"("description":"Opaque JSON payload")"),
            std::string::npos);

  const auto root_schema = rfl::json::to_schema<rfl::json::Raw>();
  EXPECT_EQ(root_schema.find("rfl__Generic"), std::string::npos);
  EXPECT_TRUE(rfl::json::Raw::from_string(root_schema).has_value());

  if constexpr (has_schema_type_any<rfl::parsing::schema::Type>()) {
    EXPECT_NE(schema.find(R"("payload":{"anyOf":[{},{"type":"null"}]})"),
              std::string::npos);
    EXPECT_NE(req_schema.find(R"("payload":{})"), std::string::npos);
    EXPECT_NE(
        desc_schema.find(R"("payload":{"description":"Opaque JSON payload"})"),
        std::string::npos);
    EXPECT_EQ(
        root_schema,
        R"({"$schema":"https://json-schema.org/draft/2020-12/schema","$defs":{}})");
  } else {
    EXPECT_NE(req_schema.find(R"("$ref":"#/$defs/rfl__json__Raw")"),
              std::string::npos);
    EXPECT_NE(root_schema.find(R"("rfl__json__Raw")"), std::string::npos);
  }
}

TEST(json, test_raw_bignum_and_nested_reparse) {
  // Arbitrary RFC 8259 integers up to 300 digits survive verbatim by default
  // (both on the compact fast path and with surrounding whitespace).
  const std::string big = "1234567890123456789012345678901234567890";
  const auto big_env = rfl::json::read<Envelope>(
      R"({"type":"bignum","payload":{"amount":)" + big + "}}");
  ASSERT_TRUE(big_env.has_value());
  EXPECT_EQ(big_env->payload.str(), R"({"amount":)" + big + "}");

  const auto big_ws = rfl::json::read<Envelope>(
      R"({"type":"bignum","payload":{ "amount" : )" + big + " }}");
  ASSERT_TRUE(big_ws.has_value());
  EXPECT_EQ(big_ws->payload.str(), R"({"amount":)" + big + "}");

  // Nested Raw inside a Raw payload can be re-parsed into a typed struct.
  const auto outer = rfl::json::read<Envelope>(
      R"({"type":"outer","payload":{"type":"inner","payload":[1,2,3]}})");
  ASSERT_TRUE(outer.has_value());
  const auto inner = rfl::json::read<Envelope>(outer->payload.str());
  ASSERT_TRUE(inner.has_value());
  EXPECT_EQ(inner->type, "inner");
  EXPECT_EQ(inner->payload.str(), "[1,2,3]");
}

TEST(json, test_raw_native_v3_codec_parity) {
  static_assert(rfl::parsing::detail::HasRawJsonSlice<rfl::json::Reader>);
  static_assert(rfl::parsing::HasRawJsonWriter<rfl::json::Writer>);
  static_assert(rfl::SchemaOverride<rfl::json::Raw>::enabled);

  // Root Raw compact canonical fast path and non-canonical fallback.
  const auto root_compact =
      rfl::json::read<rfl::json::Raw>(R"({"k":[1,true,null,"ok"]})");
  ASSERT_TRUE(root_compact.has_value());
  EXPECT_EQ(root_compact->str(), R"({"k":[1,true,null,"ok"]})");
  EXPECT_EQ(rfl::json::write(*root_compact), R"({"k":[1,true,null,"ok"]})");

  const auto root_non_canonical =
      rfl::json::read<rfl::json::Raw>(R"({ "k" : "a\/b\u0041" })");
  ASSERT_TRUE(root_non_canonical.has_value());
  EXPECT_EQ(root_non_canonical->str(), R"({"k":"a/bA"})");
  EXPECT_FALSE(rfl::json::read<rfl::json::Raw>(R"({"k":1}trailing)").has_value());

  // Compact canonical fast path (objects, arrays, standard escapes, ints, bools, null).
  const std::string compact =
      R"({"type":"mcp","payload":{"model":"llama","max_tokens":512,"stream":false,"msg":"hi\n\"world\"\\ok","tags":["a","b"],"empty":{},"nil":null}})";
  const auto env = rfl::json::read<Envelope>(compact);
  ASSERT_TRUE(env.has_value());
  EXPECT_EQ(env->type, "mcp");
  EXPECT_EQ(
      env->payload.str(),
      R"({"model":"llama","max_tokens":512,"stream":false,"msg":"hi\n\"world\"\\ok","tags":["a","b"],"empty":{},"nil":null})");
  EXPECT_EQ(rfl::json::write(*env), compact);

  // Non-canonical inputs (`\/`, `\u0041`, floats, whitespace, UTF-8) canonicalize
  // cleanly on the native zero-DOM path.
  const auto non_canonical = rfl::json::read<Envelope>(
      R"({"type":"canon","payload":{ "s" : "a\/b\u0041", "f" : 1.000, "u" : "café" }})");
  ASSERT_TRUE(non_canonical.has_value());
  EXPECT_EQ(non_canonical->payload.str(),
            R"({"s":"a/bA","f":1.0,"u":"café"})");

  // Malformed Raw field must fail cleanly.
  EXPECT_FALSE(
      rfl::json::read<Envelope>(R"({"type":"bad","payload":{broken})").has_value());
}

TEST(json, test_raw_native_engine_flags_reuse_and_diag) {
  // Native ReadFlags: BOM, comments, and trailing commas.
  const std::string relaxed =
      "\xEF\xBB\xBF{/* header */\"type\":\"flags\",// mid\n\"payload\":{\"a\":[1,2,],},}";
  const auto parsed = rfl::json::read<Envelope>(
      relaxed, rfl::json::allow_bom | rfl::json::allow_comments |
                   rfl::json::allow_trailing_commas);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->type, "flags");
  EXPECT_EQ(parsed->payload.str(), R"({"a":[1,2]})");

  // Buffer-reuse write_into path (both small and > 4 KiB reused buffers).
  std::string out_buf(5000, 'x');
  rfl::json::write_into(*parsed, out_buf);
  EXPECT_EQ(out_buf, R"({"type":"flags","payload":{"a":[1,2]}})");
  rfl::json::write_into(*parsed, out_buf, rfl::json::pretty_two_spaces);
  EXPECT_NE(out_buf.find("\n  \"type\": \"flags\""), std::string::npos);

  // Zero-DOM NoExtraFields / FailFast with Raw fields.
  const auto extra_err = rfl::json::read<Envelope, rfl::NoExtraFields>(
      R"({"type":"ok","payload":{"k":1},"unexpected":true})");
  EXPECT_FALSE(extra_err.has_value());
  EXPECT_NE(extra_err.error().what().find("unexpected"), std::string::npos);

  const auto fail_fast_err =
      rfl::json::read<Envelope, rfl::NoExtraFields, rfl::FailFast>(
          R"({"type":"ok","payload":{"k":1},"extra1":1,"extra2":2})");
  EXPECT_FALSE(fail_fast_err.has_value());
  EXPECT_NE(fail_fast_err.error().what().find("extra1"), std::string::npos);

  // Wrong field type alongside valid Raw, and NaN inside Raw.
  const auto wrong_type = rfl::json::read<Envelope>(
      R"({"type":123,"payload":{"k":[1,2,3]}})");
  EXPECT_FALSE(wrong_type.has_value());
  EXPECT_NE(wrong_type.error().what().find("type"), std::string::npos);

  const auto nan_field = rfl::json::read<Envelope>(
      R"({"type":"bad","payload":{"v":NaN}})", rfl::json::allow_inf_and_nan);
  EXPECT_FALSE(nan_field.has_value());
  EXPECT_NE(nan_field.error().what().find("Could not serialize JSON value"),
            std::string::npos);

  // Deeply nested Raw (> 256 levels) exercises iterative zero-DOM slow path.
  std::string deep;
  for (int i = 0; i < 300; ++i) deep.push_back('[');
  deep.append("42");
  for (int i = 0; i < 300; ++i) deep.push_back(']');
  const auto deep_env =
      rfl::json::read<Envelope>(R"({"type":"deep","payload":)" + deep + "}");
  ASSERT_TRUE(deep_env.has_value()) << deep_env.error().what();
  EXPECT_EQ(deep_env->payload.str(), deep);

  // Escaped NUL (`\u0000`) and `-0` / `-0.0` canonicalization.
  const auto edge = rfl::json::read<Envelope>(
      R"({"type":"edge","payload":{"z":-0,"nz":-0.0,"nul":"\u0000"}})");
  ASSERT_TRUE(edge.has_value()) << edge.error().what();
  EXPECT_EQ(edge->payload.str(), R"({"z":0,"nz":-0.0,"nul":"\u0000"})");
}

TEST(json, test_raw_streaming_canonicalizer_chunk_boundaries) {
  // Exhaustive 16-byte SIMD chunk-boundary sweep (`pad_len = 0..17`) covering
  // every canonical/non-canonical token class: `-0`, `-0.0`, trailing-zero and
  // scientific floats, out-of-range decimals (`1e400`), `true`/`false`/`null`,
  // escaped quotes (`\"`) straddling boundaries, `\/`, `\u0041`, `\u000a`,
  // lowercase `\u001f`, uppercase `\u001F`, surrogate pairs, raw UTF-8, and
  // whitespace inside vs outside strings.
  struct Case {
    std::string input;
    std::string expected;
  };
  const std::vector<Case> cases = {
      {R"({"n":-0,"nz":-0.0,"nzz":-0.00,"i":-12,"ok":true,"no":false,"nil":null})",
       R"({"n":0,"nz":-0.0,"nzz":-0.0,"i":-12,"ok":true,"no":false,"nil":null})"},
      {R"({"f1":1.000,"f2":-12.50,"f3":1e0,"f4":1E+2,"f5":0.25,"big":1e400,"tiny":1e-400})",
       R"({"f1":1.0,"f2":-12.5,"f3":1.0,"f4":100.0,"f5":0.25,"big":1e400,"tiny":1e-400})"},
      {R"({"s":"a\"b\\c\/d\u0041\u000a\u001f\u001F\u0000\uD83D\uDE00 café  \t"})",
       "{\"s\":\"a\\\"b\\\\c/dA\\n\\u001F\\u001F\\u0000\xF0\x9F\x98\x80 caf\xC3\xA9  \\t\"}"},
      {R"({ "ws" : [ 1 , true , "keep   spaces" , -0 , 2.500 ] })",
       R"({"ws":[1,true,"keep   spaces",0,2.5]})"},
      {R"({"k":"quoted \"-0\" and \"1.000\" and \"1e5\" stay verbatim","v":123456789012345678901234567890})",
       R"({"k":"quoted \"-0\" and \"1.000\" and \"1e5\" stay verbatim","v":123456789012345678901234567890})"},
  };

  for (std::size_t pad = 0; pad <= 17U; ++pad) {
    const std::string pfx(pad, 'a');
    for (const auto& tc : cases) {
      const std::string wrapped_in =
          R"({"p":")" + pfx + R"(","x":)" + tc.input + "}";
      const std::string wrapped_exp =
          R"({"p":")" + pfx + R"(","x":)" + tc.expected + "}";
      const auto res = rfl::json::read<rfl::json::Raw>(wrapped_in);
      ASSERT_TRUE(res.has_value()) << "pad=" << pad << " in=" << tc.input
                                   << " err=" << res.error().what();
      EXPECT_EQ(res->str(), wrapped_exp) << "pad=" << pad << " in=" << tc.input;
    }
  }

  // Verify 4 KiB nested float-bearing & int-only payloads match across repeated
  // Raw extraction hops (OBS BroadcastCustomEvent pattern).
  std::string items = "[";
  for (int i = 0; i < 48; ++i) {
    if (i > 0) items += ",";
    items += R"({"id":)" + std::to_string(i) + R"(,"name":"ch_)" +
             std::to_string(i) + R"(","gainDb":-12.50,"ok":)" +
             (i % 2 == 0 ? "true" : "false") + "}";
  }
  items += "]";
  const std::string hop1_in = R"({"type":"bce","payload":{"inner":)" + items + "}}";
  const auto hop1 = rfl::json::read<Envelope>(hop1_in);
  ASSERT_TRUE(hop1.has_value());
  EXPECT_EQ(hop1->payload.str().find("-12.50"), std::string::npos);
  EXPECT_NE(hop1->payload.str().find("-12.5"), std::string::npos);
  // Second hop on already-canonicalized payload stays byte-identical.
  const auto hop2 = rfl::json::read<rfl::json::Raw>(hop1->payload.str());
  ASSERT_TRUE(hop2.has_value());
  EXPECT_EQ(hop2->str(), hop1->payload.str());
}

TEST(json, test_raw_short_fixed_decimal_boundaries_and_hardening) {
  struct NumCase {
    const char* input;
    const char* expected;
  };
  const std::vector<NumCase> boundary_cases = {
      {"0.0", "0.0"},
      {"-0.0", "-0.0"},
      {"0.00", "0.0"},
      {"-0.00", "-0.0"},
      {"0.000000", "0.0"},
      {"-0.000000", "-0.0"},
      {"12.50", "12.5"},
      {"-12.50", "-12.5"},
      {"12.00", "12.0"},
      {"-12.5", "-12.5"},
      {"0.25", "0.25"},
      {"1280.0", "1280.0"},
      // lz == 5 (dot_ofs == -5 > -6): fixed notation verbatim.
      {"0.000001", "0.000001"},
      {"-0.000001", "-0.000001"},
      // lz == 6 (dot_ofs == -6): MUST reject fast path -> scientific notation.
      {"0.0000009", "9e-7"},
      {"-0.0000009", "-9e-7"},
      {"0.000000999999999999999", "9.99999999999999e-7"},
      // lz == 5 with max 15 significant digits: matches write_f64_raw verbatim.
      {"0.00000999999999999999", "0.00000999999999999999"},
      {"-0.00000999999999999999", "-0.00000999999999999999"},
      {"0.00000100000000000001", "0.00000100000000000001"},
      // int_len == 15 vs int_len == 16 boundaries.
      {"999999999999999.0", "999999999999999.0"},
      {"-999999999999999.0", "-999999999999999.0"},
      {"1000000000000000.0", "1000000000000000.0"},
      {"9007199254740992.0", "9007199254740992.0"},
      {"9007199254740993.0", "9007199254740992.0"},
      // 15 vs 16 vs 17 significant digits.
      {"99999999999999.9", "99999999999999.9"},
      {"0.999999999999999", "0.999999999999999"},
      {"1.00000000000001", "1.00000000000001"},
      {"9.007199254740993", "9.007199254740993"},
      {"1.0000000000000001", "1.0"},
      {"0.30000000000000004", "0.30000000000000004"},
      // Exponents & extreme powers always bypass fixed-decimal fast path.
      {"1e0", "1.0"},
      {"1e2", "100.0"},
      {"1e20", "100000000000000000000.0"},
      {"1.5e-3", "0.0015"},
      {"-0e0", "-0.0"},
      {"-0E+0", "-0.0"},
      {"1e400", "1e400"},
      {"1e-400", "1e-400"},
      {"1e-500", "1e-500"},
      // Root-level negative zero and escaped strings (SIMP-197(2)).
      {"-0", "0"},
      {R"("\u0041")", R"("A")"},
      {R"("\u0022\u005C\u0008\u000C\u000D\u0009")", R"("\"\\\b\f\r\t")"},
      {R"("0123456789abcdef_root_ge16")", R"("0123456789abcdef_root_ge16")"},
  };

  for (const auto& tc : boundary_cases) {
    const auto root_res = rfl::json::read<rfl::json::Raw>(tc.input);
    ASSERT_TRUE(root_res.has_value())
        << "input=" << tc.input << " err=" << root_res.error().what();
    EXPECT_EQ(root_res->str(), tc.expected) << "root input=" << tc.input;

    const std::string obj_in = std::string(R"({"v":)") + tc.input + "}";
    const std::string obj_exp = std::string(R"({"v":)") + tc.expected + "}";
    const auto obj_res = rfl::json::read<rfl::json::Raw>(obj_in);
    ASSERT_TRUE(obj_res.has_value())
        << "obj input=" << obj_in << " err=" << obj_res.error().what();
    EXPECT_EQ(obj_res->str(), obj_exp) << "obj input=" << obj_in;

    // Differential parity against canonicalize_token_to_writer (allow_comments).
    const auto slow_res =
        rfl::json::read<rfl::json::Raw>(obj_in, rfl::json::allow_comments);
    ASSERT_TRUE(slow_res.has_value()) << "slow obj input=" << obj_in;
    EXPECT_EQ(obj_res->str(), slow_res->str()) << "parity input=" << obj_in;
  }

  // Root-level 16 B exact integer and 18 B float across SSE2 chunk boundary.
  const auto root_16b_int =
      rfl::json::read<rfl::json::Raw>("1234567890123456");
  ASSERT_TRUE(root_16b_int.has_value());
  EXPECT_EQ(root_16b_int->str(), "1234567890123456");

  const auto root_18b_flt =
      rfl::json::read<rfl::json::Raw>("1234567890123456.0");
  ASSERT_TRUE(root_18b_flt.has_value());
  EXPECT_EQ(root_18b_flt->str(), "1234567890123456.0");

  const auto root_17b_flt =
      rfl::json::read<rfl::json::Raw>("123456789012345.0");
  ASSERT_TRUE(root_17b_flt.has_value());
  EXPECT_EQ(root_17b_flt->str(), "123456789012345.0");

  // Chunk-boundary sweep with `allow_bom | read_default` and `-0e0` / `-0E+0`
  // split across every 16-byte SSE2 boundary.
  for (std::size_t pad = 0U; pad <= 17U; ++pad) {
    const std::string pfx(pad, 'a');
    const std::string payload =
        R"({"p":")" + pfx +
        R"(","a":-0e0,"b":-0E+0,"c":0.000001,"d":0.0000009,"e":-12.5,"f":-0.00})";
    const std::string expected =
        R"({"p":")" + pfx +
        R"(","a":-0.0,"b":-0.0,"c":0.000001,"d":9e-7,"e":-12.5,"f":-0.0})";

    const auto plain_res = rfl::json::read<rfl::json::Raw>(payload);
    ASSERT_TRUE(plain_res.has_value())
        << "pad=" << pad << " err=" << plain_res.error().what();
    EXPECT_EQ(plain_res->str(), expected) << "pad=" << pad;

    const auto bom_res = rfl::json::read<rfl::json::Raw>(
        std::string("\xEF\xBB\xBF") + payload,
        rfl::json::allow_bom | rfl::json::read_default);
    ASSERT_TRUE(bom_res.has_value())
        << "bom pad=" << pad << " err=" << bom_res.error().what();
    EXPECT_EQ(bom_res->str(), expected) << "bom pad=" << pad;
  }

  // Unscanned manual Token with lone surrogates must be rejected regardless of
  // TokenKind or ReadFlags (defense-in-depth).
  for (const std::string_view bad_str :
       {std::string_view{R"("\uD800")"}, std::string_view{R"("\uDC00")"},
        std::string_view{R"("\uD83D")"}, std::string_view{R"("\uDE00")"}}) {
    for (const auto kind : {rfl::json::detail::TokenKind::CleanStr,
                            rfl::json::detail::TokenKind::EscStr,
                            rfl::json::detail::TokenKind::Unknown}) {
      for (const auto flags :
           {rfl::json::read_default, rfl::json::allow_comments}) {
        rfl::json::Reader::InputVarType tok{};
        tok.bytes = bad_str;
        tok.kind = kind;
        tok.flags = flags;
        tok.scanned = false;
        EXPECT_FALSE(rfl::json::Raw::from_json_obj(tok).has_value())
            << "Expected rejection for unscanned lone surrogate " << bad_str;
      }
    }
  }
}

TEST(json, test_raw_short_fixed_decimal_differential) {
  std::uint64_t rng_state = 0x9E3779B97F4A7C15ULL;
  auto next_u64 = [&]() -> std::uint64_t {
    std::uint64_t z = (rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
  };
  auto rand_range = [&](const std::size_t lo, const std::size_t hi) {
    return lo + static_cast<std::size_t>(next_u64() % (hi - lo + 1U));
  };

  std::vector<std::string> samples = {
      "0.0", "-0.0", "0.00", "-0.00", "0.000", "-0.000",
      "0.000001", "-0.000001", "0.0000009", "-0.0000009",
      "0.00000999999999999999", "-0.00000999999999999999",
      "999999999999999.0", "-999999999999999.0",
      "1000000000000000.0", "-1000000000000000.0",
      "9007199254740992.0", "9007199254740993.0",
      "0.30000000000000004", "9.007199254740993",
  };

  // Exhaustive boundary grid across lz = 0..7 and sig = 1..17.
  for (std::size_t lz = 0U; lz <= 7U; ++lz) {
    for (std::size_t sig = 1U; sig <= 17U; ++sig) {
      std::string p_low(sig, '0');
      p_low[0] = '1';
      if (sig >= 2U) p_low.back() = '1';
      std::string p_high(sig, '9');
      std::string p_pow10(sig, '0');
      p_pow10[0] = '1';
      const std::string zfx(lz, '0');
      for (const std::string& mant : {p_low, p_high, p_pow10}) {
        samples.push_back("0." + zfx + mant);
        samples.push_back("-0." + zfx + mant);
      }
    }
  }

  // Exact integer powers of 10 and all-nines for int_len = 1..17.
  for (std::size_t il = 1U; il <= 17U; ++il) {
    const std::string p10 = "1" + std::string(il - 1U, '0') + ".0";
    const std::string nines = std::string(il, '9') + ".0";
    samples.push_back(p10);
    samples.push_back("-" + p10);
    samples.push_back(nines);
    samples.push_back("-" + nines);
  }

  // 2,000 deterministic random decimal strings covering lz=0..7, sig=1..17,
  // int_len=1..17, with and without trailing zeros and negative signs.
  for (std::size_t i = 0U; i < 2000U; ++i) {
    const std::string sign = (next_u64() & 1U) ? "-" : "";
    const std::size_t kind = static_cast<std::size_t>(next_u64() % 4U);
    if (kind == 0U) {
      const std::size_t lz = rand_range(0U, 7U);
      const std::size_t sig = rand_range(1U, 17U);
      std::string d;
      d.reserve(sig);
      d.push_back(static_cast<char>('1' + (next_u64() % 9U)));
      for (std::size_t k = 1U; k < sig; ++k) {
        d.push_back(static_cast<char>('0' + (next_u64() % 10U)));
      }
      samples.push_back(sign + "0." + std::string(lz, '0') + d);
    } else if (kind == 1U) {
      const std::size_t il = rand_range(1U, 17U);
      const std::size_t fl = rand_range(1U, 17U);
      std::string ip;
      ip.push_back(static_cast<char>('1' + (next_u64() % 9U)));
      for (std::size_t k = 1U; k < il; ++k) {
        ip.push_back(static_cast<char>('0' + (next_u64() % 10U)));
      }
      std::string fp;
      for (std::size_t k = 0U; k < fl; ++k) {
        fp.push_back(static_cast<char>('0' + (next_u64() % 10U)));
      }
      samples.push_back(sign + ip + "." + fp);
    } else if (kind == 2U) {
      const std::size_t il = rand_range(1U, 17U);
      std::string ip;
      ip.push_back(static_cast<char>('1' + (next_u64() % 9U)));
      for (std::size_t k = 1U; k < il; ++k) {
        ip.push_back(static_cast<char>('0' + (next_u64() % 10U)));
      }
      samples.push_back(sign + ip + ".0");
    } else {
      // Exact 14..16 significant digits across split positions [-6..15].
      const std::size_t sig = rand_range(14U, 16U);
      std::string d;
      d.reserve(sig);
      d.push_back(static_cast<char>('1' + (next_u64() % 9U)));
      for (std::size_t k = 1U; k + 1U < sig; ++k) {
        d.push_back(static_cast<char>('0' + (next_u64() % 10U)));
      }
      d.push_back(static_cast<char>('1' + (next_u64() % 9U)));
      const int split = static_cast<int>(rand_range(0U, 21U)) - 6;
      if (split <= 0) {
        samples.push_back(sign + "0." +
                          std::string(static_cast<std::size_t>(-split), '0') +
                          d);
      } else if (static_cast<std::size_t>(split) >= d.size()) {
        samples.push_back(
            sign + d +
            std::string(static_cast<std::size_t>(split) - d.size(), '0') +
            ".0");
      } else {
        const auto pos = static_cast<std::size_t>(split);
        samples.push_back(sign + d.substr(0U, pos) + "." + d.substr(pos));
      }
    }
  }

  for (const std::string& s : samples) {
    // Fast path (`canonicalize_default_scanned` + `is_canonical_short_fixed_decimal`).
    const auto fast_res = rfl::json::read<rfl::json::Raw>(s);
    ASSERT_TRUE(fast_res.has_value())
        << "fast failed for s=" << s << " err=" << fast_res.error().what();

    // Oracle 1: `allow_comments` forces `canonicalize_token_to_writer`, which
    // unconditionally executes `parse_double(s)` + `write_f64_raw`.
    const auto writer_oracle =
        rfl::json::read<rfl::json::Raw>(s, rfl::json::allow_comments);
    ASSERT_TRUE(writer_oracle.has_value()) << "oracle failed for s=" << s;
    EXPECT_EQ(fast_res->str(), writer_oracle->str()) << "s=" << s;

    // Oracle 2: full `double` parse + `rfl::json::write(double)` round-trip.
    const auto parsed_d = rfl::json::read<double>(s);
    ASSERT_TRUE(parsed_d.has_value()) << "read<double> failed for s=" << s;
    const std::string fp_oracle = rfl::json::write(*parsed_d);
    EXPECT_EQ(fast_res->str(), fp_oracle) << "s=" << s;

    // Also verify inside an object >16 B so the SSE2 fast-skip + backup path
    // exercises `is_canonical_short_fixed_decimal` on every sample.
    const std::string obj_in =
        R"({"pad":"0123456789abcdef","v":)" + s + "}";
    const std::string obj_exp =
        R"({"pad":"0123456789abcdef","v":)" + writer_oracle->str() + "}";
    const auto obj_res = rfl::json::read<rfl::json::Raw>(obj_in);
    ASSERT_TRUE(obj_res.has_value()) << "obj failed for s=" << s;
    EXPECT_EQ(obj_res->str(), obj_exp) << "obj s=" << s;
  }
}

}  // namespace test_raw

namespace {

struct StringViewTrackingWriter {
  static constexpr bool kDirectStringViewWrite = true;

  struct OutputArrayType {};
  struct OutputObjectType {};
  struct OutputVarType {};

  mutable int sv_calls = 0;
  mutable int str_calls = 0;
  mutable std::vector<std::string> emitted_strings;

  OutputArrayType array_as_root(std::size_t) const { return {}; }
  OutputObjectType object_as_root(std::size_t) const { return {}; }
  OutputVarType null_as_root() const { return {}; }

  template <class T>
  OutputVarType value_as_root(const T& _v) const {
    record(_v);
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
  OutputVarType add_null_to_array(OutputArrayType*) const { return {}; }
  OutputVarType add_null_to_object(std::string_view, OutputObjectType*) const {
    return {};
  }

  template <class T>
  OutputVarType add_value_to_array(const T& _v, OutputArrayType*) const {
    record(_v);
    return {};
  }

  template <class T>
  OutputVarType add_value_to_object(std::string_view, const T& _v,
                                    OutputObjectType*) const {
    record(_v);
    return {};
  }

  void end_array(OutputArrayType*) const {}
  void end_object(OutputObjectType*) const {}

 private:
  template <class T>
  void record(const T& _v) const {
    if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::string_view>) {
      ++sv_calls;
      emitted_strings.emplace_back(_v);
    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::string>) {
      ++str_calls;
      emitted_strings.push_back(_v);
    }
  }
};

struct VisitJsonMockReader {
  enum class Mode {
    RootString,
    ArrayString,
    ObjectValueString,
    ObjectKeyWithInt,
    ObjectKeyWithNull,
    ObjectKeyWithEmptyObj,
  };

  struct InputArrayType {};
  struct InputObjectType {};
  struct InputVarType {
    Mode mode = Mode::RootString;
    std::string key;
    std::string val;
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
  std::optional<rfl::Error> visit_json_value(const InputVarType& _var,
                                             Sink& _sink) const {
    switch (_var.mode) {
      case Mode::RootString:
        return _sink.on_string(_var.val);
      case Mode::ArrayString: {
        auto arr = _sink.begin_array(1U);
        if (auto err = arr.on_string(_var.val)) return err;
        return _sink.end_array(arr);
      }
      case Mode::ObjectValueString: {
        auto obj = _sink.begin_object(1U);
        if (auto err = obj.validate_key(_var.key)) return err;
        auto f = obj.field(_var.key);
        if (auto err = f.on_string(_var.val)) return err;
        return _sink.end_object(obj);
      }
      case Mode::ObjectKeyWithInt: {
        auto obj = _sink.begin_object(1U);
        if (auto err = obj.validate_key(_var.key)) return err;
        auto f = obj.field(_var.key);
        if (auto err = f.on_int64(7)) return err;
        return _sink.end_object(obj);
      }
      case Mode::ObjectKeyWithNull: {
        auto obj = _sink.begin_object(1U);
        if (auto err = obj.validate_key(_var.key)) return err;
        auto f = obj.field(_var.key);
        if (auto err = f.on_null()) return err;
        return _sink.end_object(obj);
      }
      case Mode::ObjectKeyWithEmptyObj: {
        auto obj = _sink.begin_object(1U);
        if (auto err = obj.validate_key(_var.key)) return err;
        auto f = obj.field(_var.key);
        auto inner = f.begin_object(0U);
        if (auto err = f.end_object(inner)) return err;
        return _sink.end_object(obj);
      }
    }
    return std::nullopt;
  }
};

}  // namespace

TEST(json, test_raw_stream_token_clean_str_and_sink_single_pass_utf8) {
  // 1. stream_json_token_to_writer dispatches CleanStr as std::string_view
  //    without constructing a std::string when W::kDirectStringViewWrite holds.
  {
    rfl::json::detail::BoundaryBuf bounds;
    const std::string src =
        R"({"clean":"hello_world_clean_long_string","esc":"a\nb","arr":["x","y\tz"]})";
    const auto root =
        rfl::json::detail::scan(src, bounds, rfl::json::read_default);
    ASSERT_TRUE(root.has_value()) << root.error().what();

    StringViewTrackingWriter w;
    rfl::parsing::detail::stream_json_token_to_writer(
        w, *root, rfl::parsing::Parent<StringViewTrackingWriter>::Root{});
    EXPECT_EQ(w.sv_calls, 4);
    EXPECT_EQ(w.str_calls, 0);
    ASSERT_EQ(w.emitted_strings.size(), 4U);
    EXPECT_EQ(w.emitted_strings[0], "hello_world_clean_long_string");
    EXPECT_EQ(w.emitted_strings[1], "a\nb");
    EXPECT_EQ(w.emitted_strings[2], "x");
    EXPECT_EQ(w.emitted_strings[3], "y\tz");
  }

  // 2. RawJson*Sink single-pass UTF-8 validation through json::Writer accepts
  //    valid ASCII/UTF-8/escapes and returns rfl::Error on invalid UTF-8 across
  //    root, array, object-value, and object-key slots.
  using RawParser = rfl::parsing::Parser<VisitJsonMockReader, rfl::json::Writer,
                                         rfl::json::Raw, rfl::Processors<>>;
  const VisitJsonMockReader reader{};
  using Var = VisitJsonMockReader::InputVarType;
  using Mode = VisitJsonMockReader::Mode;

  const auto ok_utf8 = RawParser::read(
      reader, Var{Mode::ObjectValueString, "k_caf\xC3\xA9",
                  "v_\xF0\x9F\x9A\x80\n\"ok\""});
  ASSERT_TRUE(ok_utf8.has_value()) << ok_utf8.error().what();
  EXPECT_EQ(ok_utf8->str(),
            "{\"k_caf\xC3\xA9\":\"v_\xF0\x9F\x9A\x80\\n\\\"ok\\\"\"}");

  const std::vector<std::string> bad_utf8_samples = {
      std::string("\xFF\xFE", 2U),
      std::string("\xED\xA0\x80", 3U),  // UTF-16 high surrogate
      std::string("\xC0\xAF", 2U),      // overlong '/'
      std::string("valid_prefix_\xF0\x9F\x9A", 16U),
  };

  for (const auto& bad : bad_utf8_samples) {
    EXPECT_FALSE(RawParser::read(reader, Var{Mode::RootString, "", bad})
                     .has_value());
    EXPECT_FALSE(RawParser::read(reader, Var{Mode::ArrayString, "", bad})
                     .has_value());
    EXPECT_FALSE(
        RawParser::read(reader, Var{Mode::ObjectValueString, "k", bad})
            .has_value());
    EXPECT_FALSE(
        RawParser::read(reader, Var{Mode::ObjectKeyWithInt, bad, ""})
            .has_value());
    EXPECT_FALSE(
        RawParser::read(reader, Var{Mode::ObjectKeyWithNull, bad, ""})
            .has_value());
    EXPECT_FALSE(
        RawParser::read(reader, Var{Mode::ObjectKeyWithEmptyObj, bad, ""})
            .has_value());
  }
}
