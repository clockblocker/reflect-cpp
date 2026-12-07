#include "rfl/yaml/Reader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rfl::yaml {

namespace {

size_t hash_mark_pos(const int _pos) noexcept {
  auto x = static_cast<uint32_t>(_pos);
  x ^= x >> 16;
  x *= 0x85ebca6bU;
  x ^= x >> 13;
  x *= 0xc2b2ae35U;
  x ^= x >> 16;
  return static_cast<size_t>(x);
}

// Non-owning LIFO ancestor tracker keyed by YAML::Mark::pos.
//
// Reader::ActiveNodeGuard is private and constructed only on stack-bound
// YAML::Node lvalues (_arr.node_ / _obj.node_) in read_array / read_object,
// so storing const YAML::Node* never dangles and eliminates per-node YAML::Node
// atomic shared_ptr refcount traffic.
//
// - Shallow nesting (< kBucketThreshold) scans inline pointers directly with
//   zero Mark() calls, zero hashing, and one-instruction pop().
// - Depths [kBucketThreshold, kInlineCap] index into a fixed inline Mark::pos
//   bucket table with zero heap allocations.
// - Deeper documents spill to heap vectors that are released immediately when
//   depth unwinds back to 0 (zero unbounded thread_local memory retention).
class ActiveNodeTable {
 public:
  bool push(const YAML::Node& _node) {
    if (!bucketed_) {
      for (size_t i = 0; i < size_; ++i) {
        if (inline_entries_[i].node->is(_node)) {
          return false;
        }
      }
      inline_entries_[size_].node = &_node;
      ++size_;
      if (size_ == kBucketThreshold) {
        enable_buckets();
      }
      return true;
    }

    const int pos = _node.Mark().pos;
    if (pos < 0) {
      for (int idx = unmarked_head_; idx >= 0;) {
        const auto& e = entry_at(static_cast<size_t>(idx));
        if (e.node->is(_node)) {
          return false;
        }
        idx = e.prev;
      }
      if (size_ == kInlineCap && heap_entries_.empty()) {
        spill_to_heap();
      }
      const int new_idx = static_cast<int>(size_);
      append_entry(Entry{&_node, -1, unmarked_head_});
      unmarked_head_ = new_idx;
      return true;
    }

    int* buckets = bucket_data();
    size_t mask = bucket_count() - 1;
    size_t b = hash_mark_pos(pos) & mask;
    for (int idx = buckets[b]; idx >= 0;) {
      const auto& e = entry_at(static_cast<size_t>(idx));
      if (e.pos == pos && e.node->is(_node)) {
        return false;
      }
      idx = e.prev;
    }

    if (size_ == kInlineCap && heap_entries_.empty()) {
      spill_to_heap();
      buckets = heap_buckets_.data();
      mask = heap_buckets_.size() - 1;
      b = hash_mark_pos(pos) & mask;
    } else if (!heap_buckets_.empty() &&
               (size_ + 1) * 2 > heap_buckets_.size()) {
      rehash_heap(heap_buckets_.size() * 2);
      buckets = heap_buckets_.data();
      mask = heap_buckets_.size() - 1;
      b = hash_mark_pos(pos) & mask;
    }

    const int new_idx = static_cast<int>(size_);
    append_entry(Entry{&_node, pos, buckets[b]});
    buckets[b] = new_idx;
    return true;
  }

  void pop() noexcept {
    if (size_ == 0) {
      return;
    }
    --size_;
    if (!bucketed_) {
      return;
    }

    const Entry e = entry_at(size_);
    if (e.pos < 0) {
      unmarked_head_ = e.prev;
    } else {
      int* buckets = bucket_data();
      const size_t mask = bucket_count() - 1;
      buckets[hash_mark_pos(e.pos) & mask] = e.prev;
    }

    if (!heap_entries_.empty()) {
      heap_entries_.pop_back();
    }
    if (size_ == 0) {
      if (!heap_entries_.empty() || heap_entries_.capacity() > 0) {
        std::vector<Entry>().swap(heap_entries_);
      }
      if (!heap_buckets_.empty() || heap_buckets_.capacity() > 0) {
        std::vector<int>().swap(heap_buckets_);
      }
      unmarked_head_ = -1;
      bucketed_ = false;
    }
  }

