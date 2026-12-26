#include <gtest/gtest.h>

#include <clocale>
#include <cmath>
#include <rfl.hpp>
#include <rfl/cli.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace test_cli_r1_162_hygiene {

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

struct FloatVecConfig {
  double rate;
  float offset;
  std::vector<double> weights;
};

struct SingleFloatConfig {
  double rate;
};

struct CountedInt {
  using ReflectionType = int;
  inline static int read_calls = 0;

  int value = 0;

  CountedInt() = default;
  CountedInt(int _v) : value(_v) {
    ++read_calls;
    if (_v < 0) {
      throw std::runtime_error("negative value rejected");
    }
  }

  ReflectionType reflection() const { return value; }
};

struct ThreeFields {
  CountedInt a;
  CountedInt b;
  CountedInt c;
};

TEST(cli_r1_162, cached_locale_float_vector_and_edge_cases) {
  ScopedCommaLocale comma_locale;

  std::string weights_arg = "--weights=";
  for (int i = 0; i < 64; ++i) {
    if (i > 0) weights_arg.push_back(',');
    weights_arg += std::to_string(i) + ".25";
  }

  const char* args[] = {"program", "--rate=+3.14", "--offset=-2.5",
                        weights_arg.c_str()};
  const auto res = rfl::cli::read<FloatVecConfig>(4, const_cast<char**>(args));
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_DOUBLE_EQ(res->rate, 3.14);
  EXPECT_FLOAT_EQ(res->offset, -2.5f);
  ASSERT_EQ(res->weights.size(), 64U);
  for (int i = 0; i < 64; ++i) {
    EXPECT_DOUBLE_EQ(res->weights[static_cast<std::size_t>(i)],
                     static_cast<double>(i) + 0.25);
  }

  // Empty float, trailing garbage, and comma decimal must fail cleanly.
  const char* empty_args[] = {"program", "--rate="};
  EXPECT_FALSE(
      rfl::cli::read<SingleFloatConfig>(2, const_cast<char**>(empty_args)));

  const char* junk_args[] = {"program", "--rate=3.14xyz"};
  EXPECT_FALSE(
      rfl::cli::read<SingleFloatConfig>(2, const_cast<char**>(junk_args)));

  const char* comma_args[] = {"program", "--rate=3,14"};
  EXPECT_FALSE(
      rfl::cli::read<SingleFloatConfig>(2, const_cast<char**>(comma_args)));

  // Explicit -inf remains accepted.
  const char* inf_args[] = {"program", "--rate=-inf"};
  const auto inf_res =
      rfl::cli::read<SingleFloatConfig>(2, const_cast<char**>(inf_args));
  ASSERT_TRUE(inf_res) << inf_res.error().what();
  EXPECT_TRUE(std::isinf(inf_res->rate) && inf_res->rate < 0.0);
}

TEST(cli_r1_162, fail_fast_stops_object_iteration) {
  const char* args[] = {"program", "--a=-1", "--b=2", "--c=3"};

  CountedInt::read_calls = 0;
  EXPECT_FALSE(rfl::cli::read<ThreeFields>(4, const_cast<char**>(args)));
  EXPECT_EQ(CountedInt::read_calls, 3);

  CountedInt::read_calls = 0;
  EXPECT_FALSE(
      (rfl::cli::read<ThreeFields, rfl::FailFast>(4, const_cast<char**>(args))));
  EXPECT_EQ(CountedInt::read_calls, 1);
}

}  // namespace test_cli_r1_162_hygiene
