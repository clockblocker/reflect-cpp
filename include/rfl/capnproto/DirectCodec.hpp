#ifndef RFL_CAPNPROTO_DIRECTCODEC_HPP_
#define RFL_CAPNPROTO_DIRECTCODEC_HPP_

#include <capnp/any.h>
#include <capnp/blob.h>
#include <capnp/common.h>
#include <capnp/layout.h>
#include <capnp/message.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../Result.hpp"
#include "../Variant.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/bind_to_tuple.hpp"
#include "../internal/ptr_cast.hpp"
#include "DirectPlan.hpp"

namespace rfl::internal::capnproto {

RFL_ALWAYS_INLINE std::uint32_t direct_safe_u32(const std::size_t _n) {
  if (_n > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
      [[unlikely]] {
    throw std::overflow_error("Cap'n Proto length exceeds uint32_t max.");
  }
  return static_cast<std::uint32_t>(_n);
}

RFL_ALWAYS_INLINE capnp::_::StructSize direct_node_size(
    const NodePlan& _node) noexcept {
  return capnp::_::StructSize(
      capnp::bounded(_node.data_words) * capnp::WORDS,
      capnp::bounded(_node.pointer_count) * capnp::POINTERS);
}

template <class Elem>
constexpr capnp::ElementSize direct_scalar_element_size() noexcept {
  using U = direct_unwrapped_t<Elem>;
  constexpr auto cat = value_category_v<U>;
  if constexpr (cat == ValueCategory::Enum) {
    return capnp::ElementSize::FOUR_BYTES;
  } else if constexpr (cat == ValueCategory::Literal) {
    return capnp::ElementSize::TWO_BYTES;
  } else {
    using W = wire_scalar_t<U>;
    if constexpr (std::is_same_v<W, bool>) {
      return capnp::ElementSize::BIT;
    } else if constexpr (sizeof(W) == 1) {
      return capnp::ElementSize::BYTE;
    } else if constexpr (sizeof(W) == 2) {
      return capnp::ElementSize::TWO_BYTES;
    } else if constexpr (sizeof(W) == 4) {
      return capnp::ElementSize::FOUR_BYTES;
    } else {
      return capnp::ElementSize::EIGHT_BYTES;
    }
  }
}

// ---------------------------------------------------------------------------
// Direct Writer
// ---------------------------------------------------------------------------

template <class T>
inline constexpr std::size_t struct_field_count_v =
    []<class... Fs>(TypeList<Fs...>) { return sizeof...(Fs); }(
        direct_field_list_t<direct_unwrapped_t<T>>{});

template <class T>
inline auto load_struct_slots(const CompiledPlan& _plan,
                              const std::uint32_t _node_idx) noexcept {
  constexpr std::size_t N = struct_field_count_v<T>;
  std::array<SlotPlan, N> arr{};
  if constexpr (N > 0) {
    const auto* src = _plan.slots.data() + _plan.nodes[_node_idx].slot_start;
    for (std::size_t i = 0; i < N; ++i) {
      arr[i] = src[i];
    }
  }
  return arr;
}

template <class T, std::size_t N>
RFL_ALWAYS_INLINE void direct_write_struct_with_slots(
    const T& _obj, capnp::_::StructBuilder _sb, const CompiledPlan& _plan,
    const std::array<SlotPlan, N>& _slots);

template <class T>
inline void direct_write_struct(const T& _obj, capnp::_::StructBuilder _sb,
                                const CompiledPlan& _plan,
                                std::uint32_t _node_idx);

template <class T>
inline void direct_write_pointer(const T& _val, capnp::_::PointerBuilder _pb,
                                 const CompiledPlan& _plan,
                                 std::uint32_t _child_node);

template <class T>
inline void direct_write_standalone_union(const T& _val,
                                          capnp::_::StructBuilder _sb,
                                          const CompiledPlan& _plan,
                                          std::uint32_t _node_idx);

template <class MapT>
inline void direct_write_map_struct(const MapT& _map,
                                    capnp::_::StructBuilder _sb,
                                    const CompiledPlan& _plan,
                                    std::uint32_t _node_idx);

template <bool InStruct, class FieldT>
RFL_ALWAYS_INLINE void direct_write_struct_member(const FieldT& _raw_field,
                                                  capnp::_::StructBuilder _sb,
                                                  const CompiledPlan& _plan,
                                                  const SlotPlan& _fslot);

template <class T>
RFL_ALWAYS_INLINE void direct_write_data_slot(const T& _raw,
                                              capnp::_::StructBuilder _sb,
                                              const std::uint32_t _offset) {
  const auto& _val = direct_unwrap_cref(_raw);
  using U = direct_unwrapped_t<T>;
  constexpr auto cat = value_category_v<U>;
  if constexpr (cat == ValueCategory::Scalar) {
    using W = wire_scalar_t<U>;
    _sb.setDataField<W>(capnp::assumeDataOffset(_offset),
                        static_cast<W>(_val));
  } else if constexpr (cat == ValueCategory::Enum) {
    _sb.setDataField<std::int32_t>(
        capnp::assumeDataOffset(_offset),
        static_cast<std::int32_t>(
            static_cast<std::underlying_type_t<U>>(_val)));
  } else if constexpr (cat == ValueCategory::Literal) {
    _sb.setDataField<std::uint16_t>(capnp::assumeDataOffset(_offset),
                                    static_cast<std::uint16_t>(_val.value()));
  }
}

template <class T>
RFL_ALWAYS_INLINE void direct_write_slot(const T& _raw,
                                         capnp::_::StructBuilder _sb,
                                         const CompiledPlan& _plan,
                                         const SlotPlan& _slot) {
  const auto& _val = direct_unwrap_cref(_raw);
  using U = direct_unwrapped_t<T>;
  if constexpr (is_scalar_value_v<U>) {
    direct_write_data_slot(_val, _sb, _slot.offset);
  } else {
    direct_write_pointer(
        _val, _sb.getPointerField(capnp::assumePointerOffset(_slot.offset)),
        _plan, _slot.child_node);
  }
}

template <class Container>
inline void direct_write_sequence(const Container& _raw_seq,
                                  capnp::_::PointerBuilder _pb,
                                  const CompiledPlan& _plan,
                                  const std::uint32_t _child_node) {
  const auto& _seq = direct_unwrap_cref(_raw_seq);
  using RawElem = typename direct_unwrapped_t<Container>::value_type;
  using Elem = direct_unwrapped_t<RawElem>;
  constexpr auto ecat = value_category_v<Elem>;
  const std::uint32_t n = direct_safe_u32(_seq.size());

  if constexpr (ecat == ValueCategory::Scalar) {
    using W = wire_scalar_t<Elem>;
    auto lb = _pb.initList(direct_scalar_element_size<Elem>(),
                           capnp::bounded(n) * capnp::ELEMENTS);
    for (std::uint32_t i = 0; i < n; ++i) {
      if constexpr (std::is_same_v<RawElem, Elem>) {
        lb.template setDataElement<W>(capnp::bounded(i) * capnp::ELEMENTS,
                                      static_cast<W>(_seq[i]));
      } else {
        lb.template setDataElement<W>(
            capnp::bounded(i) * capnp::ELEMENTS,
            static_cast<W>(direct_unwrap_cref(_seq[i])));
      }
    }
  } else if constexpr (ecat == ValueCategory::Enum) {
    auto lb = _pb.initList(capnp::ElementSize::FOUR_BYTES,
                           capnp::bounded(n) * capnp::ELEMENTS);
    for (std::uint32_t i = 0; i < n; ++i) {
      lb.setDataElement<std::int32_t>(
          capnp::bounded(i) * capnp::ELEMENTS,
          static_cast<std::int32_t>(static_cast<std::underlying_type_t<Elem>>(
              direct_unwrap_cref(_seq[i]))));
    }
  } else if constexpr (ecat == ValueCategory::Literal) {
    auto lb = _pb.initList(capnp::ElementSize::TWO_BYTES,
                           capnp::bounded(n) * capnp::ELEMENTS);
    for (std::uint32_t i = 0; i < n; ++i) {
      lb.setDataElement<std::uint16_t>(
          capnp::bounded(i) * capnp::ELEMENTS,
          static_cast<std::uint16_t>(direct_unwrap_cref(_seq[i]).value()));
    }
  } else if constexpr (ecat == ValueCategory::Struct) {
    const auto cached_slots = load_struct_slots<Elem>(_plan, _child_node);
    auto lb = _pb.initStructList(capnp::bounded(n) * capnp::ELEMENTS,
                                 direct_node_size(_plan.nodes[_child_node]));
    for (std::uint32_t i = 0; i < n; ++i) {
      direct_write_struct_with_slots(
          direct_unwrap_cref(_seq[i]),
          lb.getStructElement(capnp::bounded(i) * capnp::ELEMENTS), _plan,
          cached_slots);
    }
  } else if constexpr (ecat == ValueCategory::Map) {
    auto lb = _pb.initStructList(capnp::bounded(n) * capnp::ELEMENTS,
                                 direct_node_size(_plan.nodes[_child_node]));
    for (std::uint32_t i = 0; i < n; ++i) {
      direct_write_map_struct(
          direct_unwrap_cref(_seq[i]),
          lb.getStructElement(capnp::bounded(i) * capnp::ELEMENTS), _plan,
          _child_node);
    }
  } else if constexpr (ecat == ValueCategory::OptionalLike ||
                       ecat == ValueCategory::VariantLike) {
    auto lb = _pb.initStructList(capnp::bounded(n) * capnp::ELEMENTS,
                                 direct_node_size(_plan.nodes[_child_node]));
    for (std::uint32_t i = 0; i < n; ++i) {
      direct_write_standalone_union(
          direct_unwrap_cref(_seq[i]),
          lb.getStructElement(capnp::bounded(i) * capnp::ELEMENTS), _plan,
          _child_node);
    }
  } else {
    auto lb = _pb.initList(capnp::ElementSize::POINTER,
                           capnp::bounded(n) * capnp::ELEMENTS);
    for (std::uint32_t i = 0; i < n; ++i) {
      direct_write_pointer(
          direct_unwrap_cref(_seq[i]),
          lb.getPointerElement(capnp::bounded(i) * capnp::ELEMENTS), _plan,
          _child_node);
    }
  }
}

template <class MapT>
inline void direct_write_map_struct(const MapT& _raw_map,
                                    capnp::_::StructBuilder _sb,
                                    const CompiledPlan& _plan,
                                    const std::uint32_t _node_idx) {
  const auto& _map = direct_unwrap_cref(_raw_map);
  const auto& map_node = _plan.nodes[_node_idx];
  const auto& entries_slot = _plan.slots[map_node.slot_start];
  const auto& entry_node = _plan.nodes[entries_slot.child_node];
  const auto& key_slot = _plan.slots[entry_node.slot_start];
  const auto& val_slot = _plan.slots[entry_node.slot_start + 1];

  const std::uint32_t n = direct_safe_u32(_map.size());
  auto entries =
      _sb.getPointerField(capnp::assumePointerOffset(entries_slot.offset))
          .initStructList(capnp::bounded(n) * capnp::ELEMENTS,
                          direct_node_size(entry_node));
  std::uint32_t idx = 0;
  for (const auto& [k, v] : _map) {
    auto entry =
        entries.getStructElement(capnp::bounded(idx++) * capnp::ELEMENTS);
    direct_write_pointer(
        k, entry.getPointerField(capnp::assumePointerOffset(key_slot.offset)),
        _plan, key_slot.child_node);
    direct_write_slot(v, entry, _plan, val_slot);
  }
}

template <class T>
inline void direct_write_pointer(const T& _raw, capnp::_::PointerBuilder _pb,
                                 const CompiledPlan& _plan,
                                 const std::uint32_t _child_node) {
  const auto& _val = direct_unwrap_cref(_raw);
  using U = direct_unwrapped_t<T>;
  constexpr auto cat = value_category_v<U>;

  if constexpr (cat == ValueCategory::String) {
    const std::uint32_t n = direct_safe_u32(_val.size());
    auto tb = _pb.initBlob<capnp::Text>(capnp::bounded(n) * capnp::BYTES);
    if (n > 0) {
      std::memcpy(tb.begin(), _val.data(), n);
    }
  } else if constexpr (cat == ValueCategory::Bytes) {
    const std::uint32_t n = direct_safe_u32(_val.size());
    auto db = _pb.initBlob<capnp::Data>(capnp::bounded(n) * capnp::BYTES);
    if (n > 0) {
      std::memcpy(db.begin(), _val.data(), n);
    }
  } else if constexpr (cat == ValueCategory::Vector ||
                       cat == ValueCategory::Array) {
    direct_write_sequence(_val, _pb, _plan, _child_node);
  } else if constexpr (cat == ValueCategory::Map) {
    direct_write_map_struct(
        _val, _pb.initStruct(direct_node_size(_plan.nodes[_child_node])), _plan,
        _child_node);
  } else if constexpr (cat == ValueCategory::Struct) {
    direct_write_struct(
        _val, _pb.initStruct(direct_node_size(_plan.nodes[_child_node])), _plan,
        _child_node);
  } else if constexpr (cat == ValueCategory::OptionalLike ||
                       cat == ValueCategory::VariantLike) {
    direct_write_standalone_union(
        _val, _pb.initStruct(direct_node_size(_plan.nodes[_child_node])), _plan,
        _child_node);
  }
}

template <bool InStruct, class VariantT, std::size_t... Is>
RFL_ALWAYS_INLINE void direct_write_variant_impl(
    const VariantT& _val, capnp::_::StructBuilder _sb,
    const CompiledPlan& _plan, const std::uint32_t _disc_offset,
    const SlotPlan* _members, std::index_sequence<Is...>) {
  using U = direct_unwrapped_t<VariantT>;
  const std::size_t active = _val.index();
  _sb.setDataField<std::uint16_t>(capnp::assumeDataOffset(_disc_offset),
                                  static_cast<std::uint16_t>(active));
  auto write_alt = [&]<std::size_t I>() {
    if constexpr (is_variant_like<U>::is_rfl_variant) {
      direct_write_struct_member<InStruct>(rfl::get<static_cast<int>(I)>(_val),
                                           _sb, _plan, _members[I]);
    } else {
      direct_write_struct_member<InStruct>(std::get<I>(_val), _sb, _plan,
                                           _members[I]);
    }
  };
  static_cast<void>(
      ((active == Is ? (write_alt.template operator()<Is>(), true) : false) ||
       ...));
}

template <bool InStruct, class OptT>
RFL_ALWAYS_INLINE void direct_write_optional_impl(
    const OptT& _val, capnp::_::StructBuilder _sb, const CompiledPlan& _plan,
    const std::uint32_t _disc_offset, const SlotPlan& _some_slot) {
  if (static_cast<bool>(_val)) {
    _sb.setDataField<std::uint16_t>(capnp::assumeDataOffset(_disc_offset),
                                    std::uint16_t{0});
    direct_write_struct_member<InStruct>(*_val, _sb, _plan, _some_slot);
  } else {
    _sb.setDataField<std::uint16_t>(capnp::assumeDataOffset(_disc_offset),
                                    std::uint16_t{1});
  }
}

template <class T>
inline void direct_write_standalone_union(const T& _raw,
                                          capnp::_::StructBuilder _sb,
                                          const CompiledPlan& _plan,
                                          const std::uint32_t _node_idx) {
  const auto& _val = direct_unwrap_cref(_raw);
  using U = direct_unwrapped_t<T>;
  const auto& node = _plan.nodes[_node_idx];
  const auto* members = _plan.slots.data() + node.slot_start;
  if constexpr (is_optional_like<U>::value) {
    direct_write_optional_impl<false>(_val, _sb, _plan, node.disc_offset,
                                      members[0]);
  } else {
    direct_write_variant_impl<false>(
        _val, _sb, _plan, node.disc_offset, members,
        std::make_index_sequence<is_variant_like<U>::size>{});
  }
}

template <bool InStruct, class FieldT>
RFL_ALWAYS_INLINE void direct_write_struct_member(const FieldT& _raw_field,
                                                  capnp::_::StructBuilder _sb,
                                                  const CompiledPlan& _plan,
                                                  const SlotPlan& _fslot) {
  const auto& _field = direct_unwrap_cref(_raw_field);
  using U = direct_unwrapped_t<FieldT>;
  if constexpr (!InStruct || !is_inline_union_type_v<U>) {
    direct_write_slot(_field, _sb, _plan, _fslot);
  } else if constexpr (is_optional_like<U>::value) {
    direct_write_optional_impl<true>(_field, _sb, _plan, _fslot.disc_offset,
                                     _plan.union_slots[_fslot.union_start]);
  } else {
    direct_write_variant_impl<true>(
        _field, _sb, _plan, _fslot.disc_offset,
        _plan.union_slots.data() + _fslot.union_start,
        std::make_index_sequence<is_variant_like<U>::size>{});
  }
}

template <class T, std::size_t N>
RFL_ALWAYS_INLINE void direct_write_struct_with_slots(
    const T& _raw_obj, capnp::_::StructBuilder _sb, const CompiledPlan& _plan,
    const std::array<SlotPlan, N>& _slots) {
  const auto& _obj = direct_unwrap_cref(_raw_obj);
  rfl::internal::apply_to_fields(_obj, [&](const auto&... _fields) {
    if constexpr (sizeof...(_fields) > 0) {
      [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        (direct_write_struct_member<true>(_fields, _sb, _plan, _slots[Is]),
         ...);
      }(std::make_index_sequence<sizeof...(_fields)>{});
    }
  });
}

template <class T>
inline void direct_write_struct(const T& _obj, capnp::_::StructBuilder _sb,
                                const CompiledPlan& _plan,
                                const std::uint32_t _node_idx) {
  const auto cached_slots = load_struct_slots<T>(_plan, _node_idx);
  direct_write_struct_with_slots(_obj, _sb, _plan, cached_slots);
}

template <class ObjType>
inline void populate_message_direct(
    const ObjType& _obj, capnp::MallocMessageBuilder* _message_builder,
    const CompiledPlan& _plan) {
  auto root_ptr =
      capnp::_::PointerHelpers<capnp::AnyPointer>::getInternalBuilder(
          _message_builder->initRoot<capnp::AnyPointer>());
  auto root_sb = root_ptr.initStruct(direct_node_size(_plan.nodes[0]));
  direct_write_struct(_obj, root_sb, _plan, 0);
}

// ---------------------------------------------------------------------------
// Direct Reader
// ---------------------------------------------------------------------------

template <class T, std::size_t N>
RFL_ALWAYS_INLINE bool direct_read_struct_with_slots_into(
    capnp::_::StructReader _sr, T& _out, const CompiledPlan& _plan,
    const std::array<SlotPlan, N>& _slots, rfl::Error* _err);

template <class T>
inline bool direct_read_struct_into(capnp::_::StructReader _sr, T& _out,
                                    const CompiledPlan& _plan,
                                    std::uint32_t _node_idx, rfl::Error* _err);

template <class T>
inline bool direct_read_pointer_into(capnp::_::PointerReader _pr, T& _out,
                                     const CompiledPlan& _plan,
                                     std::uint32_t _child_node,
                                     rfl::Error* _err);

template <class T>
inline bool direct_read_standalone_union_into(capnp::_::StructReader _sr,
                                              T& _out,
                                              const CompiledPlan& _plan,
                                              std::uint32_t _node_idx,
                                              rfl::Error* _err);

template <class MapT>
inline bool direct_read_map_struct_into(capnp::_::StructReader _sr, MapT& _out,
                                        const CompiledPlan& _plan,
                                        std::uint32_t _node_idx,
                                        rfl::Error* _err);

template <bool InStruct, class FieldT>
RFL_ALWAYS_INLINE bool direct_read_struct_member_into(
    capnp::_::StructReader _sr, FieldT& _raw_field, const CompiledPlan& _plan,
    const SlotPlan& _fslot, rfl::Error* _err);

template <class LitT>
RFL_ALWAYS_INLINE bool direct_read_literal_raw(const std::uint16_t _raw,
                                               LitT& _out,
                                               rfl::Error* _err) {
  if (static_cast<std::size_t>(_raw) >= LitT::size()) [[unlikely]] {
    *_err = rfl::Error("Enum value " + std::to_string(_raw) +
                       " out of range.");
    return false;
  }
  auto parsed = LitT::from_value(static_cast<typename LitT::ValueType>(_raw));
  if (!parsed) [[unlikely]] {
    *_err = std::move(parsed.error());
    return false;
  }
  _out = *parsed;
  return true;
}

template <class T>
RFL_ALWAYS_INLINE bool direct_read_data_slot_into(capnp::_::StructReader _sr,
                                                  T& _raw_out,
                                                  const std::uint32_t _offset,
                                                  rfl::Error* _err) {
  auto& _out = direct_unwrap_mref(_raw_out);
  using U = direct_unwrapped_t<T>;
  constexpr auto cat = value_category_v<U>;
  if constexpr (cat == ValueCategory::Scalar) {
    using W = wire_scalar_t<U>;
    _out = static_cast<U>(
        _sr.getDataField<W>(capnp::assumeDataOffset(_offset)));
    return true;
  } else if constexpr (cat == ValueCategory::Enum) {
    const auto raw =
        _sr.getDataField<std::int32_t>(capnp::assumeDataOffset(_offset));
    _out = static_cast<U>(static_cast<std::underlying_type_t<U>>(raw));
    return true;
  } else if constexpr (cat == ValueCategory::Literal) {
    const auto raw =
        _sr.getDataField<std::uint16_t>(capnp::assumeDataOffset(_offset));
    return direct_read_literal_raw(raw, _out, _err);
  } else {
    return true;
  }
}

template <class T>
RFL_ALWAYS_INLINE bool direct_read_slot_into(capnp::_::StructReader _sr,
                                             T& _raw_out,
                                             const CompiledPlan& _plan,
                                             const SlotPlan& _slot,
                                             rfl::Error* _err) {
  auto& _out = direct_unwrap_mref(_raw_out);
  using U = direct_unwrapped_t<T>;
  if constexpr (is_scalar_value_v<U>) {
    return direct_read_data_slot_into(_sr, _out, _slot.offset, _err);
  } else {
    return direct_read_pointer_into(
        _sr.getPointerField(capnp::assumePointerOffset(_slot.offset)), _out,
        _plan, _slot.child_node, _err);
  }
}

template <class RawElem, class Alloc>
inline bool direct_read_vector_into(capnp::_::PointerReader _pr,
                                    std::vector<RawElem, Alloc>& _out,
                                    const CompiledPlan& _plan,
                                    const std::uint32_t _child_node,
                                    rfl::Error* _err) {
  using Elem = direct_unwrapped_t<RawElem>;
  constexpr auto ecat = value_category_v<Elem>;

  if constexpr (ecat == ValueCategory::Scalar) {
    using W = wire_scalar_t<Elem>;
    const auto lr = _pr.getList(direct_scalar_element_size<Elem>(), nullptr);
    const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
    _out.resize(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      const auto val = static_cast<Elem>(
          lr.template getDataElement<W>(capnp::bounded(i) * capnp::ELEMENTS));
      if constexpr (std::is_same_v<RawElem, Elem>) {
        _out[i] = val;
      } else {
        direct_unwrap_mref(_out[i]) = val;
      }
    }
    return true;
  } else if constexpr (ecat == ValueCategory::Enum) {
    const auto lr = _pr.getList(capnp::ElementSize::FOUR_BYTES, nullptr);
    const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
    _out.resize(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      direct_unwrap_mref(_out[i]) =
          static_cast<Elem>(static_cast<std::underlying_type_t<Elem>>(
              lr.getDataElement<std::int32_t>(capnp::bounded(i) *
                                              capnp::ELEMENTS)));
    }
    return true;
  } else if constexpr (ecat == ValueCategory::Literal) {
    const auto lr = _pr.getList(capnp::ElementSize::TWO_BYTES, nullptr);
    const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
    _out.clear();
    _out.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      auto& slot = _out.emplace_back();
      if (!direct_read_literal_raw(
              lr.getDataElement<std::uint16_t>(capnp::bounded(i) *
                                               capnp::ELEMENTS),
              direct_unwrap_mref(slot), _err)) [[unlikely]] {
        return false;
      }
    }
    return true;
  } else if constexpr (ecat == ValueCategory::Struct) {
    const auto cached_slots = load_struct_slots<Elem>(_plan, _child_node);
    const auto lr = _pr.getList(capnp::ElementSize::INLINE_COMPOSITE, nullptr);
    const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
    _out.clear();
    _out.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      auto& elem = _out.emplace_back();
      if (!direct_read_struct_with_slots_into(
              lr.getStructElement(capnp::bounded(i) * capnp::ELEMENTS),
              direct_unwrap_mref(elem), _plan, cached_slots, _err))
          [[unlikely]] {
        return false;
      }
    }
    return true;
  } else if constexpr (ecat == ValueCategory::Map) {
    const auto lr = _pr.getList(capnp::ElementSize::INLINE_COMPOSITE, nullptr);
    const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
    _out.clear();
    _out.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      auto& elem = _out.emplace_back();
      if (!direct_read_map_struct_into(
              lr.getStructElement(capnp::bounded(i) * capnp::ELEMENTS),
              direct_unwrap_mref(elem), _plan, _child_node, _err))
          [[unlikely]] {
        return false;
      }
    }
    return true;
  } else if constexpr (ecat == ValueCategory::OptionalLike ||
                       ecat == ValueCategory::VariantLike) {
    const auto lr = _pr.getList(capnp::ElementSize::INLINE_COMPOSITE, nullptr);
    const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
    _out.clear();
    _out.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      auto& elem = _out.emplace_back();
      if (!direct_read_standalone_union_into(
              lr.getStructElement(capnp::bounded(i) * capnp::ELEMENTS),
              direct_unwrap_mref(elem), _plan, _child_node, _err))
          [[unlikely]] {
        return false;
      }
    }
    return true;
  } else {
    const auto lr = _pr.getList(capnp::ElementSize::POINTER, nullptr);
    const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
    _out.clear();
    _out.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      auto& elem = _out.emplace_back();
      if (!direct_read_pointer_into(
              lr.getPointerElement(capnp::bounded(i) * capnp::ELEMENTS),
              direct_unwrap_mref(elem), _plan, _child_node, _err))
          [[unlikely]] {
        return false;
      }
    }
    return true;
  }
}

