#include <gtest/gtest.h>

#include <cstddef>
#include <forward_list>
#include <list>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <set>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace test_parsing_dispatch_and_isolation {

class Tracked {
 public:
  inline static int live_count = 0;

  using ReflectionType = std::string;

  Tracked() : value_("default") { ++live_count; }
  Tracked(std::string _value) : value_(std::move(_value)) { ++live_count; }
  Tracked(const Tracked& _other) : value_(_other.value_) { ++live_count; }
  Tracked(Tracked&& _other) noexcept : value_(std::move(_other.value_)) {
    ++live_count;
  }
  Tracked& operator=(const Tracked&) = default;
  Tracked& operator=(Tracked&&) noexcept = default;
  ~Tracked() { --live_count; }

  const std::string& reflection() const { return value_; }
  const std::string& value() const { return value_; }

  bool operator==(const Tracked& _other) const = default;

 private:
  std::string value_;
};

using StdTuple16 = std::tuple<
    int, double, Tracked, int, std::string, Tracked, int, double,
    Tracked, int, std::string, Tracked, int, const std::string,
    std::optional<int>, std::optional<Tracked>>;

using StdTuple32 = std::tuple<
    int, Tracked, int, double, int, Tracked, int, std::string,
    int, Tracked, int, double, int, Tracked, int, std::string,
    int, Tracked, int, double, int, Tracked, int, std::string,
    int, Tracked, int, double, int, Tracked, int, std::string>;

using RflTuple16 = rfl::Tuple<
    int, double, Tracked, int, std::string, Tracked, int, double,
    Tracked, int, std::string, Tracked, int, const std::string,
    std::optional<int>, std::optional<Tracked>>;

using RflTuple32 = rfl::Tuple<
    int, Tracked, int, double, int, Tracked, int, std::string,
    int, Tracked, int, double, int, Tracked, int, std::string,
    int, Tracked, int, double, int, Tracked, int, std::string,
    int, Tracked, int, double, int, Tracked, int, std::string>;

struct WideDefault32 {
  int f00 = 100;
  Tracked f01 = Tracked("d01");
  int f02 = 102;
  std::string f03 = "d03";
  int f04 = 104;
  Tracked f05 = Tracked("d05");
  int f06 = 106;
  const std::string f07 = "d07";
  int f08 = 108;
  Tracked f09 = Tracked("d09");
  int f10 = 110;
  std::string f11 = "d11";
  int f12 = 112;
  Tracked f13 = Tracked("d13");
  int f14 = 114;
  std::string f15 = "d15";
  int f16 = 116;
  Tracked f17 = Tracked("d17");
  int f18 = 118;
  std::string f19 = "d19";
  int f20 = 120;
  Tracked f21 = Tracked("d21");
  int f22 = 122;
  std::string f23 = "d23";
  int f24 = 124;
  Tracked f25 = Tracked("d25");
  int f26 = 126;
  std::string f27 = "d27";
  int f28 = 128;
  Tracked f29 = Tracked("d29");
  int f30 = 130;
  std::string f31 = "d31";
};

struct WideDefaultVal32 {
  int req0 = 0;
  Tracked req1 = Tracked("r1");
  rfl::DefaultVal<int> d02 = 2;
  rfl::DefaultVal<Tracked> d03 = Tracked("dv03");
  rfl::DefaultVal<int> d04 = 4;
  rfl::DefaultVal<int> d05 = 5;
  rfl::DefaultVal<int> d06 = 6;
  rfl::DefaultVal<int> d07 = 7;
  rfl::DefaultVal<int> d08 = 8;
  rfl::DefaultVal<int> d09 = 9;
  rfl::DefaultVal<int> d10 = 10;
  rfl::DefaultVal<int> d11 = 11;
  rfl::DefaultVal<int> d12 = 12;
  rfl::DefaultVal<int> d13 = 13;
  rfl::DefaultVal<int> d14 = 14;
  rfl::DefaultVal<int> d15 = 15;
  rfl::DefaultVal<int> d16 = 16;
  rfl::DefaultVal<int> d17 = 17;
  rfl::DefaultVal<int> d18 = 18;
  rfl::DefaultVal<int> d19 = 19;
  rfl::DefaultVal<int> d20 = 20;
  rfl::DefaultVal<int> d21 = 21;
  rfl::DefaultVal<int> d22 = 22;
  rfl::DefaultVal<int> d23 = 23;
  rfl::DefaultVal<int> d24 = 24;
  rfl::DefaultVal<int> d25 = 25;
  rfl::DefaultVal<int> d26 = 26;
  rfl::DefaultVal<int> d27 = 27;
  rfl::DefaultVal<int> d28 = 28;
  rfl::DefaultVal<int> d29 = 29;
  rfl::DefaultVal<int> d30 = 30;
  rfl::DefaultVal<std::string> d31 = "tail";
};

