#include <optional>
#include <rfl/DefaultVal.hpp>
#include <rfl/Skip.hpp>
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
};
using R = rfl::wire::Record<Request, rfl::NoOptionals>;
using D = rfl::wire::Direction;
static_assert(R::size == 5 && R::Field<0>::name == "user");
static_assert(R::Field<0>::required && R::Field<0>::nullable);
static_assert(
    std::is_same_v<R::Field<1>::Representation<D::input>, std::string>);
static_assert(std::is_same_v<R::Field<1>::Representation<D::output>, int>);
static_assert(R::Field<2>::defaulted && !R::Field<2>::required);
static_assert(R::Field<3>::skip_read && !R::Field<3>::skip_write);
static_assert(std::is_same_v<R::Field<4>::Type, std::vector<Request>>);
int main() {}
