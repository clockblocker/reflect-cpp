#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/env.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace test_descriptor_table_stress {

// ----------------------------------------------------------------------------
// 1. Tracked non-default-constructible move-only type for strict lifetime /
//    partial-destruction verification under ASan + UBSan.
// ----------------------------------------------------------------------------

struct LiveCounter {
  static inline std::atomic<int> live{0};
  static inline std::atomic<int> constructed{0};
  static inline std::atomic<int> destroyed{0};

  static void reset() {
    live.store(0);
    constructed.store(0);
    destroyed.store(0);
  }
};

struct Tracked {
  using ReflectionType = std::string;

  std::string value;
  bool destroyed_ = false;

  Tracked() = delete;
  Tracked(const Tracked&) = delete;
  Tracked& operator=(const Tracked&) = delete;

  explicit Tracked(std::string v) : value(std::move(v)), destroyed_(false) {
    if (value == "__THROW__") {
      throw std::runtime_error("Tracked intentional throw");
    }
    LiveCounter::live.fetch_add(1);
    LiveCounter::constructed.fetch_add(1);
  }

  Tracked(Tracked&& other) noexcept
      : value(std::move(other.value)), destroyed_(false) {
    LiveCounter::live.fetch_add(1);
    LiveCounter::constructed.fetch_add(1);
  }

  Tracked& operator=(Tracked&& other) noexcept {
    if (this != &other) {
      value = std::move(other.value);
    }
    return *this;
  }

  ~Tracked() {
    EXPECT_FALSE(destroyed_) << "Double destruction detected!";
    destroyed_ = true;
    LiveCounter::live.fetch_sub(1);
    LiveCounter::destroyed.fetch_add(1);
  }

  const std::string& reflection() const { return value; }
};

struct TwelveTracked {
  Tracked f0;
  int n0;
  Tracked f1;
  std::string s1;
  Tracked f2;
  int n2;
  Tracked f3;
  std::optional<std::string> opt;
  Tracked f4;
  int n4;
  Tracked f5;
  Tracked f6;
};

TEST(descriptor_table_stress, tracked_full_roundtrip) {
  LiveCounter::reset();
  {
    const std::string json =
        R"({"f0":"a","n0":1,"f1":"b","s1":"x","f2":"c","n2":2,"f3":"d","opt":"y","f4":"e","n4":4,"f5":"f","f6":"g"})";
    const auto res = rfl::json::read<TwelveTracked>(json);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res->f0.value, "a");
    EXPECT_EQ(res->f6.value, "g");
    EXPECT_EQ(res->n4, 4);
    const auto out = rfl::json::write(*res);
    const auto rt = rfl::json::read<TwelveTracked>(out);
    ASSERT_TRUE(rt.has_value()) << rt.error().what();
    EXPECT_EQ(rt->f3.value, "d");
    EXPECT_EQ(rt->opt, std::optional<std::string>("y"));
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);
  EXPECT_GT(LiveCounter::constructed.load(), 0);
  EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());
}

TEST(descriptor_table_stress, tracked_mid_parse_failures_and_out_of_order) {
  // Fails at various positions, out-of-order keys, missing fields, and throwing
  // constructors — both default error collection and rfl::FailFast.
  const std::vector<std::string> bad_inputs = {
      // Fail on first field (type mismatch)
      R"({"f0":123,"n0":1,"f1":"b","s1":"x","f2":"c","n2":2,"f3":"d","f4":"e","n4":4,"f5":"f","f6":"g"})",
      // Fail in middle (n2 wrong type) after f0, f1, f2 constructed
      R"({"f0":"a","n0":1,"f1":"b","s1":"x","f2":"c","n2":"bad","f3":"d","f4":"e","n4":4,"f5":"f","f6":"g"})",
      // Out-of-order keys failing near the end
      R"({"f6":"g","f5":"f","f4":"e","f3":"d","f2":"c","f1":"b","f0":"a","n4":4,"n2":2,"s1":"x","n0":"bad"})",
      // Missing required field at start
      R"({"n0":1,"f1":"b","s1":"x","f2":"c","n2":2,"f3":"d","f4":"e","n4":4,"f5":"f","f6":"g"})",
      // Missing required field at end
      R"({"f0":"a","n0":1,"f1":"b","s1":"x","f2":"c","n2":2,"f3":"d","f4":"e","n4":4,"f5":"f"})",
      // Constructor throws mid-parse
      R"({"f0":"a","n0":1,"f1":"b","s1":"x","f2":"__THROW__","n2":2,"f3":"d","f4":"e","n4":4,"f5":"f","f6":"g"})",
      // Wrong root type
      R"([1, 2, 3])",
  };

  for (const auto& input : bad_inputs) {
    LiveCounter::reset();
    {
      const auto r1 = rfl::json::read<TwelveTracked>(input);
      EXPECT_FALSE(r1.has_value());
    }
    EXPECT_EQ(LiveCounter::live.load(), 0) << "Leaked on input: " << input;
    EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());

    LiveCounter::reset();
    {
      const auto r2 = rfl::json::read<TwelveTracked, rfl::FailFast>(input);
      EXPECT_FALSE(r2.has_value());
    }
    EXPECT_EQ(LiveCounter::live.load(), 0)
        << "Leaked (FailFast) on input: " << input;
    EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());
  }
}

// ----------------------------------------------------------------------------
// 2. Non-standard-layout aggregates: inheritance, empty base, const fields,
//    move-only fields, C-arrays, empty struct.
// ----------------------------------------------------------------------------

struct NonStandardLayoutMember {
  int a = 1;
 private:
  int b_ = 2;
 public:
  using ReflectionType = int;
  NonStandardLayoutMember() = default;
  explicit NonStandardLayoutMember(int v) : a(v), b_(v * 2) {}
  int reflection() const { return a; }
  int doubled() const { return b_; }
};

struct NonStandardLayoutAggregate {
  int base_x = 10;
  std::string base_name = "base";
  NonStandardLayoutMember nsl;
  double derived_val = 2.5;
  std::optional<std::string> derived_note;
};

TEST(descriptor_table_stress, non_standard_layout_aggregate) {
  static_assert(!std::is_standard_layout_v<NonStandardLayoutAggregate>);
  const std::string json =
      R"({"base_x":42,"base_name":"hello","nsl":7,"derived_val":3.5,"derived_note":"ok"})";
  const auto res = rfl::json::read<NonStandardLayoutAggregate>(json);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->base_x, 42);
  EXPECT_EQ(res->base_name, "hello");
  EXPECT_EQ(res->nsl.a, 7);
  EXPECT_DOUBLE_EQ(res->derived_val, 3.5);
  EXPECT_EQ(res->derived_note, std::optional<std::string>("ok"));

  const auto written = rfl::json::write(*res);
  EXPECT_EQ(written, json);

  // Also DefaultIfMissing path
  const auto res_def =
      rfl::json::read<NonStandardLayoutAggregate, rfl::DefaultIfMissing>(
          R"({"derived_val":9.0})");
  ASSERT_TRUE(res_def.has_value()) << res_def.error().what();
  EXPECT_EQ(res_def->base_x, 10);
  EXPECT_EQ(res_def->base_name, "base");
  EXPECT_EQ(res_def->nsl.a, 1);
  EXPECT_DOUBLE_EQ(res_def->derived_val, 9.0);
}

struct MoveOnlyAndConst {
  const int id = 7;
  const std::string tag = "default_tag";
  std::unique_ptr<int> ptr;
  rfl::Box<std::string> boxed = rfl::make_box<std::string>("box_default");
};

TEST(descriptor_table_stress, move_only_and_const_members) {
  const std::string json =
      R"({"id":99,"tag":"custom","ptr":123,"boxed":"hello"})";
  const auto res = rfl::json::read<MoveOnlyAndConst>(json);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->id, 99);
  EXPECT_EQ(res->tag, "custom");
  ASSERT_NE(res->ptr, nullptr);
  EXPECT_EQ(*res->ptr, 123);
  EXPECT_EQ(*res->boxed, "hello");

  const auto out = rfl::json::write(*res);
  EXPECT_EQ(out, json);

  const auto res_def =
      rfl::json::read<MoveOnlyAndConst, rfl::DefaultIfMissing>(
          R"({"id":55,"ptr":null})");
  ASSERT_TRUE(res_def.has_value()) << res_def.error().what();
  EXPECT_EQ(res_def->id, 55);
  EXPECT_EQ(res_def->tag, "default_tag");
  EXPECT_EQ(res_def->ptr, nullptr);
  EXPECT_EQ(*res_def->boxed, "box_default");
}

struct EmptyStruct {};

TEST(descriptor_table_stress, empty_struct) {
  const auto res = rfl::json::read<EmptyStruct>("{}");
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(rfl::json::write(*res), "{}");
  const auto schema = rfl::json::to_schema<EmptyStruct>();
  EXPECT_NE(schema.find("EmptyStruct"), std::string::npos);
}

// ----------------------------------------------------------------------------
// 3. Flatten + ExtraFields + Tracked partial-destruction on failure.
// ----------------------------------------------------------------------------

struct InnerFlat {
  Tracked inner_a;
  int inner_b;
};

struct OuterFlat {
  Tracked outer_first;
  rfl::Flatten<InnerFlat> flat;
  Tracked outer_last;
};