struct Stripped16 {
  int f00 = 0;
  Tracked f01 = Tracked("s01");
  double f02 = 0.0;
  std::string f03 = "s03";
  int f04 = 4;
  Tracked f05 = Tracked("s05");
  int f06 = 6;
  const std::string f07 = "s07";
  int f08 = 8;
  Tracked f09 = Tracked("s09");
  int f10 = 10;
  std::string f11 = "s11";
  int f12 = 12;
  Tracked f13 = Tracked("s13");
  int f14 = 14;
  std::string f15 = "s15";
};

struct StrippedDefaultVal16 {
  int f00 = 0;
  Tracked f01 = Tracked("dv01");
  int f02 = 2;
  int f03 = 3;
  rfl::DefaultVal<int> f04 = 40;
  rfl::DefaultVal<Tracked> f05 = Tracked("dv05");
  rfl::DefaultVal<int> f06 = 60;
  rfl::DefaultVal<int> f07 = 70;
  rfl::DefaultVal<int> f08 = 80;
  rfl::DefaultVal<int> f09 = 90;
  rfl::DefaultVal<int> f10 = 100;
  rfl::DefaultVal<int> f11 = 110;
  rfl::DefaultVal<int> f12 = 120;
  rfl::DefaultVal<int> f13 = 130;
  rfl::DefaultVal<int> f14 = 140;
  rfl::DefaultVal<std::string> f15 = "dv15";
};

struct EmptyStruct {};

