#ifndef RFL_MSGPACK_NATIVE_HPP_
#define RFL_MSGPACK_NATIVE_HPP_

#include <bitset>
#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../Bytestring.hpp"
#include "../Generic.hpp"
#include "../Processors.hpp"
#include "../Result.hpp"
#include "../concepts.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "../parsing/Parent.hpp"
#include "../parsing/Parser.hpp"
#include "../parsing/ParserBitset.hpp"
#include "../parsing/ParserGeneric.hpp"
#include "../parsing/schema/Type.hpp"
#include "Raw.hpp"
#include "internal/NativeMsgPack.hpp"

namespace rfl::parsing {

template <std::size_t N, class ProcessorsType>
struct Parser<msgpack::native::Reader, msgpack::native::Writer, std::bitset<N>,
              ProcessorsType>
    : ParserBitset<msgpack::native::Reader, msgpack::native::Writer, N,
                   ProcessorsType, Bytestring> {};

template <class ProcessorsType>
  requires AreReaderAndWriter<msgpack::native::Reader, msgpack::native::Writer,
                              Generic>
struct Parser<msgpack::native::Reader, msgpack::native::Writer, Generic,
              ProcessorsType> {
 public:
  using InputVarType = typename msgpack::native::Reader::InputVarType;
  using ParentType = Parent<msgpack::native::Writer>;

  static Result<Generic> read(const msgpack::native::Reader&,
                              const InputVarType& _var) noexcept {
    if (!_var.doc) return Generic{};
    return msgpack::native::internal::node_to_generic(*_var.doc, _var.idx);
  }

  template <class P>
  static void write(const msgpack::native::Writer& _w, const Generic& _g,
                    const P& _parent) {
    ParserGeneric<msgpack::native::Reader, msgpack::native::Writer,
                  ProcessorsType>::write(_w, _g, _parent);
  }

  static schema::Type to_schema(std::map<std::string, schema::Type>*) {
    return schema::Type{schema::Type::Any{}};
  }
};

}  // namespace rfl::parsing

namespace rfl::msgpack::native {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

/// Deserializes `T` directly from an already-parsed native MessagePack node.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const Reader::InputVarType& _var) noexcept {
  const Reader r{};
  return Parser<T, Processors<Ps...>>::read(r, _var);
}

/// Deserializes `T` directly from raw MessagePack bytes (no JSON round-trip,
/// no external dependencies). Rejects truncated input, trailing bytes,
/// reserved `0xc1`, and excessive nesting depth.
template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const std::span<const std::byte> _bytes,
    const ReadOptions& _opts = {}) noexcept {
  internal::MsgPackDoc doc;
  if (auto err = internal::parse_doc(_bytes, _opts, doc, true)) {
    return error(std::move(*err));
  }
  return read<T, Ps...>(Reader::InputVarType{&doc, doc.root});
}

template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const std::string_view _bytes, const ReadOptions& _opts = {}) noexcept {
  return read<T, Ps...>(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_bytes.data()), _bytes.size()),
      _opts);
}

template <class T, class... Ps>
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const concepts::ByteLike auto* _bytes, const std::size_t _size,
    const ReadOptions& _opts = {}) noexcept {
  if (_bytes == nullptr && _size != 0U) {
    return error("Null MessagePack buffer pointer.");
  }
  return read<T, Ps...>(
      std::span<const std::byte>(reinterpret_cast<const std::byte*>(_bytes),
                                 _size),
      _opts);
}

template <class T, class... Ps, class Container>
  requires(concepts::ContiguousByteContainer<std::remove_cvref_t<Container>> &&
           !std::same_as<std::remove_cvref_t<Container>, std::string_view> &&
           !std::same_as<std::remove_cvref_t<Container>,
                         std::span<const std::byte>> &&
           !std::same_as<std::remove_cvref_t<Container>,
                         std::span<std::byte>>)
Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const Container& _bytes, const ReadOptions& _opts = {}) noexcept {
  return read<T, Ps...>(_bytes.data(), _bytes.size(), _opts);
}

/// Appends the native MessagePack encoding of `_obj` directly into `_out`.
template <class... Ps>
void write_into(const auto& _obj, std::vector<std::byte>& _out,
                const WriteOptions& _opts = {}) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  using ParentType = parsing::Parent<Writer>;
  internal::NativeWriterState state{};
  state.out = &_out;
  state.opts = _opts;
  const Writer w(&state);
  Parser<T, Processors<Ps...>>::write(w, _obj, typename ParentType::Root{});
}

/// Serializes `_obj` directly to MessagePack bytes with zero external
/// dependencies and no JSON round-trip.
template <class... Ps>
std::vector<std::byte> write(const auto& _obj, const WriteOptions& _opts = {}) {
  std::vector<std::byte> out;
  out.reserve(64U);
  write_into<Ps...>(_obj, out, _opts);
  return out;
}

}  // namespace rfl::msgpack::native

#endif