TEST(descriptor_table_stress, flatten_tracked_partial_destruction) {
  LiveCounter::reset();
  {
    const std::string ok_json =
        R"({"outer_first":"x","inner_a":"y","inner_b":7,"outer_last":"z"})";
    const auto ok = rfl::json::read<OuterFlat>(ok_json);
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    EXPECT_EQ(ok->outer_first.value, "x");
    EXPECT_EQ(ok->flat.value_.inner_a.value, "y");
    EXPECT_EQ(ok->flat.value_.inner_b, 7);
    EXPECT_EQ(ok->outer_last.value, "z");
    EXPECT_EQ(rfl::json::write(*ok), ok_json);
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);

  LiveCounter::reset();
  {
    const std::string bad_json =
        R"({"outer_first":"x","inner_a":"y","inner_b":"not_an_int","outer_last":"z"})";
    const auto bad = rfl::json::read<OuterFlat>(bad_json);
    EXPECT_FALSE(bad.has_value());
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);
  EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());
}

struct WithExtraAndTracked {
  Tracked required_a;
  int count;
  rfl::ExtraFields<rfl::Generic> extras;
};

TEST(descriptor_table_stress, extra_fields_and_tracked_cleanup) {
  LiveCounter::reset();
  {
    const std::string ok_json =
        R"({"required_a":"hi","count":3,"dyn1":"v1","dyn2":42})";
    const auto ok = rfl::json::read<WithExtraAndTracked>(ok_json);
    ASSERT_TRUE(ok.has_value()) << ok.error().what();
    EXPECT_EQ(ok->required_a.value, "hi");
    EXPECT_EQ(ok->extras.size(), 2u);
    const auto out = rfl::json::write(*ok);
    EXPECT_NE(out.find("\"dyn1\":\"v1\""), std::string::npos);
    EXPECT_NE(out.find("\"dyn2\":42"), std::string::npos);
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);

  // Failure after extras and required_a have been constructed
  LiveCounter::reset();
  {
    const std::string bad_json =
        R"({"required_a":"hi","dyn1":"v1","count":"oops"})";
    const auto bad = rfl::json::read<WithExtraAndTracked>(bad_json);
    EXPECT_FALSE(bad.has_value());
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);
  EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());
}

// ----------------------------------------------------------------------------
// 4. Case-transform processors + Rename + Skip + DefaultVal + NoExtraFields
//    + NoFieldNames + Duplicate JSON keys + Wide struct (> 8 fields).
// ----------------------------------------------------------------------------

struct WideCaseStruct {
  int first_field = 1;
  std::string second_field = "two";
  rfl::Rename<"EXACT_WIRE_NAME", int> renamed_field = 3;
  rfl::DefaultVal<int> default_fourth = 4;
  rfl::Skip<int> skipped_fifth = 5;
  bool sixth_flag = true;
  double seventh_ratio = 1.5;
  std::optional<std::string> eighth_opt;
  int ninth_value = 9;
  std::string tenth_name = "ten";
};

TEST(descriptor_table_stress, case_transforms_respect_rename_and_skip) {
  const std::string camel_json =
      R"({"firstField":11,"secondField":"two2","EXACT_WIRE_NAME":33,"defaultFourth":44,"sixthFlag":false,"seventhRatio":2.5,"eighthOpt":"e","ninthValue":99,"tenthName":"ten10"})";
  const auto res =
      rfl::json::read<WideCaseStruct, rfl::SnakeCaseToCamelCase,
                      rfl::NoExtraFields>(camel_json);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->first_field, 11);
  EXPECT_EQ(res->renamed_field.value(), 33);
  EXPECT_EQ(res->default_fourth.value(), 44);
  EXPECT_EQ(res->skipped_fifth.value(), 5);
  EXPECT_EQ(res->tenth_name, "ten10");

  const auto written =
      rfl::json::write<rfl::SnakeCaseToCamelCase>(*res);
  EXPECT_EQ(written, camel_json);

  // Unknown key rejected under NoExtraFields + SnakeCaseToCamelCase
  const auto bad =
      rfl::json::read<WideCaseStruct, rfl::SnakeCaseToCamelCase,
                      rfl::NoExtraFields>(
          R"({"firstField":1,"secondField":"s","EXACT_WIRE_NAME":3,"sixthFlag":true,"seventhRatio":1.0,"ninthValue":9,"tenthName":"t","bogus":1})");
  EXPECT_FALSE(bad.has_value());

  // Schema respects transformed names + EXACT_WIRE_NAME + DefaultVal default
  const auto schema =
      rfl::json::to_schema<WideCaseStruct, rfl::SnakeCaseToCamelCase,
                           rfl::NoExtraFields>();
  EXPECT_NE(schema.find("\"firstField\""), std::string::npos);
  EXPECT_NE(schema.find("\"EXACT_WIRE_NAME\""), std::string::npos);
  EXPECT_EQ(schema.find("\"skippedFifth\""), std::string::npos);
  EXPECT_NE(schema.find("\"additionalProperties\":false"), std::string::npos);

  // Kebab-case + DefaultIfMissing
  const auto kebab =
      rfl::json::read<WideCaseStruct, rfl::SnakeCaseToKebabCase,
                      rfl::DefaultIfMissing>(
          R"({"first-field":77,"EXACT_WIRE_NAME":88,"tenth-name":"k"})");
  ASSERT_TRUE(kebab.has_value()) << kebab.error().what();
  EXPECT_EQ(kebab->first_field, 77);
  EXPECT_EQ(kebab->renamed_field.value(), 88);
  EXPECT_EQ(kebab->default_fourth.value(), 4);
  EXPECT_EQ(kebab->tenth_name, "k");

  // PascalCase
  const auto pascal_out =
      rfl::json::write<rfl::SnakeCaseToPascalCase>(*kebab);
  EXPECT_NE(pascal_out.find("\"FirstField\":77"), std::string::npos);
  EXPECT_NE(pascal_out.find("\"EXACT_WIRE_NAME\":88"), std::string::npos);

  // ToAllCaps
  const auto caps_out = rfl::json::write<rfl::ToAllCaps>(*kebab);
  EXPECT_NE(caps_out.find("\"FIRST_FIELD\":77"), std::string::npos);
  EXPECT_NE(caps_out.find("\"EXACT_WIRE_NAME\":88"), std::string::npos);
}

struct CamelStruct {
  int myFieldOne = 1;
  std::string anotherFieldTwo = "x";
};

TEST(descriptor_table_stress, camel_to_snake_and_no_field_names) {
  const auto res = rfl::json::read<CamelStruct, rfl::CamelCaseToSnakeCase>(
      R"({"my_field_one":5,"another_field_two":"ok"})");
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->myFieldOne, 5);
  EXPECT_EQ(rfl::json::write<rfl::CamelCaseToSnakeCase>(*res),
            R"({"my_field_one":5,"another_field_two":"ok"})");

  // NoFieldNames (array representation)
  const auto arr_res =
      rfl::json::read<CamelStruct, rfl::NoFieldNames>(R"([42,"pos"])");
  ASSERT_TRUE(arr_res.has_value()) << arr_res.error().what();
  EXPECT_EQ(arr_res->myFieldOne, 42);
  EXPECT_EQ(arr_res->anotherFieldTwo, "pos");
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(*arr_res), R"([42,"pos"])");

  // Too many array elements rejected
  const auto arr_bad =
      rfl::json::read<CamelStruct, rfl::NoFieldNames>(R"([1,"a","extra"])");
  EXPECT_FALSE(arr_bad.has_value());

  // NoFieldNames + DefaultIfMissing
  const auto arr_def =
      rfl::json::read<CamelStruct, rfl::NoFieldNames, rfl::DefaultIfMissing>(
          R"([99])");
  ASSERT_TRUE(arr_def.has_value()) << arr_def.error().what();
  EXPECT_EQ(arr_def->myFieldOne, 99);
  EXPECT_EQ(arr_def->anotherFieldTwo, "x");
}

struct DuplicateKeyStruct {
  int a;
  int b;
  int c;
  int d;
  int e;
  int f;
  int g;
  int h;
  int i;
};

TEST(descriptor_table_stress, duplicate_json_key_first_wins_and_no_extra) {
  const std::string dup_json =
      R"({"a":1,"a":999,"b":2,"c":3,"d":4,"e":5,"f":6,"g":7,"h":8,"i":9})";
  const auto res = rfl::json::read<DuplicateKeyStruct>(dup_json);
  ASSERT_TRUE(res.has_value()) << res.error().what();
  EXPECT_EQ(res->a, 1);

  // Under NoExtraFields, duplicate key is treated as unused (matches ViewReader)
  const auto res_strict =
      rfl::json::read<DuplicateKeyStruct, rfl::NoExtraFields>(dup_json);
  EXPECT_FALSE(res_strict.has_value());
}

struct TaggedItem {
  int x = 1;
  std::string label = "lbl";
};

