#include <map>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>

// Make sure things still compile when
// rfl.hpp is included after rfl/json.hpp.
#include <rfl.hpp>

#include "write_and_read.hpp"

namespace test_all_of {

using Age = rfl::Validator<unsigned int, rfl::Minimum<0>, rfl::Maximum<130>>;

struct Person {
  rfl::Rename<"firstName", std::string> first_name;
  rfl::Rename<"lastName", std::string> last_name;
  Age age;
};

TEST(json, test_all_of) {
  const auto homer =
      Person{.first_name = "Homer", .last_name = "Simpson", .age = 45};

  write_and_read(homer,
                 R"({"firstName":"Homer","lastName":"Simpson","age":45})");
}

struct ThrowingStdValidator {
  template <class T>
  static rfl::Result<T> validate(const T& _v) {
    if (_v < 0) {
      throw std::runtime_error("negative value rejected");
    }
    return _v;
  }
};

struct ThrowingNonStdValidator {
  template <class T>
  static rfl::Result<T> validate(const T& _v) {
    if (_v == 999) {
      throw 42;
    }
    return _v;
  }
};

struct ThrowingKeyValidator {
  static rfl::Result<std::string> validate(const std::string& _s) {
    if (_s == "bad_std") {
      throw std::runtime_error("bad map key");
    }
    if (_s == "bad_nonstd") {
      throw 7;
    }
    return _s;
  }
};

struct AllOfThrowingStruct {
  rfl::Validator<int, ThrowingStdValidator, ThrowingNonStdValidator> value;
};

struct MapThrowingKeyStruct {
  std::map<rfl::Validator<std::string, ThrowingKeyValidator>, int> items;
};

TEST(json, test_all_of_and_map_key_noexcept_boundaries) {
  // Multi-validator AllOf throwing std::runtime_error must return Error, not terminate.
  const auto res_std = rfl::json::read<AllOfThrowingStruct>(R"({"value":-1})");
  ASSERT_FALSE(res_std.has_value());
  EXPECT_NE(res_std.error().what().find("negative value rejected"),
            std::string::npos);

  // Multi-validator AllOf throwing a non-std::exception must return Error, not terminate.
  const auto res_nonstd =
      rfl::json::read<AllOfThrowingStruct>(R"({"value":999})");
  ASSERT_FALSE(res_nonstd.has_value());

  // Validated map keys must route through from_value() and catch non-std::exception.
  const auto map_std =
      rfl::json::read<MapThrowingKeyStruct>(R"({"items":{"bad_std":1}})");
  ASSERT_FALSE(map_std.has_value());
  EXPECT_NE(map_std.error().what().find("bad map key"), std::string::npos);

  const auto map_nonstd =
      rfl::json::read<MapThrowingKeyStruct>(R"({"items":{"bad_nonstd":1}})");
  ASSERT_FALSE(map_nonstd.has_value());
}
}  // namespace test_all_of
