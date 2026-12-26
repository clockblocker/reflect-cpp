#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/internal/base64.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace test_r4_176_174_177_162 {

// ---------------------------------------------------------------------------
// #176: PatternValidator::is_valid + OneOf / AnyOf / AllOf fast-path checks
// ---------------------------------------------------------------------------

using DigitsOnly = rfl::PatternValidator<R"(^[0-9]+$)", "DigitsOnly">;
using LowerAlpha = rfl::PatternValidator<R"(^[a-z]+$)", "LowerAlpha">;
using ShortDigits =
    rfl::Validator<std::string, DigitsOnly,
                   rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<4>>>>;
using UuidOrEmailOneOf =
    rfl::Validator<std::string, rfl::OneOf<rfl::UUIDv4::ValidationType,
                                           rfl::Email::ValidationType>>;
using UuidOrEmailAnyOf =
    rfl::Validator<std::string, rfl::AnyOf<rfl::UUIDv4::ValidationType,
                                           rfl::Email::ValidationType>>;
using OverlappingOneOf =
    rfl::Validator<std::string,
                   rfl::OneOf<rfl::PatternValidator<R"(^[a-z0-9]+$)", "Alnum">,
                              DigitsOnly>>;

static_assert(rfl::Email::kHasFastIsValid);
static_assert(rfl::UUIDv1::kHasFastIsValid);
static_assert(rfl::UUIDv2::kHasFastIsValid);
static_assert(rfl::UUIDv3::kHasFastIsValid);
static_assert(rfl::UUIDv4::kHasFastIsValid);
static_assert(rfl::AlphaNumeric::kHasFastIsValid);
static_assert(rfl::Base64Encoded::kHasFastIsValid);
static_assert(ShortDigits::kHasFastIsValid);
static_assert(UuidOrEmailOneOf::kHasFastIsValid);
static_assert(UuidOrEmailAnyOf::kHasFastIsValid);
static_assert(OverlappingOneOf::kHasFastIsValid);

static_assert(noexcept(DigitsOnly::is_valid(std::string_view{})));
static_assert(
    noexcept(rfl::Email::is_valid(std::declval<const std::string&>())));
static_assert(
    noexcept(UuidOrEmailOneOf::is_valid(std::declval<const std::string&>())));
static_assert(
    noexcept(UuidOrEmailAnyOf::is_valid(std::declval<const std::string&>())));
static_assert(
    noexcept(ShortDigits::is_valid(std::declval<const std::string&>())));

static_assert(DigitsOnly::is_valid("12345"));
static_assert(!DigitsOnly::is_valid("123a5"));

struct ContactRow {
  UuidOrEmailOneOf primary;
  UuidOrEmailAnyOf secondary;
  rfl::Email email;
  ShortDigits pin;
};

