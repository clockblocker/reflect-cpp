#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "NativeMsgPackCommon.hpp"

namespace rfl::msgpack::native::internal {

// ---------------------------------------------------------------------------
// Iterative Zero-Allocation Frame Boundary Scanner
// ---------------------------------------------------------------------------

FrameScanResult scan_frame_impl(const std::span<const std::byte> _buf,
                                const ReadOptions& _opts) {
  FrameScanResult res{};
  if (_buf.empty()) {
    res.status = FrameScanResult::Status::Incomplete;
    return res;
  }
  const int max_depth = std::max(1, _opts.max_depth);

  std::vector<std::uint64_t> remaining;
  remaining.reserve(16);
  remaining.push_back(1ULL);

  std::array<std::int32_t, 64> rec_counts{};
  rec_counts.fill(-1);
  std::array<bool, 64> rec_extended{};
  rec_extended.fill(false);
  std::vector<std::pair<std::uint16_t, std::int32_t>> ext_rec_counts;

  std::size_t pos = 0;

  auto enter_container = [&](const std::uint64_t _items) -> bool {
    if (static_cast<int>(remaining.size()) > max_depth) {
      res.status = FrameScanResult::Status::Malformed;
      res.error_message = "Maximum MessagePack nesting depth exceeded";
      return false;
    }
    if (_items > 0ULL) {
      remaining.push_back(_items);
    }
    return true;
  };

  auto skip_record_keys =
      [&](std::uint32_t& _out_count) -> FrameScanResult::Status {
    const auto arr_st =
        scan_array_header_common(_buf, pos, _out_count, res.error_message);
    if (arr_st != FrameScanResult::Status::Complete) return arr_st;
    for (std::uint32_t i = 0; i < _out_count; ++i) {
      std::size_t slen = 0;
      const auto str_st =
          scan_str_header_common(_buf, pos, slen, res.error_message);
      if (str_st != FrameScanResult::Status::Complete) return str_st;
      if (_buf.size() - pos < slen) {
        return FrameScanResult::Status::Incomplete;
      }
      pos += slen;
    }
    return FrameScanResult::Status::Complete;
  };

  while (!remaining.empty()) {
    if (pos >= _buf.size()) {
      res.status = FrameScanResult::Status::Incomplete;
      return res;
    }

    --remaining.back();
    const std::uint8_t b = u8_at(_buf, pos++);

    if (b <= 0x7fU) {
      if (_opts.allow_msgpackr_records && b >= 0x40U) {
        const std::uint8_t id = static_cast<std::uint8_t>(b & 0x3fU);
        if (rec_extended[id]) {
          if (pos >= _buf.size()) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint8_t hi = u8_at(_buf, pos++);
          const std::uint16_t key = static_cast<std::uint16_t>(
              (static_cast<std::uint16_t>(hi) << 6U) | id);
          std::int32_t count = -1;
          for (const auto& kv : ext_rec_counts) {
            if (kv.first == key) {
              count = kv.second;
              break;
            }
          }
          if (count < 0) {
            res.status = FrameScanResult::Status::Malformed;
            res.error_message = "Unknown extended msgpackr record reference";
            return res;
          }
          if (!enter_container(static_cast<std::uint64_t>(count))) return res;
        } else if (rec_counts[id] >= 0) {
          if (!enter_container(static_cast<std::uint64_t>(rec_counts[id]))) {
            return res;
          }
        }
      }
    } else if (b <= 0x8fU) {
      const std::uint64_t count = static_cast<std::uint64_t>(b & 0x0fU);
      if (!enter_container(count * 2ULL)) return res;
    } else if (b <= 0x9fU) {
      const std::uint64_t count = static_cast<std::uint64_t>(b & 0x0fU);
      if (!enter_container(count)) return res;
    } else if (b <= 0xbfU) {
      const std::size_t len = static_cast<std::size_t>(b & 0x1fU);
      if (_buf.size() - pos < len) {
        res.status = FrameScanResult::Status::Incomplete;
        return res;
      }
      pos += len;
    } else if (b >= 0xe0U) {
      // Negative fixint.
    } else {
      switch (b) {
        case 0xc0U:
        case 0xc2U:
        case 0xc3U:
          break;
        case 0xc1U:
          res.status = FrameScanResult::Status::Malformed;
          res.error_message = "Reserved MessagePack byte 0xc1";
          return res;
        case 0xc4U:
        case 0xd9U: {
          if (_buf.size() - pos < 1U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = u8_at(_buf, pos++);
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc5U:
        case 0xdaU: {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = load_be16(_buf.data() + pos);
          pos += 2U;
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc6U:
        case 0xdbU: {
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = load_be32(_buf.data() + pos);
          pos += 4U;
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc7U: {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = u8_at(_buf, pos);
          pos += 2U;
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc8U: {
          if (_buf.size() - pos < 3U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = load_be16(_buf.data() + pos);
          pos += 3U;
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xc9U: {
          if (_buf.size() - pos < 5U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::size_t len = load_be32(_buf.data() + pos);
          pos += 5U;
          if (_buf.size() - pos < len) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += len;
          break;
        }
        case 0xcaU:
        case 0xceU:
        case 0xd2U:
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 4U;
          break;
        case 0xcbU:
        case 0xcfU:
        case 0xd3U:
          if (_buf.size() - pos < 8U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 8U;
          break;
        case 0xccU:
        case 0xd0U:
          if (_buf.size() - pos < 1U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 1U;
          break;
        case 0xcdU:
        case 0xd1U:
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 2U;
          break;
        case 0xd4U: {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint8_t ext_type = u8_at(_buf, pos);
          const std::uint8_t data0 = u8_at(_buf, pos + 1);
          pos += 2U;
          if (_opts.allow_msgpackr_records && ext_type == 0x72U) {
            res.used_records = true;
            std::uint32_t key_count = 0;
            const auto st = skip_record_keys(key_count);
            if (st != FrameScanResult::Status::Complete) {
              res.status = st;
              return res;
            }
            const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
            rec_counts[id] = static_cast<std::int32_t>(key_count);
            rec_extended[id] = false;
            if (!enter_container(static_cast<std::uint64_t>(key_count))) {
              return res;
            }
          }
          break;
        }
        case 0xd5U: {
          if (_buf.size() - pos < 3U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint8_t ext_type = u8_at(_buf, pos);
          const std::uint8_t data0 = u8_at(_buf, pos + 1);
          const std::uint8_t data1 = u8_at(_buf, pos + 2);
          pos += 3U;
          if (_opts.allow_msgpackr_records && ext_type == 0x72U) {
            res.used_records = true;
            std::uint32_t key_count = 0;
            const auto st = skip_record_keys(key_count);
            if (st != FrameScanResult::Status::Complete) {
              res.status = st;
              return res;
            }
            const std::uint8_t id = static_cast<std::uint8_t>(data0 & 0x3fU);
            rec_extended[id] = true;
            const std::uint16_t key = static_cast<std::uint16_t>(
                (static_cast<std::uint16_t>(data1) << 6U) | id);
            bool updated = false;
            for (auto& kv : ext_rec_counts) {
              if (kv.first == key) {
                kv.second = static_cast<std::int32_t>(key_count);
                updated = true;
                break;
              }
            }
            if (!updated) {
              ext_rec_counts.emplace_back(
                  key, static_cast<std::int32_t>(key_count));
            }
            if (!enter_container(static_cast<std::uint64_t>(key_count))) {
              return res;
            }
          }
          break;
        }
        case 0xd6U:
          if (_buf.size() - pos < 5U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 5U;
          break;
        case 0xd7U:
          if (_buf.size() - pos < 9U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 9U;
          break;
        case 0xd8U:
          if (_buf.size() - pos < 17U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          pos += 17U;
          break;
        case 0xdcU: {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = load_be16(_buf.data() + pos);
          pos += 2U;
          if (!enter_container(count)) return res;
          break;
        }
        case 0xddU: {
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = load_be32(_buf.data() + pos);
          pos += 4U;
          if (!enter_container(count)) return res;
          break;
        }
        case 0xdeU: {
          if (_buf.size() - pos < 2U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = load_be16(_buf.data() + pos);
          pos += 2U;
          if (!enter_container(count * 2ULL)) return res;
          break;
        }
        case 0xdfU: {
          if (_buf.size() - pos < 4U) {
            res.status = FrameScanResult::Status::Incomplete;
            return res;
          }
          const std::uint64_t count = load_be32(_buf.data() + pos);
          pos += 4U;
          if (!enter_container(count * 2ULL)) return res;
          break;
        }
        default:
          res.status = FrameScanResult::Status::Malformed;
          res.error_message = "Unknown MessagePack token";
          return res;
      }
    }

    while (!remaining.empty() && remaining.back() == 0ULL) {
      remaining.pop_back();
    }
  }

  res.status = FrameScanResult::Status::Complete;
  res.frame_length = pos;
  return res;
}

}  // namespace rfl::msgpack::native::internal
