#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <deque>
#include <forward_list>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/MapReader.hpp>
#include <rfl/parsing/VectorReader.hpp>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace test_containers_r1_155 {

struct LiveItem {
  int id;
  double score;
  std::string name;
  std::vector<int> tags;

  bool operator==(const LiveItem&) const = default;
};

static_assert(
    rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, LiveItem,
                         rfl::Processors<>>::supports_read_into());

struct NoDefaultValue {
  struct ReflectionType {
    int code;
  };
  int code;

  explicit NoDefaultValue(const ReflectionType& r) : code(r.code) {}
  ReflectionType reflection() const { return ReflectionType{code}; }
  bool operator==(const NoDefaultValue&) const = default;
};

static_assert(!std::is_default_constructible_v<NoDefaultValue>);

inline unsigned char ascii_lower(const char c) noexcept {
  return static_cast<unsigned char>(
      std::tolower(static_cast<unsigned char>(c)));
}

struct CaseInsensitiveLess {
  bool operator()(const std::string& a, const std::string& b) const noexcept {
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
      const unsigned char ca = ascii_lower(a[i]);
      const unsigned char cb = ascii_lower(b[i]);
      if (ca != cb) return ca < cb;
    }
    return a.size() < b.size();
  }
};

struct TransparentCaseInsensitiveLess {
  using is_transparent = void;

  bool operator()(const std::string_view a,
                  const std::string_view b) const noexcept {
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
      const unsigned char ca = ascii_lower(a[i]);
      const unsigned char cb = ascii_lower(b[i]);
      if (ca != cb) return ca < cb;
    }
    return a.size() < b.size();
  }
};

struct CaseInsensitiveHash {
  std::size_t operator()(const std::string& s) const noexcept {
    std::size_t h = 14695981039346656037ULL;
    for (const char c : s) {
      h ^= static_cast<std::size_t>(ascii_lower(c));
      h *= 1099511628211ULL;
    }
    return h;
  }
};

struct CaseInsensitiveEqual {
  bool operator()(const std::string& a, const std::string& b) const noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
    }
    return true;
  }
};

// Intentionally NOT `noexcept`: libstdc++ disables per-node hash caching
// (`__cache_default<std::string, H> == false`) for custom `noexcept` hashers
// because `__is_fast_hash<H>` defaults to `true` (unlike `std::hash<std::string>`,
// which specializes `__is_fast_hash` to `false_type`), causing libstdc++'s
// `_Hashtable` to re-hash existing nodes during `_M_insert_bucket_begin`,
// `_M_find_before_node`, and move-construction (`_M_update_bbegin`).
// Leaving `operator()` non-`noexcept` enables per-node hash caching matching
// `std::hash<std::string>`, so `calls` measures exact `MapReader` probes.
struct CountingStringHash {
  static inline std::size_t calls = 0;
  std::size_t operator()(const std::string& s) const {
    ++calls;
    return std::hash<std::string>{}(s);
  }
};

struct TransparentStringHash {
  using is_transparent = void;
  std::size_t operator()(const std::string_view sv) const noexcept {
    return std::hash<std::string_view>{}(sv);
  }
  std::size_t operator()(const std::string& s) const noexcept {
    return std::hash<std::string_view>{}(s);
  }
};

// Compile-time proof of the MapReader NoDuplicateKeys elision invariant (#155):
// elision is restricted STRICTLY to std::string keys with standard exact
// ordering/equality (std::less<std::string>, std::less<>,
// std::equal_to<std::string>, std::equal_to<>).
template <class MapT, class... Ps>
using JsonMapReader =
    rfl::parsing::MapReader<rfl::json::Reader, rfl::json::Writer, MapT,
                            rfl::Processors<Ps...>>;

static_assert(
    JsonMapReader<std::map<std::string, int>,
                  rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    JsonMapReader<std::map<std::string, int, std::less<>>,
                  rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    JsonMapReader<std::unordered_map<std::string, int>,
                  rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    JsonMapReader<std::unordered_map<std::string, int, TransparentStringHash,
                                     std::equal_to<>>,
                  rfl::NoDuplicateKeys>::elides_duplicate_key_check);

