#ifndef RFL_INTERNAL_DIRECTFIELDNAMES_HPP_
#define RFL_INTERNAL_DIRECTFIELDNAMES_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

#include "../Metadata.hpp"
#include "../Processors.hpp"
#include "../num_fields.hpp"
#include "PackedFieldNames.hpp"
#include "bind_to_tuple.hpp"
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
#include "cpp20/FieldNameCache.hpp"
#else
#include "cpp26/get_field_names.hpp"
#endif
#include "is_extra_fields.hpp"
#include "is_flatten_field.hpp"
#include "is_rename.hpp"

namespace rfl {
struct SnakeCaseToCamelCase;
struct SnakeCaseToPascalCase;
struct CamelCaseToSnakeCase;
struct CamelCaseToKebabCase;
struct SnakeCaseToKebabCase;
struct ToAllCaps;
}  // namespace rfl

namespace rfl::internal {

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wundefined-var-template"
#pragma clang diagnostic ignored "-Wundefined-inline"
#pragma clang diagnostic ignored "-Wundefined-internal"
#endif

enum class DirectCaseOp : unsigned char {
  snake_to_camel,
  snake_to_pascal,
  camel_to_snake,
  camel_to_kebab,
  snake_to_kebab,
  to_all_caps,
};

template <DirectCaseOp... Ops>
struct DirectCasePipeline {};

template <class A, class B>
struct concat_case_pipelines;

template <DirectCaseOp... A, DirectCaseOp... B>
struct concat_case_pipelines<DirectCasePipeline<A...>,
                             DirectCasePipeline<B...>> {
  using type = DirectCasePipeline<A..., B...>;
};

template <class P>
struct extract_case_pipeline {
  using type = DirectCasePipeline<>;
};
template <>
struct extract_case_pipeline<SnakeCaseToCamelCase> {
  using type = DirectCasePipeline<DirectCaseOp::snake_to_camel>;
};
template <>
struct extract_case_pipeline<SnakeCaseToPascalCase> {
  using type = DirectCasePipeline<DirectCaseOp::snake_to_pascal>;
};
template <>
struct extract_case_pipeline<CamelCaseToSnakeCase> {
  using type = DirectCasePipeline<DirectCaseOp::camel_to_snake>;
};
template <>
struct extract_case_pipeline<CamelCaseToKebabCase> {
  using type = DirectCasePipeline<DirectCaseOp::camel_to_kebab>;
};
template <>
struct extract_case_pipeline<SnakeCaseToKebabCase> {
  using type = DirectCasePipeline<DirectCaseOp::snake_to_kebab>;
};
template <>
struct extract_case_pipeline<ToAllCaps> {
  using type = DirectCasePipeline<DirectCaseOp::to_all_caps>;
};
template <>
struct extract_case_pipeline<Processors<>> {
  using type = DirectCasePipeline<>;
};
template <class Head, class... Tail>
struct extract_case_pipeline<Processors<Head, Tail...>> {
  using type = typename concat_case_pipelines<
      typename extract_case_pipeline<Head>::type,
      typename extract_case_pipeline<Processors<Tail...>>::type>::type;
};

template <class ProcessorsType>
using direct_case_pipeline_t =
    typename extract_case_pipeline<ProcessorsType>::type;

template <class MemberList>
struct member_list_has_flatten;

template <class... Fields>
struct member_list_has_flatten<MemberTypeList<Fields...>>
    : std::bool_constant<(
          false || ... ||
          is_flatten_field<std::remove_cvref_t<Fields>>::value)> {};

template <class T>
inline constexpr bool has_direct_flatten_fields_v =
    member_list_has_flatten<member_type_list_t<std::remove_cvref_t<T>>>::value;

/// Total flattened leaf count for an aggregate struct `T` (recursing into
/// plain aggregate `rfl::Flatten<Sub>` members).
template <class T>
consteval std::size_t direct_flattened_field_count();

template <class FieldT>
consteval std::size_t direct_single_field_count() {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (is_flatten_field<U>::value) {
    return direct_flattened_field_count<
        std::remove_cvref_t<typename U::Type>>();
  } else {
    return 1;
  }
}

template <class... Fields>
consteval std::size_t direct_flattened_field_count_list(
    MemberTypeList<Fields...>) {
  return (std::size_t{0} + ... + direct_single_field_count<Fields>());
}

template <class T>
consteval std::size_t direct_flattened_field_count() {
  using Type = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<Type>) {
    return direct_flattened_field_count<std::remove_pointer_t<Type>>();
  } else if constexpr (!has_direct_flatten_fields_v<Type>) {
    return num_fields<Type>;
  } else {
    return direct_flattened_field_count_list(member_type_list_t<Type>{});
  }
}

