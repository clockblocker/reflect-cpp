#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_add_null_fields {

struct AddNullFieldsStruct {
  std::optional<int> a = std::nullopt;
  std::optional<std::string> b = "ok";
  std::unique_ptr<int> ptr = nullptr;
  std::shared_ptr<int> sptr = nullptr;
  rfl::Skip<int> skipped = 42;
  rfl::SkipSerialization<int> skip_ser = 99;
  rfl::Rename<"renamed_skip", rfl::SkipSerialization<std::optional<int>>>
      renamed_skip_ser = std::nullopt;
};

struct ContainerStruct {
  std::vector<int> items = {};
  std::map<std::string, int> mapping = {};
  std::optional<int> opt = std::nullopt;
  std::string name = "x";
};

TEST(json, test_add_null_fields_write_and_read) {
  static_assert(rfl::internal::add_null_fields_v<rfl::AddNullFields>);
  static_assert(rfl::internal::add_null_fields_v<
                rfl::Processors<rfl::Processors<rfl::AddNullFields>>>);
  static_assert(!rfl::internal::add_null_fields_v<rfl::Processors<>>);

  AddNullFieldsStruct s;
  EXPECT_EQ(rfl::json::write(s), R"({"b":"ok"})");
  EXPECT_EQ(rfl::json::write<rfl::AddNullFields>(s),
            R"({"a":null,"b":"ok","ptr":null,"sptr":null})");
  // Nested Processors<...> pack must still honor AddNullFields.
  EXPECT_EQ(rfl::json::write<rfl::Processors<rfl::AddNullFields>>(s),
            R"({"a":null,"b":"ok","ptr":null,"sptr":null})");

  // Unlike NoOptionals, AddNullFields keeps optional/nullable fields optional
  // on read.
  const auto read_back =
      rfl::json::read<AddNullFieldsStruct, rfl::AddNullFields>(R"({"b":"hi"})")
          .value();
  EXPECT_FALSE(read_back.a.has_value());
  EXPECT_EQ(read_back.b, "hi");
  EXPECT_EQ(read_back.ptr, nullptr);
  EXPECT_EQ(read_back.sptr, nullptr);
}

template <class... FieldTypes>
void write_ignoring_empty_containers(
    const rfl::generic::Writer& _w,
    const rfl::NamedTuple<FieldTypes...>& _nt) {
  rfl::parsing::NamedTupleParser<
      rfl::generic::Reader, rfl::generic::Writer,
      /*_ignore_empty_containers=*/true,
      /*_all_required=*/false,
      /*_no_field_names=*/false, rfl::Processors<rfl::AddNullFields>,
      FieldTypes...>::write(_w, _nt,
                            rfl::parsing::Parent<rfl::generic::Writer>::Root{});
}

TEST(json, test_add_null_fields_ignores_empty_containers_when_configured) {
  // With _ignore_empty_containers = true (as used by XML), AddNullFields must
  // emit null for empty std::optional while leaving non-nullable empty vectors
  // and maps omitted.
  ContainerStruct cs;
  const auto view = rfl::to_view(cs);
  rfl::generic::Writer w;
  write_ignoring_empty_containers(w, view);
  EXPECT_EQ(rfl::json::write(w.root()), R"({"opt":null,"name":"x"})");
}

}  // namespace test_add_null_fields
