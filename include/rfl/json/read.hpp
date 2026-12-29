#ifndef RFL_JSON_READ_HPP_
#define RFL_JSON_READ_HPP_

#include <cstddef>
#include <memory>
#include <new>
#include <optional>
#include <istream>
#include <string>
#include <string_view>
#include <utility>

#include "../Processors.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "../io/read_stream.hpp"
#include "Flags.hpp"
#include "Parser.hpp"

namespace rfl::json {

/// Unified single-pass forward streaming JSON reader with provably sound
/// deferred full-document syntax validation (Effect Barrier).
///
/// - Under default flags (`read_default`), parses and validates every visited
///   token strictly RFC 8259 inline with zero upfront Pass-1 scan and zero
///   `BoundaryBuf` allocation.
/// - Immediately before ANY potentially observable effect (custom `Parser`,
///   `Reflector::to`, `from_reflection`, non-pure `Validator`, non-pure user
///   constructor/destructor/NSDMI, custom container allocator/comparator/
///   hasher, `AllowRawPtrs`), `StreamSession::ensure_syntax_validated()` runs
///   a single zero-`BoundaryBuf` full-document `scan_syntax_only` pass.
/// - Non-default flags (`allow_comments`, `allow_trailing_commas`,
///   `allow_bom`, `allow_inf_and_nan`) and the private ablation switch
///   `-DRFL_JSON_P1_FORCE_UPFRONT_VALIDATE=1` run `scan_syntax_only` at byte 0
///   on the exact same streaming implementation.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    std::string_view bytes, ReadFlags flags = read_default) {
  using P = Processors<Ps...>;
  constexpr std::size_t kReqDepth = ::rfl::internal::max_depth_v<P>;

  detail::StreamSession sess;
  const char* root_start = nullptr;
#if defined(RFL_JSON_P1_FORCE_UPFRONT_VALIDATE) && \
    ((RFL_JSON_P1_FORCE_UPFRONT_VALIDATE + 0) != 0)
  constexpr bool kForceUpfront = true;
#else
  constexpr bool kForceUpfront = false;
#endif

  if (kForceUpfront || flags.raw() != 0U || bytes.empty()) [[unlikely]] {
    detail::ScanErrorInfo err{};
    if (!detail::init_stream_session_slow(bytes, flags, kReqDepth, sess,
                                          root_start, err)) [[unlikely]] {
      return error(detail::make_scan_error(bytes, err));
    }
  } else {
    const char* const begin = bytes.data();
    const char* const end = begin + bytes.size();
    sess.doc_begin = begin;
    sess.doc_end = end;
    sess.requested_max_depth = kReqDepth;
    sess.max_depth = (kReqDepth > 0U) ? kReqDepth : 1024U;
    sess.flags = flags;
    root_start = detail::skip_rfc_ws_fast(begin, end);
    if (root_start >= end) [[unlikely]] {
      const detail::ScanErrorInfo err{root_start, 0, 0U, 0};
      return error(detail::make_scan_error(bytes, err));
    }
    sess.init_prefix_proof(root_start);
  }

  const char* const end = sess.doc_end;
  const detail::Token root{
      {root_start, static_cast<std::size_t>(end - root_start)},
      nullptr,
      0U,
      flags,
      detail::TokenKind::Unknown,
      false,
      &sess,
      0U,
      nullptr};
  Reader reader;
  reader.session = &sess;

  auto finalize = [&]() -> Result<rfl::internal::wrap_in_rfl_array_t<T>> {
    auto res = parsing::read_root<Parser<T, P>, P>(reader, root);
    std::optional<Error> post_err;
    if (sess.syntax_error || !res) [[unlikely]] {
      post_err.emplace(detail::finalize_stream_error_slow(
          bytes, flags, kReqDepth, sess, res ? nullptr : &res.error()));
    } else if (!sess.syntax_validated) {
      if (!(sess.last_child_start == root_start &&
            sess.last_child_end != nullptr &&
            detail::skip_rfc_ws_fast(sess.last_child_end, end) == end))
          [[unlikely]] {
        post_err = detail::verify_stream_root_eof_slow(bytes, root_start,
                                                       kReqDepth, sess);
      }
    }
    if (post_err) [[unlikely]] {
      using ResT = decltype(res);
      std::destroy_at(&res);
      ::new (static_cast<void*>(&res)) ResT(error(std::move(*post_err)));
    }
    return res;
  };
  return finalize();
}

