#include <gtest/gtest.h>

#include <atomic>
#include <rfl.hpp>
#include <string>
#include <thread>
#include <vector>

namespace test_object_hash_index {

TEST(generic, concurrent_object_hash_index) {
  for (int sz : {8, 11, 32, 100}) {
    rfl::Object<int> obj;
    for (int i = 0; i < sz; ++i) {
      obj.insert("key_prefix_long_name_" + std::to_string(i), i * 10);
    }
    obj.insert(std::string("key_prefix_long_name_0"), 9999);

    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
      threads.emplace_back([&, t]() {
        while (!go.load(std::memory_order_acquire)) {
        }
        for (int iter = 0; iter < 100; ++iter) {
          for (int i = 0; i < sz; ++i) {
            const std::string k = "key_prefix_long_name_" + std::to_string(i);
            const int* p = obj.find_ptr(k);
            ASSERT_NE(p, nullptr);
            EXPECT_EQ(*p, i * 10);
            if (i == 0) {
              EXPECT_EQ(obj.count(k), 2u);
            } else if ((i + t) % 7 == 0) {
              EXPECT_EQ(obj.count(k), 1u);
            }
          }
          EXPECT_EQ(obj.find_ptr("missing_short"), nullptr);
          EXPECT_EQ(obj.count("missing_short"), 0u);
          auto g_short = obj.get("missing_short");
          ASSERT_FALSE(g_short.has_value());
          EXPECT_EQ(g_short.error().what(),
                    "Key named 'missing_short' not found.");
          ASSERT_EQ(g_short.error().details().size(), 1u);
          EXPECT_TRUE(g_short.error().details()[0].path.empty());

          EXPECT_EQ(obj.find_ptr("definitely_missing_very_long_key_name"),
                    nullptr);
          EXPECT_EQ(obj.count("definitely_missing_very_long_key_name"), 0u);
          auto g_long = obj.get("definitely_missing_very_long_key_name");
          ASSERT_FALSE(g_long.has_value());
          EXPECT_EQ(
              g_long.error().what(),
              "Key named 'definitely_missing_very_long_key_name' not found.");
        }
      });
    }
    go.store(true, std::memory_order_release);
    for (auto& th : threads) th.join();
  }
}

TEST(generic, mutable_iterator_key_rename_keeps_lookups_consistent) {
  rfl::Object<int> obj;
  for (int i = 0; i < 12; ++i) {
    obj.insert(std::to_string(i), i * 10);
  }
  auto it = obj.begin();
  EXPECT_EQ(obj.count("0"), 1u);
  it->first = "renamed";
  EXPECT_EQ(obj.count("0"), 0u);
  EXPECT_EQ(obj.count("renamed"), 1u);
  EXPECT_EQ(obj.at("renamed"), 0);
  EXPECT_EQ(obj["renamed"], 0);
  obj["renamed"] = 42;
  EXPECT_EQ(obj.size(), 12u);
  EXPECT_EQ(obj.count("renamed"), 1u);
  EXPECT_EQ(obj.at("renamed"), 42);

  // Move-constructed object also respects previously escaped iterator.
  auto it2 = obj.begin();
  rfl::Object<int> moved = std::move(obj);
  it2->first = "moved_renamed";
  EXPECT_EQ(moved.count("renamed"), 0u);
  EXPECT_EQ(moved.count("moved_renamed"), 1u);
  EXPECT_EQ(moved.at("moved_renamed"), 42);

  // Clearing re-enables lazy index cleanly.
  moved.clear();
  for (int i = 0; i < 12; ++i) {
    moved.insert("k" + std::to_string(i), int(i));
  }
  EXPECT_EQ(moved.count("k5"), 1u);
  EXPECT_EQ(moved.at("k5"), 5);
}

}  // namespace test_object_hash_index