TEST(r4_176_pattern_is_valid, predicate_from_value_and_combinator_parity) {
  EXPECT_TRUE(DigitsOnly::is_valid("0123456789"));
  EXPECT_FALSE(DigitsOnly::is_valid(""));
  EXPECT_FALSE(DigitsOnly::is_valid("123x"));
  EXPECT_FALSE(DigitsOnly::is_valid(std::string_view("123\045", 6)));

  const std::string valid_uuid = "550e8400-e29b-41d4-a716-446655440000";
  const std::string valid_email = "alice.smith+tag@example.com";
  const std::string invalid_str = "not-a-uuid-or-email";

  EXPECT_TRUE(rfl::UUIDv4::is_valid(valid_uuid));
  EXPECT_FALSE(rfl::UUIDv4::is_valid(valid_email));
  EXPECT_TRUE(rfl::Email::is_valid(valid_email));
  EXPECT_FALSE(rfl::Email::is_valid(valid_uuid));

  // from_value (lvalue + rvalue) parity for valid and invalid inputs.
  {
    const auto ok_copy = rfl::Email::from_value(valid_email);
    ASSERT_TRUE(ok_copy) << ok_copy.error().what();
    EXPECT_EQ(ok_copy->value(), valid_email);

    std::string moved = valid_email;
    const auto ok_move = rfl::Email::from_value(std::move(moved));
    ASSERT_TRUE(ok_move) << ok_move.error().what();
    EXPECT_EQ(ok_move->value(), valid_email);

    const auto bad = rfl::Email::from_value(invalid_str);
    ASSERT_FALSE(bad);
    const auto direct = rfl::Email::ValidationType::validate(invalid_str);
    ASSERT_FALSE(direct);
    EXPECT_EQ(bad.error().what(), direct.error().what());
  }

  // OneOf & AnyOf valid paths.
  EXPECT_TRUE(UuidOrEmailOneOf::from_value(valid_uuid).has_value());
  EXPECT_TRUE(UuidOrEmailOneOf::from_value(valid_email).has_value());
  EXPECT_TRUE(UuidOrEmailAnyOf::from_value(valid_uuid).has_value());
  EXPECT_TRUE(UuidOrEmailAnyOf::from_value(valid_email).has_value());

  // OneOf rejects 0 matches and 2 matches with exact error text.
  {
    const auto none_oneof = UuidOrEmailOneOf::from_value(invalid_str);
    ASSERT_FALSE(none_oneof);
    EXPECT_NE(none_oneof.error().what().find(
                  "Expected exactly 1 out of 2 validations to pass, but 0"),
              std::string::npos);

    const auto both_oneof = OverlappingOneOf::from_value(std::string("1234"));
    ASSERT_FALSE(both_oneof);
    EXPECT_NE(both_oneof.error().what().find(
                  "Expected exactly 1 out of 2 validations to pass, but 2"),
              std::string::npos);

    const auto only_first = OverlappingOneOf::from_value(std::string("abc1"));
    ASSERT_TRUE(only_first) << only_first.error().what();
  }

  // AnyOf rejects 0 matches with exact error text.
  {
    const auto none_anyof = UuidOrEmailAnyOf::from_value(invalid_str);
    ASSERT_FALSE(none_anyof);
    EXPECT_NE(none_anyof.error().what().find(
                  "Expected at least one of the following validations to pass"),
              std::string::npos);
  }

  // JSON read/write through FieldStorage::read_fast_basic_validator.
  const std::string json_ok =
      R"({"primary":"550e8400-e29b-41d4-a716-446655440000",)"
      R"("secondary":"alice.smith+tag@example.com",)"
      R"("email":"bob@example.org","pin":"4242"})";
  const auto parsed = rfl::json::read<ContactRow>(json_ok);
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->primary.value(), valid_uuid);
  EXPECT_EQ(parsed->secondary.value(), valid_email);
  EXPECT_EQ(parsed->email.value(), "bob@example.org");
  EXPECT_EQ(parsed->pin.value(), "4242");

  const std::string json_bad =
      R"({"primary":"bad","secondary":"bad","email":"bad","pin":"99999"})";
  const auto parsed_bad = rfl::json::read<ContactRow>(json_bad);
  EXPECT_FALSE(parsed_bad);
}

// ---------------------------------------------------------------------------
// #174: rfl::Ref<T>::make single-alloc std::make_shared + aggregate / friend
// ---------------------------------------------------------------------------

struct AtomicAggregate {
  std::atomic<std::uint64_t> counter;
  std::atomic<bool> ready;
};

struct PlainAggregate {
  int id;
  std::string label;
};

class FriendConstructed {
 public:
  int value() const noexcept { return v_; }

 private:
  friend class rfl::Ref<FriendConstructed>;
  explicit FriendConstructed(int _v) : v_(_v) {}
  int v_;
};

struct BaseNode {
  int base_id = 0;
  virtual ~BaseNode() = default;
};

struct DerivedNode : BaseNode {
  std::string extra;
  DerivedNode(int _id, std::string _e) : extra(std::move(_e)) { base_id = _id; }
};

struct SchemaRefDto {
  std::optional<std::string> opt;
  std::vector<int> list;
  std::map<std::string, double> map;
  rfl::Ref<PlainAggregate> nested;
};

static_assert(std::is_constructible_v<AtomicAggregate, std::uint64_t, bool>);
static_assert(std::is_constructible_v<PlainAggregate, int, std::string>);
static_assert(!std::is_constructible_v<FriendConstructed, int>);