TEST(descriptor_table_stress, add_struct_name_and_validators) {
  const auto out = rfl::json::write<rfl::AddStructName<"kind">>(TaggedItem{});
  EXPECT_EQ(out, R"({"kind":"TaggedItem","x":1,"label":"lbl"})");
  const auto rt = rfl::json::read<TaggedItem, rfl::AddStructName<"kind">>(out);
  ASSERT_TRUE(rt.has_value()) << rt.error().what();
  EXPECT_EQ(rt->x, 1);
  EXPECT_EQ(rt->label, "lbl");

  struct ValidatedStruct {
    rfl::Validator<int, rfl::Minimum<1>> positive = 1;
    rfl::DefaultVal<rfl::Description<"A described field", std::string>> desc =
        "hi";
  };
  const auto v_ok = rfl::json::read<ValidatedStruct>(R"({"positive":5})");
  ASSERT_TRUE(v_ok.has_value()) << v_ok.error().what();
  EXPECT_EQ(v_ok->positive.value(), 5);
  EXPECT_EQ(v_ok->desc.value().value(), "hi");

  const auto v_bad = rfl::json::read<ValidatedStruct>(R"({"positive":0})");
  EXPECT_FALSE(v_bad.has_value());
}

// ----------------------------------------------------------------------------
// 5. Review Round 1 regression tests:
//    - ExtraFields key matching C++ member name (first key, uninit + default)
//    - Throwing move constructor during Result<T>(std::move(*ptr))
//    - Throwing move-assign inside read_with_default (must return Error, not terminate)
//    - Flatten<const Sub> mutability + multi-op xml_content preservation
// ----------------------------------------------------------------------------

struct ExtraStringStruct {
  std::string name = "default";
  rfl::ExtraFields<std::string> extras;
};

TEST(descriptor_table_stress, extra_fields_key_matching_member_name) {
  // Key literally named "extras" arrives FIRST, before any other extra key.
  const std::string input = R"({"extras":"first_val","name":"Alice","k2":"v2"})";
  const auto r1 = rfl::json::read<ExtraStringStruct>(input);
  ASSERT_TRUE(r1.has_value()) << r1.error().what();
  EXPECT_EQ(r1->name, "Alice");
  ASSERT_EQ(r1->extras.size(), 2u);
  EXPECT_EQ(r1->extras.get("extras").value(), "first_val");
  EXPECT_EQ(r1->extras.get("k2").value(), "v2");

  const auto r2 =
      rfl::json::read<ExtraStringStruct, rfl::DefaultIfMissing>(input);
  ASSERT_TRUE(r2.has_value()) << r2.error().what();
  EXPECT_EQ(r2->extras.get("extras").value(), "first_val");
  EXPECT_EQ(r2->extras.get("k2").value(), "v2");
}

// Minimal non-noexcept custom named Reader that opts in via
// `UnsizedObjectReader` and throws mid-parse on a sentinel key to exercise
// TableStructParser's UninitFieldsGuard and read_with_default exception
// catching.
struct CustomThrowingReader {
  using UnsizedObjectReader = void;
  struct InputVarType {
    std::string str{};
    bool is_obj = false;
    std::vector<std::pair<std::string, std::string>> entries{};
  };
  using InputObjectType = InputVarType;
  using InputArrayType = InputVarType;

  template <class T>
  static constexpr bool has_custom_constructor = false;

  rfl::Result<InputVarType> get_field_from_array(const std::size_t,
                                                 const InputArrayType&) const {
    return rfl::error("unused");
  }

  rfl::Result<InputVarType> get_field_from_object(const std::string&,
                                                  const InputObjectType&) const {
    return rfl::error("unused");
  }

  bool is_empty(const InputVarType& _var) const {
    return !_var.is_obj && _var.str.empty();
  }

  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const {
    if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::string>) {
      return _var.str;
    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, int>) {
      return std::stoi(_var.str);
    } else {
      return rfl::error("unsupported");
    }
  }

  rfl::Result<InputArrayType> to_array(const InputVarType&) const {
    return rfl::error("not array");
  }

  rfl::Result<InputObjectType> to_object(const InputVarType& _var) const {
    if (!_var.is_obj) return rfl::error("not object");
    return _var;
  }

  template <class ArrayReader>
  std::optional<rfl::Error> read_array(const ArrayReader&,
                                       const InputArrayType&) const {
    return rfl::Error("unused");
  }

  template <class ObjectReader>
  std::optional<rfl::Error> read_object(const ObjectReader& _reader,
                                        const InputObjectType& _obj) const {
    for (const auto& [k, v] : _obj.entries) {
      if (k == "__THROW_READER__") {
        throw std::runtime_error("intentional reader throw");
      }
      _reader.read(std::string_view(k), InputVarType{.str = v});
    }
    return std::nullopt;
  }

  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const {
    return rfl::error("unused");
  }
};

struct ThrowingReaderTarget {
  Tracked before;
  Tracked after;
  int pad0;
  int pad1;
  int pad2;
  int pad3;
  int pad4;
  int pad5;
};

struct ThrowingDefaultTarget {
  std::string label = "init";
  int count = 0;
  int pad0 = 0;
  int pad1 = 0;
  int pad2 = 0;
  int pad3 = 0;
  int pad4 = 0;
  int pad5 = 0;
};

TEST(descriptor_table_stress,
     throwing_reader_guard_and_custom_named_reader_extra_fields) {
  using PUninit = rfl::parsing::Parser<CustomThrowingReader, rfl::json::Writer,
                                       ThrowingReaderTarget, rfl::Processors<>>;
  using PDefault =
      rfl::parsing::Parser<CustomThrowingReader, rfl::json::Writer,
                           ThrowingDefaultTarget,
                           rfl::Processors<rfl::DefaultIfMissing>>;
  using PExtra = rfl::parsing::Parser<CustomThrowingReader, rfl::json::Writer,
                                      ExtraStringStruct, rfl::Processors<>>;

  const CustomThrowingReader reader{};

  static_assert(rfl::parsing::kTableStructParserMinFields > 8 ||
                rfl::parsing::can_use_table_struct_parser_v<
                    CustomThrowingReader, rfl::json::Writer,
                    ThrowingReaderTarget, rfl::Processors<>>);
  static_assert(rfl::parsing::kTableStructParserMinFields > 8 ||
                rfl::parsing::can_use_table_struct_parser_v<
                    CustomThrowingReader, rfl::json::Writer,
                    ThrowingDefaultTarget,
                    rfl::Processors<rfl::DefaultIfMissing>>);

  // 1. UninitFieldsGuard must destroy `before` when read_object throws mid-parse
  if constexpr (rfl::parsing::can_use_table_struct_parser_v<
                    CustomThrowingReader, rfl::json::Writer,
                    ThrowingReaderTarget, rfl::Processors<>>) {
    LiveCounter::reset();
    bool caught = false;
    try {
      const CustomThrowingReader::InputVarType input{
          .is_obj = true,
          .entries = {{"before", "alive_val"}, {"__THROW_READER__", "boom"}}};
      (void)PUninit::read(reader, input);
    } catch (const std::runtime_error& e) {
      caught = (std::string_view(e.what()) == "intentional reader throw");
    }
    EXPECT_TRUE(caught);
    EXPECT_EQ(LiveCounter::live.load(), 0);
    EXPECT_GT(LiveCounter::constructed.load(), 0);
    EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());
  }

  // 2. read_with_default is noexcept and catches exceptions internally,
  //    returning an rfl::Error cleanly without terminating.
  if constexpr (rfl::parsing::can_use_table_struct_parser_v<
                    CustomThrowingReader, rfl::json::Writer,
                    ThrowingDefaultTarget,
                    rfl::Processors<rfl::DefaultIfMissing>>) {
    const CustomThrowingReader::InputVarType input{
        .is_obj = true,
        .entries = {{"label", "ok"}, {"__THROW_READER__", "boom"}}};
    const auto res = PDefault::read(reader, input);
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().what().find("intentional reader throw"),
              std::string::npos);
  }

  // 3. External/custom named Reader without UnsizedObjectReader tag must still
  //    compile and handle rfl::ExtraFields cleanly via NamedTupleParser fallback.
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                CustomThrowingReader, rfl::json::Writer, ExtraStringStruct,
                rfl::Processors<>>);
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, CamelStruct,
                rfl::Processors<rfl::NoFieldNames>>);
  {
    const CustomThrowingReader::InputVarType input{
        .is_obj = true,
        .entries = {{"extras", "first_val"}, {"name", "Bob"}, {"dyn", "v"}}};
    const auto res = PExtra::read(reader, input);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_EQ(res->name, "Bob");
    EXPECT_EQ(res->extras.get("extras").value(), "first_val");
    EXPECT_EQ(res->extras.get("dyn").value(), "v");
  }
}

struct InnerPlain {
  int a = 1;
  std::string b = "init";
};

struct FlattenConstWrapper {
  rfl::Flatten<const InnerPlain> flat;
  int tail = 2;
};

struct XmlMultiOpStruct {
  int firstField = 1;
  std::string xmlContent = "body";
};