template <class RawElem, std::size_t N>
inline bool direct_read_array_into(capnp::_::PointerReader _pr,
                                   std::array<RawElem, N>& _out,
                                   const CompiledPlan& _plan,
                                   const std::uint32_t _child_node,
                                   rfl::Error* _err) {
  using Elem = direct_unwrapped_t<RawElem>;
  constexpr auto ecat = value_category_v<Elem>;

  constexpr auto expected_size = []() {
    if constexpr (ecat == ValueCategory::Scalar ||
                  ecat == ValueCategory::Enum ||
                  ecat == ValueCategory::Literal) {
      return direct_scalar_element_size<Elem>();
    } else if constexpr (ecat == ValueCategory::Struct ||
                         ecat == ValueCategory::Map ||
                         ecat == ValueCategory::OptionalLike ||
                         ecat == ValueCategory::VariantLike) {
      return capnp::ElementSize::INLINE_COMPOSITE;
    } else {
      return capnp::ElementSize::POINTER;
    }
  }();

  const auto lr = _pr.getList(expected_size, nullptr);
  const std::uint32_t n = capnp::unbound(lr.size() / capnp::ELEMENTS);
  if (static_cast<std::size_t>(n) != N) [[unlikely]] {
    *_err = rfl::Error("Expected " + std::to_string(N) + " elements, got " +
                       std::to_string(n) + ".");
    return false;
  }

  for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(N); ++i) {
    auto& dst = direct_unwrap_mref(_out[i]);
    if constexpr (ecat == ValueCategory::Scalar) {
      using W = wire_scalar_t<Elem>;
      dst = static_cast<Elem>(
          lr.template getDataElement<W>(capnp::bounded(i) * capnp::ELEMENTS));
    } else if constexpr (ecat == ValueCategory::Enum) {
      dst = static_cast<Elem>(static_cast<std::underlying_type_t<Elem>>(
          lr.template getDataElement<std::int32_t>(capnp::bounded(i) *
                                                   capnp::ELEMENTS)));
    } else if constexpr (ecat == ValueCategory::Literal) {
      if (!direct_read_literal_raw(
              lr.template getDataElement<std::uint16_t>(capnp::bounded(i) *
                                                        capnp::ELEMENTS),
              dst, _err)) [[unlikely]] {
        return false;
      }
    } else if constexpr (ecat == ValueCategory::Struct) {
      if (!direct_read_struct_into(
              lr.getStructElement(capnp::bounded(i) * capnp::ELEMENTS), dst,
              _plan, _child_node, _err)) [[unlikely]] {
        return false;
      }
    } else if constexpr (ecat == ValueCategory::Map) {
      if (!direct_read_map_struct_into(
              lr.getStructElement(capnp::bounded(i) * capnp::ELEMENTS), dst,
              _plan, _child_node, _err)) [[unlikely]] {
        return false;
      }
    } else if constexpr (ecat == ValueCategory::OptionalLike ||
                         ecat == ValueCategory::VariantLike) {
      if (!direct_read_standalone_union_into(
              lr.getStructElement(capnp::bounded(i) * capnp::ELEMENTS), dst,
              _plan, _child_node, _err)) [[unlikely]] {
        return false;
      }
    } else {
      if (!direct_read_pointer_into(
              lr.getPointerElement(capnp::bounded(i) * capnp::ELEMENTS), dst,
              _plan, _child_node, _err)) [[unlikely]] {
        return false;
      }
    }
  }
  return true;
}

