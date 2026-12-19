#ifndef RFL_MSGPACK_NATIVE_READ_HPP_
#define RFL_MSGPACK_NATIVE_READ_HPP_

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Processors.hpp"
#include "../Result.hpp"
#include "../concepts.hpp"
#include "../internal/allow_raw_ptrs_v.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/cold.hpp"
#include "../internal/direct/StructMeta.hpp"
#include "../internal/direct/TypeTraits.hpp"
#include "../internal/fail_fast_v.hpp"
#include "../internal/noinline.hpp"
#include "../internal/wrap_in_rfl_array_t.hpp"
#include "../parsing/Parser.hpp"
#include "Raw.hpp"
#include "internal/DirectMsgPackBuf.hpp"
#include "internal/DirectMsgPackRead.hpp"
#include "internal/DirectMsgPackTraits.hpp"
#include "internal/NativeMsgPack.hpp"

namespace rfl::msgpack::native {

namespace internal {

template <class T, class ProcessorsType>
consteval bool fail_fast_blocks_direct_mp_reader() noexcept {
  if constexpr (rfl::internal::fail_fast_v<ProcessorsType>) {
    return rfl::internal::direct::fail_fast_has_user_reflection<T>();
  } else {
    return false;
  }
}

template <class T, class... Ps>
inline constexpr bool use_direct_mp_reader_v =
    std::is_same_v<T, std::remove_cvref_t<T>> &&
    !rfl::internal::direct::is_c_array_v<T> &&
    rfl::internal::direct::is_direct_processor_pack_v<Processors<Ps...>> &&
    !rfl::internal::allow_raw_ptrs_v<Processors<Ps...>> &&
    !fail_fast_blocks_direct_mp_reader<T, Processors<Ps...>>();

template <class T, class ReaderPs>
inline bool read_root_thunk(MpReadCtx& _ctx, void* _opt_out) {
  return DirectMsgPackRead<ReaderPs>::read_val_opt(
      _ctx, *static_cast<std::optional<T>*>(_opt_out));
}

template <class T>
inline void reset_opt_thunk(void* _opt_out) noexcept {
  static_cast<std::optional<T>*>(_opt_out)->reset();
}

template <class T>
RFL_COLD inline void reset_and_retie_in_place_thunk(void* _obj,
                                                    void** _ptrs) noexcept {
  T* const cur = static_cast<T*>(_obj);
  cur->~T();
  T* const fresh = ::new (_obj) T();
  const auto fresh_refs = rfl::internal::direct::tie_flattened_fields(*fresh);
  std::memcpy(_ptrs, fresh_refs.ptrs, sizeof(fresh_refs.ptrs));
}

template <class T, class ReaderPs>
consteval bool use_direct_root_struct_in_place() noexcept {
  using R = DirectMsgPackRead<ReaderPs>;
  if constexpr (R::template kIsDirectStruct<T>) {
    return R::template kUseInPlaceStruct<T> &&
           std::is_nothrow_default_constructible_v<T>;
  } else {
    return false;
  }
}

template <class T, class ReaderPs>
consteval bool use_direct_root_struct_slots() noexcept {
  using R = DirectMsgPackRead<ReaderPs>;
  if constexpr (R::template kIsDirectStruct<T>) {
    return !R::template kUseInPlaceStruct<T>;
  } else {
    return false;
  }
}

#ifndef REFLECTCPP_USE_STD_EXPECTED
template <class T, class ReaderPs>
RFL_NOINLINE Result<T> read_direct_span_in_place(
    const std::span<const std::byte> _bytes,
    const ReadOptions& _opts) noexcept {
  using R = DirectMsgPackRead<ReaderPs>;
  using Holder = typename R::template ReadPlanHolder<T, false>;
  using M = rfl::internal::direct::StructLayoutMeta<T, ReaderPs>;
  constexpr bool kNeedsResetOnRetry =
      (M::kPosExtra >= 0) || M::kHasDefaultVal || M::kDefaultIfMissing;
  using Builder = rfl::internal::cpp20::ResultBuilderAccess;
  Result<T> res = Builder::make_uninit<T>();
  T* const obj = ::new (Builder::raw_storage(res)) T();
  Builder::mark_value(res);
  auto refs = rfl::internal::direct::tie_flattened_fields(*obj);
  const bool fresh = R::fresh_empty_flag(*obj);
  alignas(Error) std::byte err_buf[sizeof(Error)];
  const bool ok = [&]() noexcept {
    if constexpr (!kNeedsResetOnRetry && !Holder::kHasCustom &&
                  !Holder::kDirectResetFn && !Holder::kHasAuxStruct) {
      if (fresh) [[likely]] {
        return mp_read_root_struct_plain_into_buf(
            _bytes, _opts, Holder::kPlanBlob.data(), Holder::packed_names_ptr(),
            refs.ptrs, err_buf);
      }
      const MpReadPlanRef plan_ref = Holder::plan_ref(false);
      return mp_read_root_struct_in_place_into_buf(_bytes, _opts, &plan_ref,
                                                   refs.ptrs, err_buf);
    } else {
      const MpReadPlanRef plan_ref = Holder::plan_ref(fresh);
      if constexpr (kNeedsResetOnRetry) {
        return mp_read_root_struct_in_place_resettable_into_buf(
            _bytes, _opts, &plan_ref, refs.ptrs, err_buf, obj,
            &reset_and_retie_in_place_thunk<T>);
      } else {
        return mp_read_root_struct_in_place_into_buf(_bytes, _opts, &plan_ref,
                                                     refs.ptrs, err_buf);
      }
    }
  }();
  if (!ok) [[unlikely]] {
    Builder::destroy_value_to_uninit(res);
    mp_move_and_destroy_err_into(Builder::raw_storage(res), err_buf);
    Builder::mark_error(res);
  }
  return res;
}

template <class T, class ReaderPs>
RFL_ALWAYS_INLINE Result<T> read_direct_span_slots(
    const std::span<const std::byte> _bytes,
    const ReadOptions& _opts) noexcept {
  using R = DirectMsgPackRead<ReaderPs>;
  using Builder = rfl::internal::cpp20::ResultBuilderAccess;
  Result<T> res = Builder::make_uninit<T>();
  bool ok = false;
  if constexpr (use_direct_root_struct_slots<T, ReaderPs>()) {
    using Holder = typename R::template ReadPlanHolder<T, true>;
    constexpr bool kNeedFill = mp_struct_slots_need_fill<T, ReaderPs>();
    if constexpr (!Holder::kHasCustom && !Holder::kHasAuxStruct) {
      ok = mp_read_root_struct_slots_plain_into_err(
          _bytes, _opts, Holder::kPlanBlob.data(), Holder::packed_names_ptr(),
          Builder::raw_storage(res), &read_struct_slots_into_raw<T, kNeedFill>);
    } else {
      const MpReadPlanRef plan_ref = Holder::plan_ref();
      ok = mp_read_root_struct_slots_into_err(
          _bytes, _opts, &plan_ref, Builder::raw_storage(res),
          &read_struct_slots_into_raw<T, kNeedFill>);
    }
  } else {
    using NTPlan = typename R::template NamedTupleReadPlanHolder<T>;
    if constexpr (!NTPlan::kHasCustom && !NTPlan::kHasAuxStruct) {
      ok = mp_read_root_struct_slots_plain_into_err(
          _bytes, _opts, NTPlan::kPlanBlob.data(),
          static_cast<const void*>(NTPlan::kPackedNames.data),
          Builder::raw_storage(res),
          &read_named_tuple_slots_into_raw<T, NTPlan::kHasOptionalFields>);
    } else {
      const MpReadPlanRef plan_ref = NTPlan::plan_ref();
      ok = mp_read_root_struct_slots_into_err(
          _bytes, _opts, &plan_ref, Builder::raw_storage(res),
          &read_named_tuple_slots_into_raw<T, NTPlan::kHasOptionalFields>);
    }
  }
  if (ok) [[likely]] {
    Builder::mark_value(res);
  } else {
    Builder::mark_error(res);
  }
  return res;
}

template <class T, class ReaderPs>
RFL_NOINLINE Result<T> read_direct_node_in_place(
    const Reader::InputVarType& _var) noexcept {
  using R = DirectMsgPackRead<ReaderPs>;
  using Holder = typename R::template ReadPlanHolder<T, false>;
  using Builder = rfl::internal::cpp20::ResultBuilderAccess;
  Result<T> res = Builder::make_uninit<T>();
  T* const obj = ::new (Builder::raw_storage(res)) T();
  Builder::mark_value(res);
  auto refs = rfl::internal::direct::tie_flattened_fields(*obj);
  const bool fresh = R::fresh_empty_flag(*obj);
  alignas(Error) std::byte err_buf[sizeof(Error)];
  const bool ok = [&]() noexcept {
    if constexpr (!Holder::kHasCustom && !Holder::kDirectResetFn &&
                  !Holder::kHasAuxStruct) {
      if (fresh) [[likely]] {
        return mp_read_root_node_struct_plain_into_buf(
            _var.doc, _var.idx, Holder::kPlanBlob.data(),
            Holder::packed_names_ptr(), refs.ptrs, err_buf);
      }
      const MpReadPlanRef plan_ref = Holder::plan_ref(false);
      return mp_read_root_node_struct_in_place_into_buf(
          _var.doc, _var.idx, &plan_ref, refs.ptrs, err_buf);
    } else {
      const MpReadPlanRef plan_ref = Holder::plan_ref(fresh);
      return mp_read_root_node_struct_in_place_into_buf(
          _var.doc, _var.idx, &plan_ref, refs.ptrs, err_buf);
    }
  }();
  if (!ok) [[unlikely]] {
    Builder::destroy_value_to_uninit(res);
    mp_move_and_destroy_err_into(Builder::raw_storage(res), err_buf);
    Builder::mark_error(res);
  }
  return res;
}

template <class T, class ReaderPs>
RFL_NOINLINE Result<T> read_direct_node_slots(
    const Reader::InputVarType& _var) noexcept {
  using R = DirectMsgPackRead<ReaderPs>;
  using Builder = rfl::internal::cpp20::ResultBuilderAccess;
  Result<T> res = Builder::make_uninit<T>();
  bool ok = false;
  if constexpr (use_direct_root_struct_slots<T, ReaderPs>()) {
    constexpr bool kNeedFill = mp_struct_slots_need_fill<T, ReaderPs>();
    const MpReadPlanRef plan_ref =
        R::template ReadPlanHolder<T, true>::plan_ref();
    ok = mp_read_root_node_struct_slots_into_err(
        _var.doc, _var.idx, &plan_ref, Builder::raw_storage(res),
        &read_struct_slots_into_raw<T, kNeedFill>);
  } else {
    using NTPlan = typename R::template NamedTupleReadPlanHolder<T>;
    const MpReadPlanRef plan_ref = NTPlan::plan_ref();
    ok = mp_read_root_node_struct_slots_into_err(
        _var.doc, _var.idx, &plan_ref, Builder::raw_storage(res),
        &read_named_tuple_slots_into_raw<T, NTPlan::kHasOptionalFields>);
  }
  if (ok) [[likely]] {
    Builder::mark_value(res);
  } else {
    Builder::mark_error(res);
  }
  return res;
}
#endif

template <class T, class ReaderPs>
RFL_NOINLINE Result<T> read_direct_span_generic(
    const std::span<const std::byte> _bytes,
    const ReadOptions& _opts) noexcept {
#ifdef REFLECTCPP_USE_STD_EXPECTED
  using R = DirectMsgPackRead<ReaderPs>;
  if constexpr (use_direct_root_struct_in_place<T, ReaderPs>()) {
    using M = rfl::internal::direct::StructLayoutMeta<T, ReaderPs>;
    constexpr bool kNeedsResetOnRetry =
        (M::kPosExtra >= 0) || M::kHasDefaultVal || M::kDefaultIfMissing;
    Result<T> res(std::in_place);
    auto refs = rfl::internal::direct::tie_flattened_fields(*res);
    const MpReadPlanRef plan_ref =
        R::template ReadPlanHolder<T, false>::plan_ref(
            R::fresh_empty_flag(*res));
    auto err = [&]() noexcept {
      if constexpr (kNeedsResetOnRetry) {
        return mp_read_root_struct_in_place_resettable(
            _bytes, _opts, &plan_ref, refs.ptrs, std::addressof(*res),
            &reset_and_retie_in_place_thunk<T>);
      } else {
        return mp_read_root_struct_in_place(_bytes, _opts, &plan_ref,
                                            refs.ptrs);
      }
    }();
    if (err) [[unlikely]] {
      res = error(std::move(*err));
    }
    return res;
  }
#endif
  std::optional<T> out;
  if (auto err = mp_read_root(_bytes, _opts, &out,
                              &read_root_thunk<T, ReaderPs>,
                              &reset_opt_thunk<T>)) [[unlikely]] {
    return error(std::move(*err));
  }
  return Result<T>(std::move(*out));
}

template <class T, class ReaderPs>
RFL_NOINLINE Result<T> read_direct_node_generic(
    const Reader::InputVarType& _var) noexcept {
#ifdef REFLECTCPP_USE_STD_EXPECTED
  using R = DirectMsgPackRead<ReaderPs>;
  if constexpr (use_direct_root_struct_in_place<T, ReaderPs>()) {
    Result<T> res(std::in_place);
    auto refs = rfl::internal::direct::tie_flattened_fields(*res);
    const MpReadPlanRef plan_ref =
        R::template ReadPlanHolder<T, false>::plan_ref(
            R::fresh_empty_flag(*res));
    if (auto err = mp_read_root_node_struct_in_place(_var.doc, _var.idx,
                                                     &plan_ref, refs.ptrs))
        [[unlikely]] {
      res = error(std::move(*err));
    }
    return res;
  }
#endif
  std::optional<T> out;
  if (auto err = mp_read_root_node(_var.doc, _var.idx, &out,
                                   &read_root_thunk<T, ReaderPs>,
                                   &reset_opt_thunk<T>)) [[unlikely]] {
    return error(std::move(*err));
  }
  return Result<T>(std::move(*out));
}

template <class T, class ReaderPs>
RFL_ALWAYS_INLINE Result<T> read_direct_span(
    const std::span<const std::byte> _bytes,
    const ReadOptions& _opts) noexcept {
#ifndef REFLECTCPP_USE_STD_EXPECTED
  using R = DirectMsgPackRead<ReaderPs>;
  if constexpr (use_direct_root_struct_in_place<T, ReaderPs>()) {
    return read_direct_span_in_place<T, ReaderPs>(_bytes, _opts);
  } else if constexpr (use_direct_root_struct_slots<T, ReaderPs>() ||
                       R::template kIsDirectNamedTuple<T>) {
    return read_direct_span_slots<T, ReaderPs>(_bytes, _opts);
  } else {
    return read_direct_span_generic<T, ReaderPs>(_bytes, _opts);
  }
#else
  return read_direct_span_generic<T, ReaderPs>(_bytes, _opts);
#endif
}

template <class T, class ReaderPs>
RFL_ALWAYS_INLINE Result<T> read_direct_node(
    const Reader::InputVarType& _var) noexcept {
#ifndef REFLECTCPP_USE_STD_EXPECTED
  using R = DirectMsgPackRead<ReaderPs>;
  if constexpr (use_direct_root_struct_in_place<T, ReaderPs>()) {
    return read_direct_node_in_place<T, ReaderPs>(_var);
  } else if constexpr (use_direct_root_struct_slots<T, ReaderPs>() ||
                       R::template kIsDirectNamedTuple<T>) {
    return read_direct_node_slots<T, ReaderPs>(_var);
  } else {
    return read_direct_node_generic<T, ReaderPs>(_var);
  }
#else
  return read_direct_node_generic<T, ReaderPs>(_var);
#endif
}

}  // namespace internal

/// Deserializes `T` directly from raw MessagePack bytes (zero-DOM streaming
/// fast path, zero external dependencies). Rejects truncated input, trailing
/// bytes, reserved `0xc1`, and excessive nesting depth.
template <class T, class... Ps>
RFL_ALWAYS_INLINE Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const std::span<const std::byte> _bytes,
    const ReadOptions& _opts = {}) noexcept {
  if constexpr (internal::use_direct_mp_reader_v<T, Ps...>) {
    using ReaderPs = internal::direct_mp_reader_processors_t<T, Ps...>;
    return internal::read_direct_span<T, ReaderPs>(_bytes, _opts);
  } else {
    internal::MsgPackDoc doc;
    if (auto err = internal::parse_doc(_bytes, _opts, doc, true)) {
      return error(std::move(*err));
    }
    const Reader r{};
    return parsing::Parser<Reader, Writer, T, Processors<Ps...>>::read(
        r, Reader::InputVarType{&doc, doc.root});
  }
}

