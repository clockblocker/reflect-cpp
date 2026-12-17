#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/enums.hpp>
#include <rfl/json.hpp>
#include <rfl/to_view.hpp>
#include <rfl/type_name.hpp>
#include <string>
#include <string_view>
#include <vector>

#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
#error "Expected -fno-exceptions to be active in test_no_exceptions_rtti.cpp"
#endif

#if defined(__cpp_rtti) || defined(__GXX_RTTI)
#error "Expected -fno-rtti to be active in test_no_exceptions_rtti.cpp"
#endif

#define RFL_NOEX_CHECK(cond)                                                 \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__,          \
                   __LINE__, #cond);                                         \
      std::abort();                                                          \
    }                                                                        \
  } while (false)

namespace test_no_exceptions_rtti {

enum class Mode { fast, strict };

struct PositiveInt {
  using ReflectionType = int;
  int value = 1;

  static rfl::Result<PositiveInt> from_reflection(int _v) noexcept {
    if (_v <= 0) {
      return rfl::error("PositiveInt must be > 0");
    }
    return PositiveInt{_v};
  }

  int reflection() const noexcept { return value; }
};

struct Circle {
  using Tag = rfl::Literal<"circle">;
  double radius = 1.0;
};

struct Square {
  using Tag = rfl::Literal<"square">;
  double side = 1.0;
};

using Shape = rfl::TaggedUnion<"kind", Circle, Square>;

struct Config {
  std::string name;
  Mode mode = Mode::fast;
  rfl::Validator<int, rfl::Minimum<1>> threads = 1;
  PositiveInt batch_size{4};
  rfl::Timestamp<"%Y-%m-%d"> created_at{"2026-01-01"};
  Shape shape = Circle{2.5};
  std::optional<std::vector<int>> tags;
  std::map<double, std::string> weights;
};

struct OobProfile {
  std::string targetName;
  bool isDefault = true;
  void* runtimeHandle = nullptr;
};

}  // namespace test_no_exceptions_rtti

template <>
struct rfl::Metadata<test_no_exceptions_rtti::OobProfile> {
  static constexpr std::array<rfl::FieldMeta, 2> fields = {{
      {.name = "isDefault", .rename = "default", .default_if_missing = true},
      {.name = "runtimeHandle", .skip_read = true, .skip_write = true},
  }};
};

template <>
struct rfl::SchemaName<test_no_exceptions_rtti::OobProfile> {
  static constexpr std::string_view value = "OobProfile";
};