template <class MapT>
inline bool direct_read_map_struct_into(capnp::_::StructReader _sr,
                                        MapT& _raw_out,
                                        const CompiledPlan& _plan,
                                        const std::uint32_t _node_idx,
                                        rfl::Error* _err) {
  auto& _out = direct_unwrap_mref(_raw_out);
  using Traits = is_string_map<direct_unwrapped_t<MapT>>;
  using V = typename Traits::mapped_type;

  const auto& map_node = _plan.nodes[_node_idx];
  const auto& entries_slot = _plan.slots[map_node.slot_start];
  const auto& entry_node = _plan.nodes[entries_slot.child_node];
  const auto& key_slot = _plan.slots[entry_node.slot_start];
  const auto& val_slot = _plan.slots[entry_node.slot_start + 1];

  const auto entries =
      _sr.getPointerField(capnp::assumePointerOffset(entries_slot.offset))
          .getList(capnp::ElementSize::INLINE_COMPOSITE, nullptr);
  const std::uint32_t n = capnp::unbound(entries.size() / capnp::ELEMENTS);

  _out.clear();
  if constexpr (!Traits::is_ordered) {
    _out.reserve(n);
  }

  for (std::uint32_t i = 0; i < n; ++i) {
    const auto entry =
        entries.getStructElement(capnp::bounded(i) * capnp::ELEMENTS);
    const auto key_blob =
        entry.getPointerField(capnp::assumePointerOffset(key_slot.offset))
            .getBlob<capnp::Text>(nullptr, capnp::ZERO * capnp::BYTES);
    auto& val_ref = [&]() -> V& {
      if constexpr (Traits::is_ordered) {
        auto it = _out.emplace_hint(
            _out.end(), std::piecewise_construct,
            std::forward_as_tuple(key_blob.cStr(), key_blob.size()),
            std::forward_as_tuple());
        return it->second;
      } else {
        auto [it, inserted] = _out.emplace(
            std::piecewise_construct,
            std::forward_as_tuple(key_blob.cStr(), key_blob.size()),
            std::forward_as_tuple());
        (void)inserted;
        return it->second;
      }
    }();
    if (!direct_read_slot_into(entry, val_ref, _plan, val_slot, _err))
        [[unlikely]] {
      return false;
    }
  }
  return true;
}

