#ifndef RFL_INTERNAL_WIRE_TRAITS_HPP_
#define RFL_INTERNAL_WIRE_TRAITS_HPP_

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

#include "../Bytestring.hpp"
#include "../Vectorstring.hpp"
#include "StringLiteral.hpp"

namespace rfl {

enum class Copyability;
template <class T, Copyability _copyability>
class Box;
template <class T>
class Ref;
template <class... Ts>
class Tuple;
template <class... AlternativeTypes>
class Variant;
template <internal::StringLiteral _discriminator, class... AlternativeTypes>
struct TaggedUnion;

namespace internal {

template <class T>
  requires std::is_array_v<T>
struct Array;

template <class T, bool _skip_serialization, bool _skip_deserialization>
class Skip;

namespace wire_traits {

template <class T>
struct is_optional_t : std::false_type {};
template <class T>
struct is_optional_t<std::optional<T>> : std::true_type {};
template <class T>
inline constexpr bool is_optional_v =
    is_optional_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_shared_ptr_t : std::false_type {};
template <class T>
struct is_shared_ptr_t<std::shared_ptr<T>> : std::true_type {};
template <class T>
inline constexpr bool is_shared_ptr_v =
    is_shared_ptr_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_unique_ptr_t : std::false_type {};
template <class T>
struct is_unique_ptr_t<std::unique_ptr<T>> : std::true_type {};
template <class T>
inline constexpr bool is_unique_ptr_v =
    is_unique_ptr_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_box_t : std::false_type {};
template <class T, Copyability C>
struct is_box_t<Box<T, C>> : std::true_type {
  using element_type = T;
};
template <class T>
inline constexpr bool is_box_v = is_box_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_ref_t : std::false_type {};
template <class T>
struct is_ref_t<Ref<T>> : std::true_type {
  using element_type = T;
};
template <class T>
inline constexpr bool is_ref_v = is_ref_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_std_array_t : std::false_type {};
template <class T, std::size_t N>
struct is_std_array_t<std::array<T, N>> : std::true_type {
  using element_type = T;
  static constexpr std::size_t size = N;
};
template <class T>
inline constexpr bool is_std_array_v =
    is_std_array_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_c_array_t : std::false_type {};
template <class T, std::size_t N>
struct is_c_array_t<T[N]> : std::true_type {
  using element_type = T;
  static constexpr std::size_t size = N;
};
template <class T>
inline constexpr bool is_c_array_v =
    is_c_array_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_rfl_array_t : std::false_type {};
template <class T>
struct is_rfl_array_t<internal::Array<T>> : std::true_type {
  using inner_type = T;
};
template <class T>
inline constexpr bool is_rfl_array_v =
    is_rfl_array_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_std_tuple_t : std::false_type {};
template <class... Ts>
struct is_std_tuple_t<std::tuple<Ts...>> : std::true_type {};
template <class T>
inline constexpr bool is_std_tuple_v =
    is_std_tuple_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_rfl_tuple_t : std::false_type {};
template <class... Ts>
struct is_rfl_tuple_t<Tuple<Ts...>> : std::true_type {};
template <class T>
inline constexpr bool is_rfl_tuple_v =
    is_rfl_tuple_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_pair_t : std::false_type {};
template <class T1, class T2>
struct is_pair_t<std::pair<T1, T2>> : std::true_type {};
template <class T>
inline constexpr bool is_pair_v = is_pair_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_std_variant_t : std::false_type {};
template <class... Ts>
struct is_std_variant_t<std::variant<Ts...>> : std::true_type {};
template <class T>
inline constexpr bool is_std_variant_v =
    is_std_variant_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_rfl_variant_t : std::false_type {};
template <class... Ts>
struct is_rfl_variant_t<Variant<Ts...>> : std::true_type {};
template <class T>
inline constexpr bool is_rfl_variant_v =
    is_rfl_variant_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_tagged_union_t : std::false_type {};
template <internal::StringLiteral Disc, class... Ts>
struct is_tagged_union_t<TaggedUnion<Disc, Ts...>> : std::true_type {};
template <class T>
inline constexpr bool is_tagged_union_v =
    is_tagged_union_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_duration_t : std::false_type {};
template <class Rep, class Period>
struct is_duration_t<std::chrono::duration<Rep, Period>> : std::true_type {};
template <class T>
inline constexpr bool is_duration_v =
    is_duration_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_time_point_t : std::false_type {};
template <class Duration>
struct is_time_point_t<
    std::chrono::time_point<std::chrono::system_clock, Duration>>
    : std::true_type {};
template <class T>
inline constexpr bool is_time_point_v =
    is_time_point_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_span_t : std::false_type {};
template <class T, std::size_t Extent>
struct is_span_t<std::span<T, Extent>> : std::true_type {
  using element_type = T;
};
template <class T>
inline constexpr bool is_span_v = is_span_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_reference_wrapper_t : std::false_type {};
template <class T>
struct is_reference_wrapper_t<std::reference_wrapper<T>> : std::true_type {};
template <class T>
inline constexpr bool is_reference_wrapper_v =
    is_reference_wrapper_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_atomic_t : std::false_type {};
template <class T>
struct is_atomic_t<std::atomic<T>> : std::true_type {};
template <class T>
inline constexpr bool is_atomic_v = is_atomic_t<std::remove_cvref_t<T>>::value;

template <class T>
struct is_skip_wrapper_t : std::false_type {};
template <class T, bool SkipSer, bool SkipDeser>
struct is_skip_wrapper_t<internal::Skip<T, SkipSer, SkipDeser>>
    : std::true_type {};
template <class T>
inline constexpr bool is_skip_wrapper_v =
    is_skip_wrapper_t<std::remove_cvref_t<T>>::value;

template <class T>
inline constexpr bool is_bytestring_v =
    std::is_same_v<std::remove_cvref_t<T>, Bytestring>;

template <class T>
inline constexpr bool is_vectorstring_v =
    std::is_same_v<std::remove_cvref_t<T>, Vectorstring>;

template <class T>
inline constexpr bool is_filepath_v =
    std::is_same_v<std::remove_cvref_t<T>, std::filesystem::path>;

template <class T>
inline constexpr bool is_wstring_v =
    std::is_same_v<std::remove_cvref_t<T>, std::wstring>;

template <class T>
inline constexpr bool is_string_view_v =
    std::is_same_v<std::remove_cvref_t<T>, std::string_view>;

template <class T>
inline constexpr bool is_atomic_flag_v =
    std::is_same_v<std::remove_cvref_t<T>, std::atomic_flag>;

}  // namespace wire_traits
}  // namespace internal
}  // namespace rfl

#endif