/// Deserializes `T` from an already-parsed native MessagePack DOM node
/// (e.g. `rfl::rpc::effect::msgpack` pre-parsed payload). Routes through the
/// zero-DOM direct reader via raw slice (or stack-normalized bytes for
/// `msgpackr` record streams) so callers avoid legacy `Parser` bloat.
template <class T, class... Ps>
RFL_ALWAYS_INLINE Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const Reader::InputVarType& _var) noexcept {
  if constexpr (internal::use_direct_mp_reader_v<T, Ps...> &&
                !std::is_same_v<std::remove_cvref_t<T>, Generic> &&
                (!Reader::template has_custom_constructor<
                     std::remove_cvref_t<T>> ||
                 internal::has_direct_codec_read_v<T>)) {
    using ReaderPs = internal::direct_mp_reader_processors_t<T, Ps...>;
    return internal::read_direct_node<T, ReaderPs>(_var);
  } else {
    const Reader r{};
    return parsing::Parser<Reader, Writer, T, Processors<Ps...>>::read(r, _var);
  }
}

template <class T, class... Ps>
RFL_ALWAYS_INLINE Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const std::string_view _bytes, const ReadOptions& _opts = {}) noexcept {
  return read<T, Ps...>(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_bytes.data()), _bytes.size()),
      _opts);
}

template <class T, class... Ps>
RFL_ALWAYS_INLINE Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const concepts::ByteLike auto* _bytes, const std::size_t _size,
    const ReadOptions& _opts = {}) noexcept {
  if (_bytes == nullptr && _size != 0U) [[unlikely]] {
    return error(internal::mp_null_ptr_error());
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
RFL_ALWAYS_INLINE Result<rfl::internal::wrap_in_rfl_array_t<T>> read(
    const Container& _bytes, const ReadOptions& _opts = {}) noexcept {
  return read<T, Ps...>(
      std::span<const std::byte>(
          reinterpret_cast<const std::byte*>(_bytes.data()), _bytes.size()),
      _opts);
}

}  // namespace rfl::msgpack::native

#endif