template <class T>
inline constexpr std::size_t direct_flattened_field_count_v =
    direct_flattened_field_count<T>();

namespace direct_field_names {

constexpr bool ascii_is_upper(const char _c) noexcept {
  return _c >= 'A' && _c <= 'Z';
}
constexpr char ascii_to_upper(const char _c) noexcept {
  return _c >= 'a' && _c <= 'z' ? static_cast<char>(_c + ('A' - 'a')) : _c;
}
constexpr char ascii_to_lower(const char _c) noexcept {
  return ascii_is_upper(_c) ? static_cast<char>(_c - ('A' - 'a')) : _c;
}

template <template <class> class Pred, class T>
constexpr void append_flattened_flags(bool* _out, std::size_t& _pos);

template <template <class> class Pred, class FieldT>
constexpr void append_single_flag(bool* _out, std::size_t& _pos) {
  using U = std::remove_cvref_t<FieldT>;
  if constexpr (is_flatten_field<U>::value) {
    append_flattened_flags<Pred, std::remove_cvref_t<typename U::Type>>(_out,
                                                                        _pos);
  } else {
    _out[_pos++] = Pred<U>::value;
  }
}

template <template <class> class Pred, class... Fields>
constexpr void append_flattened_flags_list(MemberTypeList<Fields...>,
                                           bool* _out, std::size_t& _pos) {
  (append_single_flag<Pred, Fields>(_out, _pos), ...);
}

template <template <class> class Pred, class T>
constexpr void append_flattened_flags(bool* _out, std::size_t& _pos) {
  using Type = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<Type>) {
    append_flattened_flags<Pred, std::remove_pointer_t<Type>>(_out, _pos);
  } else {
    append_flattened_flags_list<Pred>(member_type_list_t<Type>{}, _out, _pos);
  }
}

template <template <class> class Pred, class T>
constexpr std::array<bool, direct_flattened_field_count_v<T>>
extract_flattened_flags() {
  std::array<bool, direct_flattened_field_count_v<T>> out{};
  if constexpr (direct_flattened_field_count_v<T> > 0) {
    std::size_t pos = 0;
    append_flattened_flags<Pred, T>(out.data(), pos);
  }
  return out;
}

template <class T>
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::no_sanitize_undefined]]
#endif
consteval auto extract_flattened_name_views() {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  return cpp20::FieldNameCache<std::remove_cvref_t<T>>::views;
#else
  return cpp26::get_field_name_views<std::remove_cvref_t<T>>();
#endif
}

