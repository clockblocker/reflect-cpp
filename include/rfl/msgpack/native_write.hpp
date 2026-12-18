#ifndef RFL_MSGPACK_NATIVE_WRITE_HPP_
#define RFL_MSGPACK_NATIVE_WRITE_HPP_

#include <cstddef>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "../Processors.hpp"
#include "../internal/direct/TypeTraits.hpp"
#include "../parsing/Parent.hpp"
#include "../parsing/Parser.hpp"
#include "Raw.hpp"
#include "internal/DirectMsgPackBuf.hpp"
#include "internal/DirectMsgPackWrite.hpp"
#include "internal/NativeMsgPack.hpp"

namespace rfl::msgpack::native {

namespace internal {

template <class T, class... Ps>
inline void write_root_thunk(DirectMsgPackBuf& _buf, const void* _ptr) {
  const auto& obj = *static_cast<const T*>(_ptr);
  if constexpr (rfl::internal::direct::is_direct_processor_pack_v<
                    Processors<Ps...>>) {
    using CanonPs =
        rfl::internal::direct::canonical_direct_writer_processors_t<
            Processors<Ps...>>;
    DirectMsgPackWrite<CanonPs>::write_val(_buf, obj);
  } else {
    using ParentType = parsing::Parent<Writer>;
    NativeWriterState state{};
    state.direct_buf = &_buf;
    state.opts.msgpackr_records = _buf.msgpackr_records;
    const Writer w(&state);
    parsing::Parser<Reader, Writer, T, Processors<Ps...>>::write(
        w, obj, typename ParentType::Root{});
  }
}

}  // namespace internal

/// Appends the native MessagePack encoding of `_obj` directly into `_out`.
template <class... Ps>
void write_into(const auto& _obj, std::vector<std::byte>& _out,
                const WriteOptions& _opts = {}) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  internal::mp_write_root_into_vec(std::addressof(_obj),
                                   &internal::write_root_thunk<T, Ps...>, _out,
                                   _opts);
}

/// Appends the native MessagePack encoding of `_obj` directly into a
/// `std::string` without an intermediate `std::vector<std::byte>` copy.
template <class... Ps>
void write_into(const auto& _obj, std::string& _out,
                const WriteOptions& _opts = {}) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  internal::mp_write_root_into_str(std::addressof(_obj),
                                   &internal::write_root_thunk<T, Ps...>, _out,
                                   _opts);
}

/// Serializes `_obj` directly to MessagePack bytes in a `std::vector<std::byte>`
/// with zero external dependencies and no JSON round-trip.
template <class... Ps>
std::vector<std::byte> write(const auto& _obj, const WriteOptions& _opts = {}) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  return internal::mp_write_root_vec(std::addressof(_obj),
                                     &internal::write_root_thunk<T, Ps...>,
                                     _opts);
}

/// Serializes `_obj` directly to MessagePack bytes in a `std::string` with zero
/// external dependencies and no intermediate vector allocation.
template <class... Ps>
std::string write_string(const auto& _obj, const WriteOptions& _opts = {}) {
  using T = std::remove_cvref_t<decltype(_obj)>;
  return internal::mp_write_root_str(std::addressof(_obj),
                                     &internal::write_root_thunk<T, Ps...>,
                                     _opts);
}

}  // namespace rfl::msgpack::native

#endif
