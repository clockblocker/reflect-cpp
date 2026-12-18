#ifndef RFL_RPC_MSGPACK_HPP_
#define RFL_RPC_MSGPACK_HPP_

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>

#include "../Result.hpp"
#include "../msgpack/Raw.hpp"
#include "../msgpack/native.hpp"
#include "Router.hpp"
#include "Types.hpp"

namespace rfl::rpc {

/// Read options for `MsgPackFormat::read`, supporting both raw binary byte
/// slices and zero-copy pre-parsed MessagePack frame nodes.
struct MsgPackReadOptions {
  msgpack::native::ReadOptions msgpack{};
  const msgpack::native::internal::MsgPackDoc* pre_parsed_doc = nullptr;
  std::uint32_t pre_parsed_node = 0;
};

/// Serialization format policy for native zero-dependency MessagePack RPC
/// routing (`rfl::rpc::MsgPackRouter<WirePs...>`).
///
/// Decodes typed request payloads directly from MessagePack binary bytes (or
/// from an already-parsed frame document node) and encodes typed responses,
/// chunks, and domain errors directly to `rfl::msgpack::Raw` without any JSON
/// text round-trip or external MessagePack library dependency.
struct MsgPackFormat {
  using Raw = msgpack::Raw;
  using ByteView = std::span<const std::byte>;
  using ReadOptions = MsgPackReadOptions;
  using WriteOptions = msgpack::native::WriteOptions;

  static Raw null_raw() { return msgpack::Raw{}; }

  static ByteView empty_object_bytes() noexcept {
    static constexpr std::byte kEmptyMap[1]{std::byte{0x80}};
    return std::span<const std::byte>(kEmptyMap, 1U);
  }

  template <class T, class... WirePs>
  static Result<T> read(const ByteView _bytes,
                        const ReadOptions& _opts = {}) noexcept {
    if (_opts.pre_parsed_doc != nullptr) {
      return msgpack::native::read<T, WirePs...>(
          msgpack::native::Reader::InputVarType{_opts.pre_parsed_doc,
                                                _opts.pre_parsed_node});
    }
    return msgpack::native::read<T, WirePs...>(_bytes, _opts.msgpack);
  }

  template <class... WirePs, class T>
  static Raw write(const T& _val, const WriteOptions& _opts = {}) {
    return msgpack::Raw::from_trusted_bytes(
        msgpack::native::write<WirePs...>(_val, _opts), _opts.msgpackr_records);
  }

  static std::string describe_raw(const Raw&) {
    return std::string("MessagePack error");
  }
};

/// Native MessagePack RPC router alias
/// (`rfl::rpc::BasicRouter<rfl::rpc::MsgPackFormat, WirePs...>`).
template <class... WirePs>
using MsgPackRouter = BasicRouter<MsgPackFormat, WirePs...>;

using MsgPackEncodedFailure = BasicEncodedFailure<MsgPackFormat>;
using MsgPackResponse = BasicResponse<MsgPackFormat>;
using MsgPackRpcError = BasicRpcError<MsgPackFormat>;
using MsgPackAsyncResponder = BasicAsyncResponder<MsgPackFormat>;

template <class ChunkType, class... WirePs>
using MsgPackChunkSink = BasicChunkSink<MsgPackFormat, ChunkType, WirePs...>;

template <class... WirePs>
using MsgPackResponder = BasicResponder<MsgPackFormat, WirePs...>;

template <class ErrorsTuple, class... WirePs>
using MsgPackTypedResponder =
    BasicTypedResponder<MsgPackFormat, ErrorsTuple, WirePs...>;

}  // namespace rfl::rpc

#endif
