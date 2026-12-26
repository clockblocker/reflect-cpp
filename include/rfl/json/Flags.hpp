#ifndef RFL_JSON_FLAGS_HPP_
#define RFL_JSON_FLAGS_HPP_

#include <cstdint>

namespace rfl::json {

namespace detail {

struct ReadTag {};
struct WriteTag {};

/// Private strong bitmask base shared by `ReadFlags` and `WriteFlags`.
/// Deliberately does not implicitly convert from `int`, `std::uint32_t`, or
/// the opposite direction, and omits bitwise `~` (which would synthesize
/// invalid upper bits).
template <class Tag>
class FlagMask {
  std::uint32_t bits_ = 0U;

 public:
  constexpr FlagMask() noexcept = default;
  explicit constexpr FlagMask(const std::uint32_t _bits) noexcept
      : bits_(_bits) {}

  constexpr std::uint32_t raw() const noexcept { return bits_; }
  constexpr bool empty() const noexcept { return bits_ == 0U; }
  constexpr bool has(const FlagMask _flag) const noexcept {
    return (bits_ & _flag.bits_) == _flag.bits_;
  }
  explicit constexpr operator bool() const noexcept { return bits_ != 0U; }
  constexpr bool operator==(const FlagMask&) const noexcept = default;

  friend constexpr FlagMask operator|(const FlagMask _a,
                                      const FlagMask _b) noexcept {
    return FlagMask(_a.bits_ | _b.bits_);
  }
  friend constexpr FlagMask operator&(const FlagMask _a,
                                      const FlagMask _b) noexcept {
    return FlagMask(_a.bits_ & _b.bits_);
  }
  friend constexpr FlagMask operator^(const FlagMask _a,
                                      const FlagMask _b) noexcept {
    return FlagMask(_a.bits_ ^ _b.bits_);
  }
  constexpr FlagMask& operator|=(const FlagMask _b) noexcept {
    bits_ |= _b.bits_;
    return *this;
  }
  constexpr FlagMask& operator&=(const FlagMask _b) noexcept {
    bits_ &= _b.bits_;
    return *this;
  }
  constexpr FlagMask& operator^=(const FlagMask _b) noexcept {
    bits_ ^= _b.bits_;
    return *this;
  }
};

}  // namespace detail

/// Strong bitmask type for optional flags accepted by `rfl::json::read` /
/// `rfl::json::load`.
using ReadFlags = detail::FlagMask<detail::ReadTag>;

/// Strong bitmask type for optional flags accepted by `rfl::json::write` /
/// `rfl::json::write_into` / `rfl::json::save` / `rfl::json::to_schema`.
using WriteFlags = detail::FlagMask<detail::WriteTag>;

/// Flag valid for both reading and writing (e.g., `allow_inf_and_nan`).
/// Implicitly converts to either `ReadFlags` or `WriteFlags`, while combining
/// with a direction-specific flag produces that direction's strong type.
class ReadWriteFlags {
  std::uint32_t read_bits_ = 0U;
  std::uint32_t write_bits_ = 0U;

 public:
  constexpr ReadWriteFlags() noexcept = default;
  explicit constexpr ReadWriteFlags(const std::uint32_t _read_bits,
                                    const std::uint32_t _write_bits) noexcept
      : read_bits_(_read_bits), write_bits_(_write_bits) {}

  constexpr bool operator==(const ReadWriteFlags&) const noexcept = default;

  constexpr operator ReadFlags() const noexcept {
    return ReadFlags(read_bits_);
  }
  constexpr operator WriteFlags() const noexcept {
    return WriteFlags(write_bits_);
  }

