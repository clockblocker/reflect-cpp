#ifndef RFL_PARSING_FIND_FIELD_INDEX_HPP_
#define RFL_PARSING_FIND_FIELD_INDEX_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <type_traits>

#include "../Literal.hpp"
#include "../internal/StringLiteral.hpp"
#include "../internal/always_inline.hpp"

namespace rfl::parsing {

struct FieldNameEntry {
  std::string_view name;
  int field_idx;
};

struct FieldNameHashSlot {
  std::uint32_t hash = 0;
  int field_idx = -1;
};

constexpr std::uint32_t read_field_u32_le(const char* _p) noexcept {
  if (std::is_constant_evaluated()) {
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[0]))) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[2])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(_p[3])) << 24);
  }
  std::uint32_t v = 0;
  std::memcpy(&v, _p, 4);
  if constexpr (std::endian::native == std::endian::big) {
    v = ((v & 0x000000FFU) << 24) | ((v & 0x0000FF00U) << 8) |
        ((v & 0x00FF0000U) >> 8) | ((v & 0xFF000000U) >> 24);
  }
  return v;
}

constexpr std::uint64_t read_field_u64_le(const char* _p) noexcept {
  if (std::is_constant_evaluated()) {
    return (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[0]))) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[1])) << 8) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[2])) << 16) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[3])) << 24) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[4])) << 32) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[5])) << 40) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[6])) << 48) |
           (static_cast<std::uint64_t>(static_cast<unsigned char>(_p[7])) << 56);
  }
  std::uint64_t v = 0;
  std::memcpy(&v, _p, 8);
  if constexpr (std::endian::native == std::endian::big) {
    v = ((v & 0x00000000000000FFULL) << 56) |
        ((v & 0x000000000000FF00ULL) << 40) |
        ((v & 0x0000000000FF0000ULL) << 24) |
        ((v & 0x00000000FF000000ULL) << 8) |
        ((v & 0x000000FF00000000ULL) >> 8) |
        ((v & 0x0000FF0000000000ULL) >> 24) |
        ((v & 0x00FF000000000000ULL) >> 40) |
        ((v & 0xFF00000000000000ULL) >> 56);
  }
  return v;
}

constexpr std::uint32_t field_name_hash(const std::string_view _s) noexcept {
  constexpr std::uint64_t kMul = 0x9E3779B97F4A7C15ULL;
  const std::size_t n = _s.size();
  std::uint64_t h = static_cast<std::uint64_t>(n) * kMul;
  const char* p = _s.data();
  if (n >= 8) {
    if (n <= 16) {
      const std::uint64_t a = read_field_u64_le(p);
      const std::uint64_t b = read_field_u64_le(p + n - 8);
      h ^= a;
      h *= kMul;
      h ^= (h >> 32) ^ b;
      h *= kMul;
    } else {
      std::size_t i = 0;
      for (; i + 8 <= n; i += 8) {
        h ^= read_field_u64_le(p + i);
        h *= kMul;
        h ^= (h >> 32);
      }
      h ^= read_field_u64_le(p + n - 8);
      h *= kMul;
    }
  } else if (n >= 4) {
    const std::uint64_t a = read_field_u32_le(p);
    const std::uint64_t b = read_field_u32_le(p + n - 4);
    h ^= a | (b << 32);
    h *= kMul;
  } else if (n > 0) {
    const std::uint64_t a =
        static_cast<std::uint64_t>(static_cast<unsigned char>(p[0])) |
        (static_cast<std::uint64_t>(static_cast<unsigned char>(p[n >> 1]))
         << 8) |
        (static_cast<std::uint64_t>(static_cast<unsigned char>(p[n - 1]))
         << 16);
    h ^= a;
    h *= kMul;
  }
  h ^= (h >> 32);
  return static_cast<std::uint32_t>(h);
}

constexpr std::size_t field_name_hash_capacity(const std::size_t _n) noexcept {
  std::size_t cap = 8;
  while (cap < _n * 2) {
    cap *= 2;
  }
  return cap;
}

template <std::size_t _n, std::size_t _cap>
struct FieldNameHashTable {
  std::array<std::string_view, _n> names{};
  std::array<FieldNameHashSlot, _cap> slots{};
  std::uint64_t len_mask = 0;
};