template <class T>
inline bool direct_read_pointer_into(capnp::_::PointerReader _pr, T& _raw_out,
                                     const CompiledPlan& _plan,
                                     const std::uint32_t _child_node,
                                     rfl::Error* _err) {
  auto& _out = direct_unwrap_mref(_raw_out);
  using U = direct_unwrapped_t<T>;
  constexpr auto cat = value_category_v<U>;

  if constexpr (cat == ValueCategory::String) {
    const auto tr =
        _pr.getBlob<capnp::Text>(nullptr, capnp::ZERO * capnp::BYTES);
    _out.assign(tr.cStr(), tr.size());
    return true;
  } else if constexpr (cat == ValueCategory::Bytes) {
    using ValueType = typename U::value_type;
    const auto dr =
        _pr.getBlob<capnp::Data>(nullptr, capnp::ZERO * capnp::BYTES);
    const auto* begin = rfl::internal::ptr_cast<const ValueType*>(dr.begin());
    _out.assign(begin, begin + dr.size());
    return true;
  } else if constexpr (cat == ValueCategory::Vector) {
    return direct_read_vector_into(_pr, _out, _plan, _child_node, _err);
  } else if constexpr (cat == ValueCategory::Array) {
    return direct_read_array_into(_pr, _out, _plan, _child_node, _err);
  } else if constexpr (cat == ValueCategory::Map) {
    return direct_read_map_struct_into(_pr.getStruct(nullptr), _out, _plan,
                                       _child_node, _err);
  } else if constexpr (cat == ValueCategory::Struct) {
    return direct_read_struct_into(_pr.getStruct(nullptr), _out, _plan,
                                   _child_node, _err);
  } else if constexpr (cat == ValueCategory::OptionalLike ||
                       cat == ValueCategory::VariantLike) {
    return direct_read_standalone_union_into(_pr.getStruct(nullptr), _out,
                                             _plan, _child_node, _err);
  } else {
    return false;
  }
}