/// Applies one case-transform op from `src[0..src_len)` into `dst`, mirroring
/// `include/rfl/internal/transform_case.hpp`.
constexpr std::size_t apply_one_case_op(const DirectCaseOp _op,
                                        const char* _src,
                                        const std::size_t _src_len,
                                        char* _dst) {
  switch (_op) {
    case DirectCaseOp::to_all_caps:
      for (std::size_t i = 0; i < _src_len; ++i)
        _dst[i] = ascii_to_upper(_src[i]);
      return _src_len;
    case DirectCaseOp::snake_to_kebab:
      for (std::size_t i = 0; i < _src_len; ++i)
        _dst[i] = _src[i] == '_' ? '-' : _src[i];
      return _src_len;
    case DirectCaseOp::snake_to_camel:
    case DirectCaseOp::snake_to_pascal: {
      std::size_t non_us = 0;
      for (std::size_t i = 0; i < _src_len; ++i) {
        if (_src[i] != '_') ++non_us;
      }
      if (non_us == 0) return 0;
      _dst[0] = (_op == DirectCaseOp::snake_to_pascal)
                    ? ascii_to_upper(_src[0])
                    : ascii_to_lower(_src[0]);
      std::size_t shift = 1;
      for (std::size_t i = 1; i < _src_len && shift < non_us; ++i) {
        if (_src[i] == '_') continue;
        _dst[shift++] = _src[i - 1] == '_' ? ascii_to_upper(_src[i]) : _src[i];
      }
      return non_us;
    }
    case DirectCaseOp::camel_to_snake: {
      std::size_t out_len = 0;
      for (std::size_t i = 0; i < _src_len; ++i) {
        if (ascii_is_upper(_src[i])) {
          if (i > 0) _dst[out_len++] = '_';
          _dst[out_len++] = ascii_to_lower(_src[i]);
        } else {
          _dst[out_len++] = _src[i];
        }
      }
      return out_len;
    }
    case DirectCaseOp::camel_to_kebab: {
      std::size_t out_len = 0;
      for (std::size_t i = 0; i < _src_len; ++i) {
        if (ascii_is_upper(_src[i])) {
          if (i > 0) _dst[out_len++] = '-';
          _dst[out_len++] = ascii_to_lower(_src[i]);
        } else {
          _dst[out_len++] = (_src[i] == '_') ? '-' : _src[i];
        }
      }
      return out_len;
    }
  }
  return _src_len;
}

template <DirectCaseOp... Ops>
constexpr std::size_t worst_case_scratch_for_len(const std::size_t _raw_len,
                                                 DirectCasePipeline<Ops...>) {
  std::size_t cap = _raw_len > 0 ? _raw_len : 1;
  if constexpr (sizeof...(Ops) > 0) {
    for (const auto op : std::array<DirectCaseOp, sizeof...(Ops)>{Ops...}) {
      if (op == DirectCaseOp::camel_to_snake ||
          op == DirectCaseOp::camel_to_kebab) {
        cap *= 2;
      }
    }
  }
  return cap;
}

template <std::size_t _scratch_cap, DirectCaseOp... Ops>
constexpr std::size_t transform_name_into(const std::string_view _name,
                                          const bool _is_renamed,
                                          char* _out_buf,
                                          DirectCasePipeline<Ops...>) {
  constexpr std::size_t kNumOps = sizeof...(Ops);
  if constexpr (kNumOps == 0) {
    for (std::size_t i = 0; i < _name.size(); ++i) _out_buf[i] = _name[i];
    return _name.size();
  } else {
    if (_is_renamed) {
      for (std::size_t i = 0; i < _name.size(); ++i) _out_buf[i] = _name[i];
      return _name.size();
    }
    std::array<char, _scratch_cap> a{}, b{};
    std::size_t len = _name.size();
    for (std::size_t i = 0; i < len; ++i) a[i] = _name[i];
    bool in_a = true;
    for (const auto op : std::array<DirectCaseOp, kNumOps>{Ops...}) {
      const char* cur = in_a ? a.data() : b.data();
      if (std::string_view(cur, len) == "xml_content") break;
      len = in_a ? apply_one_case_op(op, a.data(), len, b.data())
                 : apply_one_case_op(op, b.data(), len, a.data());
      in_a = !in_a;
    }
    const char* final_src = in_a ? a.data() : b.data();
    for (std::size_t i = 0; i < len; ++i) _out_buf[i] = final_src[i];
    return len;
  }
}

constexpr bool length_first_less(const std::string_view _a,
                                 const std::string_view _b) noexcept {
  return _a.size() != _b.size() ? (_a.size() < _b.size()) : (_a < _b);
}

template <std::size_t _n>
constexpr void sift_down_length_first(
    const std::array<std::string_view, _n>& _names,
    std::array<std::uint32_t, _n>& _idx, std::size_t _root,
    const std::size_t _end) noexcept {
  while (true) {
    std::size_t child = _root * 2 + 1;
    if (child >= _end) break;
    if (child + 1 < _end &&
        length_first_less(_names[_idx[child]], _names[_idx[child + 1]])) {
      ++child;
    }
    if (length_first_less(_names[_idx[_root]], _names[_idx[child]])) {
      const auto tmp = _idx[_root];
      _idx[_root] = _idx[child];
      _idx[child] = tmp;
      _root = child;
    } else {
      break;
    }
  }
}

