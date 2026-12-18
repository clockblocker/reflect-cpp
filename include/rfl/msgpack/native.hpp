#ifndef RFL_MSGPACK_NATIVE_HPP_
#define RFL_MSGPACK_NATIVE_HPP_

#include <bitset>
#include <cstddef>

#include "../Bytestring.hpp"
#include "../parsing/Parser.hpp"
#include "../parsing/ParserBitset.hpp"
#include "Raw.hpp"
#include "internal/NativeMsgPack.hpp"
#include "native_read.hpp"
#include "native_write.hpp"

namespace rfl::parsing {

template <std::size_t N, class ProcessorsType>
struct Parser<msgpack::native::Reader, msgpack::native::Writer, std::bitset<N>,
              ProcessorsType>
    : ParserBitset<msgpack::native::Reader, msgpack::native::Writer, N,
                   ProcessorsType, Bytestring> {};

}  // namespace rfl::parsing

namespace rfl::msgpack::native {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

}  // namespace rfl::msgpack::native

#endif