TEST(descriptor_table_stress, flatten_const_sub_and_multi_op_xml_content) {
  const auto r = rfl::json::read<FlattenConstWrapper, rfl::DefaultIfMissing>(
      R"({"a":10,"b":"updated","tail":20})");
  ASSERT_TRUE(r.has_value()) << r.error().what();
  EXPECT_EQ(r->flat.value_.a, 10);
  EXPECT_EQ(r->flat.value_.b, "updated");
  EXPECT_EQ(r->tail, 20);

  // CamelCaseToSnakeCase turns xmlContent -> xml_content, then ToAllCaps must
  // leave xml_content untouched (matching NamedTuple processor semantics).
  const auto out =
      rfl::json::write<rfl::CamelCaseToSnakeCase, rfl::ToAllCaps>(
          XmlMultiOpStruct{});
  EXPECT_EQ(out, R"({"FIRST_FIELD":1,"xml_content":"body"})");
  const auto rt =
      rfl::json::read<XmlMultiOpStruct, rfl::CamelCaseToSnakeCase,
                      rfl::ToAllCaps>(out);
  ASSERT_TRUE(rt.has_value()) << rt.error().what();
  EXPECT_EQ(rt->firstField, 1);
  EXPECT_EQ(rt->xmlContent, "body");
}

struct LeadingUnderscoreStruct {
  int _leading_one = 1;
  std::string __double_lead = "two";
  int _a = 3;
  int trailing_ = 4;
};

struct Wide66Fields {
  int f00 = 0, f01 = 1, f02 = 2, f03 = 3, f04 = 4, f05 = 5, f06 = 6, f07 = 7;
  int f08 = 8, f09 = 9, f10 = 10, f11 = 11, f12 = 12, f13 = 13, f14 = 14,
      f15 = 15;
  int f16 = 16, f17 = 17, f18 = 18, f19 = 19, f20 = 20, f21 = 21, f22 = 22,
      f23 = 23;
  int f24 = 24, f25 = 25, f26 = 26, f27 = 27, f28 = 28, f29 = 29, f30 = 30,
      f31 = 31;
  int f32 = 32, f33 = 33, f34 = 34, f35 = 35, f36 = 36, f37 = 37, f38 = 38,
      f39 = 39;
  int f40 = 40, f41 = 41, f42 = 42, f43 = 43, f44 = 44, f45 = 45, f46 = 46,
      f47 = 47;
  int f48 = 48, f49 = 49, f50 = 50, f51 = 51, f52 = 52, f53 = 53, f54 = 54,
      f55 = 55;
  int f56 = 56, f57 = 57, f58 = 58, f59 = 59, f60 = 60, f61 = 61, f62 = 62,
      f63 = 63;
  int f64 = 64;
  std::string f65 = "tail";
};

TEST(descriptor_table_stress, leading_underscore_and_wide66_fallback) {
  // Verify leading-underscore SnakeCaseToCamelCase / SnakeCaseToPascalCase
  // parity between DirectFieldNames (TableStructParser) and transform_case
  // (NamedTupleParser via AddStructName fallback).
  const auto table_camel = rfl::json::write<rfl::SnakeCaseToCamelCase>(
      LeadingUnderscoreStruct{});
  EXPECT_EQ(
      table_camel,
      R"({"_LeadingOne":1,"_DoubleLead":"two","_A":3,"trailing":4})");
  const auto nt_camel =
      rfl::json::write<rfl::SnakeCaseToCamelCase, rfl::AddStructName<"k">>(
          LeadingUnderscoreStruct{});
  EXPECT_EQ(
      nt_camel,
      R"({"k":"LeadingUnderscoreStruct","_LeadingOne":1,"_DoubleLead":"two","_A":3,"trailing":4})");

  // Exercise N > 64 (non-bitmask bool-array fallback) read/write/default.
  Wide66Fields w{};
  w.f00 = 100;
  w.f64 = 164;
  w.f65 = "sixty_five";
  const auto j = rfl::json::write(w);
  const auto rt = rfl::json::read<Wide66Fields>(j);
  ASSERT_TRUE(rt.has_value()) << rt.error().what();
  EXPECT_EQ(rt->f00, 100);
  EXPECT_EQ(rt->f64, 164);
  EXPECT_EQ(rt->f65, "sixty_five");

  const auto def = rfl::json::read<Wide66Fields, rfl::DefaultIfMissing>(
      R"({"f64":999,"f65":"patched"})");
  ASSERT_TRUE(def.has_value()) << def.error().what();
  EXPECT_EQ(def->f00, 0);
  EXPECT_EQ(def->f64, 999);
  EXPECT_EQ(def->f65, "patched");
}

// ----------------------------------------------------------------------------
// 6. Wave 2 Judge-Fix edge-case coverage (P0-1, P1-2, P1-6):
//    - Exact N == 64 bitmask boundary (`Wide64Fields`) including bit 63
//    - Flatten<EmptyStruct> and const Flatten<InnerPlain>
//    - Case-transform edge cases ("___" and "a__b")
//    - AllowRawPtrs raw-pointer-to-wrapper fields
//    - Reference-member aggregate rejection in can_use_table_struct_parser_v
//    - External ViewType-inspecting Reader staying on NamedTupleParser
//    - rfl::env::Reader (TableStructParser) & rfl::NamedTuple / rfl::Field
//      fallback sanity checks
// ----------------------------------------------------------------------------

struct Wide64Fields {
  int f00 = 0, f01 = 1, f02 = 2, f03 = 3, f04 = 4, f05 = 5, f06 = 6, f07 = 7;
  int f08 = 8, f09 = 9, f10 = 10, f11 = 11, f12 = 12, f13 = 13, f14 = 14,
      f15 = 15;
  int f16 = 16, f17 = 17, f18 = 18, f19 = 19, f20 = 20, f21 = 21, f22 = 22,
      f23 = 23;
  int f24 = 24, f25 = 25, f26 = 26, f27 = 27, f28 = 28, f29 = 29, f30 = 30,
      f31 = 31;
  int f32 = 32, f33 = 33, f34 = 34, f35 = 35, f36 = 36, f37 = 37, f38 = 38,
      f39 = 39;
  int f40 = 40, f41 = 41, f42 = 42, f43 = 43, f44 = 44, f45 = 45, f46 = 46,
      f47 = 47;
  int f48 = 48, f49 = 49, f50 = 50, f51 = 51, f52 = 52, f53 = 53, f54 = 54,
      f55 = 55;
  int f56 = 56, f57 = 57, f58 = 58, f59 = 59, f60 = 60, f61 = 61, f62 = 62;
  std::string f63 = "bit63";
};

TEST(descriptor_table_stress, wide64_exact_bitmask_boundary) {
  using TSP = rfl::parsing::TableStructParser<rfl::json::Reader,
                                              rfl::json::Writer, Wide64Fields,
                                              rfl::Processors<>>;
  static_assert(TSP::size_ == 64);
  static_assert(TSP::use_bitmask_);

  Wide64Fields w{};
  w.f00 = 100;
  w.f62 = 162;
  w.f63 = "sixty_three_heap_allocated_string";
  const auto j = rfl::json::write(w);
  const auto rt = rfl::json::read<Wide64Fields>(j);
  ASSERT_TRUE(rt.has_value()) << rt.error().what();
  EXPECT_EQ(rt->f00, 100);
  EXPECT_EQ(rt->f62, 162);
  EXPECT_EQ(rt->f63, "sixty_three_heap_allocated_string");

  // DefaultIfMissing patching only bit 63
  const auto def =
      rfl::json::read<Wide64Fields, rfl::DefaultIfMissing>(R"({"f63":"patched63"})");
  ASSERT_TRUE(def.has_value()) << def.error().what();
  EXPECT_EQ(def->f00, 0);
  EXPECT_EQ(def->f62, 62);
  EXPECT_EQ(def->f63, "patched63");

  // Missing required field at bit 63 must be detected by make_all_bits_mask(64)
  const auto pos63 = j.rfind(",\"f63\"");
  ASSERT_NE(pos63, std::string::npos);
  const std::string missing63 = j.substr(0, pos63) + "}";
  const auto miss_res = rfl::json::read<Wide64Fields>(missing63);
  ASSERT_FALSE(miss_res.has_value());
  EXPECT_NE(miss_res.error().what().find("f63"), std::string::npos);

  // Partial failure AFTER bit 63 (non-trivial std::string) is constructed:
  // UninitFieldsGuard must destroy bit 63 cleanly (verified under ASan/LSan).
  const auto fail_after_63 = rfl::json::read<Wide64Fields>(
      R"({"f63":"must_be_destroyed_heap_string_over_sso_threshold","f00":"not_int"})");
  EXPECT_FALSE(fail_after_63.has_value());
}

struct WithFlattenEmpty {
  int head = 1;
  rfl::Flatten<EmptyStruct> empty;
  std::string tail = "ok";
};

struct OnlyFlattenEmpty {
  rfl::Flatten<EmptyStruct> empty;
};

struct WithConstFlatten {
  const rfl::Flatten<InnerPlain> flat = InnerPlain{3, "c"};
  int tail = 4;
};

