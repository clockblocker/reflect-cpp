#ifndef REFLECTCPP_TESTS_FLOAT_LOCALE_HPP_
#define REFLECTCPP_TESTS_FLOAT_LOCALE_HPP_

#include <gtest/gtest.h>

#include <clocale>
#include <string>

namespace float_edges {

// Only change the C numeric locale. A C++ stream locale is a separate case.
class FloatLocale : public ::testing::Test {
 protected:
  void SetUp() override {
    for (const char* locale : {"de_DE.UTF-8", "fr_FR.UTF-8", "en_DK.UTF-8",
                               "de_DE", "German_Germany.1252"}) {
      if (std::setlocale(LC_NUMERIC, locale) &&
          std::string(std::localeconv()->decimal_point) == ",") {
        return;
      }
    }
    GTEST_SKIP() << "Install a comma-decimal locale to exercise LC_NUMERIC";
  }

  void TearDown() override {
    EXPECT_NE(std::setlocale(LC_NUMERIC, saved_.c_str()), nullptr);
  }

 private:
  const std::string saved_ = std::setlocale(LC_NUMERIC, nullptr);
};

}  // namespace float_edges

#endif