template <bool InStruct, class VariantT, std::size_t... Is>
RFL_ALWAYS_INLINE bool direct_read_variant_impl(
    capnp::_::StructReader _sr, VariantT& _out, const CompiledPlan& _plan,
    const std::uint32_t _disc_offset, const SlotPlan* _members,
    rfl::Error* _err, std::index_sequence<Is...>) {
  using U = direct_unwrapped_t<VariantT>;
  constexpr std::size_t K = sizeof...(Is);
  const std::uint16_t disc =
      _sr.getDataField<std::uint16_t>(capnp::assumeDataOffset(_disc_offset));
  if (disc >= K) [[unlikely]] {
    *_err = rfl::Error("Invalid Cap'n Proto union discriminant: " +
                       std::to_string(disc) + ".");
    return false;
  }
  bool ok = true;
  auto read_alt = [&]<std::size_t I>() {
    if constexpr (is_variant_like<U>::is_rfl_variant) {
      auto& alt = _out.template emplace<static_cast<int>(I)>();
      ok = direct_read_struct_member_into<InStruct>(_sr, alt, _plan,
                                                    _members[I], _err);
    } else {
      auto& alt = _out.template emplace<I>();
      ok = direct_read_struct_member_into<InStruct>(_sr, alt, _plan,
                                                    _members[I], _err);
    }
  };
  static_cast<void>(
      ((disc == Is ? (read_alt.template operator()<Is>(), true) : false) ||
       ...));
  return ok;
}