TEST(descriptor_table_stress, flatten_empty_and_const_flatten) {
  static_assert(rfl::parsing::kTableStructParserMinFields > 2 ||
                rfl::parsing::can_use_table_struct_parser_v<
                    rfl::json::Reader, rfl::json::Writer, WithFlattenEmpty,
                    rfl::Processors<>>);
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, OnlyFlattenEmpty,
                rfl::Processors<>>);
  static_assert(rfl::parsing::kTableStructParserMinFields > 3 ||
                rfl::parsing::can_use_table_struct_parser_v<
                    rfl::json::Reader, rfl::json::Writer, WithConstFlatten,
                    rfl::Processors<>>);

  const auto fe = rfl::json::read<WithFlattenEmpty>(R"({"head":11,"tail":"t"})");
  ASSERT_TRUE(fe.has_value()) << fe.error().what();
  EXPECT_EQ(fe->head, 11);
  EXPECT_EQ(fe->tail, "t");
  EXPECT_EQ(rfl::json::write(*fe), R"({"head":11,"tail":"t"})");
  const auto fe_def = rfl::json::read<WithFlattenEmpty, rfl::DefaultIfMissing>(
      R"({"head":22})");
  ASSERT_TRUE(fe_def.has_value()) << fe_def.error().what();
  EXPECT_EQ(fe_def->head, 22);
  EXPECT_EQ(fe_def->tail, "ok");

  const auto ofe = rfl::json::read<OnlyFlattenEmpty>("{}");
  ASSERT_TRUE(ofe.has_value()) << ofe.error().what();
  EXPECT_EQ(rfl::json::write(*ofe), "{}");

  const auto cf =
      rfl::json::read<WithConstFlatten>(R"({"a":9,"b":"nine","tail":10})");
  ASSERT_TRUE(cf.has_value()) << cf.error().what();
  EXPECT_EQ(cf->flat.value_.a, 9);
  EXPECT_EQ(cf->flat.value_.b, "nine");
  EXPECT_EQ(cf->tail, 10);
  EXPECT_EQ(rfl::json::write(*cf), R"({"a":9,"b":"nine","tail":10})");

  const auto cf_def =
      rfl::json::read<WithConstFlatten, rfl::DefaultIfMissing>(R"({"b":"patched"})");
  ASSERT_TRUE(cf_def.has_value()) << cf_def.error().what();
  EXPECT_EQ(cf_def->flat.value_.a, 3);
  EXPECT_EQ(cf_def->flat.value_.b, "patched");
  EXPECT_EQ(cf_def->tail, 4);
}

struct CaseEdgeStruct {
  int ___ = 1;
  int a__b = 2;
};

TEST(descriptor_table_stress, case_transform_all_underscores_and_double_underscore) {
  // Parity between DirectFieldNames (TableStructParser) and transform_case
  // (NamedTupleParser via AddStructName fallback).
  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToCamelCase>(CaseEdgeStruct{}),
            R"({"":1,"aB":2})");
  EXPECT_EQ((rfl::json::write<rfl::SnakeCaseToCamelCase,
                              rfl::AddStructName<"k">>(CaseEdgeStruct{})),
            R"({"k":"CaseEdgeStruct","":1,"aB":2})");

  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToPascalCase>(CaseEdgeStruct{}),
            R"({"":1,"AB":2})");
  EXPECT_EQ((rfl::json::write<rfl::SnakeCaseToPascalCase,
                              rfl::AddStructName<"k">>(CaseEdgeStruct{})),
            R"({"k":"CaseEdgeStruct","":1,"AB":2})");

  EXPECT_EQ(rfl::json::write<rfl::SnakeCaseToKebabCase>(CaseEdgeStruct{}),
            R"({"---":1,"a--b":2})");
  EXPECT_EQ(rfl::json::write<rfl::ToAllCaps>(CaseEdgeStruct{}),
            R"({"___":1,"A__B":2})");

  const auto rt = rfl::json::read<CaseEdgeStruct, rfl::SnakeCaseToCamelCase>(
      R"({"":10,"aB":20})");
  ASSERT_TRUE(rt.has_value()) << rt.error().what();
  EXPECT_EQ(rt->___, 10);
  EXPECT_EQ(rt->a__b, 20);
}

struct RawPtrWrappersStruct {
  rfl::Rename<"rx", int>* p_ren = nullptr;
  rfl::DefaultVal<int>* p_def = nullptr;
  rfl::Flatten<InnerPlain>* p_flat = nullptr;
  rfl::ExtraFields<int>* p_extra = nullptr;
  int val = 7;
};

struct ConstRefMemberStruct {
  int x;
  const int& ref_x;
};

struct FlattenConstRefMemberStruct {
  rfl::Flatten<ConstRefMemberStruct> flat;
  int tail;
};

TEST(descriptor_table_stress, raw_ptr_wrappers_and_reference_member_rejection) {
  static_assert(!rfl::internal::has_default_val_v<RawPtrWrappersStruct>);
  static_assert(rfl::parsing::kTableStructParserMinFields > 5 ||
                rfl::parsing::can_use_table_struct_parser_v<
                    rfl::json::Reader, rfl::json::Writer, RawPtrWrappersStruct,
                    rfl::Processors<rfl::AllowRawPtrs>>);
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, ConstRefMemberStruct,
                rfl::Processors<>>);
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer,
                FlattenConstRefMemberStruct, rfl::Processors<>>);

  RawPtrWrappersStruct s{};
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(s),
            R"({"p_ren":null,"p_def":null,"p_flat":null,"p_extra":null,"val":7})");

  rfl::Rename<"rx", int> ren_val = 42;
  rfl::DefaultVal<int> def_val = 99;
  s.p_ren = &ren_val;
  s.p_def = &def_val;
  EXPECT_EQ(rfl::json::write<rfl::AllowRawPtrs>(s),
            R"({"p_ren":42,"p_def":99,"p_flat":null,"p_extra":null,"val":7})");
}

// External custom reader WITHOUT `UnsizedObjectReader` that inspects
// `ObjectReader::ViewType` (modeled after third-party readers / rfl::env::Reader).
struct ExternalViewTypeReader {
  using InputVarType = CustomThrowingReader::InputVarType;
  using InputObjectType = InputVarType;
  using InputArrayType = InputVarType;
  mutable bool saw_view_type = false;

  template <class T>
  static constexpr bool has_custom_constructor = false;

  rfl::Result<InputVarType> get_field_from_array(const std::size_t,
                                                 const InputArrayType&) const {
    return rfl::error("unused");
  }
  rfl::Result<InputVarType> get_field_from_object(const std::string&,
                                                  const InputObjectType&) const {
    return rfl::error("unused");
  }
  bool is_empty(const InputVarType& _var) const {
    return !_var.is_obj && _var.str.empty();
  }
  template <class T>
  rfl::Result<T> to_basic_type(const InputVarType& _var) const {
    if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::string>) {
      return _var.str;
    } else if constexpr (std::is_same_v<std::remove_cvref_t<T>, int>) {
      return std::stoi(_var.str);
    } else {
      return rfl::error("unsupported");
    }
  }
  rfl::Result<InputArrayType> to_array(const InputVarType&) const {
    return rfl::error("not array");
  }
  rfl::Result<InputObjectType> to_object(const InputVarType& _var) const {
    if (!_var.is_obj) return rfl::error("not object");
    return _var;
  }
  template <class ArrayReader>
  std::optional<rfl::Error> read_array(const ArrayReader&,
                                       const InputArrayType&) const {
    return rfl::Error("unused");
  }
  template <class ObjectReader>
  std::optional<rfl::Error> read_object(const ObjectReader& _reader,
                                        const InputObjectType& _obj) const {
    saw_view_type =
        requires { typename std::remove_cvref_t<ObjectReader>::ViewType; };
    for (const auto& [k, v] : _obj.entries) {
      _reader.read(std::string_view(k), InputVarType{.str = v});
    }
    return std::nullopt;
  }
  template <class T>
  rfl::Result<T> use_custom_constructor(const InputVarType&) const {
    return rfl::error("unused");
  }
};

struct EnvConfig {
  std::string RFL_DTS_HOST;
  int RFL_DTS_PORT;
};

struct FieldSyntaxStruct {
  rfl::Field<"alpha", int> a;
  rfl::Field<"beta", std::string> b;
};

TEST(descriptor_table_stress,
     external_view_type_reader_env_and_named_tuple_fallback) {
  // P1-2: External reader without UnsizedObjectReader stays on NamedTupleParser
  // and continues to observe ObjectReader::ViewType.
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                ExternalViewTypeReader, rfl::json::Writer, InnerPlain,
                rfl::Processors<>>);
  {
    ExternalViewTypeReader ext{};
    const ExternalViewTypeReader::InputVarType input{
        .is_obj = true, .entries = {{"a", "12"}, {"b", "ext_ok"}}};
    const auto res =
        rfl::parsing::Parser<ExternalViewTypeReader, rfl::json::Writer,
                             InnerPlain, rfl::Processors<>>::read(ext, input);
    ASSERT_TRUE(res.has_value()) << res.error().what();
    EXPECT_TRUE(ext.saw_view_type);
    EXPECT_EQ(res->a, 12);
    EXPECT_EQ(res->b, "ext_ok");
  }

  // rfl::env uses TableStructParser via env::Reader::UnsizedObjectReader +
  // field_names() without ViewType.
  static_assert(rfl::parsing::kTableStructParserMinFields > 2 ||
                rfl::parsing::can_use_table_struct_parser_v<
                    rfl::env::Reader, rfl::env::Writer, EnvConfig,
                    rfl::Processors<>>);
#ifndef _WIN32
  setenv("RFL_DTS_HOST", "localhost", 1);
  setenv("RFL_DTS_PORT", "8080", 1);
  const auto env_res = rfl::env::read<EnvConfig>();
  unsetenv("RFL_DTS_HOST");
  unsetenv("RFL_DTS_PORT");
  ASSERT_TRUE(env_res.has_value()) << env_res.error().what();
  EXPECT_EQ(env_res->RFL_DTS_HOST, "localhost");
  EXPECT_EQ(env_res->RFL_DTS_PORT, 8080);