// Must NOT elide without NoDuplicateKeys, on custom comparators/equalities,
// on non-standard comparators (std::greater), or on non-std::string keys.
static_assert(
    !JsonMapReader<std::map<std::string, int>>::elides_duplicate_key_check);
static_assert(
    !JsonMapReader<std::unordered_map<std::string, int>>::
        elides_duplicate_key_check);
static_assert(
    !JsonMapReader<std::map<std::string, int, CaseInsensitiveLess>,
                   rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    !JsonMapReader<std::map<std::string, int, TransparentCaseInsensitiveLess>,
                   rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    !JsonMapReader<std::unordered_map<std::string, int, CaseInsensitiveHash,
                                      CaseInsensitiveEqual>,
                   rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    !JsonMapReader<std::map<std::string, int, std::greater<std::string>>,
                   rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    !JsonMapReader<std::map<int, int>,
                   rfl::NoDuplicateKeys>::elides_duplicate_key_check);
static_assert(
    !JsonMapReader<std::unordered_map<int, int>,
                   rfl::NoDuplicateKeys>::elides_duplicate_key_check);

TEST(json, test_containers_r1_155_map_custom_comparator_no_elision) {
  // Raw-unique JSON keys "Alpha" and "alpha" pass NoDuplicateKeys raw check,
  // but collide under case-insensitive comparators/equalities.
  // Because elision MUST NOT trigger on custom comparators, the second entry's
  // invalid value ("not_an_int" / "not_an_object") is skipped and the first
  // value wins.
  using CiMap = std::map<std::string, int, CaseInsensitiveLess>;
  using TransparentCiMap =
      std::map<std::string, int, TransparentCaseInsensitiveLess>;
  using CiUnordered = std::unordered_map<std::string, int, CaseInsensitiveHash,
                                         CaseInsensitiveEqual>;
  using CiUnorderedLive =
      std::unordered_map<std::string, LiveItem, CaseInsensitiveHash,
                         CaseInsensitiveEqual>;

  // 1. std::map with non-transparent case-insensitive comparator + NoDuplicateKeys.
  {
    const auto res =
        rfl::json::read<CiMap, rfl::NoDuplicateKeys>(R"({"Alpha":1,"alpha":2})");
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 1U);
    EXPECT_EQ(res->at("ALPHA"), 1);

    const auto res_invalid_dup = rfl::json::read<CiMap, rfl::NoDuplicateKeys>(
        R"({"Alpha":1,"alpha":"not_an_int"})");
    ASSERT_TRUE(res_invalid_dup) << res_invalid_dup.error().what();
    ASSERT_EQ(res_invalid_dup->size(), 1U);
    EXPECT_EQ(res_invalid_dup->at("alpha"), 1);

    // Exact raw duplicate STILL fails under NoDuplicateKeys.
    const auto res_raw_dup = rfl::json::read<CiMap, rfl::NoDuplicateKeys>(
        R"({"Alpha":1,"Alpha":2})");
    EXPECT_FALSE(res_raw_dup);
  }

  // 2. std::map with transparent case-insensitive comparator + NoDuplicateKeys.
  {
    const auto res = rfl::json::read<TransparentCiMap, rfl::NoDuplicateKeys>(
        R"({"Alpha":7,"alpha":"not_an_int"})");
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 1U);
    EXPECT_EQ(res->find("ALPHA")->second, 7);
  }

  // 3. std::unordered_map with custom CaseInsensitiveEqual + NoDuplicateKeys.
  {
    const auto res = rfl::json::read<CiUnordered, rfl::NoDuplicateKeys>(
        R"({"Alpha":11,"alpha":"not_an_int"})");
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 1U);
    EXPECT_EQ(res->at("ALPHA"), 11);

    const auto res_live =
        rfl::json::read<CiUnorderedLive, rfl::NoDuplicateKeys>(
            R"({"Alpha":{"id":5,"score":2.5,"name":"ok","tags":[1,2]},"alpha":"not_an_object"})");
    ASSERT_TRUE(res_live) << res_live.error().what();
    ASSERT_EQ(res_live->size(), 1U);
    EXPECT_EQ(res_live->at("alpha"), (LiveItem{5, 2.5, "ok", {1, 2}}));
  }

  // 4. Normalized numeric keys ("1" vs "+1") under NoDuplicateKeys must NOT
  //    elide duplicate checking either.
  {
    const auto res_ord =
        rfl::json::read<std::map<int, int>, rfl::NoDuplicateKeys>(
            R"({"1":10,"+1":"not_an_int"})");
    ASSERT_TRUE(res_ord) << res_ord.error().what();
    ASSERT_EQ(res_ord->size(), 1U);
    EXPECT_EQ(res_ord->at(1), 10);

    const auto res_unord =
        rfl::json::read<std::unordered_map<int, int>, rfl::NoDuplicateKeys>(
            R"({"1":10,"+1":"not_an_int"})");
    ASSERT_TRUE(res_unord) << res_unord.error().what();
    ASSERT_EQ(res_unord->size(), 1U);
    EXPECT_EQ(res_unord->at(1), 10);
  }

  // 5. Standard exact std::string maps WITH NoDuplicateKeys accept distinct
  //    case keys and reject exact duplicates.
  {
    const auto res_std =
        rfl::json::read<std::unordered_map<std::string, int>,
                        rfl::NoDuplicateKeys>(R"({"Alpha":1,"alpha":2})");
    ASSERT_TRUE(res_std) << res_std.error().what();
    ASSERT_EQ(res_std->size(), 2U);
    EXPECT_EQ(res_std->at("Alpha"), 1);
    EXPECT_EQ(res_std->at("alpha"), 2);

    const auto res_dup =
        rfl::json::read<std::unordered_map<std::string, int>,
                        rfl::NoDuplicateKeys>(R"({"Alpha":1,"Alpha":2})");
    EXPECT_FALSE(res_dup);
  }
}