template <bool InStruct, class OptT>
RFL_ALWAYS_INLINE bool direct_read_optional_impl(
    capnp::_::StructReader _sr, OptT& _out, const CompiledPlan& _plan,
    const std::uint32_t _disc_offset, const SlotPlan& _some_slot,
    rfl::Error* _err) {
  using U = direct_unwrapped_t<OptT>;
  using Inner = typename is_optional_like<U>::inner_type;
  const std::uint16_t disc =
      _sr.getDataField<std::uint16_t>(capnp::assumeDataOffset(_disc_offset));
  if (disc == 0) {
    if constexpr (is_optional_like<U>::kind == 0) {
      return direct_read_struct_member_into<InStruct>(_sr, _out.emplace(),
                                                      _plan, _some_slot, _err);
    } else if constexpr (is_optional_like<U>::kind == 1) {
      _out = std::make_unique<Inner>();
      return direct_read_struct_member_into<InStruct>(_sr, *_out, _plan,
                                                      _some_slot, _err);
    } else {
      _out = std::make_shared<Inner>();
      return direct_read_struct_member_into<InStruct>(_sr, *_out, _plan,
                                                      _some_slot, _err);
    }
  }
  if (disc == 1) {
    _out.reset();
    return true;
  }
  *_err = rfl::Error("Invalid Cap'n Proto optional discriminant: " +
                     std::to_string(disc) + ".");
  return false;
}