#endif

  // rfl::Field and rfl::NamedTuple fall back cleanly to NamedTupleParser.
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, FieldSyntaxStruct,
                rfl::Processors<>>);
  const auto fs =
      rfl::json::read<FieldSyntaxStruct>(R"({"alpha":5,"beta":"ok"})");
  ASSERT_TRUE(fs.has_value()) << fs.error().what();
  EXPECT_EQ(fs->a.value(), 5);
  EXPECT_EQ(fs->b.value(), "ok");
  EXPECT_EQ(rfl::json::write(*fs), R"({"alpha":5,"beta":"ok"})");

  using NT = rfl::NamedTuple<rfl::Field<"k", int>, rfl::Field<"v", std::string>>;
  const auto nt = rfl::json::read<NT>(R"({"k":9,"v":"nine"})");
  ASSERT_TRUE(nt.has_value()) << nt.error().what();
  EXPECT_EQ(rfl::json::write(*nt), R"({"k":9,"v":"nine"})");
}

struct ThreeFieldSmall {
  int a = 1;
  int b = 2;
  int c = 3;
};

struct FourFieldThreshold {
  int a = 1;
  int b = 2;
  int c = 3;
  int d = 4;
};

struct TaggedAppCmd {
  std::string cmd;
  std::string working_dir;
  int timeout_sec = 30;
  bool detached = false;
};

struct TaggedAppDocker {
  std::string image;
  std::string name;
  int port = 8080;
  bool privileged = false;
};

struct FlattenConstPtrWrapper {
  std::string tag;
  rfl::Flatten<const TaggedAppCmd*> payload;
  int extra1 = 1;
  int extra2 = 2;
};

TEST(descriptor_table_stress, k4_threshold_and_tagged_union_flatten_const_ptr) {
  // Locked K = 4 threshold: < 4 fields stay on NamedTupleParser, >= 4 use
  // TableStructParser.
  static_assert(rfl::parsing::kTableStructParserMinFields == 4);
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, ThreeFieldSmall,
                rfl::Processors<>>);
  static_assert(rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, FourFieldThreshold,
                rfl::Processors<>>);

  // Regression test for TaggedUnionWrapperWithFields (rfl::Flatten<const T*>):
  // table_single_field_supported must short-circuit with `if constexpr` before
  // recursing into table_fields_are_supported<const T*>().
  static_assert(!rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, FlattenConstPtrWrapper,
                rfl::Processors<>>);
  static_assert(rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, TaggedAppCmd,
                rfl::Processors<>>);
  static_assert(rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, TaggedAppDocker,
                rfl::Processors<>>);

  using AppVariant =
      rfl::TaggedUnion<"type", TaggedAppCmd, TaggedAppDocker>;
  const AppVariant cmd_var = TaggedAppCmd{"/bin/echo", "/tmp", 15, true};
  const auto cmd_json = rfl::json::write(cmd_var);
  const auto parsed_cmd = rfl::json::read<AppVariant>(cmd_json);
  ASSERT_TRUE(parsed_cmd.has_value()) << parsed_cmd.error().what();
  const auto* cmd_ptr = rfl::get_if<TaggedAppCmd>(&parsed_cmd->variant());
  ASSERT_NE(cmd_ptr, nullptr);
  EXPECT_EQ(cmd_ptr->cmd, "/bin/echo");
  EXPECT_EQ(cmd_ptr->working_dir, "/tmp");
  EXPECT_EQ(cmd_ptr->timeout_sec, 15);
  EXPECT_TRUE(cmd_ptr->detached);

  const AppVariant docker_var = TaggedAppDocker{"alpine:3", "runner", 9090, false};
  const auto docker_json = rfl::json::write(docker_var);
  const auto parsed_docker = rfl::json::read<AppVariant>(docker_json);
  ASSERT_TRUE(parsed_docker.has_value()) << parsed_docker.error().what();
  const auto* docker_ptr =
      rfl::get_if<TaggedAppDocker>(&parsed_docker->variant());
  ASSERT_NE(docker_ptr, nullptr);
  EXPECT_EQ(docker_ptr->image, "alpine:3");
  EXPECT_EQ(docker_ptr->port, 9090);

  const auto schema = rfl::json::to_schema<AppVariant>();
  EXPECT_NE(schema.find("TaggedAppCmd"), std::string::npos);
  EXPECT_NE(schema.find("TaggedAppDocker"), std::string::npos);
}

// ----------------------------------------------------------------------------
// 7. UB-free Description / Deprecated / Rename wrapper peeling parity &
//    lifetime safety (ASan + UBSan + LSan)
// ----------------------------------------------------------------------------

template <class T, class... Ps>
std::string named_tuple_json_schema() {
  using P = rfl::Processors<Ps...>;
  using NT = rfl::internal::processed_t<T, P>;
  using Type = rfl::parsing::schema::Type;
  std::map<std::string, Type> defs;
  const auto name = rfl::parsing::make_type_name<T>();
  defs[name] = Type{Type::Integer{}};
  if constexpr (rfl::internal::has_default_val_v<T>) {
    auto defaults = T{};
    auto view = P::template process<T>(rfl::to_view(defaults));
    defs[name] = rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, NT,
                                      P>::to_schema(&defs, &view);
  } else {
    defs[name] = rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, NT,
                                      P>::to_schema(&defs);
  }
  const rfl::parsing::schema::Definition def{
      .root_ = Type{Type::Reference{name}}, .definitions_ = std::move(defs)};
  return rfl::json::to_schema_internal_schema(
      def, 0, rfl::internal::default_if_missing_v<P>);
}

template <class T, class... Ps>
std::string named_tuple_json_write(const T& _val) {
  using P = rfl::Processors<Ps...>;
  const auto nt = P::template process<T>(rfl::internal::to_ptr_named_tuple(_val));
  return rfl::json::write<Ps...>(nt);
}

struct WrapperPeelMatrix {
  rfl::Description<"Plain int description", int> plain_desc = 1;
  rfl::Deprecated<"Use plain_desc", "Old int field", int> plain_dep = 2;
  rfl::Deprecated<"Empty desc deprecation", "", int> empty_desc_dep = 3;
  rfl::Rename<"wire_renamed", int> plain_ren = 4;

  // Both nesting orders of Description & Deprecated
  rfl::Description<"outer desc wins",
                   rfl::Deprecated<"dep msg 1", "inner dep desc", int>>
      desc_of_dep = 5;
  rfl::Deprecated<"dep msg 2", "outer dep desc wins",
                  rfl::Description<"inner desc", int>>
      dep_of_desc = 6;
  rfl::Deprecated<"dep msg empty outer", "",
                  rfl::Description<"inner desc overridden by empty", int>>
      empty_dep_of_desc = 7;
  rfl::Description<"outer desc over empty dep",
                   rfl::Deprecated<"dep msg empty inner", "", int>>
      desc_of_empty_dep = 8;

  // Both nesting orders of Rename & Description / Deprecated
  rfl::Rename<"wire_ren_desc",
              rfl::Description<"renamed then described", std::optional<int>>>
      ren_of_desc = 9;
  rfl::Description<"described then renamed",
                   rfl::Rename<"ignored_inner_wire", std::optional<int>>>
      desc_of_ren = 10;
  rfl::Rename<"wire_ren_dep",
              rfl::Deprecated<"dep ren msg", "dep ren desc", std::string>>
      ren_of_dep = "hello";
  rfl::Deprecated<"dep ren msg2", "dep ren desc2",
                  rfl::Rename<"ignored_inner_wire2", std::string>>
      dep_of_ren = "world";

  // 3-level nesting
  rfl::Rename<
      "wire_triple",
      rfl::Description<"triple outer desc",
                       rfl::Deprecated<"triple msg", "triple inner desc", int>>>
      triple = 11;

  // Non-peeled inner wrappers (Validator must remain intact!)
  rfl::Description<"validated positive",
                   rfl::Validator<int, rfl::Minimum<0>>>
      desc_validator = 42;
};

struct WrapperPeelGuardedDefaults {
  rfl::Rename<"wire_dv", rfl::DefaultVal<int>> renamed_dv = 77;
  rfl::Description<"desc around default val", rfl::DefaultVal<int>> desc_dv =
      88;
  rfl::DefaultVal<rfl::Description<"default val around desc", std::string>>
      dv_desc = std::string("abc");
  rfl::Description<"desc around skip", rfl::Skip<int>> desc_skip = 5;
  rfl::Skip<int> plain_skip = 6;
};

struct WrapperPeelLifetime {
  rfl::Description<"move-only heap int", std::unique_ptr<int>> uptr;
  rfl::Rename<"wire_uptr",
              rfl::Description<"nested move-only", std::unique_ptr<int>>>
      nested_uptr;
  const rfl::Description<"const wrapped string", std::string> c_str =
      std::string("initial_const_heap_string_exceeding_sso");
  rfl::Description<"inner const string", const std::string> inner_c_str =
      std::string("inner_const_heap_string_exceeding_sso");
  rfl::Deprecated<"old tracked", "tracked lifetime", Tracked> tracked =
      Tracked{"init"};
  int tail = 0;
};

