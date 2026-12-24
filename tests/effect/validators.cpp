// Generate a standalone module and native acceptance results for the same
// inputs. Run validators.test.ts beside the generated files.
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <rfl/AnyOf.hpp>
#include <rfl/Description.hpp>
#include <rfl/OneOf.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/effect.hpp>
#include <rfl/json/read.hpp>
#include <rfl/json/save.hpp>
#include <rfl/patterns.hpp>
#include <string>
#include <vector>

using Level = rfl::Validator<std::uint32_t, rfl::Minimum<1>, rfl::Maximum<100>>;
using Nonempty = rfl::Size<rfl::Minimum<1>>;
struct Rules {
  rfl::Description<"Inclusive level.", Level> level;
  rfl::Validator<double, rfl::ExclusiveMinimum<-1>, rfl::ExclusiveMaximum<2>,
                 rfl::NotEqualTo<0>>
      fraction;
  rfl::Validator<int, rfl::AnyOf<rfl::EqualTo<0>,
                                 rfl::AllOf<rfl::Minimum<3>, rfl::Maximum<7>>>>
      either;
  rfl::Validator<int, rfl::OneOf<rfl::Minimum<0>, rfl::Maximum<2>>> unique;
  rfl::Validator<std::string, rfl::Size<rfl::EqualTo<2>>> utf8;
  rfl::Validator<std::map<std::string, int>, Nonempty> labels;
  rfl::Validator<std::vector<Level>, Nonempty> levels;
  rfl::Pattern<"[A-Z]{2}|[0-9]+", "code"> code;
  rfl::Pattern<"..", "two bytes"> pair;
  rfl::Email email;
  rfl::Pattern<R"(\s+)", "space"> space;
  rfl::Validator<std::vector<int>,
                 rfl::Size<rfl::AnyOf<rfl::EqualTo<0>, rfl::EqualTo<2>>>>
      sizes;
  rfl::Validator<float, rfl::Maximum<3>> rounded;
  std::optional<Level> extra;
};

struct Case {
  std::string input;
  bool accepted;
};

int main() {
  const auto module = rfl::effect::generate_typescript<Rules>("rules.ts");
  if (!module) {
    std::cerr << module.error().what() << '\n';
    return 1;
  }
  std::vector<Case> cases;
  const auto add = [&](const std::string& field, const std::string& value) {
    std::map<std::string, std::string> fields{
        {"level", "1"},           {"fraction", "0.5"}, {"either", "0"},
        {"unique", "-1"},         {"utf8", R"("ab")"}, {"labels", R"({"x":1})"},
        {"levels", "[10]"},       {"code", R"("AB")"}, {"pair", R"("ab")"},
        {"email", R"("a@b.cc")"}, {"space", R"(" ")"}, {"sizes", "[]"},
        {"rounded", "3"}};
    fields[field] = value;
    std::string input = "{";
    for (const auto& [key, val] : fields) {
      if (input.size() > 1) input += ",";
      input += "\"" + key + "\":" + val;
    }
    input += "}";
    cases.push_back({input, static_cast<bool>(rfl::json::read<Rules>(input))});
  };
  for (const auto* n :
       {"-2", "-1", "0", "1", "2", "3", "7", "8", "100", "101"}) {
    for (const auto* key : {"level", "fraction", "either", "unique", "extra"})
      add(key, n);
  }
  add("extra", "null");
  add("fraction", "-0.5");
  for (const auto* s : {R"("AB")", R"("12")", R"("abc")", R"("aAB")",
                        R"("AB\n")", R"("\u00e9")", R"("a\n")", R"("a@b.cc")"})
    for (const auto* key : {"utf8", "code", "pair", "email"}) add(key, s);
  add("labels", "{}");
  for (const auto* n : {"3.00000001", "3.1", "2.9"}) add("rounded", n);
  for (const auto* s : {R"(" ")", "\"\\t\"", R"("\u00a0")", R"("a")"})
    add("space", s);
  for (const auto* s : {"[]", "[1]", "[1,2]", "[1,2,3]"}) add("sizes", s);
  for (const auto* s : {"[]", "[1,100]", "[1,101]"}) add("levels", s);
  return rfl::json::save("cases.json", cases) ? 0 : 1;
}
