#include <gtest/gtest.h>

#include <clocale>
#include <rfl.hpp>
#include <rfl/xml.hpp>
#include <string>

namespace test_xml_r1_161_correctness {

class ScopedCommaLocale {
 public:
  ScopedCommaLocale() {
    const char* cur = std::setlocale(LC_NUMERIC, nullptr);
    saved_ = cur ? cur : "C";
    static constexpr const char* kCandidates[] = {
        "de_DE.UTF-8", "de_DE.utf8", "de_DE",     "fr_FR.UTF-8",
        "fr_FR.utf8",  "en_DK.utf8", "en_DK.UTF-8"};
    for (const char* loc : kCandidates) {
      if (std::setlocale(LC_NUMERIC, loc) != nullptr) {
        const auto* lc = std::localeconv();
        if (lc != nullptr && lc->decimal_point != nullptr &&
            lc->decimal_point[0] == ',') {
          active_ = true;
          return;
        }
      }
    }
    std::setlocale(LC_NUMERIC, saved_.c_str());
  }

  ~ScopedCommaLocale() { std::setlocale(LC_NUMERIC, saved_.c_str()); }

  bool active() const noexcept { return active_; }

 private:
  std::string saved_;
  bool active_ = false;
};

struct FloatBox {
  double d;
  float f;
  double pos;
  double sci;
};

struct SingleDouble {
  double x;
};

TEST(xml_r1_161, float_and_double_ignore_comma_locale) {
  ScopedCommaLocale comma_locale;
  if (!comma_locale.active()) {
    GTEST_SKIP() << "No comma-decimal locale installed on this host";
  }

  const std::string xml =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<FloatBox><d>3.14</d><f>-2.5</f><pos>+1.25</pos><sci>1.5e-3</sci></FloatBox>";
  const auto res = rfl::xml::read<FloatBox>(xml);
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_DOUBLE_EQ(res->d, 3.14);
  EXPECT_FLOAT_EQ(res->f, -2.5f);
  EXPECT_DOUBLE_EQ(res->pos, 1.25);
  EXPECT_DOUBLE_EQ(res->sci, 1.5e-3);

  const auto bad_comma = rfl::xml::read<SingleDouble>(
      "<SingleDouble><x>3,14</x></SingleDouble>");
  EXPECT_FALSE(bad_comma);
}

TEST(xml_r1_161, rejects_trailing_garbage_and_empty_float) {
  EXPECT_FALSE(rfl::xml::read<SingleDouble>(
      "<SingleDouble><x>3.14abc</x></SingleDouble>"));
  EXPECT_FALSE(
      rfl::xml::read<SingleDouble>("<SingleDouble><x></x></SingleDouble>"));
  EXPECT_FALSE(rfl::xml::read<SingleDouble>(
      "<SingleDouble><x>1e500</x></SingleDouble>"));
}

}  // namespace test_xml_r1_161_correctness