  friend constexpr ReadFlags operator|(const ReadFlags _a,
                                       const ReadWriteFlags _b) noexcept {
    return _a | ReadFlags(_b);
  }
  friend constexpr ReadFlags operator|(const ReadWriteFlags _a,
                                       const ReadFlags _b) noexcept {
    return ReadFlags(_a) | _b;
  }
  friend constexpr ReadFlags operator&(const ReadFlags _a,
                                       const ReadWriteFlags _b) noexcept {
    return _a & ReadFlags(_b);
  }
  friend constexpr ReadFlags operator&(const ReadWriteFlags _a,
                                       const ReadFlags _b) noexcept {
    return ReadFlags(_a) & _b;
  }
  friend constexpr ReadFlags operator^(const ReadFlags _a,
                                       const ReadWriteFlags _b) noexcept {
    return _a ^ ReadFlags(_b);
  }
  friend constexpr ReadFlags operator^(const ReadWriteFlags _a,
                                       const ReadFlags _b) noexcept {
    return ReadFlags(_a) ^ _b;
  }
  friend constexpr WriteFlags operator|(const WriteFlags _a,
                                        const ReadWriteFlags _b) noexcept {
    return _a | WriteFlags(_b);
  }
  friend constexpr WriteFlags operator|(const ReadWriteFlags _a,
                                        const WriteFlags _b) noexcept {
    return WriteFlags(_a) | _b;
  }
  friend constexpr WriteFlags operator&(const WriteFlags _a,
                                        const ReadWriteFlags _b) noexcept {
    return _a & WriteFlags(_b);
  }
  friend constexpr WriteFlags operator&(const ReadWriteFlags _a,
                                        const WriteFlags _b) noexcept {
    return WriteFlags(_a) & _b;
  }
  friend constexpr WriteFlags operator^(const WriteFlags _a,
                                        const ReadWriteFlags _b) noexcept {
    return _a ^ WriteFlags(_b);
  }
  friend constexpr WriteFlags operator^(const ReadWriteFlags _a,
                                        const WriteFlags _b) noexcept {
    return WriteFlags(_a) ^ _b;
  }
  friend constexpr ReadWriteFlags operator|(const ReadWriteFlags _a,
                                            const ReadWriteFlags _b) noexcept {
    return ReadWriteFlags(_a.read_bits_ | _b.read_bits_,
                          _a.write_bits_ | _b.write_bits_);
  }
  friend constexpr ReadWriteFlags operator&(const ReadWriteFlags _a,
                                            const ReadWriteFlags _b) noexcept {
    return ReadWriteFlags(_a.read_bits_ & _b.read_bits_,
                          _a.write_bits_ & _b.write_bits_);
  }
  friend constexpr ReadWriteFlags operator^(const ReadWriteFlags _a,
                                            const ReadWriteFlags _b) noexcept {
    return ReadWriteFlags(_a.read_bits_ ^ _b.read_bits_,
                          _a.write_bits_ ^ _b.write_bits_);
  }
};

/// Default strict RFC 8259 reading mode (zero flags).
inline constexpr ReadFlags read_default{};

/// Allow a single trailing comma before `}` or `]` when reading JSON.
inline constexpr ReadFlags allow_trailing_commas{1U << 0};

/// Allow C/C++ style `//` and `/* ... */` comments when reading JSON.
inline constexpr ReadFlags allow_comments{1U << 1};

/// Skip a single leading UTF-8 BOM (`\xEF\xBB\xBF`) when reading JSON.
inline constexpr ReadFlags allow_bom{1U << 2};

/// Allow non-standard `NaN` / `Infinity` / `-Infinity` literals when reading
/// or writing JSON.
inline constexpr ReadWriteFlags allow_inf_and_nan{1U << 3, 1U << 3};

/// Default compact RFC 8259 writing mode (zero flags).
inline constexpr WriteFlags write_default{};

/// Write JSON pretty-printed with 4-space indentation.
inline constexpr WriteFlags pretty{1U << 0};

/// Write JSON pretty-printed with 2-space indentation. Takes precedence over
/// `pretty` when both are set, regardless of combination order.
inline constexpr WriteFlags pretty_two_spaces{1U << 1};

/// Escape non-ASCII UTF-8 characters as uppercase `\uXXXX` (or UTF-16
/// surrogate pairs for supplementary code points >= U+10000).
inline constexpr WriteFlags escape_unicode{1U << 2};

/// Escape forward slashes `/` as `\/` inside JSON strings and object keys.
inline constexpr WriteFlags escape_slashes{1U << 4};

/// Append a trailing newline `\n` after the serialized JSON document.
inline constexpr WriteFlags newline_at_end{1U << 5};

/// Write non-finite floating-point numbers (`NaN`, `Infinity`, `-Infinity`) as
/// JSON `null` literals. Strictly write-only; overrides `allow_inf_and_nan`
/// when both flags are set, regardless of combination order.
inline constexpr WriteFlags inf_and_nan_as_null{1U << 6};

namespace detail {
inline constexpr std::uint32_t kValidReadFlagsMask =
    (allow_trailing_commas | allow_comments | allow_bom | allow_inf_and_nan)
        .raw();

inline constexpr std::uint32_t kValidWriteFlagsMask =
    (pretty | pretty_two_spaces | escape_unicode | escape_slashes |
     newline_at_end | allow_inf_and_nan | inf_and_nan_as_null)
        .raw();
}  // namespace detail

}  // namespace rfl::json

#endif