TEST(r4_174_ref_make_shared, make_shared_aggregates_friend_and_schema) {
  auto agg = rfl::make_ref<PlainAggregate>(7, std::string("hello"));
  EXPECT_EQ(agg->id, 7);
  EXPECT_EQ(agg->label, "hello");

  auto atomic_agg = rfl::make_ref<AtomicAggregate>(123456789ULL, true);
  EXPECT_EQ(atomic_agg->counter.load(), 123456789ULL);
  EXPECT_TRUE(atomic_agg->ready.load());

  // Private constructor friending rfl::Ref<T> continues to work via fallback.
  auto secret = rfl::Ref<FriendConstructed>::make(99);
  EXPECT_EQ(secret->value(), 99);

  // Derived -> Base upcast preserves shared ownership.
  auto derived = rfl::make_ref<DerivedNode>(5, std::string("tag"));
  rfl::Ref<BaseNode> base = derived;
  EXPECT_EQ(base->base_id, 5);
  EXPECT_EQ(base.ptr().use_count(), 2);

  // shared_ptr overloads reject nullptr and accept valid pointers.
  const std::shared_ptr<int> null_sp;
  EXPECT_FALSE(rfl::Ref<int>::make(null_sp));
  EXPECT_FALSE(rfl::Ref<int>::make(std::shared_ptr<int>{}));
  const auto valid_sp = std::make_shared<int>(42);
  const auto from_sp = rfl::Ref<int>::make(valid_sp);
  ASSERT_TRUE(from_sp);
  EXPECT_EQ(**from_sp, 42);

  // Exercise schema::make (10 Ref<Type>::make call sites).
  const auto schema_json = rfl::json::to_schema<SchemaRefDto>();
  EXPECT_NE(schema_json.find("\"nested\""), std::string::npos);
}

// ---------------------------------------------------------------------------
// #177: decode_base64 256B constexpr LUT + 4-to-3 loop
// ---------------------------------------------------------------------------

static_assert([]() consteval {
  int valid_count = 0;
  for (const auto v : rfl::internal::kBase64DecodeLut) {
    if (v >= 0) ++valid_count;
  }
  return valid_count == 66;
}());
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('A')] ==
              0);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('Z')] ==
              25);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('a')] ==
              26);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('z')] ==
              51);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('0')] ==
              52);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('9')] ==
              61);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('+')] ==
              62);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('-')] ==
              62);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('/')] ==
              63);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('_')] ==
              63);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('=')] ==
              -1);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>(' ')] ==
              -1);
static_assert(rfl::internal::kBase64DecodeLut[static_cast<unsigned char>('\n')] ==
              -1);
static_assert(rfl::internal::kBase64DecodeLut[0x00U] == -1);
static_assert(rfl::internal::kBase64DecodeLut[0x80U] == -1);
static_assert(rfl::internal::kBase64DecodeLut[0xFFU] == -1);

TEST(r4_177_base64_lut, roundtrip_all_remainders_large_and_url_safe) {
  // All lengths 0..260 covering every byte value and rem in {0, 1, 2}.
  rfl::Bytestring payload;
  for (std::size_t n = 0U; n <= 260U; ++n) {
    if (n > 0U) {
      payload.push_back(static_cast<std::byte>((n * 37U + 11U) & 0xffU));
    }
    const std::string std_b64 = rfl::internal::encode_base64(payload);
    const auto dec_std = rfl::internal::decode_base64(std_b64);
    ASSERT_TRUE(dec_std) << "len=" << n << " err=" << dec_std.error().what();
    EXPECT_EQ(*dec_std, payload);

    // URL-safe without padding.
    std::string url_b64 = std_b64;
    for (char& ch : url_b64) {
      if (ch == '+') ch = '-';
      if (ch == '/') ch = '_';
    }
    while (!url_b64.empty() && url_b64.back() == '=') {
      url_b64.pop_back();
    }
    const auto dec_url = rfl::internal::decode_base64(url_b64);
    ASSERT_TRUE(dec_url) << "url len=" << n << " err=" << dec_url.error().what();
    EXPECT_EQ(*dec_url, payload);
  }

  // 64 KiB random-pattern payload via JSON round-trip.
  rfl::Bytestring big(65536U);
  std::uint32_t rng = 0x12345678U;
  for (auto& b : big) {
    rng = rng * 1664525U + 1013904223U;
    b = static_cast<std::byte>((rng >> 24U) & 0xffU);
  }
  const std::string json_big = rfl::json::write(big);
  const auto dec_big = rfl::json::read<rfl::Bytestring>(json_big);
  ASSERT_TRUE(dec_big) << dec_big.error().what();
  EXPECT_EQ(*dec_big, big);

  // Non-zero trailing unused bits remain leniently accepted (ProtoJSON parity).
  const auto lenient2 = rfl::internal::decode_base64("Zh==");
  ASSERT_TRUE(lenient2);
  ASSERT_EQ(lenient2->size(), 1U);
  EXPECT_EQ((*lenient2)[0], std::byte{'f'});

  const auto lenient3 = rfl::internal::decode_base64("Zm9=");
  ASSERT_TRUE(lenient3);
  ASSERT_EQ(lenient3->size(), 2U);
  EXPECT_EQ((*lenient3)[0], std::byte{'f'});
  EXPECT_EQ((*lenient3)[1], std::byte{'o'});
}