 private:
  static constexpr size_t kBucketThreshold = 12;
  static constexpr size_t kInlineCap = 64;
  static constexpr size_t kInlineBuckets = 64;

  struct Entry {
    const YAML::Node* node = nullptr;
    int pos = -1;
    int prev = -1;
  };

  Entry& entry_at(const size_t _idx) noexcept {
    return heap_entries_.empty() ? inline_entries_[_idx] : heap_entries_[_idx];
  }

  int* bucket_data() noexcept {
    return heap_buckets_.empty() ? inline_buckets_.data()
                                 : heap_buckets_.data();
  }

  size_t bucket_count() const noexcept {
    return heap_buckets_.empty() ? kInlineBuckets : heap_buckets_.size();
  }

  void append_entry(const Entry& _e) {
    if (heap_entries_.empty()) {
      inline_entries_[size_++] = _e;
    } else {
      heap_entries_.push_back(_e);
      ++size_;
    }
  }

  void enable_buckets() {
    inline_buckets_.fill(-1);
    unmarked_head_ = -1;
    constexpr size_t mask = kInlineBuckets - 1;
    for (size_t i = 0; i < size_; ++i) {
      auto& e = inline_entries_[i];
      const int pos = e.node->Mark().pos;
      e.pos = pos;
      if (pos < 0) {
        e.prev = unmarked_head_;
        unmarked_head_ = static_cast<int>(i);
      } else {
        const size_t b = hash_mark_pos(pos) & mask;
        e.prev = inline_buckets_[b];
        inline_buckets_[b] = static_cast<int>(i);
      }
    }
    bucketed_ = true;
  }

  void spill_to_heap() {
    std::vector<Entry> new_entries;
    new_entries.reserve(kInlineCap * 2);
    new_entries.assign(
        inline_entries_.begin(),
        inline_entries_.begin() + static_cast<std::ptrdiff_t>(size_));
    std::vector<int> new_buckets(kInlineBuckets * 4, -1);
    const size_t mask = new_buckets.size() - 1;
    for (size_t i = 0; i < size_; ++i) {
      auto& e = new_entries[i];
      if (e.pos < 0) {
        continue;
      }
      const size_t b = hash_mark_pos(e.pos) & mask;
      e.prev = new_buckets[b];
      new_buckets[b] = static_cast<int>(i);
    }
    heap_entries_.swap(new_entries);
    heap_buckets_.swap(new_buckets);
  }

  void rehash_heap(const size_t _new_bucket_count) {
    std::vector<int> new_buckets(_new_bucket_count, -1);
    const size_t mask = _new_bucket_count - 1;
    for (size_t i = 0; i < size_; ++i) {
      auto& e = heap_entries_[i];
      if (e.pos < 0) {
        continue;
      }
      const size_t b = hash_mark_pos(e.pos) & mask;
      e.prev = new_buckets[b];
      new_buckets[b] = static_cast<int>(i);
    }
    heap_buckets_.swap(new_buckets);
  }

  std::array<Entry, kInlineCap> inline_entries_{};
  std::array<int, kInlineBuckets> inline_buckets_{};
  std::vector<Entry> heap_entries_;
  std::vector<int> heap_buckets_;
  size_t size_ = 0;
  int unmarked_head_ = -1;
  bool bucketed_ = false;
};

ActiveNodeTable& active_nodes() noexcept {
  static thread_local ActiveNodeTable nodes;
  return nodes;
}

}  // namespace

Reader::ActiveNodeGuard::ActiveNodeGuard(const YAML::Node& _node)
    : is_cycle_(false), pushed_(false) {
  if (!_node.IsDefined()) {
    return;
  }
  if (!active_nodes().push(_node)) {
    is_cycle_ = true;
    return;
  }
  pushed_ = true;
}

Reader::ActiveNodeGuard::~ActiveNodeGuard() {
  if (pushed_) {
    active_nodes().pop();
  }
}

}  // namespace rfl::yaml