TEST(json, test_containers_r1_155_object_cursor_size_map_reserve_and_single_probe) {
  // 1. ObjectCursor::size() reports exact Pass-1 entry count.
  {
    rfl::json::detail::BoundaryBuf bounds;
    const auto tok =
        rfl::json::detail::scan(R"({"a":1,"b":2,"c":3})", bounds);
    ASSERT_TRUE(tok) << tok.error().what();
    rfl::json::detail::ObjectCursor cur(*tok);
    EXPECT_EQ(cur.size(), 3U);

    rfl::json::detail::BoundaryBuf empty_bounds;
    const auto empty_tok = rfl::json::detail::scan("{}", empty_bounds);
    ASSERT_TRUE(empty_tok);
    rfl::json::detail::ObjectCursor empty_cur(*empty_tok);
    EXPECT_EQ(empty_cur.size(), 0U);
  }

  // 2. Single-probe hash count + upfront reserve (no rehash hash calls!).
  {
    constexpr std::size_t kEntries = 256U;
    std::string payload = "{";
    for (std::size_t i = 0; i < kEntries; ++i) {
      if (i > 0) payload += ",";
      payload += "\"k_" + std::to_string(i) + "\":" + std::to_string(i);
    }
    payload += "}";

    using CountingMap =
        std::unordered_map<std::string, int, CountingStringHash>;
    CountingStringHash::calls = 0;
    const auto res = rfl::json::read<CountingMap>(payload);
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), kEntries);
    // Upfront reserve avoids rehash-triggered re-hashing, and try_emplace
    // performs 1 hash probe per entry instead of 2 (find + emplace).
    EXPECT_GE(res->bucket_count(), kEntries);
    EXPECT_EQ(CountingStringHash::calls, kEntries);
    EXPECT_EQ(res->at("k_0"), 0);
    EXPECT_EQ(res->at("k_255"), 255);

    // Duplicate key skips parsing invalid second value in 1 hash probe per
    // input entry (2 total, not 3 or 4).
    CountingStringHash::calls = 0;
    const auto dup = rfl::json::read<CountingMap>(R"({"a":1,"a":"ignored"})");
    ASSERT_TRUE(dup) << dup.error().what();
    ASSERT_EQ(dup->size(), 1U);
    EXPECT_EQ(CountingStringHash::calls, 2U);
    EXPECT_EQ(dup->at("a"), 1);
  }

  // 3. Single-probe + read_into on live aggregate values & rollback on error.
  {
    using CountingLiveMap =
        std::unordered_map<std::string, LiveItem, CountingStringHash>;
    const std::string ok_json =
        R"({"x":{"id":1,"score":1.5,"name":"one","tags":[1,2]},"y":{"id":2,"score":2.5,"name":"two","tags":[3]}})";
    CountingStringHash::calls = 0;
    const auto res = rfl::json::read<CountingLiveMap>(ok_json);
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 2U);
    EXPECT_EQ(CountingStringHash::calls, 2U);
    EXPECT_EQ(res->at("x"), (LiveItem{1, 1.5, "one", {1, 2}}));
    EXPECT_EQ(res->at("y"), (LiveItem{2, 2.5, "two", {3}}));

    // Error in value must roll back cleanly via EraseGuard (no leaked key).
    {
      CountingLiveMap partial_map;
      rfl::parsing::FieldErrors<rfl::Processors<>> errs;
      const rfl::json::Reader reader;
      const rfl::parsing::MapReader<rfl::json::Reader, rfl::json::Writer,
                                    CountingLiveMap, rfl::Processors<>>
          map_reader(&reader, &partial_map, &errs);
      rfl::json::detail::BoundaryBuf bounds;
      const auto tok = rfl::json::detail::scan(
          R"({"x":{"id":1,"score":1.5,"name":"one","tags":[1]},"bad":{"id":"oops","score":0.0,"name":"b","tags":[]}})",
          bounds);
      ASSERT_TRUE(tok);
      const auto obj = reader.to_object(*tok);
      ASSERT_TRUE(obj);
      EXPECT_FALSE(reader.read_object(map_reader, *obj).has_value());
      EXPECT_EQ(partial_map.size(), 1U);
      EXPECT_EQ(partial_map.count("x"), 1U);
      EXPECT_EQ(partial_map.count("bad"), 0U);
      EXPECT_EQ(errs.size(), 1U);
    }
  }

  // 4. std::map with std::less<> (transparent lower_bound + emplace_hint) and
  //    non-default-constructible values on std::unordered_map.
  {
    using TransMap = std::map<std::string, LiveItem, std::less<>>;
    const auto res = rfl::json::read<TransMap>(
        R"({"b":{"id":2,"score":2.0,"name":"b","tags":[]},"a":{"id":1,"score":1.0,"name":"a","tags":[9]},"b":"ignored_dup"})");
    ASSERT_TRUE(res) << res.error().what();
    ASSERT_EQ(res->size(), 2U);
    EXPECT_EQ(res->at("a"), (LiveItem{1, 1.0, "a", {9}}));
    EXPECT_EQ(res->at("b"), (LiveItem{2, 2.0, "b", {}}));

    using NoDefMap = std::unordered_map<std::string, NoDefaultValue>;
    const auto nd = rfl::json::read<NoDefMap>(
        R"({"first":{"code":42},"first":"ignored_dup","second":{"code":99}})");
    ASSERT_TRUE(nd) << nd.error().what();
    ASSERT_EQ(nd->size(), 2U);
    EXPECT_EQ(nd->at("first").code, 42);
    EXPECT_EQ(nd->at("second").code, 99);
  }

  // 5. rfl::Object<int> and MapReader::reserve excessive-size error handling.
  {
    const auto obj = rfl::json::read<rfl::Object<int>>(
        R"({"z":3,"a":1,"m":2})");
    ASSERT_TRUE(obj) << obj.error().what();
    ASSERT_EQ(obj->size(), 3U);
    EXPECT_EQ(obj->at("z"), 3);
    EXPECT_EQ(obj->at("a"), 1);
    EXPECT_EQ(obj->at("m"), 2);

    rfl::Object<int> o;
    rfl::parsing::FieldErrors<rfl::Processors<>> errs;
    const rfl::json::Reader reader;
    const rfl::parsing::MapReader<rfl::json::Reader, rfl::json::Writer,
                                  rfl::Object<int>, rfl::Processors<>>
        map_reader(&reader, &o, &errs);
    const auto reserve_err =
        map_reader.reserve(std::numeric_limits<std::size_t>::max());
    EXPECT_TRUE(reserve_err.has_value());
    EXPECT_TRUE(o.empty());
  }
}