TEST(r4_177_base64_lut, exhaustive_invalid_chars_and_padding) {
  // Invalid lengths & padding.
  const std::string_view bad_len[] = {
      "A",     "AAAAA", "=",     "==",    "===",   "====",  "Zg=",   "Zg===",
      "Zm8==", "Zm9v=", "A=",    "A==",   "A===",  "AAAA=", "AAAA=="};
  for (const auto s : bad_len) {
    const auto r = rfl::internal::decode_base64(s);
    ASSERT_FALSE(r) << "expected failure for: " << s;
    EXPECT_EQ(r.error().what(), "Invalid Base64 length or padding.");
  }

  // Every one of the 190 invalid byte values tested in all 4 group slots,
  // plus rem==2 (slots 0, 1) and rem==3 (slots 0, 1, 2).
  for (unsigned int code = 0U; code < 256U; ++code) {
    if (rfl::internal::kBase64DecodeLut[code] >= 0) {
      continue;
    }
    const char bad_c = static_cast<char>(code);
    for (std::size_t pos = 0U; pos < 4U; ++pos) {
      std::string s = "AAAA";
      s[pos] = bad_c;
      // Note: trailing '=' on position 2 or 3 triggers length/padding check.
      const auto r = rfl::internal::decode_base64(s);
      if (bad_c == '=' && pos == 3U) {
        // "AAA=" is valid padding.
        EXPECT_TRUE(r.has_value());
      } else {
        ASSERT_FALSE(r) << "code=" << code << " pos=" << pos;
        if (bad_c != '=') {
          EXPECT_EQ(r.error().what(), "Invalid character in Base64 string.");
        }
      }
    }
    if (bad_c != '=') {
      for (std::size_t pos = 0U; pos < 2U; ++pos) {
        std::string s = "AA";
        s[pos] = bad_c;
        const auto r = rfl::internal::decode_base64(s);
        ASSERT_FALSE(r) << "rem2 code=" << code << " pos=" << pos;
        EXPECT_EQ(r.error().what(), "Invalid character in Base64 string.");
      }
      for (std::size_t pos = 0U; pos < 3U; ++pos) {
        std::string s = "AAA";
        s[pos] = bad_c;
        const auto r = rfl::internal::decode_base64(s);
        ASSERT_FALSE(r) << "rem3 code=" << code << " pos=" << pos;
        EXPECT_EQ(r.error().what(), "Invalid character in Base64 string.");
      }
    }
  }

  // Embedded '=' inside otherwise valid groups must be rejected.
  EXPECT_FALSE(rfl::internal::decode_base64("=AAA"));
  EXPECT_FALSE(rfl::internal::decode_base64("A=AA"));
  EXPECT_FALSE(rfl::internal::decode_base64("Zg==AAAA"));
}

// ---------------------------------------------------------------------------
// #162 (R4-F13b + R3-M1): Timestamp non-throwing from_string / from_reflection
// ---------------------------------------------------------------------------

using IsoTs = rfl::Timestamp<"%Y-%m-%dT%H:%M:%SZ">;
using DateTs = rfl::Timestamp<"%Y-%m-%d">;

struct ValueFromRefl {
  using ReflectionType = int;
  int x = 0;
  static ValueFromRefl from_reflection(int _x) { return ValueFromRefl{_x}; }
  int reflection() const { return x; }
};

struct ResultFromRefl {
  using ReflectionType = int;
  int x = 0;
  static rfl::Result<ResultFromRefl> from_reflection(int _x) noexcept {
    if (_x < 0) return rfl::error("negative");
    return ResultFromRefl{_x};
  }
  int reflection() const { return x; }
};

