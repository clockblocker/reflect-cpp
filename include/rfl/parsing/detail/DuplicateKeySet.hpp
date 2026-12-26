#ifndef RFL_PARSING_DETAIL_DUPLICATEKEYSET_HPP_
#define RFL_PARSING_DETAIL_DUPLICATEKEYSET_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rfl::parsing::detail {

/// Lightweight duplicate-key tracker with zero `<unordered_set>` header
/// dependency: linear scan for small objects (<= 16 keys), promoting to a
/// power-of-two open-addressed FNV-1a index table over owned keys for larger
/// objects with heterogeneous `std::string_view` lookup (zero temporary
/// `std::string` allocations on hits).
struct DuplicateKeySet {
  static constexpr std::size_t kSmallLimit = 16U;

  std::vector<std::string> keys;
  std::vector<std::uint32_t> buckets;  // 0 = empty, else index + 1

  static std::uint64_t hash_sv(const std::string_view _sv) noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    for (const unsigned char c : _sv) {
      h ^= static_cast<std::uint64_t>(c);
      h *= 1099511628211ULL;
    }
    return h;
  }

  void rehash(const std::size_t _cap) {
    buckets.assign(_cap, 0U);
    const std::size_t mask = _cap - 1U;
    for (std::size_t i = 0U; i < keys.size(); ++i) {
      std::size_t slot = static_cast<std::size_t>(hash_sv(keys[i])) & mask;
      while (buckets[slot] != 0U) {
        slot = (slot + 1U) & mask;
      }
      buckets[slot] = static_cast<std::uint32_t>(i + 1U);
    }
  }

  /// Inserts `_key` if not yet seen. Returns `true` when inserted (new key),
  /// `false` if `_key` was already present (duplicate).
  bool insert(const std::string_view _key) {
    if (buckets.empty()) {
      for (const auto& existing : keys) {
        if (existing == _key) return false;
      }
      keys.emplace_back(_key);
      if (keys.size() > kSmallLimit) {
        rehash(64U);
      }
      return true;
    }
    if ((keys.size() + 1U) * 2U > buckets.size()) {
      rehash(buckets.size() * 2U);
    }
    const std::size_t mask = buckets.size() - 1U;
    std::size_t slot = static_cast<std::size_t>(hash_sv(_key)) & mask;
    while (buckets[slot] != 0U) {
      if (keys[buckets[slot] - 1U] == _key) {
        return false;
      }
      slot = (slot + 1U) & mask;
    }
    keys.emplace_back(_key);
    buckets[slot] = static_cast<std::uint32_t>(keys.size());
    return true;
  }
};

}  // namespace rfl::parsing::detail

#endif  // RFL_PARSING_DETAIL_DUPLICATEKEYSET_HPP_