/// Decodes a type `T` from a whole-frame validated revisitable slice
/// (`detail::Token` produced by `detail::scan` / `detail::scan_fast` /
/// `detail::ValidatedFrame`, e.g. RPC `params`) on the EXACT same single JSON
/// grammar and local fast paths (`OrderedRecordReader`,
/// `CompactRecordArrayReader`, `Bytes::try_read_vector_fast`,
/// `RecordReader::read_object_direct`) WITHOUT performing a second full scan.
///
/// Safety contract: ONLY trusts `slice.has_syntax_proof()` (`slice.scanned ==
/// true` for bounded slices, or `slice.session->syntax_validated` for
/// streaming tokens). An unvalidated `known_end` offset alone NEVER implies
/// syntax proof and always falls back to full validating `rfl::json::read`.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read_validated_slice(
    const detail::Token& slice) {
  if (!slice.has_syntax_proof()) [[unlikely]] {
    return read<T, Ps...>(slice.raw_json_slice(), slice.flags);
  }
  const std::string_view slice_bytes = slice.raw_json_slice();
  if (slice_bytes.empty()) [[unlikely]] {
    return read<T, Ps...>(slice_bytes, slice.flags);
  }
  using P = Processors<Ps...>;
  constexpr std::size_t kReqDepth = ::rfl::internal::max_depth_v<P>;
  const std::size_t proven_depth = slice.effective_validated_max_depth();
  if constexpr (kReqDepth > 0U) {
    if (proven_depth == 0U || proven_depth > kReqDepth) [[unlikely]] {
      return read<T, Ps...>(slice_bytes, slice.flags);
    }
  }

  detail::StreamSession sess;
  const char* const begin = slice_bytes.data();
  const char* const end = begin + slice_bytes.size();
  sess.doc_begin = begin;
  sess.doc_end = end;
  sess.requested_max_depth = kReqDepth;
  sess.max_depth =
      (kReqDepth > 0U)
          ? kReqDepth
          : (proven_depth > 0U ? proven_depth
                               : (std::numeric_limits<std::size_t>::max)());
  sess.flags = slice.flags;
  sess.syntax_validated = true;

  const char* root_start = begin;
  if (slice.flags & allow_comments) [[unlikely]] {
    if (!detail::skip_stream_ws_comments_slow(root_start, end, sess) ||
        root_start >= end) [[unlikely]] {
      const detail::ScanErrorInfo err =
          sess.syntax_error ? sess.err_info
                            : detail::ScanErrorInfo{root_start, 0, 0U, 0};
      return error(detail::make_scan_error(slice_bytes, err));
    }
  } else {
    root_start = detail::skip_rfc_ws_fast(begin, end);
    if (root_start >= end) [[unlikely]] {
      const detail::ScanErrorInfo err{root_start, 0, 0U, 0};
      return error(detail::make_scan_error(slice_bytes, err));
    }
  }

  const detail::Token root{
      {root_start, static_cast<std::size_t>(end - root_start)},
      nullptr,
      0U,
      slice.flags,
      detail::TokenKind::Unknown,
      true,
      &sess,
      0U,
      nullptr,
      sess.max_depth};
  Reader reader;
  reader.session = &sess;

  auto res = parsing::read_root<Parser<T, P>, P>(reader, root);
  if (sess.syntax_error || !res) [[unlikely]] {
    Error err = detail::finalize_stream_error_slow(
        slice_bytes, slice.flags, kReqDepth, sess,
        res ? nullptr : &res.error());
    using ResT = decltype(res);
    std::destroy_at(&res);
    ::new (static_cast<void*>(&res)) ResT(error(std::move(err)));
  }
  return res;
}

template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    std::istream& stream, ReadFlags flags = read_default) {
  return io::internal::read_stream<std::string>(
             stream, "Could not read JSON from stream")
      .and_then([flags](const std::string& bytes) {
        return read<T, Ps...>(bytes, flags);
      });
}

}  // namespace rfl::json
#endif