template <class T>
inline bool direct_read_standalone_union_into(capnp::_::StructReader _sr,
                                              T& _raw_out,
                                              const CompiledPlan& _plan,
                                              const std::uint32_t _node_idx,
                                              rfl::Error* _err) {
  auto& _out = direct_unwrap_mref(_raw_out);
  using U = direct_unwrapped_t<T>;
  const auto& node = _plan.nodes[_node_idx];
  const auto* members = _plan.slots.data() + node.slot_start;
  if constexpr (is_optional_like<U>::value) {
    return direct_read_optional_impl<false>(_sr, _out, _plan, node.disc_offset,
                                            members[0], _err);
  } else {
    return direct_read_variant_impl<false>(
        _sr, _out, _plan, node.disc_offset, members, _err,
        std::make_index_sequence<is_variant_like<U>::size>{});
  }
}

template <bool InStruct, class FieldT>
RFL_ALWAYS_INLINE bool direct_read_struct_member_into(
    capnp::_::StructReader _sr, FieldT& _raw_field, const CompiledPlan& _plan,
    const SlotPlan& _fslot, rfl::Error* _err) {
  auto& _field = direct_unwrap_mref(_raw_field);
  using U = direct_unwrapped_t<FieldT>;
  if constexpr (!InStruct || !is_inline_union_type_v<U>) {
    return direct_read_slot_into(_sr, _field, _plan, _fslot, _err);
  } else if constexpr (is_optional_like<U>::value) {
    return direct_read_optional_impl<true>(_sr, _field, _plan,
                                           _fslot.disc_offset,
                                           _plan.union_slots[_fslot.union_start],
                                           _err);
  } else {
    return direct_read_variant_impl<true>(
        _sr, _field, _plan, _fslot.disc_offset,
        _plan.union_slots.data() + _fslot.union_start, _err,
        std::make_index_sequence<is_variant_like<U>::size>{});
  }
}