TEST(json, test_containers_r1_155_vector_reader_reserve_emplace_and_rollback) {
  // 1. Live aggregate vector/deque/list read_into_lazy + upfront reserve.
  {
    constexpr std::size_t kCount = 128U;
    std::string arr = "[";
    for (std::size_t i = 0; i < kCount; ++i) {
      if (i > 0) arr += ",";
      arr += "{\"id\":" + std::to_string(i) + ",\"score\":" +
             std::to_string(static_cast<double>(i) + 0.25) + ",\"name\":\"n" +
             std::to_string(i) + "\",\"tags\":[" + std::to_string(i) + "]}";
    }
    arr += "]";

    const auto vec = rfl::json::read<std::vector<LiveItem>>(arr);
    ASSERT_TRUE(vec) << vec.error().what();
    ASSERT_EQ(vec->size(), kCount);
    EXPECT_GE(vec->capacity(), kCount);
    EXPECT_EQ((*vec)[0], (LiveItem{0, 0.25, "n0", {0}}));
    EXPECT_EQ((*vec)[kCount - 1],
              (LiveItem{static_cast<int>(kCount - 1),
                        static_cast<double>(kCount - 1) + 0.25,
                        "n" + std::to_string(kCount - 1),
                        {static_cast<int>(kCount - 1)}}));

    const auto deq = rfl::json::read<std::deque<LiveItem>>(arr);
    ASSERT_TRUE(deq) << deq.error().what();
    EXPECT_EQ(deq->size(), kCount);

    const auto lst = rfl::json::read<std::list<LiveItem>>(arr);
    ASSERT_TRUE(lst) << lst.error().what();
    EXPECT_EQ(lst->size(), kCount);
  }

  // 2. Error index reporting after pop_back() rollback on LiveItem and
  //    std::string vectors.
  {
    const auto bad_live = rfl::json::read<std::vector<LiveItem>>(
        R"([{"id":0,"score":0.0,"name":"ok","tags":[]},{"id":"bad","score":1.0,"name":"x","tags":[]}])");
    ASSERT_FALSE(bad_live);
    // Element index must be 1 (not 2!) after pop_back() rollback.
    const auto bad_live_details = bad_live.error().details();
    ASSERT_EQ(bad_live_details.size(), 1U);
    ASSERT_EQ(bad_live_details[0].path.size(), 2U);
    EXPECT_EQ(bad_live_details[0].path[0],
              rfl::ErrorDetail::PathSegment{std::size_t{1}});
    EXPECT_EQ(bad_live_details[0].path[1],
              rfl::ErrorDetail::PathSegment{std::string("id")});

    const auto wrong_kind = rfl::json::read<std::vector<LiveItem>>(
        R"([{"id":0,"score":0.0,"name":"ok","tags":[]},123])");
    ASSERT_FALSE(wrong_kind);
    const auto wrong_kind_details = wrong_kind.error().details();
    ASSERT_EQ(wrong_kind_details.size(), 1U);
    ASSERT_EQ(wrong_kind_details[0].path.size(), 1U);
    EXPECT_EQ(wrong_kind_details[0].path[0],
              rfl::ErrorDetail::PathSegment{std::size_t{1}});

    const auto bad_str =
        rfl::json::read<std::vector<std::string>>(R"(["ok","still_ok",42])");
    ASSERT_FALSE(bad_str);
    const auto bad_str_details = bad_str.error().details();
    ASSERT_EQ(bad_str_details.size(), 1U);
    ASSERT_EQ(bad_str_details[0].path.size(), 1U);
    EXPECT_EQ(bad_str_details[0].path[0],
              rfl::ErrorDetail::PathSegment{std::size_t{2}});

    // Direct VectorReader rollback verification: failed emplace pops back.
    std::vector<std::string> partial_strs;
    const rfl::json::Reader reader;
    const rfl::parsing::VectorReader<rfl::json::Reader, rfl::json::Writer,
                                     std::vector<std::string>,
                                     rfl::Processors<>>
        vr(&reader, &partial_strs);
    rfl::json::detail::BoundaryBuf bounds;
    const auto tok = rfl::json::detail::scan(R"(["first",42])", bounds);
    ASSERT_TRUE(tok);
    const auto arr = reader.to_array(*tok);
    ASSERT_TRUE(arr);
    const auto err = reader.read_array(vr, *arr);
    ASSERT_TRUE(err.has_value());
    ASSERT_EQ(partial_strs.size(), 1U);
    EXPECT_EQ(partial_strs[0], "first");
  }

  // 3. Direct basic-type reads including std::vector<bool> proxy safety,
  //    escaped strings, doubles, and sets.
  {
    const auto bools =
        rfl::json::read<std::vector<bool>>("[true,false,true,true]");
    ASSERT_TRUE(bools) << bools.error().what();
    EXPECT_EQ(*bools, (std::vector<bool>{true, false, true, true}));

    const auto strs = rfl::json::read<std::vector<std::string>>(
        R"(["plain","line1\nline2","quote\"here"])");
    ASSERT_TRUE(strs) << strs.error().what();
    EXPECT_EQ(*strs,
              (std::vector<std::string>{"plain", "line1\nline2",
                                        "quote\"here"}));

    const auto dbl = rfl::json::read<std::vector<double>>("[1.5,-2.25,0,3e2]");
    ASSERT_TRUE(dbl) << dbl.error().what();
    EXPECT_EQ(*dbl, (std::vector<double>{1.5, -2.25, 0.0, 300.0}));

    const auto s = rfl::json::read<std::set<int>>("[3,1,2,1]");
    ASSERT_TRUE(s) << s.error().what();
    EXPECT_EQ(*s, (std::set<int>{1, 2, 3}));

    const auto us =
        rfl::json::read<std::unordered_set<std::string>>(R"(["a","b","a"])");
    ASSERT_TRUE(us) << us.error().what();
    EXPECT_EQ(us->size(), 2U);
  }
}