static_assert(rfl::internal::HasFromReflectionMethod<IsoTs>);
static_assert(rfl::internal::HasFromReflectionMethod<DateTs>);
static_assert(rfl::internal::HasFromReflectionMethod<ValueFromRefl>);
static_assert(rfl::internal::HasFromReflectionMethod<ResultFromRefl>);
// A-P2-3: Timestamp::from_string / from_reflection allocate std::string on
// error paths and must not be noexcept (prevents std::terminate() on OOM).
static_assert(!noexcept(IsoTs::from_string(std::declval<const char*>())));
static_assert(!noexcept(IsoTs::from_string(std::declval<const std::string&>())));
static_assert(
    !noexcept(IsoTs::from_reflection(std::declval<const std::string&>())));

struct EventRecord {
  IsoTs created_at;
  DateTs day;
  std::variant<IsoTs, DateTs> flexible;
};

TEST(r4_162_timestamp, non_throwing_from_reflection_and_throwing_ctor_parity) {
  const std::string iso_str = "2026-12-25T23:45:00Z";
  const std::string date_str = "2026-12-25";

  // Valid parsing & formatting (including >15B ISO-8601 format string).
  const auto iso_res = IsoTs::from_string(iso_str);
  ASSERT_TRUE(iso_res) << iso_res.error().what();
  EXPECT_EQ(iso_res->str(), iso_str);
  EXPECT_EQ(iso_res->reflection(), iso_str);

  const auto iso_refl = IsoTs::from_reflection(iso_str);
  ASSERT_TRUE(iso_refl) << iso_refl.error().what();
  EXPECT_EQ(iso_refl->str(), iso_str);

  // Public throwing ctors succeed on valid and throw std::runtime_error with
  // exact error message on invalid inputs.
  const IsoTs ctor_ok(iso_str);
  EXPECT_EQ(ctor_ok.str(), iso_str);

  const std::string bad_ts = "2026-12-25x";
  const std::string expected_err =
      "String '2026-12-25x' did not match format '%Y-%m-%dT%H:%M:%SZ'.";
  const auto from_cstr_err = IsoTs::from_string(bad_ts.c_str());
  ASSERT_FALSE(from_cstr_err);
  EXPECT_EQ(from_cstr_err.error().what(), expected_err);

  const auto from_str_err = IsoTs::from_string(bad_ts);
  ASSERT_FALSE(from_str_err);
  EXPECT_EQ(from_str_err.error().what(), expected_err);

  const auto from_refl_err = IsoTs::from_reflection(bad_ts);
  ASSERT_FALSE(from_refl_err);
  EXPECT_EQ(from_refl_err.error().what(), expected_err);

  // Embedded NUL after valid prefix is rejected on std::string overload.
  const std::string nul_ts = std::string("2026-12-25") + std::string(1, '\0') + "x";
  EXPECT_FALSE(DateTs::from_string(nul_ts));
  EXPECT_FALSE(IsoTs::from_string(static_cast<const char*>(nullptr)));

  try {
    const IsoTs should_throw(bad_ts);
    (void)should_throw;
    FAIL() << "Expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    EXPECT_EQ(std::string(e.what()), expected_err);
  }

  // JSON roundtrip & variant fallback (IsoTs fails cleanly without throwing ->
  // falls back to DateTs).
  const std::string ev_json =
      R"({"created_at":"2026-12-25T23:45:00Z","day":"2026-12-25","flexible":"2026-12-25"})";
  const auto ev = rfl::json::read<EventRecord>(ev_json);
  ASSERT_TRUE(ev) << ev.error().what();
  EXPECT_EQ(ev->created_at.str(), iso_str);
  EXPECT_EQ(ev->day.str(), date_str);
  ASSERT_TRUE(std::holds_alternative<DateTs>(ev->flexible));
  EXPECT_EQ(std::get<DateTs>(ev->flexible).str(), date_str);
  EXPECT_EQ(rfl::json::write(*ev), ev_json);

  // Result-returning and value-returning custom from_reflection both work.
  EXPECT_TRUE(rfl::json::read<ValueFromRefl>("7").has_value());
  EXPECT_TRUE(rfl::json::read<ResultFromRefl>("7").has_value());
  EXPECT_FALSE(rfl::json::read<ResultFromRefl>("-1").has_value());
}

}  // namespace test_r4_176_174_177_162