RFL_ALWAYS_INLINE bool field_name_equals(const std::string_view _a,
                                         const std::string_view _b) noexcept {
  const std::size_t n = _a.size();
  if (n != _b.size()) {
    return false;
  }
  if (n == 0) {
    return true;
  }
  const char* p = _a.data();
  const char* q = _b.data();
  if (n >= 8) {
    if (n <= 16) {
      std::uint64_t a0 = 0;
      std::uint64_t b0 = 0;
      std::uint64_t a1 = 0;
      std::uint64_t b1 = 0;
      std::memcpy(&a0, p, 8);
      std::memcpy(&b0, q, 8);
      std::memcpy(&a1, p + n - 8, 8);
      std::memcpy(&b1, q + n - 8, 8);
      return ((a0 ^ b0) | (a1 ^ b1)) == 0;
    }
    return std::memcmp(p, q, n) == 0;
  }
  if (n >= 4) {
    std::uint32_t a0 = 0;
    std::uint32_t b0 = 0;
    std::uint32_t a1 = 0;
    std::uint32_t b1 = 0;
    std::memcpy(&a0, p, 4);
    std::memcpy(&b0, q, 4);
    std::memcpy(&a1, p + n - 4, 4);
    std::memcpy(&b1, q + n - 4, 4);
    return ((a0 ^ b0) | (a1 ^ b1)) == 0;
  }
  return p[0] == q[0] && p[n >> 1] == q[n >> 1] && p[n - 1] == q[n - 1];
}