TEST(json, test_containers_r1_155_vector_parser_write_sized_and_unsized) {
  // Sized non-random-access containers use O(1) .size() (#155 / F-16).
  const std::list<int> lst{10, 20, 30};
  EXPECT_EQ(rfl::json::write(lst), "[10,20,30]");

  const std::set<int> ordered_set{3, 1, 2};
  EXPECT_EQ(rfl::json::write(ordered_set), "[1,2,3]");

  const std::multiset<int> mset{2, 1, 2};
  EXPECT_EQ(rfl::json::write(mset), "[1,2,2]");

  const std::unordered_set<int> uset{7};
  EXPECT_EQ(rfl::json::write(uset), "[7]");

  const std::multimap<int, std::string> mmap{{1, "a"}, {1, "b"}};
  EXPECT_EQ(rfl::json::write(mmap), R"([[1,"a"],[1,"b"]])");

  // Unsized container (std::forward_list lacks .size()) falls back cleanly to
  // std::distance.
  const std::forward_list<int> flist{4, 5, 6};
  EXPECT_EQ(rfl::json::write(flist), "[4,5,6]");
  const auto flist_rt = rfl::json::read<std::forward_list<int>>("[4,5,6]");
  ASSERT_TRUE(flist_rt) << flist_rt.error().what();
  EXPECT_EQ(*flist_rt, flist);
}

}  // namespace test_containers_r1_155
