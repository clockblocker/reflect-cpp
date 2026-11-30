#include <gtest/gtest.h>

#include <atomic>
#include <optional>
#include <rfl.hpp>
#include <rfl/avro.hpp>
#include <string>
#include <thread>
#include <vector>

namespace test_cached_schema {

struct InnerRecord {
  int item_id;
  double item_score;
  std::string item_label;
};

struct OuterRecord {
  int record_id;
  std::string record_name;
  std::vector<InnerRecord> items;
  std::optional<std::string> maybe_note;
};

TEST(avro, test_cached_schema_repeated_roundtrip) {
  const auto explicit_schema = rfl::avro::to_schema<OuterRecord>();

  for (int i = 0; i < 200; ++i) {
    const OuterRecord input{
        .record_id = i,
        .record_name = "rec_" + std::to_string(i),
        .items =
            {
                InnerRecord{i * 2, static_cast<double>(i) + 0.25, "a"},
                InnerRecord{i * 2 + 1, static_cast<double>(i) + 0.75, "b"},
            },
        .maybe_note =
            (i % 2 == 0) ? std::optional<std::string>("even") : std::nullopt,
    };

    const auto cached_bytes = rfl::avro::write(input);
    const auto explicit_bytes = rfl::avro::write(input, explicit_schema);
    EXPECT_EQ(cached_bytes, explicit_bytes);

    const auto res = rfl::avro::read<OuterRecord>(cached_bytes);
    ASSERT_TRUE(res.has_value())
        << "Iteration " << i << ": " << res.error().what();
    EXPECT_EQ(res.value().record_id, input.record_id);
    EXPECT_EQ(res.value().record_name, input.record_name);
    ASSERT_EQ(res.value().items.size(), 2U);
    EXPECT_EQ(res.value().items[0].item_id, input.items[0].item_id);
    EXPECT_DOUBLE_EQ(res.value().items[1].item_score, input.items[1].item_score);
    EXPECT_EQ(res.value().maybe_note, input.maybe_note);
  }

  // Distinct processor set gets its own cached schema.
  const OuterRecord proc_input{
      .record_id = 7,
      .record_name = "camel",
      .items = {InnerRecord{1, 1.5, "x"}},
      .maybe_note = std::string("ok"),
  };
  const auto camel_bytes =
      rfl::avro::write<rfl::SnakeCaseToCamelCase>(proc_input);
  const auto camel_res =
      rfl::avro::read<OuterRecord, rfl::SnakeCaseToCamelCase>(camel_bytes);
  ASSERT_TRUE(camel_res.has_value()) << camel_res.error().what();
  EXPECT_EQ(camel_res.value().record_id, 7);
  EXPECT_EQ(camel_res.value().record_name, "camel");
}

TEST(avro, test_cached_schema_multithreaded) {
  constexpr int kThreads = 4;
  constexpr int kIters = 100;
  std::atomic<int> failures{0};
  std::vector<std::thread> threads;
  threads.reserve(kThreads);

  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([t, &failures]() {
      for (int i = 0; i < kIters; ++i) {
        const OuterRecord input{
            .record_id = t * 1000 + i,
            .record_name = "thread_" + std::to_string(t),
            .items = {InnerRecord{i, static_cast<double>(t), "v"}},
            .maybe_note = std::nullopt,
        };
        const auto bytes = rfl::avro::write(input);
        const auto res = rfl::avro::read<OuterRecord>(bytes);
        if (!res.has_value() || res.value().record_id != input.record_id ||
            res.value().record_name != input.record_name ||
            res.value().items.size() != 1U ||
            res.value().items[0].item_id != i) {
          failures.fetch_add(1, std::memory_order_relaxed);
        }
      }
    });
  }

  for (auto& th : threads) {
    th.join();
  }
  EXPECT_EQ(failures.load(), 0);
}

}  // namespace test_cached_schema
