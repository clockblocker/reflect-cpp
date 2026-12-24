#ifndef RFL_JSON_INTERNAL_DIRECTJSONUTF8_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONUTF8_HPP_

#include <cstddef>
#include <cstdint>

#include "../../common.hpp"

namespace rfl::json::internal::utf8_simd {

/// Runtime-dispatched ISA level selected once via CPUID + OSXSAVE/XGETBV
/// (x86-64), compile-time NEON64 (ARM64), or portable scalar fallback.
enum class IsaLevel : std::uint8_t {
  Scalar = 0,
  Ssse3 = 1,
  Avx2 = 2,
  Neon64 = 3,
};

/// Returns the active runtime ISA level (automatic, no user configuration).
RFL_API IsaLevel active_isa() noexcept;

/// Validates UTF-8 strictly per RFC 3629 (rejects overlongs, UTF-16 surrogates
/// U+D800..U+DFFF, > U+10FFFF, stray continuations, and truncated sequences).
/// Implementation: Keiser & Lemire (SPE 2021, arXiv:2010.03090 §3-4) lookup4.
RFL_API bool validate_utf8(const char* _data, std::size_t _len) noexcept;

/// Result of fused single-pass JSON string scan + strict UTF-8 validation.
/// Scans from `_p` up to `_end`, validating all UTF-8 bytes in a single SIMD
/// pass while searching for the first JSON escape/delimiter byte
/// (`< 0x20`, `'"'`, or `'\\'`).
/// - On valid prefix ending at an ASCII special byte or `_end`:
///   `valid == true`, `stop` points to that byte (or `_end`).
/// - On malformed or truncated UTF-8 before any special byte / `_end`:
///   `valid == false`, `stop == nullptr`.
struct FusedScanResult {
  const char* stop;
  bool valid;
};

RFL_API FusedScanResult scan_json_str_utf8_fused(const char* _p,
                                                 const char* _end) noexcept;

/// Fused single-pass JSON string copy + strict UTF-8 validation for the write
/// path. Copies up to `_len` bytes from `_src` into `_dst` while validating
/// UTF-8 and stopping at the first JSON escape byte (`< 0x20`, `'"'`, `'\\'`).
struct FusedCopyResult {
  std::size_t consumed;
  bool valid;
};

RFL_API FusedCopyResult copy_json_str_utf8_fused(char* _dst, const char* _src,
                                                 std::size_t _len) noexcept;

/// Fused single-pass JSON string copy + strict UTF-8 validation + inline ASCII
/// escape emission. Writes up to `_dst_cap` bytes into `_dst` without returning
/// on individual escape bytes; stops cleanly on a UTF-8 codepoint boundary if
/// `_dst_cap` headroom is exhausted so the caller can grow and resume.
struct FusedEscapeCopyResult {
  std::size_t src_consumed;
  std::size_t dst_written;
  bool valid;
};

RFL_API FusedEscapeCopyResult copy_json_str_utf8_escaped(
    char* _dst, std::size_t _dst_cap, const char* _src,
    std::size_t _len) noexcept;

/// Internal-only ISA-forced hooks for differential testing & ablation studies
/// (NOT part of any public API).
RFL_API bool validate_utf8_scalar(const char* _data, std::size_t _len) noexcept;
RFL_API FusedScanResult scan_json_str_utf8_scalar(const char* _p,
                                                  const char* _end) noexcept;
RFL_API FusedCopyResult copy_json_str_utf8_scalar(char* _dst, const char* _src,
                                                  std::size_t _len) noexcept;
RFL_API FusedEscapeCopyResult copy_json_str_utf8_escaped_scalar(
    char* _dst, std::size_t _dst_cap, const char* _src,
    std::size_t _len) noexcept;

#if (defined(__x86_64__) || defined(_M_AMD64)) && !defined(_M_ARM64EC)
RFL_API bool validate_utf8_ssse3(const char* _data, std::size_t _len) noexcept;
RFL_API bool validate_utf8_avx2(const char* _data, std::size_t _len) noexcept;
RFL_API FusedScanResult scan_json_str_utf8_ssse3(const char* _p,
                                                 const char* _end) noexcept;
RFL_API FusedScanResult scan_json_str_utf8_avx2(const char* _p,
                                                const char* _end) noexcept;
RFL_API FusedCopyResult copy_json_str_utf8_ssse3(char* _dst, const char* _src,
                                                 std::size_t _len) noexcept;
RFL_API FusedCopyResult copy_json_str_utf8_avx2(char* _dst, const char* _src,
                                                std::size_t _len) noexcept;
RFL_API FusedEscapeCopyResult copy_json_str_utf8_escaped_ssse3(
    char* _dst, std::size_t _dst_cap, const char* _src,
    std::size_t _len) noexcept;
RFL_API FusedEscapeCopyResult copy_json_str_utf8_escaped_avx2(
    char* _dst, std::size_t _dst_cap, const char* _src,
    std::size_t _len) noexcept;
#endif

}  // namespace rfl::json::internal::utf8_simd

#endif  // RFL_JSON_INTERNAL_DIRECTJSONUTF8_HPP_
