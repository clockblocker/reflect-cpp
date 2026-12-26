#include <cassert>
#include <optional>
#include <rfl/DefaultVal.hpp>
#include <rfl/Description.hpp>
#include <rfl/ExtraFields.hpp>
#include <rfl/Literal.hpp>
#include <rfl/Rename.hpp>
#include <rfl/Skip.hpp>
#include <rfl/TaggedUnion.hpp>
#include <rfl/enums.hpp>
#include <rfl/wire.hpp>
#include <string>
#include <vector>

struct Id {
  Id() = delete;
  using ReflectionType = int;
};
template <>
struct rfl::Reflector<Id> {
  using ReflType = std::string;
  static Id to(const std::string&);
};
int initializer();

struct Request {
  rfl::Rename<"user", std::optional<int>> id;
  Id token;
  rfl::DefaultVal<int> quota = initializer();
  rfl::SkipDeserialization<int> local;
  std::vector<Request> children;
  rfl::Rename<"rx", rfl::DefaultVal<int>> nested_default = 7;
  rfl::Rename<"ro", rfl::DefaultVal<std::optional<int>>> nested_opt_default;
  rfl::Rename<"rs", rfl::SkipSerialization<int>> nested_skip_write;
  rfl::Description<"desc", rfl::DefaultVal<int>> described_default = 3;
  rfl::ExtraFields<int> extra;
};

using R = rfl::wire::Record<Request, rfl::NoOptionals>;
using D = rfl::wire::Direction;
static_assert(R::size == 10 && R::Field<0>::name == "user");
static_assert(R::Field<0>::required && R::Field<0>::nullable);
static_assert(
    std::is_same_v<R::Field<1>::Representation<D::input>, std::string>);
static_assert(std::is_same_v<R::Field<1>::Representation<D::output>, int>);
static_assert(R::Field<2>::defaulted && !R::Field<2>::required);
static_assert(R::Field<3>::skip_read && !R::Field<3>::skip_write);
static_assert(std::is_same_v<R::Field<4>::Type, std::vector<Request>>);
static_assert(R::Field<5>::name == "rx" && R::Field<5>::defaulted &&
              !R::Field<5>::required && !R::Field<5>::nullable);
static_assert(R::Field<6>::name == "ro" && R::Field<6>::defaulted &&
              !R::Field<6>::required && R::Field<6>::nullable);
static_assert(R::Field<7>::name == "rs" && R::Field<7>::skip_write &&
              !R::Field<7>::skip_read);
static_assert(R::Field<8>::defaulted && !R::Field<8>::required);
static_assert(R::Field<9>::extra && R::extra_index == 9);
static_assert(R::fields[0].name == "user" && R::fields[0].required);
static_assert(R::fields[7].skip_write && !R::fields[7].skip_read);

using DefaultR = rfl::wire::Record<Request>;
static_assert(DefaultR::Field<6>::omit_empty && DefaultR::Field<6>::nullable);

enum class Mode { alpha, beta, gamma, delta, epsilon, zeta };
using ModeInfo = rfl::wire::Enum<Mode>;
static_assert(ModeInfo::size == 6 && !ModeInfo::is_flag);

using StatusLit = rfl::Literal<"ok", "warn", "err", "retry", "timeout", "halt">;
using StatusInfo = rfl::wire::LiteralInfo<StatusLit>;
static_assert(StatusInfo::size == 6 && StatusInfo::names[0] == "ok");

struct Circle {
  rfl::Literal<"circle", "round"> kind;
  int r;
};
struct Square {
  using Tag = rfl::Literal<"square">;
  int side;
};
struct Triangle {
  int b;
};
using Shape = rfl::TaggedUnion<"kind", Circle, Square, Triangle>;
using ShapeInfo = rfl::wire::TaggedUnionInfo<Shape>;
static_assert(ShapeInfo::discriminator == "kind");
static_assert(ShapeInfo::num_alternatives == 3);
static_assert(ShapeInfo::num_tags == 4);

int main() {
  // Codec-free runtime discovery through shared NameIndex (no JSON/YAML headers)
  assert(R::find_field("user") == 0);
  assert(R::find_field("rs") == 7);
  assert(R::find_field("extra") == R::size);
  assert(R::find_field("missing") == R::size);
  assert(R::has_declared_name("rx"));
  assert(!R::has_declared_name("extra"));

  assert(ModeInfo::find("gamma") == Mode::gamma);
  assert(!ModeInfo::find("unknown").has_value());

  assert(StatusInfo::find("timeout") == 4);
  assert(StatusInfo::contains("ok"));
  assert(!StatusInfo::contains("nope"));

  assert(ShapeInfo::find_alternative("circle") == 0);
  assert(ShapeInfo::find_alternative("round") == 0);
  assert(ShapeInfo::find_alternative("square") == 1);
  assert(ShapeInfo::find_alternative("Triangle") == 2);
  assert(ShapeInfo::find_alternative("pentagon") ==
         ShapeInfo::num_alternatives);
  return 0;
}