TEST(json, test_wide_std_tuple_16_and_32_roundtrip_and_errors) {
  Tracked::live_count = 0;
  {
    const StdTuple16 orig{
        1, 2.5, Tracked("t2"), 3, "s4", Tracked("t5"), 6, 7.5, Tracked("t8"),
        9, "s10", Tracked("t11"), 12, "c13", 14, Tracked("t15")};
    const auto json_str = rfl::json::write(orig);
    const auto parsed = rfl::json::read<StdTuple16>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(std::get<0>(*parsed), 1);
    EXPECT_DOUBLE_EQ(std::get<1>(*parsed), 2.5);
    EXPECT_EQ(std::get<2>(*parsed).value(), "t2");
    EXPECT_EQ(std::get<8>(*parsed).value(), "t8");
    EXPECT_EQ(std::get<13>(*parsed), "c13");
    EXPECT_EQ(std::get<14>(*parsed), 14);
    ASSERT_TRUE(std::get<15>(*parsed).has_value());
    EXPECT_EQ(std::get<15>(*parsed)->value(), "t15");

    const auto schema = rfl::json::to_schema<StdTuple16>();
    EXPECT_FALSE(schema.empty());
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Trailing optionals omitted cleanly.
  {
    const auto parsed = rfl::json::read<StdTuple16>(
        R"([1,2.5,"t2",3,"s4","t5",6,7.5,"t8",9,"s10","t11",12,"c13"])");
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(std::get<13>(*parsed), "c13");
    EXPECT_FALSE(std::get<14>(*parsed).has_value());
    EXPECT_FALSE(std::get<15>(*parsed).has_value());
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Short array missing required element -> error + destructor rollback.
  {
    const auto short_res = rfl::json::read<StdTuple16>(
        R"([1,2.5,"t2",3,"s4","t5",6,7.5,"t8"])");
    ASSERT_FALSE(short_res.has_value());
    EXPECT_NE(short_res.error().what().find("Field 9 was required"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Extra element beyond tuple size -> error + destructor rollback.
  {
    const auto extra_res = rfl::json::read<StdTuple16>(
        R"([1,2.5,"t2",3,"s4","t5",6,7.5,"t8",9,"s10","t11",12,"c13",14,"t15",999])");
    ASSERT_FALSE(extra_res.has_value());
    EXPECT_NE(extra_res.error().what().find("Expected 16 fields"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Bad element type mid-tuple (index 9 expects int, gets string) -> rollback.
  {
    const auto bad_res = rfl::json::read<StdTuple16>(
        R"([1,2.5,"t2",3,"s4","t5",6,7.5,"t8","not_an_int","s10","t11",12,"c13",14,"t15"])");
    ASSERT_FALSE(bad_res.has_value());
    EXPECT_NE(bad_res.error().what().find("Failed to parse field 9"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // 32-element std::tuple round-trip and mid-tuple rollback.
  {
    const StdTuple32 orig{
        0,  Tracked("1"),  2,  3.5,  4,  Tracked("5"),  6,  "7",
        8,  Tracked("9"),  10, 11.5, 12, Tracked("13"), 14, "15",
        16, Tracked("17"), 18, 19.5, 20, Tracked("21"), 22, "23",
        24, Tracked("25"), 26, 27.5, 28, Tracked("29"), 30, "31"};
    const auto json_str = rfl::json::write(orig);
    const auto parsed = rfl::json::read<StdTuple32>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(std::get<0>(*parsed), 0);
    EXPECT_EQ(std::get<17>(*parsed).value(), "17");
    EXPECT_EQ(std::get<30>(*parsed), 30);
    EXPECT_EQ(std::get<31>(*parsed), "31");

    const auto bad32 = rfl::json::read<StdTuple32>(
        R"([0,"1",2,3.5,4,"5",6,"7",8,"9",10,11.5,12,"13",14,"15",16,"17","bad_int"])");
    ASSERT_FALSE(bad32.has_value());
    EXPECT_NE(bad32.error().what().find("Failed to parse field 18"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Empty std::tuple<> round-trip, extra element rejection, schema.
  {
    const std::tuple<> empty{};
    EXPECT_EQ(rfl::json::write(empty), "[]");
    const auto ok = rfl::json::read<std::tuple<>>("[]");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    const auto too_many = rfl::json::read<std::tuple<>>("[1]");
    ASSERT_FALSE(too_many.has_value());
    EXPECT_NE(too_many.error().what().find("Expected 0 fields"),
              std::string::npos);
    EXPECT_FALSE(rfl::json::to_schema<std::tuple<>>().empty());
  }
}

TEST(json, test_wide_rfl_tuple_16_and_32_roundtrip_and_errors) {
  Tracked::live_count = 0;
  {
    const RflTuple16 orig{
        1, 2.5, Tracked("r2"), 3, "s4", Tracked("r5"), 6, 7.5, Tracked("r8"),
        9, "s10", Tracked("r11"), 12, "c13", 14, Tracked("r15")};
    const auto json_str = rfl::json::write(orig);
    const auto parsed = rfl::json::read<RflTuple16>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(rfl::get<0>(*parsed), 1);
    EXPECT_EQ(rfl::get<2>(*parsed).value(), "r2");
    EXPECT_EQ(rfl::get<13>(*parsed), "c13");
    ASSERT_TRUE(rfl::get<15>(*parsed).has_value());
    EXPECT_EQ(rfl::get<15>(*parsed)->value(), "r15");

    const auto bad = rfl::json::read<RflTuple16>(
        R"([1,2.5,"r2",3,"s4","r5",6,7.5,"r8","oops"])");
    ASSERT_FALSE(bad.has_value());
    EXPECT_NE(bad.error().what().find("Failed to parse field 9"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  {
    const RflTuple32 orig{
        0,  Tracked("1"),  2,  3.5,  4,  Tracked("5"),  6,  "7",
        8,  Tracked("9"),  10, 11.5, 12, Tracked("13"), 14, "15",
        16, Tracked("17"), 18, 19.5, 20, Tracked("21"), 22, "23",
        24, Tracked("25"), 26, 27.5, 28, Tracked("29"), 30, "31"};
    const auto json_str = rfl::json::write(orig);
    const auto parsed = rfl::json::read<RflTuple32>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(rfl::get<1>(*parsed).value(), "1");
    EXPECT_EQ(rfl::get<29>(*parsed).value(), "29");
    EXPECT_EQ(rfl::get<31>(*parsed), "31");

    const auto extra = rfl::json::read<RflTuple32>(
        json_str.substr(0, json_str.size() - 1) + ",99]");
    ASSERT_FALSE(extra.has_value());
    EXPECT_NE(extra.error().what().find("Expected 32 fields"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Empty rfl::Tuple<>
  {
    const rfl::Tuple<> empty{};
    EXPECT_EQ(rfl::json::write(empty), "[]");
    const auto ok = rfl::json::read<rfl::Tuple<>>("[]");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    const auto too_many = rfl::json::read<rfl::Tuple<>>("[1]");
    ASSERT_FALSE(too_many.has_value());
    EXPECT_FALSE(rfl::json::to_schema<rfl::Tuple<>>().empty());
  }
}

TEST(json, test_view_reader_with_default_stack_found_wide_and_rollback) {
  using DefaultReaderType = rfl::parsing::ViewReaderWithDefault<
      rfl::json::Reader, rfl::json::Writer,
      decltype(rfl::to_view(std::declval<WideDefault32&>())),
      rfl::Processors<>>;
  static_assert(!std::is_copy_constructible_v<DefaultReaderType>);
  static_assert(!std::is_copy_assignable_v<DefaultReaderType>);

  Tracked::live_count = 0;

  // Wide 32-field struct with DefaultIfMissing (partial out-of-order fields).
  {
    const auto parsed = rfl::json::read<WideDefault32, rfl::DefaultIfMissing>(
        R"({"f31":"override31","f07":"const_override","f01":"t01","f20":999})");
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(parsed->f00, 100);
    EXPECT_EQ(parsed->f01.value(), "t01");
    EXPECT_EQ(parsed->f05.value(), "d05");
    EXPECT_EQ(parsed->f07, "const_override");
    EXPECT_EQ(parsed->f20, 999);
    EXPECT_EQ(parsed->f29.value(), "d29");
    EXPECT_EQ(parsed->f31, "override31");
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Duplicate key rejected under DefaultIfMissing + NoExtraFields (verifies
  // stack-allocated found_ tracks seen fields properly).
  {
    const auto dup =
        rfl::json::read<WideDefault32, rfl::DefaultIfMissing,
                        rfl::NoExtraFields>(R"({"f20":1,"f20":2})");
    ASSERT_FALSE(dup.has_value());
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Mid-struct parse failure with DefaultIfMissing -> all Tracked destroyed.
  {
    const auto bad = rfl::json::read<WideDefault32, rfl::DefaultIfMissing>(
        R"({"f01":"set1","f05":"set5","f10":"not_an_int","f29":"set29"})");
    ASSERT_FALSE(bad.has_value());
    EXPECT_NE(bad.error().what().find("f10"), std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Wide 32-field struct with rfl::DefaultVal (partial, missing required, bad).
  {
    const auto ok = rfl::json::read<WideDefaultVal32>(
        R"({"req0":42,"req1":"hello","d03":"custom","d31":"end"})");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    EXPECT_EQ(ok->req0, 42);
    EXPECT_EQ(ok->req1.value(), "hello");
    EXPECT_EQ(ok->d02.get(), 2);
    EXPECT_EQ(ok->d03.get().value(), "custom");
    EXPECT_EQ(ok->d30.get(), 30);
    EXPECT_EQ(ok->d31.get(), "end");

    const auto missing_req =
        rfl::json::read<WideDefaultVal32>(R"({"req0":42,"d03":"custom"})");
    ASSERT_FALSE(missing_req.has_value());
    EXPECT_NE(missing_req.error().what().find("req1"), std::string::npos);

    const auto bad_val = rfl::json::read<WideDefaultVal32>(
        R"({"req0":42,"req1":"hello","d15":"bad"})");
    ASSERT_FALSE(bad_val.has_value());
    EXPECT_NE(bad_val.error().what().find("d15"), std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // Empty struct with DefaultIfMissing + NoExtraFields.
  {
    const auto ok =
        rfl::json::read<EmptyStruct, rfl::DefaultIfMissing, rfl::NoExtraFields>(
            "{}");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    const auto extra =
        rfl::json::read<EmptyStruct, rfl::DefaultIfMissing, rfl::NoExtraFields>(
            R"({"x":1})");
    ASSERT_FALSE(extra.has_value());
  }
}

TEST(json, test_stripped_field_names_wide_defaults_and_rollback) {
  Tracked::live_count = 0;

  // 16-field NoFieldNames round-trip.
  {
    const Stripped16 orig{
        10, Tracked("a1"), 2.5, "a3", 14, Tracked("a5"), 16, "a7",
        18, Tracked("a9"), 20, "a11", 22, Tracked("a13"), 24, "a15"};
    const auto json_str = rfl::json::write<rfl::NoFieldNames>(orig);
    const auto parsed = rfl::json::read<Stripped16, rfl::NoFieldNames>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(parsed->f00, 10);
    EXPECT_EQ(parsed->f01.value(), "a1");
    EXPECT_DOUBLE_EQ(parsed->f02, 2.5);
    EXPECT_EQ(parsed->f07, "a7");
    EXPECT_EQ(parsed->f13.value(), "a13");
    EXPECT_EQ(parsed->f15, "a15");
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // 16-field NoFieldNames mid-array error -> verifies destructor rollback.
  {
    const auto bad = rfl::json::read<Stripped16, rfl::NoFieldNames>(
        R"([10,"a1",2.5,"a3",14,"a5",16,"a7",18,"a9","bad_int","a11",22,"a13",24,"a15"])");
    ASSERT_FALSE(bad.has_value());
    EXPECT_NE(bad.error().what().find("f10"), std::string::npos);

    const auto bad_ff =
        rfl::json::read<Stripped16, rfl::NoFieldNames, rfl::FailFast>(
            R"([10,"a1",2.5,"a3",14,"a5",16,"a7",18,"a9","bad_int","a11","bad2","a13",24,"a15"])");
    ASSERT_FALSE(bad_ff.has_value());
    EXPECT_NE(bad_ff.error().what().find("f10"), std::string::npos);
    EXPECT_EQ(bad_ff.error().what().find("f12"), std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // 16-field NoFieldNames too many elements -> error + rollback.
  {
    const auto extra = rfl::json::read<Stripped16, rfl::NoFieldNames>(
        R"([0,"1",2.0,"3",4,"5",6,"7",8,"9",10,"11",12,"13",14,"15",16])");
    ASSERT_FALSE(extra.has_value());
    EXPECT_NE(extra.error().what().find("Expected a maximum of 16 fields"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // 16-field NoFieldNames + DefaultIfMissing (partial, bad, too many).
  {
    const auto partial =
        rfl::json::read<Stripped16, rfl::NoFieldNames, rfl::DefaultIfMissing>(
            R"([99,"p1",3.25,"p3",44])");
    ASSERT_TRUE(partial.has_value()) << partial.error().what();
    EXPECT_EQ(partial->f00, 99);
    EXPECT_EQ(partial->f01.value(), "p1");
    EXPECT_DOUBLE_EQ(partial->f02, 3.25);
    EXPECT_EQ(partial->f04, 44);
    EXPECT_EQ(partial->f05.value(), "s05");
    EXPECT_EQ(partial->f07, "s07");
    EXPECT_EQ(partial->f15, "s15");

    const auto bad =
        rfl::json::read<Stripped16, rfl::NoFieldNames, rfl::DefaultIfMissing>(
            R"([99,"p1",3.25,"p3","not_int"])");
    ASSERT_FALSE(bad.has_value());

    const auto extra =
        rfl::json::read<Stripped16, rfl::NoFieldNames, rfl::DefaultIfMissing>(
            R"([0,"1",2.0,"3",4,"5",6,"7",8,"9",10,"11",12,"13",14,"15",16])");
    ASSERT_FALSE(extra.has_value());
    EXPECT_NE(extra.error().what().find("Expected a maximum of 16 fields"),
              std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // 16-field NoFieldNames with rfl::DefaultVal (partial trailing defaults).
  {
    const auto ok = rfl::json::read<StrippedDefaultVal16, rfl::NoFieldNames>(
        R"([1,"v1",2,3,44,"v5"])");
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    EXPECT_EQ(ok->f00, 1);
    EXPECT_EQ(ok->f01.value(), "v1");
    EXPECT_EQ(ok->f04.get(), 44);
    EXPECT_EQ(ok->f05.get().value(), "v5");
    EXPECT_EQ(ok->f06.get(), 60);
    EXPECT_EQ(ok->f15.get(), "dv15");

    const auto missing =
        rfl::json::read<StrippedDefaultVal16, rfl::NoFieldNames>(R"([1,"v1"])");
    ASSERT_FALSE(missing.has_value());
    EXPECT_NE(missing.error().what().find("f02"), std::string::npos);
  }
  EXPECT_EQ(Tracked::live_count, 0);

  // 32-field NoFieldNames round-trip + DefaultIfMissing partial.
  {
    const WideDefault32 orig{};
    const auto json_str = rfl::json::write<rfl::NoFieldNames>(orig);
    const auto parsed =
        rfl::json::read<WideDefault32, rfl::NoFieldNames>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(parsed->f00, 100);
    EXPECT_EQ(parsed->f07, "d07");
    EXPECT_EQ(parsed->f29.value(), "d29");
    EXPECT_EQ(parsed->f31, "d31");

    const auto partial =
        rfl::json::read<WideDefault32, rfl::NoFieldNames,
                        rfl::DefaultIfMissing>(R"([777,"first"])");
    ASSERT_TRUE(partial.has_value()) << partial.error().what();
    EXPECT_EQ(partial->f00, 777);
    EXPECT_EQ(partial->f01.value(), "first");
    EXPECT_EQ(partial->f31, "d31");
  }
  EXPECT_EQ(Tracked::live_count, 0);
}

TEST(json, test_vector_parser_write_size_containers) {
  // std::list (has O(1) .size())
  {
    const std::list<int> empty_list;
    EXPECT_EQ(rfl::json::write(empty_list), "[]");

    const std::list<int> list_vals{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    const auto json_str = rfl::json::write(list_vals);
    EXPECT_EQ(json_str, "[1,2,3,4,5,6,7,8,9,10]");
    const auto parsed = rfl::json::read<std::list<int>>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, list_vals);
  }

  // std::forward_list (has NO .size() -> falls back to std::distance)
  {
    const std::forward_list<int> empty_flist;
    EXPECT_EQ(rfl::json::write(empty_flist), "[]");

    const std::forward_list<int> flist_vals{10, 20, 30, 40, 50};
    const auto json_str = rfl::json::write(flist_vals);
    EXPECT_EQ(json_str, "[10,20,30,40,50]");
    const auto parsed = rfl::json::read<std::forward_list<int>>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, flist_vals);
  }

  // std::set (has O(1) .size())
  {
    const std::set<int> set_vals{5, 1, 9, 3, 7};
    const auto json_str = rfl::json::write(set_vals);
    EXPECT_EQ(json_str, "[1,3,5,7,9]");
    const auto parsed = rfl::json::read<std::set<int>>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, set_vals);
  }

  // std::unordered_set (has O(1) .size())
  {
    const std::unordered_set<int> uset_vals{2, 4, 6, 8};
    const auto json_str = rfl::json::write(uset_vals);
    const auto parsed = rfl::json::read<std::unordered_set<int>>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, uset_vals);
  }

  // std::unordered_map (numeric key -> MapParser) and std::multimap /
  // std::unordered_multimap (array path in VectorParser with O(1) .size()).
  {
    const std::unordered_map<int, std::string> umap_vals{{1, "a"}, {2, "b"}};
    const auto json_str = rfl::json::write(umap_vals);
    const auto parsed =
        rfl::json::read<std::unordered_map<int, std::string>>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, umap_vals);
  }

  {
    const std::multimap<int, std::string> mmap_vals{
        {1, "a"}, {1, "b"}, {2, "c"}};
    const auto json_str = rfl::json::write(mmap_vals);
    const auto parsed =
        rfl::json::read<std::multimap<int, std::string>>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, mmap_vals);
  }

  {
    const std::unordered_multimap<int, std::string> ummap_vals{
        {1, "a"}, {1, "b"}, {2, "c"}};
    const auto json_str = rfl::json::write(ummap_vals);
    const auto parsed =
        rfl::json::read<std::unordered_multimap<int, std::string>>(json_str);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, ummap_vals);
  }
}

}  // namespace test_parsing_dispatch_and_isolation