/// O(N log N) constexpr heapsort for length-first sorted uint32_t field
/// indices.
template <std::size_t _n>
constexpr std::array<std::uint32_t, _n> make_length_first_sorted_indices(
    const std::array<std::string_view, _n>& _names) noexcept {
  std::array<std::uint32_t, _n> idx{};
  for (std::size_t i = 0; i < _n; ++i) idx[i] = static_cast<std::uint32_t>(i);
  if constexpr (_n > 1) {
    for (std::size_t start = _n / 2; start > 0; --start) {
      sift_down_length_first(_names, idx, start - 1, _n);
    }
    for (std::size_t end = _n; end > 1; --end) {
      const auto tmp = idx[0];
      idx[0] = idx[end - 1];
      idx[end - 1] = tmp;
      sift_down_length_first(_names, idx, 0, end - 1);
    }
  }
  return idx;
}

}  // namespace direct_field_names

/// Value-level flattened field name storage keyed solely by
/// `(std::remove_cvref_t<T>, CasePipeline)`. Consumes
/// `cpp20::FieldNameCache<T>::views` directly on C++20 and copies all names
/// into a compact null-terminated char buffer so `__PRETTY_FUNCTION__` slices
/// never leak into `.rodata`.
template <class T, class CasePipeline = DirectCasePipeline<>>
struct DirectFieldNames {
  using CleanT = std::remove_cvref_t<T>;
  static constexpr std::size_t size_ = direct_flattened_field_count_v<CleanT>;

 private:
  static constexpr bool kIdentityPipeline =
      std::is_same_v<CasePipeline, DirectCasePipeline<>>;

  static constexpr auto raw_views_ =
      direct_field_names::extract_flattened_name_views<CleanT>();

  static_assert(
      !metadata_needs_wire_processing_v<CleanT> ||
          metadata_validate_wire_trait_names<CleanT>(raw_views_),
      "rfl::WireMetadata<T>::fields / rfl::Metadata<T>::fields specifies a "
      "wire trait (rename/default_if_missing/skip_read/skip_write) for an "
      "unknown field name.");

  static constexpr auto meta_flags_ = []() constexpr {
    if constexpr (metadata_has_wire_traits_v<CleanT>) {
      return metadata_extract_field_flags<CleanT, size_>(raw_views_);
    } else {
      return MetadataFieldFlagsTable<size_>{};
    }
  }();

  static constexpr auto effective_raw_views_ = []() constexpr {
    if constexpr (!metadata_has_field_renames_v<CleanT>) {
      return raw_views_;
    } else {
      auto out = raw_views_;
      for (std::size_t i = 0; i < size_; ++i) {
        if (const auto meta =
                metadata_find_constexpr_field<CleanT>(raw_views_[i]);
            meta.has_value() && !meta->rename.empty()) {
          out[i] = meta->rename;
        }
      }
      return out;
    }
  }();

  static constexpr auto is_renamed_ = []() constexpr {
    if constexpr (kIdentityPipeline) {
      return std::array<bool, size_>{};
    } else {
      auto flags =
          direct_field_names::extract_flattened_flags<is_rename, CleanT>();
      if constexpr (metadata_has_field_renames_v<CleanT>) {
        for (std::size_t i = 0; i < size_; ++i) {
          if (const auto meta =
                  metadata_find_constexpr_field<CleanT>(raw_views_[i]);
              meta.has_value() && !meta->rename.empty()) {
            flags[i] = true;
          }
        }
      }
      return flags;
    }
  }();

  static constexpr auto is_extra_ =
      direct_field_names::extract_flattened_flags<is_extra_fields, CleanT>();