inline int find_in_field_name_list(const std::string_view* _names,
                                   const std::size_t _n,
                                   const std::string_view _name,
                                   const int _exclude_idx = -1) noexcept {
  for (std::size_t i = 0; i < _n; ++i) {
    if (static_cast<int>(i) == _exclude_idx) {
      continue;
    }
    if (field_name_equals(_names[i], _name)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

inline int find_in_field_name_hash_table(
    const FieldNameHashSlot* _slots, const std::size_t _mask,
    const std::string_view* _names, const std::string_view _name) noexcept {
  const std::uint32_t h = field_name_hash(_name);
  std::size_t slot = static_cast<std::size_t>(h) & _mask;
  while (true) {
    const auto entry = _slots[slot];
    if (entry.field_idx < 0) {
      return -1;
    }
    if (entry.hash == h &&
        field_name_equals(_names[static_cast<std::size_t>(entry.field_idx)],
                          _name)) [[likely]] {
      return entry.field_idx;
    }
    slot = (slot + 1) & _mask;
  }
}

/// O(N log N) constexpr heapsort for FieldNameEntry tables (avoids relying on
/// C++20 constexpr std::sort support in older libc++ releases).
template <std::size_t _n>
constexpr void sort_field_name_table(
    std::array<FieldNameEntry, _n>& _table) noexcept {
  auto sift_down = [&](std::size_t _root, const std::size_t _end) {
    while (true) {
      std::size_t child = _root * 2 + 1;
      if (child >= _end) {
        break;
      }
      if (child + 1 < _end && _table[child].name < _table[child + 1].name) {
        ++child;
      }
      if (_table[_root].name < _table[child].name) {
        const auto tmp = _table[_root];
        _table[_root] = _table[child];
        _table[child] = tmp;
        _root = child;
      } else {
        break;
      }
    }
  };
  for (std::size_t start = _n / 2; start > 0; --start) {
    sift_down(start - 1, _n);
  }
  for (std::size_t end = _n; end > 1; --end) {
    const auto tmp = _table[0];
    _table[0] = _table[end - 1];
    _table[end - 1] = tmp;
    sift_down(0, end - 1);
  }
}

/// Looks up `_name` in a `FieldNameEntry` table (linear scan with
/// `field_name_equals` for small tables `<= 8`, binary search on a sorted
/// table for `> 8`), returning the matching `field_idx` or `-1` if not found.
inline int find_in_field_name_table(const std::array<FieldNameEntry, 0>&,
                                    const std::string_view) noexcept {
  return -1;
}

template <std::size_t _n>
inline int find_in_field_name_table(
    const std::array<FieldNameEntry, _n>& _table,
    const std::string_view _name) noexcept {
  if constexpr (_n <= 8) {
    for (std::size_t i = 0; i < _n; ++i) {
      if (field_name_equals(_table[i].name, _name)) {
        return _table[i].field_idx;
      }
    }
    return -1;
  } else {
    std::size_t lo = 0;
    std::size_t hi = _n;
    while (lo < hi) {
      const std::size_t mid = lo + (hi - lo) / 2;
      if (_table[mid].name < _name) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    if (lo < _n && field_name_equals(_table[lo].name, _name)) {
      return _table[lo].field_idx;
    }
    return -1;
  }
}

/// Compile-time field name lookup keyed solely on a NamedTuple's `Names`
/// (`rfl::Literal<_names...>`) and an optional excluded slot index (e.g.
/// `ViewType::pos_extra_fields()`), so the lookup table is independent of
/// field value types (e.g., `rfl::Description` wrappers) and shared across
/// `ViewReader`, `ViewReaderWithDefault`, readers, writers, and processors.
template <class NamesLiteral, int _exclude_idx = -1>
struct FieldNameLookup;

template <int _exclude_idx>
struct FieldNameLookup<Literal<>, _exclude_idx> {
  static constexpr std::size_t size_ = 0;

  static RFL_ALWAYS_INLINE int find_direct(const std::string_view) noexcept {
    return -1;
  }

  static RFL_ALWAYS_INLINE int find(const std::string_view) noexcept {
    return -1;
  }

  static RFL_ALWAYS_INLINE int find_with_hint(const std::string_view,
                                              std::size_t&) noexcept {
    return -1;
  }

  static constexpr const std::string_view* names_data() noexcept {
    return nullptr;
  }
};

template <internal::StringLiteral... _names, int _exclude_idx>
struct FieldNameLookup<Literal<_names...>, _exclude_idx> {
  static constexpr std::size_t size_ = sizeof...(_names);

  static constexpr std::size_t hash_cap_ =
      size_ <= 4 ? 1 : field_name_hash_capacity(size_);

  static constexpr auto make_table() noexcept {
    if constexpr (size_ <= 4) {
      return std::array<std::string_view, size_>{_names.string_view()...};
    } else {
      FieldNameHashTable<size_, hash_cap_> table{
          {_names.string_view()...}, {}, 0};
      constexpr std::size_t mask = hash_cap_ - 1;
      for (std::size_t i = 0; i < size_; ++i) {
        if constexpr (_exclude_idx >= 0) {
          if (static_cast<int>(i) == _exclude_idx) {
            continue;
          }
        }
        const std::size_t len = table.names[i].size();
        table.len_mask |= (std::uint64_t{1} << (len < 63 ? len : 63));
        const std::uint32_t h = field_name_hash(table.names[i]);
        std::size_t slot = static_cast<std::size_t>(h) & mask;
        while (table.slots[slot].field_idx >= 0) {
          slot = (slot + 1) & mask;
        }
        table.slots[slot] = FieldNameHashSlot{h, static_cast<int>(i)};
      }
      return table;
    }
  }

  static constexpr auto table_ = make_table();

  static constexpr const std::string_view* names_data() noexcept {
    if constexpr (size_ <= 4) {
      return table_.data();
    } else {
      return table_.names.data();
    }
  }

  static RFL_ALWAYS_INLINE int find_direct(
      const std::string_view _name) noexcept {
    if constexpr (size_ <= 4) {
      return find_in_field_name_list(table_.data(), size_, _name, _exclude_idx);
    } else {
      const std::size_t len = _name.size();
      if (((table_.len_mask >> (len < 63 ? len : 63)) & std::uint64_t{1}) ==
          0) {
        return -1;
      }
      return find_in_field_name_hash_table(table_.slots.data(), hash_cap_ - 1,
                                           table_.names.data(), _name);
    }
  }

  static RFL_ALWAYS_INLINE int find(const std::string_view _name) noexcept {
    return find_direct(_name);
  }

  static RFL_ALWAYS_INLINE int find_with_hint(const std::string_view _name,
                                              std::size_t& _next_idx) noexcept {
    if constexpr (_exclude_idx >= 0) {
      if (_next_idx == static_cast<std::size_t>(_exclude_idx)) {
        ++_next_idx;
      }
    }
    if (_next_idx < size_ &&
        field_name_equals(names_data()[_next_idx], _name)) [[likely]] {
      const int idx = static_cast<int>(_next_idx);
      ++_next_idx;
      return idx;
    }
    const int idx = find_direct(_name);
    if (idx >= 0) {
      _next_idx = static_cast<std::size_t>(idx) + 1;
    }
    return idx;
  }
};

/// Zero-overhead EBO holder for the sequential-key cursor hint so views with
/// `size_ <= 4` pay no extra object size or initialization cost across GCC,
/// Clang, MSVC, and clang-cl.
template <bool _enabled>
struct FieldLookupCursor {
  mutable std::size_t next_idx_ = 0;
};

template <>
struct FieldLookupCursor<false> {};

}  // namespace rfl::parsing

#endif