template <class T, std::size_t N>
RFL_ALWAYS_INLINE bool direct_read_struct_with_slots_into(
    capnp::_::StructReader _sr, T& _raw_out, const CompiledPlan& _plan,
    const std::array<SlotPlan, N>& _slots, rfl::Error* _err) {
  auto& _out = direct_unwrap_mref(_raw_out);
  return rfl::internal::apply_to_fields(_out, [&](auto&... _fields) {
    if constexpr (sizeof...(_fields) > 0) {
      return [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        return (direct_read_struct_member_into<true>(_sr, _fields, _plan,
                                                     _slots[Is], _err) &&
                ...);
      }(std::make_index_sequence<sizeof...(_fields)>{});
    } else {
      return true;
    }
  });
}

template <class T>
inline bool direct_read_struct_into(capnp::_::StructReader _sr, T& _out,
                                    const CompiledPlan& _plan,
                                    const std::uint32_t _node_idx,
                                    rfl::Error* _err) {
  const auto cached_slots = load_struct_slots<T>(_plan, _node_idx);
  return direct_read_struct_with_slots_into(_sr, _out, _plan, cached_slots,
                                            _err);
}

template <class ObjType>
inline rfl::Result<ObjType> read_root_direct(
    capnp::MessageReader& _message_reader, const CompiledPlan& _plan) {
  auto root_ptr =
      capnp::_::PointerHelpers<capnp::AnyPointer>::getInternalReader(
          _message_reader.getRoot<capnp::AnyPointer>());
  const auto root_sr = root_ptr.getStruct(nullptr);
  ObjType out{};
  rfl::Error err("");
  if (!direct_read_struct_into(root_sr, out, _plan, 0, &err)) [[unlikely]] {
    return rfl::error(std::move(err));
  }
  return out;
}

}  // namespace rfl::internal::capnproto

#endif