struct WrapperPeelMoveOnlyDefault {
  rfl::Description<"move-only heap int", std::unique_ptr<int>> uptr;
  rfl::Rename<"wire_uptr",
              rfl::Description<"nested move-only", std::unique_ptr<int>>>
      nested_uptr;
  const rfl::Description<"const wrapped string", std::string> c_str =
      std::string("default_const_heap_string_exceeding_sso");
  int tail = 7;
};

struct WrapperPeelRawPtrs {
  rfl::Description<"desc optional ptr", std::optional<int>*> desc_opt_ptr =
      nullptr;
  rfl::Rename<"wire_opt_ptr", std::optional<int>*> ren_opt_ptr = nullptr;
  rfl::Description<"desc raw int ptr", int*> desc_int_ptr = nullptr;
  int tail = 1;
};

struct WrapperPeelRefWrapper {
  rfl::Description<"desc const int ref", std::reference_wrapper<const int>>
      desc_ref;
  rfl::Rename<"wire_const_ref", std::reference_wrapper<const int>> ren_ref;
  int pad_a = 1;
  int pad_b = 2;
};

TEST(descriptor_table_stress, wrapper_peel_traits_and_parity_with_named_tuple) {
  // Compile-time peeling trait invariants
  static_assert(std::is_same_v<
                rfl::parsing::peeled_type_t<rfl::Description<"d", int>>, int>);
  static_assert(
      std::is_same_v<rfl::parsing::peeled_type_t<
                         const rfl::Description<"d", std::string>>,
                     const std::string>);
  // P0-3: const inner type must NOT be peeled; const outer wrapper must NOT
  // be peeled on read_with_default() (matching NamedTupleParser).
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", const std::string>>);
  static_assert(
      std::is_same_v<rfl::parsing::peeled_type_t<
                         rfl::Description<"d", const std::string>>,
                     rfl::Description<"d", const std::string>>);
  static_assert(
      std::is_same_v<rfl::parsing::read_default_field_t<
                         const rfl::Description<"d", std::string>>,
                     const rfl::Description<"d", std::string>>);
  static_assert(
      std::is_same_v<rfl::parsing::read_default_field_t<
                         rfl::Description<"d", std::string>>,
                     std::string>);
  static_assert(
      std::is_same_v<
          rfl::parsing::peeled_type_t<rfl::Rename<
              "w", rfl::Description<"d", rfl::Deprecated<"m", "d2", int>>>>,
          int>);
  static_assert(
      std::is_same_v<
          rfl::parsing::peeled_type_t<rfl::Rename<"w", rfl::DefaultVal<int>>>,
          rfl::DefaultVal<int>>);
  // Attribute trait boundary
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", rfl::Attribute<int>>>);
  static_assert(
      std::is_same_v<
          rfl::parsing::peeled_type_t<rfl::Rename<"a", rfl::Attribute<int>>>,
          rfl::Attribute<int>>);
  // Non-peelable wrappers must stay unpeeled
  static_assert(!rfl::parsing::is_peeled_field_v<rfl::DefaultVal<int>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Validator<int, rfl::Minimum<0>>>);
  static_assert(!rfl::parsing::is_peeled_field_v<rfl::Skip<int>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", rfl::DefaultVal<int>>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", rfl::Skip<int>>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", int>*>);
  // P0-1: raw-pointer inner types must NOT be peeled (write/is_required parity)
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", std::optional<int>*>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Rename<"r", std::optional<int>*>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Deprecated<"m", "d", std::unique_ptr<int>*>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", int*>>);
  // P0-2: reference inner types must NOT be peeled or form pointer-to-ref
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", int&>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Description<"d", const int&>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Rename<"w", const int&>>);
  static_assert(!rfl::parsing::is_peeled_field_v<
                rfl::Deprecated<"m", "d", int&>>);
  static_assert(std::is_same_v<
                rfl::parsing::peeled_type_t<rfl::Description<"d", const int&>>,
                rfl::Description<"d", const int&>>);
  static_assert(std::is_same_v<
                rfl::parsing::peeled_type_t<rfl::Rename<"w", const int&>>,
                rfl::Rename<"w", const int&>>);
  static_assert(
      std::is_same_v<
          decltype(&rfl::parsing::peel_mut_ptr<
                   rfl::Description<"d", const int&>>),
          rfl::Description<"d", const int&>* (*)(
              rfl::Description<"d", const int&>&) noexcept>);
  static_assert(
      std::is_same_v<
          decltype(&rfl::parsing::peel_const_ptr<
                   rfl::Description<"d", const int&>>),
          const rfl::Description<"d", const int&>* (*)(
              const rfl::Description<"d", const int&>&) noexcept>);

  // Strictly verify every peeling test struct exercises TableStructParser at K=4.
  static_assert(rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, WrapperPeelMatrix,
                rfl::Processors<>>);
  static_assert(rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer,
                WrapperPeelGuardedDefaults, rfl::Processors<>>);

  // 1. Byte-for-byte identical to_schema() vs NamedTupleParser
  const auto table_schema = rfl::json::to_schema<WrapperPeelMatrix>();
  const auto nt_schema = named_tuple_json_schema<WrapperPeelMatrix>();
  EXPECT_EQ(table_schema, nt_schema);

  // Explicit spot-checks for empty description and nesting order
  EXPECT_NE(table_schema.find(
                R"("empty_desc_dep":{"type":"integer","description":"","deprecated":true,"deprecationMessage":"Empty desc deprecation"})"),
            std::string::npos)
      << table_schema;
  EXPECT_NE(table_schema.find(
                R"("desc_of_dep":{"type":"integer","description":"outer desc wins","deprecated":true,"deprecationMessage":"dep msg 1"})"),
            std::string::npos)
      << table_schema;
  EXPECT_NE(table_schema.find(
                R"("dep_of_desc":{"type":"integer","description":"outer dep desc wins","deprecated":true,"deprecationMessage":"dep msg 2"})"),
            std::string::npos)
      << table_schema;
  EXPECT_NE(table_schema.find(
                R"("empty_dep_of_desc":{"type":"integer","description":"","deprecated":true,"deprecationMessage":"dep msg empty outer"})"),
            std::string::npos)
      << table_schema;
  EXPECT_NE(table_schema.find(
                R"("desc_of_empty_dep":{"type":"integer","description":"outer desc over empty dep","deprecated":true,"deprecationMessage":"dep msg empty inner"})"),
            std::string::npos)
      << table_schema;
  EXPECT_NE(table_schema.find(R"("wire_ren_desc":)"), std::string::npos)
      << table_schema;
  EXPECT_NE(table_schema.find(R"("desc_of_ren":)"), std::string::npos)
      << table_schema;
  EXPECT_NE(table_schema.find(
                R"("wire_triple":{"type":"integer","description":"triple outer desc","deprecated":true,"deprecationMessage":"triple msg"})"),
            std::string::npos)
      << table_schema;

  // Guarded wrappers (Rename<DefaultVal>, Description<DefaultVal>,
  // DefaultVal<Description>, Description<Skip>, Skip) schema parity
  EXPECT_EQ(rfl::json::to_schema<WrapperPeelGuardedDefaults>(),
            named_tuple_json_schema<WrapperPeelGuardedDefaults>());

  // 2. Byte-for-byte identical write() and read() vs NamedTupleParser
  WrapperPeelMatrix sample{};
  sample.ren_of_desc = std::nullopt;
  const auto table_json = rfl::json::write(sample);
  const auto nt_json = named_tuple_json_write(sample);
  EXPECT_EQ(table_json, nt_json);

  const auto rt = rfl::json::read<WrapperPeelMatrix>(table_json);
  ASSERT_TRUE(rt.has_value()) << rt.error().what();
  EXPECT_EQ(rfl::json::write(*rt), nt_json);
  EXPECT_FALSE(rt->ren_of_desc.value().value().has_value());
  EXPECT_EQ(rt->desc_of_ren.value().value(), 10);
  EXPECT_EQ(rt->triple.value().value().value(), 11);
  EXPECT_EQ(rt->desc_validator.value().value(), 42);

  // Validator inside Description still rejects invalid input
  const auto bad_val = rfl::json::read<WrapperPeelMatrix, rfl::DefaultIfMissing>(
      R"({"desc_validator":-5})");
  EXPECT_FALSE(bad_val.has_value());

  // DefaultIfMissing read parity
  const auto def_rt = rfl::json::read<WrapperPeelMatrix, rfl::DefaultIfMissing>(
      R"({"wire_renamed":40,"wire_triple":111,"wire_ren_dep":"patched"})");
  ASSERT_TRUE(def_rt.has_value()) << def_rt.error().what();
  EXPECT_EQ(def_rt->plain_desc.value(), 1);
  EXPECT_EQ(def_rt->plain_ren.value(), 40);
  EXPECT_EQ(def_rt->triple.value().value().value(), 111);
  EXPECT_EQ(def_rt->ren_of_dep.value().value(), "patched");

  // Guarded DefaultVal read & write parity
  const auto g_def = rfl::json::read<WrapperPeelGuardedDefaults>(
      R"({"desc_dv":123,"desc_skip":9})");
  ASSERT_TRUE(g_def.has_value()) << g_def.error().what();
  EXPECT_EQ(g_def->renamed_dv.value().value(), 77);
  EXPECT_EQ(g_def->desc_dv.value().value(), 123);
  EXPECT_EQ(g_def->dv_desc.value().value(), "abc");
  EXPECT_EQ(rfl::json::write(*g_def), named_tuple_json_write(*g_def));

  // Case-transform processor parity with Rename + Description/Deprecated
  EXPECT_EQ((rfl::json::write<rfl::SnakeCaseToCamelCase>(sample)),
            (named_tuple_json_write<WrapperPeelMatrix,
                                    rfl::SnakeCaseToCamelCase>(sample)));
  EXPECT_EQ((rfl::json::to_schema<WrapperPeelMatrix,
                                  rfl::SnakeCaseToCamelCase>()),
            (named_tuple_json_schema<WrapperPeelMatrix,
                                     rfl::SnakeCaseToCamelCase>()));

  // P0-1: Description<"d", std::optional<int>*> with AllowRawPtrs must omit
  // null/empty optional pointers identically to NamedTupleParser.
  {
    static_assert(rfl::parsing::can_use_table_struct_parser_v<
                  rfl::json::Reader, rfl::json::Writer, WrapperPeelRawPtrs,
                  rfl::Processors<rfl::AllowRawPtrs>>);
    std::optional<int> empty_opt = std::nullopt;
    std::optional<int> full_opt = 42;
    int raw_int = 7;

    WrapperPeelRawPtrs all_null{};
    EXPECT_EQ(
        (rfl::json::write<rfl::AllowRawPtrs>(all_null)),
        (named_tuple_json_write<WrapperPeelRawPtrs, rfl::AllowRawPtrs>(
            all_null)));
    EXPECT_EQ((rfl::json::write<rfl::AllowRawPtrs>(all_null)),
              R"({"desc_int_ptr":null,"tail":1})");

    WrapperPeelRawPtrs pointing_empty{
        .desc_opt_ptr = &empty_opt,
        .ren_opt_ptr = &empty_opt,
        .desc_int_ptr = &raw_int,
        .tail = 1,
    };
    EXPECT_EQ(
        (rfl::json::write<rfl::AllowRawPtrs>(pointing_empty)),
        (named_tuple_json_write<WrapperPeelRawPtrs, rfl::AllowRawPtrs>(
            pointing_empty)));
    EXPECT_EQ((rfl::json::write<rfl::AllowRawPtrs>(pointing_empty)),
              R"({"desc_int_ptr":7,"tail":1})");

    WrapperPeelRawPtrs pointing_full{
        .desc_opt_ptr = &full_opt,
        .ren_opt_ptr = &full_opt,
        .desc_int_ptr = &raw_int,
        .tail = 1,
    };
    EXPECT_EQ(
        (rfl::json::write<rfl::AllowRawPtrs>(pointing_full)),
        (named_tuple_json_write<WrapperPeelRawPtrs, rfl::AllowRawPtrs>(
            pointing_full)));
    EXPECT_EQ((rfl::json::write<rfl::AllowRawPtrs>(pointing_full)),
              R"({"desc_opt_ptr":42,"wire_opt_ptr":42,"desc_int_ptr":7,"tail":1})");

    EXPECT_EQ((rfl::json::to_schema<WrapperPeelRawPtrs, rfl::AllowRawPtrs>()),
              (named_tuple_json_schema<WrapperPeelRawPtrs,
                                       rfl::AllowRawPtrs>()));
  }

  // P0-2: Reference-wrapping fields write() & to_schema() parity
  {
    static_assert(rfl::parsing::can_use_table_struct_parser_v<
                  rfl::json::Reader, rfl::json::Writer, WrapperPeelRefWrapper,
                  rfl::Processors<>>);
    const int a = 19;
    const int b = 23;
    const WrapperPeelRefWrapper rw{.desc_ref = std::cref(a),
                                   .ren_ref = std::cref(b),
                                   .pad_a = 1,
                                   .pad_b = 2};
    EXPECT_EQ(rfl::json::write(rw), named_tuple_json_write(rw));
    EXPECT_EQ(rfl::json::write(rw),
              R"({"desc_ref":19,"wire_const_ref":23,"pad_a":1,"pad_b":2})");
    EXPECT_EQ(rfl::json::to_schema<WrapperPeelRefWrapper>(),
              named_tuple_json_schema<WrapperPeelRefWrapper>());
  }
}

