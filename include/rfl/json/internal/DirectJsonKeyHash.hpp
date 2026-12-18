#ifndef RFL_JSON_INTERNAL_DIRECTJSONKEYHASH_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONKEYHASH_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "../../internal/direct/KeyHash.hpp"

namespace rfl::json::internal {

namespace direct = rfl::internal::direct;

constexpr bool is_simple_json_key(const std::string_view _name) noexcept {
  for (const char ch : _name) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c < 0x20 || c >= 0x80 || c == '"' || c == '\\') return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Compile-time baked JSON key chunks
// ---------------------------------------------------------------------------

template <std::size_t _len>
struct BakedChunk {
  char data[_len];
  static constexpr std::size_t size = _len;
};

template <char _prefix, std::size_t _n>
constexpr BakedChunk<_n + 4> make_prefixed_key_colon(
    const std::string_view _name) noexcept {
  BakedChunk<_n + 4> out{};
  out.data[0] = _prefix;
  out.data[1] = '"';
  for (std::size_t i = 0; i < _n; ++i) out.data[2 + i] = _name[i];
  out.data[2 + _n] = '"';
  out.data[3 + _n] = ':';
  return out;
}

template <std::size_t _dlen, std::size_t _tlen>
constexpr BakedChunk<_dlen + _tlen + 6> make_tagged_union_prefix(
    const std::string_view _disc, const std::string_view _tag) noexcept {
  BakedChunk<_dlen + _tlen + 6> out{};
  std::size_t p = 0;
  out.data[p++] = '{';
  out.data[p++] = '"';
  for (std::size_t i = 0; i < _dlen; ++i) out.data[p++] = _disc[i];
  out.data[p++] = '"';
  out.data[p++] = ':';
  out.data[p++] = '"';
  for (std::size_t i = 0; i < _tlen; ++i) out.data[p++] = _tag[i];
  out.data[p++] = '"';
  return out;
}

// ---------------------------------------------------------------------------
// JSON `"key":` cursor table layered atop format-agnostic StructKeyTable
// ---------------------------------------------------------------------------

template <class CleanS, class CasePipeline>
struct DirectStructKeyLookup : direct::StructKeyTable<CleanS, CasePipeline> {
  using Base = direct::StructKeyTable<CleanS, CasePipeline>;
  using Base::kN;
  using Base::kPosExtra;
  using Base::kSkipDeserMask;
  using typename Base::Names;

  struct KeyColonMeta {
    bool all_simple = true;
    std::size_t total_bytes = 0;
    std::size_t min_len = 65535U;
    std::size_t max_len = 0;
    std::array<std::uint16_t, kN> off{};
    std::array<std::uint16_t, kN> len{};
  };

  static constexpr KeyColonMeta kMeta = []() consteval {
    KeyColonMeta m{};
    for (std::size_t i = 0; i < kN; ++i) {
      if (static_cast<int>(i) == kPosExtra) continue;
      if (!is_simple_json_key(Names::names_[i])) {
        m.all_simple = false;
        m.total_bytes = 0;
        m.min_len = 0;
        m.max_len = 0;
        m.off = {};
        m.len = {};
        return m;
      }
      if (kSkipDeserMask.test(i)) continue;
      const std::size_t l = Names::names_[i].size() + 3U;
      m.off[i] = static_cast<std::uint16_t>(m.total_bytes);
      m.len[i] = static_cast<std::uint16_t>(l);
      m.total_bytes += l;
      if (l < m.min_len) m.min_len = l;
      if (l > m.max_len) m.max_len = l;
    }
    if (m.max_len == 0U) m.min_len = 0U;
    return m;
  }();

  static constexpr bool kAllSimpleKeys = kMeta.all_simple;
  static constexpr std::size_t kKeyColonTotalBytes = kMeta.total_bytes;
  static constexpr std::size_t kMinKeyColonLen = kMeta.min_len;
  static constexpr std::size_t kMaxKeyColonLen = kMeta.max_len;
  static constexpr bool kUseCursorTable = kAllSimpleKeys &&
                                          (kKeyColonTotalBytes > 0U) &&
                                          (kKeyColonTotalBytes <= 65535U);

  /// Single packed `.rodata` blob combining offsets, lengths, and `"key":`
  /// bytes so each struct emits one COMDAT symbol instead of three.
  struct PackedKeyColon {
    std::array<std::uint16_t, kN> off{};
    std::array<std::uint16_t, kN> len{};
    std::array<char, kUseCursorTable ? (kKeyColonTotalBytes + 8U) : 8U> buf{};
  };

  static constexpr PackedKeyColon kKeyColon = []() consteval {
    PackedKeyColon out{};
    out.off = kMeta.off;
    out.len = kMeta.len;
    if constexpr (kUseCursorTable) {
      std::size_t pos = 0;
      for (std::size_t i = 0; i < kN; ++i) {
        if (out.len[i] == 0U) continue;
        out.buf[pos++] = '"';
        for (const char c : Names::names_[i]) out.buf[pos++] = c;
        out.buf[pos++] = '"';
        out.buf[pos++] = ':';
      }
    }
    return out;
  }();
};

}  // namespace rfl::json::internal

#endif
