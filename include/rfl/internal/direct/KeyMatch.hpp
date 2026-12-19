#ifndef RFL_INTERNAL_DIRECT_KEYMATCH_HPP_
#define RFL_INTERNAL_DIRECT_KEYMATCH_HPP_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "../PackedFieldNames.hpp"
#include "../always_inline.hpp"

namespace rfl::internal::direct {

RFL_ALWAYS_INLINE constexpr std::uint32_t fnv1a_32(
    const std::string_view _s) noexcept {
  std::uint32_t h = 2166136261U;
  for (const char c : _s) {
    h ^= static_cast<std::uint8_t>(c);
    h *= 16777619U;
  }
  return h;
}

/// O(1) 4-instruction word key hash (first 4B + last 4B + mid byte + length).
/// Verified collision-free per struct at consteval time; falls back to
/// `fnv1a_32` if any two keys in the same struct collide.
RFL_ALWAYS_INLINE constexpr std::uint32_t word_key_hash(
    const std::string_view _s) noexcept {
  const std::size_t n = _s.size();
  std::uint32_t h = static_cast<std::uint32_t>(n) * 0x9E3779B1U;
  if (n >= 4) {
    std::uint32_t w0 = 0;
    std::uint32_t w1 = 0;
    if (std::is_constant_evaluated() ||
        std::endian::native != std::endian::little) {
      w0 =
          static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[0])) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[1])) << 8) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[2])) << 16) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[3])) << 24);
      w1 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 4])) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 3]))
            << 8) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 2]))
            << 16) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 1]))
            << 24);
    } else {
      std::memcpy(&w0, _s.data(), 4);
      std::memcpy(&w1, _s.data() + n - 4, 4);
    }
    h ^= w0 * 0x85EBCA77U;
    h ^= w1 * 0xC2B2AE3DU;
    h ^= static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n >> 1])) *
         0x27D4EB2FU;
  } else if (n > 0) {
    h ^= static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[0])) *
         0x85EBCA77U;
    h ^= static_cast<std::uint32_t>(static_cast<std::uint8_t>(_s[n - 1])) *
         0xC2B2AE3DU;
  }
  return h ^ (h >> 16);
}

/// Non-templated hash-table slot for data-driven struct key lookup.
struct StructKeyHashSlot {
  std::uint8_t idx = 0xFFU;
  std::uint8_t tag = 0U;
};

/// Non-templated base for raw placement-construction slots shared across
/// out-of-line root drivers and `DirectRawSlot<T>` without strict-aliasing UB.
struct DirectRawSlotBase {
  void* ptr = nullptr;
  bool constructed = false;
};

/// Non-templated descriptor allowing a single shared key matcher to serve all
/// structs across slow/cold paths without emitting per-struct `match_key_fn`
/// COMDAT functions.
struct StructKeyMatchDesc {
  const void* packed_names = nullptr;
  const StructKeyHashSlot* hash_table = nullptr;
  std::uint16_t n = 0U;
  std::uint16_t table_mask = 0U;
  std::int16_t pos_extra = -1;
  bool use_word_hash = false;
};

template <class GetName>
inline int match_struct_key_with(const StructKeyMatchDesc& _d,
                                 const StructKeyHashSlot* const _hash_table,
                                 GetName _get_name,
                                 const std::string_view _ksv) noexcept {
  if (_d.n == 0U) return -1;
  if (_hash_table != nullptr) {
    const std::uint32_t h =
        _d.use_word_hash ? word_key_hash(_ksv) : fnv1a_32(_ksv);
    const std::uint8_t tag = static_cast<std::uint8_t>(h >> 24);
    std::size_t slot = static_cast<std::size_t>(h) & _d.table_mask;
    for (;;) {
      const StructKeyHashSlot entry = _hash_table[slot];
      if (entry.idx == 0xFFU) return -1;
      if (entry.tag == tag) [[likely]] {
        if (_ksv == _get_name(entry.idx)) {
          return static_cast<int>(entry.idx);
        }
      }
      slot = (slot + 1U) & _d.table_mask;
    }
  }
  for (std::size_t i = 0U; i < _d.n; ++i) {
    if (static_cast<int>(i) == _d.pos_extra) continue;
    if (_ksv == _get_name(i)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

inline int match_struct_key(const StructKeyMatchDesc& _d,
                            const std::string_view _ksv) noexcept {
  if (!_d.packed_names || _d.n == 0U) return -1;
  return match_struct_key_with(
      _d, _d.hash_table,
      [packed = _d.packed_names](const std::size_t _i) noexcept {
        return rfl::internal::packed_field_name(packed, _i);
      },
      _ksv);
}

}  // namespace rfl::internal::direct

#endif
