#include "rfl/yaml/Reader.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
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

// Thread-local set of active ancestor YAML nodes keyed by Mark().pos.
// Parsed nodes carry distinct byte offsets (pos >= 0), giving O(1) amortized
// cycle checks with zero per-node heap allocations once warmed up.
// Programmatically constructed nodes have Mark::null_mark() (pos == -1) and
// fall back to an unmarked stack, preserving identical cycle-detection
// semantics.
//
// Note: YAML::Node::operator= mutates the underlying graph when the LHS owns a
// node; all slot rebinds and clears therefore use YAML::Node::reset().
class ActiveNodeSet {
 public:
  bool push(const YAML::Node& _node, const int _pos) {
    if (_pos < 0) {
      for (const auto& active : unmarked_) {
        if (active.is(_node)) {
          return false;
        }
      }
      unmarked_.push_back(_node);
      return true;
    }

    if (capacity_ == 0) {
      rehash(16);
    }

    size_t mask = capacity_ - 1;
    size_t idx = hash_mark_pos(_pos) & mask;
    while (slots_[idx].occupied) {
      if (slots_[idx].pos == _pos) {
        if (slots_[idx].first.is(_node)) {
          return false;
        }
        for (const auto& active : slots_[idx].overflow) {
          if (active.is(_node)) {
            return false;
          }
        }
        slots_[idx].overflow.push_back(_node);
        return true;
      }
      idx = (idx + 1) & mask;
    }

    if ((occupied_ + 1) * 2 > capacity_) {
      rehash(capacity_ * 2);
      mask = capacity_ - 1;
      idx = hash_mark_pos(_pos) & mask;
      while (slots_[idx].occupied) {
        idx = (idx + 1) & mask;
      }
    }

    slots_[idx].pos = _pos;
    slots_[idx].occupied = true;
    slots_[idx].first.reset(_node);
    ++occupied_;
    return true;
  }

  void pop(const int _pos) noexcept {
    if (_pos < 0) {
      if (!unmarked_.empty()) {
        unmarked_.pop_back();
      }
      return;
    }

    if (capacity_ == 0) {
      return;
    }

    const size_t mask = capacity_ - 1;
    size_t idx = hash_mark_pos(_pos) & mask;
    while (slots_[idx].occupied) {
      if (slots_[idx].pos == _pos) {
        if (!slots_[idx].overflow.empty()) {
          slots_[idx].overflow.pop_back();
        } else {
          erase_slot(idx);
        }
        return;
      }
      idx = (idx + 1) & mask;
    }
  }

 private:
  struct Slot {
    Slot() = default;
    Slot(const Slot&) = delete;
    Slot& operator=(const Slot&) = delete;
    Slot(Slot&&) = delete;
    Slot& operator=(Slot&&) = delete;

    void move_from(Slot& _other) noexcept {
      pos = _other.pos;
      occupied = true;
      first.reset(_other.first);
      overflow = std::move(_other.overflow);
    }

    void clear() noexcept {
      first.reset();
      if (overflow.capacity() > 0) {
        std::vector<YAML::Node>().swap(overflow);
      }
      pos = 0;
      occupied = false;
    }

    int pos = 0;
    bool occupied = false;
    YAML::Node first;
    std::vector<YAML::Node> overflow;
  };

  void rehash(const size_t _new_cap) {
    auto new_slots = std::make_unique<Slot[]>(_new_cap);
    const size_t new_mask = _new_cap - 1;
    for (size_t i = 0; i < capacity_; ++i) {
      auto& slot = slots_[i];
      if (!slot.occupied) {
        continue;
      }
      size_t idx = hash_mark_pos(slot.pos) & new_mask;
      while (new_slots[idx].occupied) {
        idx = (idx + 1) & new_mask;
      }
      new_slots[idx].move_from(slot);
      slot.clear();
    }
    slots_ = std::move(new_slots);
    capacity_ = _new_cap;
  }

  void erase_slot(size_t _hole) noexcept {
    const size_t mask = capacity_ - 1;
    size_t curr = (_hole + 1) & mask;
    while (slots_[curr].occupied) {
      const size_t natural = hash_mark_pos(slots_[curr].pos) & mask;
      if (((_hole - natural) & mask) < ((curr - natural) & mask)) {
        slots_[_hole].move_from(slots_[curr]);
        _hole = curr;
      }
      curr = (curr + 1) & mask;
    }
    slots_[_hole].clear();
    --occupied_;
  }

  std::unique_ptr<Slot[]> slots_;
  size_t capacity_ = 0;
  size_t occupied_ = 0;
  std::vector<YAML::Node> unmarked_;
};

ActiveNodeSet& active_nodes() noexcept {
  static thread_local ActiveNodeSet nodes;
  return nodes;
}

}  // namespace

Reader::ActiveNodeGuard::ActiveNodeGuard(const YAML::Node& _node)
    : mark_pos_(-1), is_cycle_(false), pushed_(false) {
  if (!_node.IsDefined()) {
    return;
  }
  mark_pos_ = _node.Mark().pos;
  if (!active_nodes().push(_node, mark_pos_)) {
    is_cycle_ = true;
    return;
  }
  pushed_ = true;
}

Reader::ActiveNodeGuard::~ActiveNodeGuard() {
  if (pushed_) {
    active_nodes().pop(mark_pos_);
  }
}

}  // namespace rfl::yaml
