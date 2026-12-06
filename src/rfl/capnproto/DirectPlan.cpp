#include "rfl/capnproto/DirectPlan.hpp"

#include <capnp/schema.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace rfl::internal::capnproto {

namespace {

WireKind capnp_type_to_wire_kind(const capnp::Type& _type) noexcept {
  switch (_type.which()) {
    case capnp::schema::Type::VOID:
      return WireKind::Void;
    case capnp::schema::Type::BOOL:
      return WireKind::Bool;
    case capnp::schema::Type::INT8:
      return WireKind::Int8;
    case capnp::schema::Type::INT16:
      return WireKind::Int16;
    case capnp::schema::Type::INT32:
      return WireKind::Int32;
    case capnp::schema::Type::INT64:
      return WireKind::Int64;
    case capnp::schema::Type::UINT8:
      return WireKind::UInt8;
    case capnp::schema::Type::UINT16:
      return WireKind::UInt16;
    case capnp::schema::Type::UINT32:
      return WireKind::UInt32;
    case capnp::schema::Type::UINT64:
      return WireKind::UInt64;
    case capnp::schema::Type::FLOAT32:
      return WireKind::Float32;
    case capnp::schema::Type::FLOAT64:
      return WireKind::Float64;
    case capnp::schema::Type::ENUM:
      return WireKind::Enum;
    case capnp::schema::Type::TEXT:
      return WireKind::Text;
    case capnp::schema::Type::DATA:
      return WireKind::Data;
    case capnp::schema::Type::LIST:
      return WireKind::List;
    case capnp::schema::Type::STRUCT:
      return WireKind::Struct;
    default:
      return WireKind::Void;
  }
}

class PlanCompiler {
 public:
  std::shared_ptr<const CompiledPlan> compile(
      const capnp::StructSchema& _root) {
    plan_ = std::make_shared<CompiledPlan>();
    if (!compile_struct(_root).has_value()) {
      return nullptr;
    }
    return plan_;
  }

 private:
  struct VisitedEntry {
    capnp::StructSchema schema;
    std::uint32_t node_idx;
  };

  bool populate_slot_type(const capnp::Type& _type, SlotPlan* _slot) {
    _slot->wire_kind = capnp_type_to_wire_kind(_type);
    if (_type.isEnum()) {
      const auto count = _type.asEnum().getEnumerants().size();
      if (count > std::numeric_limits<std::uint16_t>::max()) {
        return false;
      }
      _slot->union_count = static_cast<std::uint16_t>(count);
      return true;
    }
    if (_type.isList()) {
      std::uint8_t depth = 0;
      capnp::Type cur = _type;
      while (cur.isList()) {
        if (depth == std::numeric_limits<std::uint8_t>::max()) {
          return false;
        }
        ++depth;
        cur = cur.asList().getElementType();
      }
      _slot->list_depth = depth;
      _slot->list_leaf_kind = capnp_type_to_wire_kind(cur);
      if (cur.isEnum()) {
        const auto count = cur.asEnum().getEnumerants().size();
        if (count > std::numeric_limits<std::uint16_t>::max()) {
          return false;
        }
        _slot->union_count = static_cast<std::uint16_t>(count);
      } else if (cur.isStruct()) {
        const auto child = compile_struct(cur.asStruct());
        if (!child) {
          return false;
        }
        _slot->child_node = *child;
      }
      return true;
    }
    if (_type.isStruct()) {
      const auto child = compile_struct(_type.asStruct());
      if (!child) {
        return false;
      }
      _slot->child_node = *child;
    }
    return true;
  }

  bool compile_field(const capnp::StructSchema::Field& _field,
                     SlotPlan* _out_slot) {
    const auto fproto = _field.getProto();
    SlotPlan sp{};
    if (fproto.isSlot()) {
      if (!populate_slot_type(_field.getType(), &sp)) {
        return false;
      }
      sp.offset = fproto.getSlot().getOffset();
      *_out_slot = sp;
      return true;
    }
    if (fproto.isGroup()) {
      const auto group_schema = _field.getType().asStruct();
      const auto group_proto = group_schema.getProto().getStruct();
      if (group_proto.getDiscriminantCount() == 0) {
        return false;
      }
      const auto ufields = group_schema.getUnionFields();
      if (ufields.size() > std::numeric_limits<std::uint16_t>::max()) {
        return false;
      }
      std::vector<SlotPlan> local_members(ufields.size());
      for (unsigned int i = 0; i < ufields.size(); ++i) {
        if (!compile_field(ufields[i], &local_members[i])) {
          return false;
        }
      }
      sp.wire_kind = WireKind::InlineUnion;
      sp.disc_offset = group_proto.getDiscriminantOffset();
      sp.union_start = static_cast<std::uint32_t>(plan_->union_slots.size());
      sp.union_count = static_cast<std::uint16_t>(local_members.size());
      plan_->union_slots.insert(plan_->union_slots.end(), local_members.begin(),
                                local_members.end());
      *_out_slot = sp;
      return true;
    }
    return false;
  }

  std::optional<std::uint32_t> compile_struct(
      const capnp::StructSchema& _schema) {
    for (const auto& entry : visited_) {
      if (entry.schema == _schema) {
        return entry.node_idx;
      }
    }

    const auto node_idx = static_cast<std::uint32_t>(plan_->nodes.size());
    plan_->nodes.emplace_back();
    visited_.push_back(VisitedEntry{_schema, node_idx});

    const auto struct_proto = _schema.getProto().getStruct();
    const auto data_words = struct_proto.getDataWordCount();
    const auto pointer_count = struct_proto.getPointerCount();
    const auto disc_count = struct_proto.getDiscriminantCount();
    const auto disc_offset = struct_proto.getDiscriminantOffset();

    std::vector<SlotPlan> local_slots;
    bool is_standalone_union = false;

    if (disc_count > 0 && _schema.getNonUnionFields().size() == 0) {
      // Standalone union struct (e.g. UnionN for optional/variant in list/map).
      is_standalone_union = true;
      const auto ufields = _schema.getUnionFields();
      local_slots.resize(ufields.size());
      for (unsigned int i = 0; i < ufields.size(); ++i) {
        if (!compile_field(ufields[i], &local_slots[i])) {
          return std::nullopt;
        }
      }
    } else {
      // Regular struct (or Map / Entry struct).
      const auto fields = _schema.getFields();
      local_slots.resize(fields.size());
      for (const auto f : fields) {
        const auto code_order =
            static_cast<std::size_t>(f.getProto().getCodeOrder());
        if (code_order >= local_slots.size()) {
          return std::nullopt;
        }
        if (!compile_field(f, &local_slots[code_order])) {
          return std::nullopt;
        }
      }
    }

    const auto slot_start = static_cast<std::uint32_t>(plan_->slots.size());
    plan_->slots.insert(plan_->slots.end(), local_slots.begin(),
                        local_slots.end());

    auto& node = plan_->nodes[node_idx];
    node.data_words = data_words;
    node.pointer_count = pointer_count;
    node.disc_offset = disc_offset;
    node.slot_start = slot_start;
    node.slot_count = static_cast<std::uint32_t>(local_slots.size());
    node.is_standalone_union = is_standalone_union;
    return node_idx;
  }

  std::shared_ptr<CompiledPlan> plan_;
  std::vector<VisitedEntry> visited_;
};

}  // namespace

std::shared_ptr<const CompiledPlan> compile_direct_plan(
    const capnp::StructSchema& _root_schema) {
  PlanCompiler compiler;
  return compiler.compile(_root_schema);
}

}  // namespace rfl::internal::capnproto