TEST(descriptor_table_stress, wrapper_peel_move_only_const_and_partial_failure) {
  static_assert(rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer, WrapperPeelLifetime,
                rfl::Processors<>>);
  static_assert(rfl::parsing::can_use_table_struct_parser_v<
                rfl::json::Reader, rfl::json::Writer,
                WrapperPeelMoveOnlyDefault, rfl::Processors<>>);

  // 1. Uninitialized read() with present + missing move-only unique_ptr & const
  //    Description<std::string>
  LiveCounter::reset();
  {
    const auto r = rfl::json::read<WrapperPeelLifetime>(
        R"({"uptr":42,"c_str":"parsed_const_heap_string_exceeding_sso","inner_c_str":"parsed_inner_const_heap_string_exceeding_sso","tracked":"alive_trk","tail":9})");
    ASSERT_TRUE(r.has_value()) << r.error().what();
    ASSERT_NE(r->uptr.value(), nullptr);
    EXPECT_EQ(*r->uptr.value(), 42);
    EXPECT_EQ(r->nested_uptr.value().value(), nullptr);
    EXPECT_EQ(r->c_str.value(), "parsed_const_heap_string_exceeding_sso");
    EXPECT_EQ(r->inner_c_str.value(),
              "parsed_inner_const_heap_string_exceeding_sso");
    EXPECT_EQ(r->tracked.value().value, "alive_trk");
    EXPECT_EQ(r->tail, 9);

    const auto written = rfl::json::write(*r);
    EXPECT_EQ(
        written,
        R"({"uptr":42,"c_str":"parsed_const_heap_string_exceeding_sso","inner_c_str":"parsed_inner_const_heap_string_exceeding_sso","tracked":"alive_trk","tail":9})");
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);
  EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());

  // 2. Partial-failure destruction: uptr, nested_uptr, c_str, inner_c_str, and
  //    tracked are ALL constructed in buf BEFORE `tail` fails type check!
  //    UninitFieldsGuard must destroy every constructed wrapper cleanly (ASan+LSan).
  LiveCounter::reset();
  {
    const auto fail = rfl::json::read<WrapperPeelLifetime>(
        R"({"uptr":101,"wire_uptr":202,"c_str":"must_free_const_heap_string_exceeding_sso","inner_c_str":"must_free_inner_const_heap_string_exceeding_sso","tracked":"must_destroy","tail":"not_an_int"})");
    EXPECT_FALSE(fail.has_value());
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);
  EXPECT_GT(LiveCounter::constructed.load(), 0);
  EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());

  // 3. Partial-failure when a required field (`tail`) is missing after
  //    constructing non-trivial wrappers + default-constructing missing optional
  //    move-only wrapper (`nested_uptr`)
  LiveCounter::reset();
  {
    const auto fail = rfl::json::read<WrapperPeelLifetime>(
        R"({"uptr":303,"c_str":"heap_string_for_missing_tail_exceeding_sso","inner_c_str":"heap_string_inner_for_missing_tail_sso","tracked":"must_destroy_2"})");
    EXPECT_FALSE(fail.has_value());
  }
  EXPECT_EQ(LiveCounter::live.load(), 0);
  EXPECT_EQ(LiveCounter::constructed.load(), LiveCounter::destroyed.load());

  // 4. read_with_default() on move-only & const Description<..., std::string>
  //    (unpeeled on read_with_default to match NamedTupleParser)
  {
    const std::string input =
        R"({"uptr":55,"wire_uptr":88,"c_str":"updated_const_heap_string_exceeding_sso"})";
    const auto d =
        rfl::json::read<WrapperPeelMoveOnlyDefault, rfl::DefaultIfMissing>(
            input);
    ASSERT_TRUE(d.has_value()) << d.error().what();
    ASSERT_NE(d->uptr.value(), nullptr);
    EXPECT_EQ(*d->uptr.value(), 55);
    ASSERT_NE(d->nested_uptr.value().value(), nullptr);
    EXPECT_EQ(*d->nested_uptr.value().value(), 88);
    EXPECT_EQ(d->c_str.value(), "updated_const_heap_string_exceeding_sso");
    EXPECT_EQ(d->tail, 7);

    // Verify exact NamedTupleParser parity via AddStructName (falls back to
    // NamedTupleParser, proving const outer wrapper read_with_default parity).
    const std::string nt_input =
        R"({"type":"WrapperPeelMoveOnlyDefault","uptr":55,"wire_uptr":88,"c_str":"updated_const_heap_string_exceeding_sso"})";
    const auto nt_d = rfl::json::read<WrapperPeelMoveOnlyDefault,
                                      rfl::DefaultIfMissing,
                                      rfl::AddStructName<"type">>(nt_input);
    ASSERT_TRUE(nt_d.has_value()) << nt_d.error().what();
    EXPECT_EQ(rfl::json::write(*d), rfl::json::write(*nt_d));
  }
}

}  // namespace test_descriptor_table_stress