  static constexpr std::size_t scratch_cap_ = []() consteval {
    if constexpr (kIdentityPipeline) {
      return std::size_t{1};
    } else {
      std::size_t max_len = 1;
      for (const auto sv : effective_raw_views_) {
        if (sv.size() > max_len) max_len = sv.size();
      }
      return direct_field_names::worst_case_scratch_for_len(max_len,
                                                            CasePipeline{});
    }
  }();

  struct LengthsMeta {
    std::array<std::size_t, size_> lengths{};
    std::size_t total_buf_size = size_;
  };

  static constexpr LengthsMeta lengths_meta_ = []() consteval {
    LengthsMeta meta{};
    if constexpr (kIdentityPipeline) {
      for (std::size_t i = 0; i < size_; ++i) {
        meta.lengths[i] = effective_raw_views_[i].size();
        meta.total_buf_size += meta.lengths[i];
      }
    } else {
      std::array<char, scratch_cap_> scratch{};
      for (std::size_t i = 0; i < size_; ++i) {
        meta.lengths[i] = direct_field_names::transform_name_into<scratch_cap_>(
            effective_raw_views_[i], is_renamed_[i], scratch.data(),
            CasePipeline{});
        meta.total_buf_size += meta.lengths[i];
      }
    }
    return meta;
  }();

  static constexpr auto buffer_ = []() consteval {
    std::array<char, lengths_meta_.total_buf_size> buf{};
    std::size_t offset = 0;
    for (std::size_t i = 0; i < size_; ++i) {
      offset += direct_field_names::transform_name_into<scratch_cap_>(
          effective_raw_views_[i], is_renamed_[i], buf.data() + offset,
          CasePipeline{});
      buf[offset++] = '\0';
    }
    return buf;
  }();

  static constexpr auto make_names() {
    std::array<std::string_view, size_> names{};
    std::size_t offset = 0;
    for (std::size_t i = 0; i < size_; ++i) {
      names[i] =
          std::string_view(buffer_.data() + offset, lengths_meta_.lengths[i]);
      offset += lengths_meta_.lengths[i] + 1;
    }
    return names;
  }

  static constexpr bool has_unique_names() {
    if constexpr (size_ <= 8) {
      for (std::size_t i = 0; i < size_; ++i) {
        if (is_extra_[i]) continue;
        for (std::size_t j = i + 1; j < size_; ++j) {
          if (is_extra_[j]) continue;
          if (names_[i] == names_[j]) return false;
        }
      }
      return true;
    } else {
      const auto sorted =
          direct_field_names::make_length_first_sorted_indices(names_);
      std::size_t prev = size_;
      for (std::size_t i = 0; i < size_; ++i) {
        const std::size_t cur = sorted[i];
        if (is_extra_[cur]) continue;
        if (prev < size_ && names_[prev] == names_[cur]) {
          return false;
        }
        prev = cur;
      }
      return true;
    }
  }

 public:
  static constexpr std::size_t packed_blob_bytes_ =
      lengths_meta_.total_buf_size >= size_
          ? (lengths_meta_.total_buf_size - size_)
          : 0U;
  static constexpr auto names_ = make_names();
  static constexpr auto meta_default_if_missing_ =
      meta_flags_.default_if_missing;
  static constexpr auto meta_skip_read_ = meta_flags_.skip_read;
  static constexpr auto meta_skip_write_ = meta_flags_.skip_write;
  static_assert(has_unique_names(), "Duplicate field names are not allowed.");
};

/// On-demand pure-`.rodata` packed field-name table. Kept out of
/// `DirectFieldNames<T>` so write-only / schema / embedded-ReadPlan structs
/// never instantiate or evaluate packed storage at compile time.
template <class _Names>
struct DirectPackedFieldNames {
  static constexpr std::size_t kN = _Names::size_;
  static constexpr std::size_t kBlobBytes = _Names::packed_blob_bytes_;
  static constexpr bool kWide = (kBlobBytes > 65535U);
  static constexpr PackedFieldNamesStorage<kN, kBlobBytes, kWide> kData =
      make_packed_field_names<kN, kBlobBytes>(
          [](const std::size_t _i) constexpr { return _Names::names_[_i]; });
};

#ifdef __clang__
#pragma clang diagnostic pop
#endif

}  // namespace rfl::internal

#endif
