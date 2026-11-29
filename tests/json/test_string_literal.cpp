#include <rfl/StringLiteral.hpp>

#include <gtest/gtest.h>

#include <concepts>
#include <rfl.hpp>
#include <rfl/internal/StringLiteral.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>

namespace test_string_literal {

static_assert(
    std::same_as<rfl::StringLiteral<6>, rfl::internal::StringLiteral<6>>);
static_assert(
    std::same_as<rfl::StringLiteral<1>, rfl::internal::StringLiteral<1>>);

template <rfl::StringLiteral _name>
struct PublicNttpHolder {
  static constexpr std::string_view value = _name.string_view();
};

template <rfl::internal::StringLiteral _name>
struct InternalNttpHolder {
  static constexpr std::string_view value = _name.string_view();
};

template <class T>
struct ExtractLiteralName;

template <rfl::StringLiteral _name>
struct ExtractLiteralName<rfl::Literal<_name>> {
  static constexpr std::string_view value = _name.string_view();
};

constexpr rfl::StringLiteral kHello("hello");
constexpr rfl::StringLiteral kSpace(" ");
constexpr rfl::StringLiteral kWorld("world");
constexpr rfl::StringLiteral kEmpty("");

static_assert(noexcept(kHello.string_view()));
static_assert(kHello.string_view() == "hello");
static_assert(kHello.length == 5);
static_assert(kEmpty.length == 0);
static_assert(kEmpty.string_view().empty());

// Concatenation via operator+
constexpr auto kGreeting = kHello + kSpace + kWorld;
static_assert(std::same_as<decltype(kGreeting), const rfl::StringLiteral<12>>);
static_assert(kGreeting.string_view() == "hello world");
static_assert(kGreeting.arr_[11] == '\0');
static_assert(kGreeting == rfl::StringLiteral("hello world"));
static_assert(kGreeting != kHello);
static_assert((kEmpty + kHello) == kHello);
static_assert((kHello + kEmpty) == kHello);
static_assert((kEmpty + kEmpty) == kEmpty);
static_assert((kEmpty + kEmpty).arr_[0] == '\0');

// StringLiteral(std::string_view) clamping and null-termination
constexpr rfl::StringLiteral<6> kSvExact(std::string_view("hello"));
static_assert(kSvExact.string_view() == "hello");
static_assert(kSvExact.arr_[5] == '\0');

constexpr rfl::StringLiteral<6> kSvShort(std::string_view("hi"));
static_assert(kSvShort.arr_[0] == 'h');
static_assert(kSvShort.arr_[1] == 'i');
static_assert(kSvShort.arr_[2] == '\0');
static_assert(kSvShort.arr_[5] == '\0');

constexpr rfl::StringLiteral<5> kSvClamped(std::string_view("hello"));
static_assert(kSvClamped.string_view() == "hell");
static_assert(kSvClamped.arr_[4] == '\0');

constexpr rfl::StringLiteral<4> kSvOversized(std::string_view("hello world"));
static_assert(kSvOversized.string_view() == "hel");
static_assert(kSvOversized.arr_[3] == '\0');

// Compatibility with rfl::internal::StringLiteral ADL & CTAD
constexpr rfl::internal::StringLiteral kInternalHello("hello");
static_assert(kHello == kInternalHello);
static_assert((kInternalHello + kWorld) == rfl::StringLiteral("helloworld"));
static_assert(PublicNttpHolder<"abc">::value == "abc");
static_assert(InternalNttpHolder<"abc">::value == "abc");
static_assert(ExtractLiteralName<rfl::Literal<"tag">>::value == "tag");

// Single-value rfl::Literal::name_view()
template <class T>
concept HasNameView = requires { T::name_view(); };

using SingleLit = rfl::Literal<"only">;
using MultiLit = rfl::Literal<"first", "second">;
static_assert(HasNameView<SingleLit>);
static_assert(!HasNameView<MultiLit>);
static_assert(SingleLit::name_view() == "only");
static_assert(noexcept(SingleLit::name_view()));
static_assert(MultiLit::name_of<1>().name_view() == "second");

constexpr rfl::StringLiteral kPrefix("user_");
constexpr rfl::StringLiteral kSuffix("name");
constexpr rfl::StringLiteral kDesc =
    rfl::StringLiteral("Display ") + rfl::StringLiteral("name");

struct Composed {
  rfl::Rename<kPrefix + kSuffix, rfl::Description<kDesc, std::string>> name;
  rfl::Literal<kHello + kWorld> tag;
};

TEST(json, test_string_literal) {
  EXPECT_EQ(kGreeting.str(), "hello world");
  EXPECT_EQ(SingleLit().name_view(), "only");

  const auto field = rfl::Field<kPrefix + kSuffix, int>(42);
  EXPECT_EQ(field.name(), "user_name");
  EXPECT_EQ(field.value(), 42);

  const Composed input{.name = std::string("Alice"),
                       .tag = rfl::Literal<kHello + kWorld>()};
  const auto json_str = rfl::json::write(input);
  EXPECT_EQ(json_str, R"({"user_name":"Alice","tag":"helloworld"})");

  const auto parsed = rfl::json::read<Composed>(json_str);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->name.value().value(), "Alice");
  EXPECT_EQ(parsed->tag.name_view(), "helloworld");
}

}  // namespace test_string_literal