int main() {
  using namespace test_no_exceptions_rtti;

  const auto raw = rfl::json::Raw::from_string(R"({"ok":true})");
  RFL_NOEX_CHECK(raw && !rfl::json::Raw::from_string("{bad"));
  const auto generic = raw->to_generic();
  RFL_NOEX_CHECK(generic);
  const auto restored = rfl::json::Raw::from_generic(*generic);
  RFL_NOEX_CHECK(restored && *restored == *raw);
  RFL_NOEX_CHECK(!rfl::json::Raw::from_json_obj({}));

  // 1. Header-only reflection (rfl::type_name, rfl::to_view, rfl::enums)
  static_assert(rfl::type_name_v<Config>.find("Config") !=
                std::string_view::npos);
  Config cfg{.name = "holoscan",
             .mode = Mode::strict,
             .threads = 8,
             .batch_size = PositiveInt{16},
             .created_at = rfl::Timestamp<"%Y-%m-%d">("2026-12-16"),
             .shape = Square{3.0},
             .tags = std::vector<int>{1, 2, 3},
             .weights = {{1.5, "high"}}};

  std::size_t field_count = 0;
  rfl::to_view(cfg).apply([&](const auto&) { ++field_count; });
  RFL_NOEX_CHECK(field_count == 8);

  const auto enum_str = rfl::enum_to_string(Mode::strict);
  RFL_NOEX_CHECK(enum_str == "strict");
  const auto enum_val = rfl::string_to_enum<Mode>("fast");
  RFL_NOEX_CHECK(enum_val && *enum_val == Mode::fast);
  const auto enum_bad = rfl::string_to_enum<Mode>("bogus");
  RFL_NOEX_CHECK(!enum_bad);

  // 2. Direct zero-yyjson JSON write + read round-trip
  const std::string encoded = rfl::json::write(cfg);
  const auto decoded = rfl::json::read<Config>(encoded);
  RFL_NOEX_CHECK(decoded.has_value());
  RFL_NOEX_CHECK(decoded->name == "holoscan");
  RFL_NOEX_CHECK(decoded->mode == Mode::strict);
  RFL_NOEX_CHECK(decoded->threads.value() == 8);
  RFL_NOEX_CHECK(decoded->batch_size.value == 16);
  RFL_NOEX_CHECK(decoded->created_at.str() == "2026-12-16");
  RFL_NOEX_CHECK(rfl::get_if<Square>(&decoded->shape.variant()) != nullptr);
  RFL_NOEX_CHECK(rfl::get_if<Square>(&decoded->shape.variant())->side == 3.0);
  RFL_NOEX_CHECK(decoded->tags.has_value() && decoded->tags->size() == 3);
  const auto wit = decoded->weights.find(1.5);
  RFL_NOEX_CHECK(wit != decoded->weights.end() && wit->second == "high");

  // 3. Non-throwing error paths (validator, custom from_reflection, Timestamp,
  // syntax, missing field, bad float map key)
  const auto bad_validator = rfl::json::read<Config>(
      R"({"name":"x","mode":"fast","threads":0,"batch_size":4,"created_at":"2026-01-01","shape":{"kind":"circle","radius":1.0},"weights":{}})");
  RFL_NOEX_CHECK(!bad_validator);

  const auto bad_from_refl = rfl::json::read<Config>(
      R"({"name":"x","mode":"fast","threads":1,"batch_size":-5,"created_at":"2026-01-01","shape":{"kind":"circle","radius":1.0},"weights":{}})");
  RFL_NOEX_CHECK(!bad_from_refl);
  RFL_NOEX_CHECK(bad_from_refl.error().what().find("PositiveInt must be > 0") !=
                 std::string::npos);

  const auto bad_ts = rfl::json::read<Config>(
      R"({"name":"x","mode":"fast","threads":1,"batch_size":4,"created_at":"not-a-date","shape":{"kind":"circle","radius":1.0},"weights":{}})");
  RFL_NOEX_CHECK(!bad_ts);

  const auto bad_map_key =
      rfl::json::read<std::map<double, int>>(R"({"not_a_float":1})");
  RFL_NOEX_CHECK(!bad_map_key);

  const auto bad_syntax = rfl::json::read<Config>("{");
  RFL_NOEX_CHECK(!bad_syntax);

  // 4. rfl::Generic round-trip + JSON Schema generation
  const auto gen = rfl::json::read<rfl::Generic>(encoded);
  RFL_NOEX_CHECK(gen.has_value());
  const std::string gen_out = rfl::json::write(*gen);
  RFL_NOEX_CHECK(!gen_out.empty());

  const std::string schema = rfl::json::to_schema<Config>();
  RFL_NOEX_CHECK(schema.find("\"threads\"") != std::string::npos);
  RFL_NOEX_CHECK(schema.find("\"minimum\"") != std::string::npos);

  // 5. Out-of-band Metadata wire traits + CamelCaseToKebabCase under
  // -fno-exceptions -fno-rtti
  const auto oob =
      rfl::json::read<OobProfile, rfl::CamelCaseToKebabCase>(
          R"({"target-name":"cudaq"})");
  RFL_NOEX_CHECK(oob.has_value());
  RFL_NOEX_CHECK(oob->targetName == "cudaq");
  RFL_NOEX_CHECK(oob->isDefault == true);
  RFL_NOEX_CHECK(oob->runtimeHandle == nullptr);
  const std::string oob_out =
      rfl::json::write<rfl::CamelCaseToKebabCase>(*oob);
  RFL_NOEX_CHECK(oob_out == R"({"target-name":"cudaq","default":true})");

  // 6. Composable DTO utilities (Pick, Omit, Extend, Partial, Required,
  // Readonly) under -fno-exceptions -fno-rtti
  struct DtoSource {
    int percent;
    bool muted;
    std::optional<std::string> label;
    int hidden;
  };
  using PublicDto = rfl::Omit<DtoSource, "hidden">;
  using PatchDto = rfl::Partial<PublicDto>;
  using StrictDto = rfl::Required<PatchDto>;
  using FrozenDto = rfl::Readonly<rfl::Extend<
      rfl::Pick<DtoSource, "percent", "muted">, rfl::Field<"online", bool>>>;

  const auto patch_null_bad = rfl::json::read<PatchDto>(R"({"muted":null})");
  RFL_NOEX_CHECK(!patch_null_bad);
  const auto patch_clear = rfl::json::read<PatchDto>(R"({"label":null})");
  RFL_NOEX_CHECK(patch_clear.has_value());
  RFL_NOEX_CHECK(patch_clear->get<"label">().has_value() &&
                 !patch_clear->get<"label">()->has_value());
  RFL_NOEX_CHECK(rfl::json::write(*patch_clear) == R"({"label":null})");

  const auto strict_ok = rfl::json::read<StrictDto>(
      R"({"percent":50,"muted":false,"label":null})");
  RFL_NOEX_CHECK(strict_ok.has_value());
  const auto strict_missing =
      rfl::json::read<StrictDto>(R"({"percent":50,"muted":false})");
  RFL_NOEX_CHECK(!strict_missing);

  const auto frozen = rfl::json::read<FrozenDto>(
      R"({"percent":80,"muted":true,"online":true})");
  RFL_NOEX_CHECK(frozen.has_value());
  RFL_NOEX_CHECK(frozen->get<"percent">() == 80);
  RFL_NOEX_CHECK(*rfl::to_view(*frozen).get<"online">() == true);

  // 7. Stable SchemaName overrides under -fno-exceptions -fno-rtti
  const std::string named_schema = rfl::json::to_schema<OobProfile>();
  RFL_NOEX_CHECK(named_schema.find(R"("$ref":"#/$defs/OobProfile")") !=
                 std::string::npos);
  RFL_NOEX_CHECK(named_schema.find(R"("OobProfile":{)") != std::string::npos);
  RFL_NOEX_CHECK(named_schema.find("test_no_exceptions_rtti") ==
                 std::string::npos);

  return 0;
}
