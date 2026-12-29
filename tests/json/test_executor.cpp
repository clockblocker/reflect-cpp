#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <rfl/json.hpp>
#if defined(REFLECTCPP_TEST_YYJSON_DOCUMENT)
#include <rfl/json/document.hpp>
#endif
#include <rfl/wire.hpp>
#include <sstream>
#include <variant>

namespace executor_test {
struct Local {
  const int id = 42;
  int x;
};
}  // namespace executor_test
template <>
inline constexpr bool rfl::wire::skip_input<executor_test::Local, "id"> = true;

namespace executor_test {
using Path = std::vector<rfl::ErrorDetail::PathSegment>;
namespace json = rfl::json;
struct Shift {
  static inline int calls = 0;
  static rfl::Result<int> validate(int n) {
    ++calls;
    if (n < 0) return rfl::error("negative");
    return n + 1;
  }
};
using Id = rfl::Validator<int, Shift>;
struct Handle {
  static inline int acquired = 0, released = 0;
  using ReflectionType = int;
  bool owns = false;
  explicit Handle(int) : owns(true) { ++acquired; }
  Handle(Handle&& other) noexcept : owns(std::exchange(other.owns, false)) {}
  ~Handle() {
    if (owns) ++released;
  }
};
struct Child {
  static inline int initializers = 0;
  rfl::DefaultVal<int> quota = (++initializers, 42);
  std::optional<int> score = 17;
};
struct Row {
  rfl::Rename<"wire-id", Id> id;
  const rfl::Rename<"fixed-id", Id> fixed;
  Handle handle;
  Child child;
  int tail;
};
TEST(executor, effects_are_not_replayed_to_explain_a_late_error) {
  constexpr auto input =
      R"({"wire-id":1,"fixed-id":4,"handle":1,"child":{"score":null},"tail":1.5})";
  auto check = [](auto read) {
    Shift::calls = Child::initializers = Handle::acquired = Handle::released =
        0;
    auto bad = read();
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().details().at(0).path, Path{"tail"});
    EXPECT_EQ(Shift::calls, 2);
    EXPECT_EQ(Child::initializers, 1);
    EXPECT_EQ(Handle::acquired, 1);
    EXPECT_EQ(Handle::released, 1);
  };
  check([&] { return json::read<Row>(input); });
  check([&] { return json::read<Row, rfl::FailFast>(input); });
#if defined(REFLECTCPP_TEST_YYJSON_DOCUMENT)
  auto doc = json::parse_document(input);
  ASSERT_TRUE(doc);
  check([&] { return json::read_document<Row>(*doc); });
#endif
  auto ok = json::read<Row>(
      R"({"wire-id":1,"fixed-id":4,"handle":1,"child":{"score":null},"tail":0})");
  ASSERT_TRUE(ok);
  EXPECT_EQ(ok->id().get(), 2);
  EXPECT_EQ(ok->fixed().get(), 5);
  EXPECT_EQ(ok->child.quota.get(), 42);
  EXPECT_FALSE(ok->child.score);
}
TEST(executor, key_identity_and_error_order) {
  struct Data {
    Id id;
    int tail;
    rfl::ExtraFields<int> extra;
  };
  Shift::calls = 0;
  auto x = json::read<Data>(
      R"({"id":1,"\u0069d":-1,"":3,"a\u0000b":4,"a\u0000b":5,"tail":8})");
  ASSERT_TRUE(x);
  EXPECT_EQ(Shift::calls, 1);
  EXPECT_EQ(x->extra.size(), 2u);
  EXPECT_EQ(x->extra.get("").value(), 3);
  EXPECT_EQ(x->extra.get(std::string("a\0b", 3)).value(), 4);
  x->extra.emplace(std::string("id"), 9);
  EXPECT_THROW(json::write(*x), std::runtime_error);
  struct Pair {
    Id id;
    int tail;
    int missing;
  };
  constexpr auto bad = R"({"unknown":1,"tail":"bad","id":-1,"\u0069d":2})";
  Shift::calls = 0;
  auto first = json::read<Pair, rfl::NoExtraFields, rfl::FailFast>(bad);
  ASSERT_FALSE(first);
  EXPECT_EQ(Shift::calls, 0);
  EXPECT_EQ(first.error().details().at(0).path, Path{"unknown"});
  auto all = json::read<Pair, rfl::NoExtraFields>(bad);
  ASSERT_FALSE(all);
  EXPECT_EQ(Shift::calls, 1);
  auto errors = all.error().details();
  ASSERT_EQ(errors.size(), 4u);
  EXPECT_EQ(errors[0].path, Path{"unknown"});
  EXPECT_EQ(errors[1].path, Path{"tail"});
  EXPECT_EQ(errors[2].path, Path{"id"});
  EXPECT_EQ(errors[3].path, Path{"missing"});
}
TEST(executor, malformed_skipped_input_precedes_effects) {
  struct Data {
    Id id;
  };
  Shift::calls = 0;
  for (auto bytes :
       {R"({"id":2,"ignored":[true,]})", R"({"id":2,"ignored":"\ud800"})",
        R"({"id":2} x)", R"({"id":2,"ignored":01})", R"({"id":1,"id":2e+})"})
    EXPECT_FALSE(json::read<Data>(bytes));
  EXPECT_EQ(Shift::calls, 0);
}
TEST(executor, skip_never_initializes_a_const_slot_from_input) {
  static_assert(rfl::wire::Record<Local>::Field<0>::skip_read);
  for (const auto* bytes :
       {R"({"x":1})", R"({"id":99,"x":1})", R"({"id":null,"x":1})"}) {
    auto x = json::read<Local>(bytes);
    ASSERT_TRUE(x);
    EXPECT_EQ(x->id, 42);
    EXPECT_EQ(x->x, 1);
  }
  EXPECT_FALSE(json::read<Local>(R"({"id":1})"));
}
struct Lazy {
  static inline int calls = 0;
  const int a = (++calls, 2);
  int b = a + 1;
};
TEST(executor, lazy_default_record) {
  // Queue 157bc519 parent-first DefaultIfMissing contract (MC Option 1):
  // plain read without DefaultIfMissing runs zero initializers; explicit
  // DefaultIfMissing seeds Lazy{} eagerly (even on complete input), while
  // malformed tails still trigger zero effects.
  Lazy::calls = 0;
  auto plain = json::read<Lazy>(R"({"a":8,"b":1})");
  ASSERT_TRUE(plain);
  EXPECT_EQ(plain->a, 8);
  EXPECT_EQ(plain->b, 1);
  EXPECT_EQ(Lazy::calls, 0);

  Lazy::calls = 0;
  auto x = json::read<Lazy, rfl::DefaultIfMissing>(R"({"a":8,"b":1})");
  ASSERT_TRUE(x);
  EXPECT_EQ(x->a, 8);
  EXPECT_EQ(x->b, 1);
  EXPECT_EQ(Lazy::calls, 1);

  Lazy::calls = 0;
  auto y = json::read<Lazy, rfl::DefaultIfMissing>(R"({"a":8})");
  ASSERT_TRUE(y);
  EXPECT_EQ(y->a, 8);
  EXPECT_EQ(y->b, 3);
  EXPECT_EQ(Lazy::calls, 1);

  Lazy::calls = 0;
  auto bad_tail =
      json::read<Lazy, rfl::DefaultIfMissing>(R"({"a":8,"b":1} GARBAGE)");
  EXPECT_FALSE(bad_tail);
  EXPECT_EQ(Lazy::calls, 0);
}
TEST(executor, integer_ranges_and_key_before_value) {
  EXPECT_EQ(json::read<std::int64_t>("-9223372036854775808").value(),
            INT64_MIN);
  EXPECT_EQ(json::read<std::uint64_t>("18446744073709551615").value(),
            UINT64_MAX);
  EXPECT_FALSE(json::read<std::uint64_t>("18446744073709551616"));
  EXPECT_FALSE(json::read<unsigned>("-1"));
  EXPECT_FALSE(json::read<std::int8_t>("128"));
  EXPECT_FALSE(json::read<int>("1e0"));
  EXPECT_FALSE(json::read<float>("1e40"));
  EXPECT_FALSE(rfl::from_generic<std::uint8_t>(rfl::Generic(256)));
  using Map = std::map<int, Id>;
  Shift::calls = 0;
  auto bad = json::read<Map>(R"({"bad":1})");
  ASSERT_FALSE(bad);
  EXPECT_EQ(Shift::calls, 0);
  auto x = json::read<Map>(R"({"1":1,"+1":2})");
  ASSERT_TRUE(x);
  EXPECT_EQ(Shift::calls, 1);
  EXPECT_EQ(x->at(1).get(), 2);
}
struct Converted {
  using ReflectionType = int;
  static inline int calls = 0;
  explicit Converted(int) {
    ++calls;
    EXPECT_FALSE(json::read<int>("bad"));
  }
};
TEST(executor, untagged_attempts_and_reentrant_diagnostics) {
  struct Packet {
    std::variant<Converted, std::string> v;
    int a;
  };
  Converted::calls = 0;
  auto x = json::read<Packet>(R"({"v":1,"a":"bad"})");
  ASSERT_FALSE(x);
  EXPECT_EQ(x.error().details().at(0).path, Path{"a"});
  EXPECT_EQ(Converted::calls, 1);
  Shift::calls = 0;
  auto v = json::read<std::variant<Id, int>>("-1");
  ASSERT_TRUE(v);
  EXPECT_EQ(v->index(), 1u);
  EXPECT_EQ(Shift::calls, 1);
}
struct Counted {
  using ReflectionType = std::optional<int>;
  static inline int calls = 0;
  int n;
  ReflectionType reflection() const {
    ++calls;
    if (n < 0) throw std::runtime_error("rejected");
    if (!n) return {};
    return n;
  }
};
TEST(executor, omission_and_publication) {
  struct Output {
    std::string_view borrowed;
    Counted present;
    Counted missing;
  };
  std::string dest = "abc";
  Counted::calls = 0;
  json::write_into(Output{dest, {2}, {0}}, dest);
  EXPECT_EQ(Counted::calls, 2);
  EXPECT_EQ(dest, R"({"borrowed":"abc","present":2})");
  auto saved = dest;
  EXPECT_THROW(json::write_into(Output{dest, {2}, {-1}}, dest),
               std::runtime_error);
  EXPECT_EQ(dest, saved);
  EXPECT_EQ(Counted::calls, 4);
  std::ostringstream stream;
  json::write(Output{"abc", {2}, {0}}, stream);
  EXPECT_EQ(stream.str(), saved);
  EXPECT_EQ(Counted::calls, 6);
}
struct Branch {
  int x;
  std::unique_ptr<Branch> child;
};
TEST(executor, recursive_positional_and_numeric_path) {
  auto tree = json::read<Branch, rfl::NoFieldNames>("[1,[2]]");
  ASSERT_TRUE(tree);
  ASSERT_TRUE(tree->child);
  EXPECT_EQ(tree->child->x, 2);
  EXPECT_EQ(json::write<rfl::NoFieldNames>(*tree), "[1,[2,null]]");
  auto bad = json::read<Branch, rfl::NoFieldNames>("[1,[false]]");
  ASSERT_FALSE(bad);
  EXPECT_EQ(bad.error().details().at(0).path, (Path{size_t{1}, size_t{0}}));
}
struct Circle {
  int radius;
};
using A = rfl::TaggedUnion<"shape", Circle>;
using B = rfl::TaggedUnion<"kind", Circle>;
struct Shapes {
  A a;
  B b;
};
struct Reverse {
  B b;
  A a;
};
TEST(executor, presence_and_tag_context) {
  struct Request {
    std::optional<int> id;
  };
  EXPECT_FALSE((json::read<Request, rfl::NoOptionals>("{}")));
  auto x = json::read<Request, rfl::NoOptionals>(R"({"id":null})");
  ASSERT_TRUE(x);
  EXPECT_EQ(json::write<rfl::NoOptionals>(*x), R"({"id":null})");
  auto schema = json::to_schema<Request, rfl::NoOptionals>();
  EXPECT_NE(schema.find(R"("required":["id"])"), schema.npos);
  EXPECT_NE(schema.find(R"("type":"null")"), schema.npos);
  for (auto s : {json::to_schema<Shapes>(), json::to_schema<Reverse>()}) {
    EXPECT_NE(
        s.find(R"(__tagged_shape":{"type":"object","properties":{"shape")"),
        s.npos);
    EXPECT_NE(s.find(R"(__tagged_kind":{"type":"object","properties":{"kind")"),
              s.npos);
  }
  auto shapes = json::read<Shapes>(
      R"({"a":{"shape":"Circle","radius":1},"b":{"kind":"Circle","radius":2}})");
  ASSERT_TRUE(shapes);
  EXPECT_TRUE(json::read<Reverse>(json::write(*shapes)));
}
TEST(executor, provisional_allocations_unwind) {
  struct Views {
    std::string_view text;
    int* raw;
    int tail;
  };
  auto bad = json::read<Views, rfl::AllowRawPtrs>(
      R"({"text":"abc","raw":7,"tail":false})");
  EXPECT_FALSE(bad);
  struct Fallback {
    std::string text;
    int raw;
  };
  auto ok = json::read<std::variant<Views, Fallback>, rfl::AllowRawPtrs>(
      R"({"text":"abc","raw":7})");
  ASSERT_TRUE(ok);
  EXPECT_EQ(ok->index(), 1u);
}
}  // namespace executor_test
