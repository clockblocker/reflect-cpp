#ifndef RFL_INTERNAL_ENUM_NAME_TRANSFORM_V_HPP_
#define RFL_INTERNAL_ENUM_NAME_TRANSFORM_V_HPP_

#include <type_traits>

#include "../Processors.hpp"
#include "../TransformEnumNames.hpp"

namespace rfl::internal {

template <class ProcessorsType>
struct enum_name_transform_from_processors {
  static constexpr EnumNameTransform value = EnumNameTransform::none;
};

template <EnumNameTransform _t>
struct enum_name_transform_from_processors<TransformEnumNames<_t>> {
  static constexpr EnumNameTransform value = _t;
};

template <>
struct enum_name_transform_from_processors<Processors<>> {
  static constexpr EnumNameTransform value = EnumNameTransform::none;
};

template <class Head, class... Tail>
struct enum_name_transform_from_processors<Processors<Head, Tail...>> {
  static constexpr EnumNameTransform head_val =
      enum_name_transform_from_processors<
          std::remove_cvref_t<std::remove_pointer_t<Head>>>::value;
  static constexpr EnumNameTransform tail_val =
      enum_name_transform_from_processors<Processors<Tail...>>::value;
  static_assert(head_val == EnumNameTransform::none ||
                    tail_val == EnumNameTransform::none ||
                    head_val == tail_val,
                "Conflicting rfl::TransformEnumNames processors cannot be "
                "combined.");
  static constexpr EnumNameTransform value =
      head_val != EnumNameTransform::none ? head_val : tail_val;
};

template <class ProcessorsType>
inline constexpr EnumNameTransform enum_name_transform_v =
    enum_name_transform_from_processors<
        std::remove_cvref_t<std::remove_pointer_t<ProcessorsType>>>::value;

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_ENUM_NAME_TRANSFORM_V_HPP_
