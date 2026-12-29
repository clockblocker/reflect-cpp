#ifndef RFL_PARSING_VECTORPARSER_HPP_
#define RFL_PARSING_VECTORPARSER_HPP_

#include <cstddef>
#include <utility>
#include <tuple>
#include <cstdint>
#include <concepts>
#include <array>
#include <iterator>
#include <map>
#include <string>
#include <type_traits>

#include "../Bytestring.hpp"
#include "../Result.hpp"
#include "../Vectorstring.hpp"
#include "../always_false.hpp"
#include "../internal/always_inline.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/is_basic_type.hpp"
#include "../internal/max_depth.hpp"
#include "EffectGuard.hpp"
#include "MapParser.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "VectorReader.hpp"
#include "detail/adaptive_reserve.hpp"
#include "detail/treat_as_map.hpp"
#include "is_forward_list.hpp"

namespace rfl {
namespace parsing {

namespace detail {
template <class R, class W, class VecType, class ProcessorsType>
struct CompactRecordArrayWriter {
  static constexpr bool enabled = false;
};
template <class R, class W, class VecType, class ProcessorsType>
struct CompactRecordArrayReader {
  static constexpr bool enabled = false;
};
}  // namespace detail


namespace schema {
struct Type;
}  // namespace schema

/// This can be used for data structures that would be expressed as array in
/// serialized format (std::vector, std::set, std::deque, ...),
/// but also includes map-like types, when the key is not of type
/// std::string.
template <class R, class W, class VecType, class ProcessorsType>
  requires AreReaderAndWriter<R, W, VecType>
struct VectorParser {
 public:
  using DefaultDispatch = Parser<R, W, VecType, ProcessorsType>;
  struct DefaultToSchemaTag {};
  using DefaultSchemaTarget = VecType;
  static DefaultToSchemaTag to_schema(DefaultToSchemaTag);
  using InputArrayType = typename R::InputArrayType;
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using T = typename VecType::value_type;

  static_assert(!std::is_same_v<std::remove_cvref_t<VecType>, Bytestring>,
                "Cannot be a bytestring.");
  static_assert(!std::is_same_v<std::remove_cvref_t<VecType>, Vectorstring>,
                "Cannot be a vectorstring.");

  /**
   * @brief Reads a vector-like type from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed type or an error.
   */
  static Result<VecType> read(const R& _r, const InputVarType& _var) {
    if constexpr (treat_as_map()) {
      return MapParser<R, W, VecType, ProcessorsType>::read(_r, _var);
    } else if constexpr (is_forward_list<VecType>()) {
      const auto to_forward_list = [](auto&& vec) -> std::forward_list<T> {
        std::forward_list<T> list;
        for (auto it = vec.rbegin(); it != vec.rend(); ++it) {
          list.emplace_front(std::move(*it));
        }
        return list;
      };
      return guarded_parser_read<Parser<R, W, std::vector<T>, ProcessorsType>>(
                 _r, _var)
          .transform(to_forward_list);
    } else {
      if constexpr (!is_standard_vector_container_v<VecType>) {
        if (!guard_observable_effect(_r)) [[unlikely]] {
          return error("Could not parse document.");
        }
      }
      const auto try_fast = [&]() -> std::optional<Result<VecType>> {
        if constexpr (detail::CompactRecordArrayReader<
                          R, W, VecType, ProcessorsType>::enabled) {
          VecType vec;
          std::optional<Error> fast_err;
          const FastReadStatus st =
              detail::CompactRecordArrayReader<R, W, VecType, ProcessorsType>::
                  read(_r, _var, vec, fast_err);
          if (st == FastReadStatus::success) [[likely]] {
            return Result<VecType>(std::move(vec));
          }
          if (st == FastReadStatus::mismatch) [[unlikely]] {
            return Result<VecType>(error(std::move(*fast_err)));
          }
        }
        if constexpr (requires(VecType& v, std::optional<Error>& e) {
                        {
                          _r.template try_read_vector_fast<VecType, W,
                                                           ProcessorsType>(
                              _var, v, e)
                        } -> std::same_as<FastReadStatus>;
                      }) {
          VecType vec;
          std::optional<Error> fast_err;
          const FastReadStatus st =
              _r.template try_read_vector_fast<VecType, W, ProcessorsType>(
                  _var, vec, fast_err);
          if (st == FastReadStatus::success) [[likely]] {
            return Result<VecType>(std::move(vec));
          }
          if (st == FastReadStatus::mismatch) [[unlikely]] {
            return Result<VecType>(error(std::move(*fast_err)));
          }
        }
        return std::nullopt;
      };
      if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
        if constexpr (requires(VecType& v, std::optional<Error>& e) {
                        {
                          _r.template try_read_vector_fast<VecType, W,
                                                           ProcessorsType>(
                              _var, v, e)
                        } -> std::same_as<FastReadStatus>;
                      }) {
          if (_var.is_array()) {
            const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
                depth_guard;
            if (depth_guard.exceeded()) {
              return error(depth_guard.make_error());
            }
            if (auto fast_res = try_fast()) {
              return std::move(*fast_res);
            }
          }
        }
      } else {
        if (auto fast_res = try_fast()) {
          return std::move(*fast_res);
        }
      }
      const auto parse = [&](const InputArrayType& _arr) -> Result<VecType> {
        if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
          const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
              depth_guard;
          if (depth_guard.exceeded()) {
            return error(depth_guard.make_error());
          }
          VecType vec;
          auto vector_reader =
              VectorReader<R, W, VecType, ProcessorsType>(&_r, &vec);
          auto err = _r.read_array(vector_reader, _arr);
          if (err) {
            return error(std::move(*err));
          }
          return vec;
        } else {
          VecType vec;
          auto vector_reader =
              VectorReader<R, W, VecType, ProcessorsType>(&_r, &vec);
          auto err = _r.read_array(vector_reader, _arr);
          if (err) {
            return error(std::move(*err));
          }
          return vec;
        }
      };
      return _r.to_array(_var).and_then(parse);
    }
  }

  /**
   * @brief Writes a vector-like type to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _vec The vector-like type to write.
   * @param _parent The parent object.
   */
  template <class P>
  static RFL_ALWAYS_INLINE void write(const W& _w, const VecType& _vec,
                                      const P& _parent) {
    if constexpr (treat_as_map()) {
      MapParser<R, W, VecType, ProcessorsType>::write(_w, _vec, _parent);
    } else {
      const std::size_t total = [&]() -> std::size_t {
        if constexpr (requires { static_cast<std::size_t>(_vec.size()); }) {
          return static_cast<std::size_t>(_vec.size());
        } else if constexpr (requires { static_cast<bool>(_vec.empty()); }) {
          return _vec.empty()
                     ? std::size_t{0}
                     : static_cast<std::size_t>(
                           std::distance(_vec.begin(), _vec.end()));
        } else {
          return static_cast<std::size_t>(
              std::distance(_vec.begin(), _vec.end()));
        }
      }();
      if (total == 0U) {
        ParentType::add_empty_array(_w, _parent);
        return;
      }
      auto arr = ParentType::add_array(_w, total, _parent);
      write_nonempty_arr(_w, _vec, total, arr);
    }
  }

  /// Defined out-of-line in `rfl/parsing/schema/make.hpp` (SIMP-80 / CP43-3).
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions);

 private:
  template <class U>
  static consteval bool is_custom_elem_writer() noexcept {
    using ElemParser = Parser<R, W, U, ProcessorsType>;
    if constexpr (requires { typename ElemParser::DefaultDispatch; }) {
      return !std::is_same_v<typename ElemParser::DefaultDispatch, ElemParser>;
    } else {
      return true;
    }
  }

  template <class ElemP>
  static RFL_ALWAYS_INLINE void write_element(
      const W& _w, const std::remove_cvref_t<T>& _v,
      const ElemP& _elem_parent) {
    using ElemType = std::remove_cvref_t<T>;
    if constexpr (internal::is_basic_type_v<ElemType> &&
                  !internal::has_write_reflector<ElemType> &&
                  !is_custom_elem_writer<ElemType>()) {
      ParentType::add_value(_w, _v, _elem_parent);
    } else {
      Parser<R, W, ElemType, ProcessorsType>::write(_w, _v, _elem_parent);
    }
  }

  static void write_nonempty_arr(const W& _w, const VecType& _vec,
                                 const std::size_t total,
                                 typename W::OutputArrayType& arr) {
    if (try_write_batched_compact(_w, _vec, total)) {
      if constexpr (requires { arr.empty = false; }) {
        arr.empty = false;
      }
      _w.end_array(&arr);
      return;
    }
    const auto new_parent = typename ParentType::Array{&arr};
    if constexpr (detail::CompactRecordArrayWriter<
                      R, W, VecType, ProcessorsType>::enabled) {
      if (detail::CompactRecordArrayWriter<
              R, W, VecType, ProcessorsType>::write(_w, _vec, &arr)) {
        _w.end_array(&arr);
        return;
      }
    }
    if constexpr (detail::HasReserveHint<W>) {
      if (total >= detail::AdaptiveReserveSampler::kMinTotal) {
        detail::AdaptiveReserveSampler sampler(total, _w.current_size());
        for (const auto& v : _vec) {
          write_element(_w, v, new_parent);
          sampler.after_element(_w);
        }
      } else {
        for (const auto& v : _vec) {
          write_element(_w, v, new_parent);
        }
      }
    } else {
      for (const auto& v : _vec) {
        write_element(_w, v, new_parent);
      }
    }
    _w.end_array(&arr);
  }

  template <class U>
  static consteval bool is_custom_batch_writer() noexcept {
    using ElemParser = Parser<R, W, U, ProcessorsType>;
    if constexpr (requires { typename ElemParser::DefaultDispatch; }) {
      return !std::is_same_v<typename ElemParser::DefaultDispatch, ElemParser>;
    } else {
      return true;
    }
  }

  template <class U>
  static constexpr bool is_double_pair_elem_v =
      std::is_same_v<U, std::tuple<double, double>> ||
      std::is_same_v<U, std::pair<double, double>> ||
      std::is_same_v<U, std::array<double, 2>>;

  static void hint_batched_reserve(const W& _w, const std::size_t _total,
                                   const std::size_t _est_per_elem) {
    if constexpr (detail::HasReserveHint<W>) {
      if (_total >= detail::AdaptiveReserveSampler::kMinTotal) {
        const std::size_t cur = _w.current_size();
        if (cur < detail::AdaptiveReserveSampler::kMaxAdaptiveReserve) {
          const std::size_t max_extra =
              detail::AdaptiveReserveSampler::kMaxAdaptiveReserve - cur;
          const std::size_t est = _total > max_extra / _est_per_elem
                                      ? max_extra
                                      : (_total * _est_per_elem);
          _w.reserve_hint(est);
        }
      }
    }
  }

  static bool try_write_batched_compact(const W& _w, const VecType& _vec,
                                        const std::size_t _total) {
    using ElemType = std::remove_cvref_t<T>;
    constexpr bool kContiguous =
        !std::is_same_v<ElemType, bool> &&
        requires(const VecType& c) {
          { c.data() } -> std::convertible_to<const ElemType*>;
          requires std::contiguous_iterator<decltype(c.begin())>;
        };
    if constexpr (!kContiguous) {
      return false;
    } else if constexpr (is_double_pair_elem_v<ElemType> &&
                         requires(const W& w, const double* p, std::size_t n,
                                  bool c) {
                           { w.is_compact() } -> std::convertible_to<bool>;
                           { w.write_compact_f64_pairs(p, n, c) }
                               -> std::convertible_to<bool>;
                         }) {
      if constexpr (internal::has_write_reflector<ElemType> ||
                    internal::has_write_reflector<double> ||
                    is_custom_batch_writer<ElemType>() ||
                    is_custom_batch_writer<double>()) {
        return false;
      } else {
        if (!_w.is_compact()) [[unlikely]] {
          return false;
        }
        hint_batched_reserve(_w, _total, 36U);
        constexpr std::size_t kPairBatch = 64U;
        double vals[kPairBatch * 2U];
        const ElemType* const data = _vec.data();
        for (std::size_t i = 0U; i < _total;) {
          const std::size_t cnt =
              (_total - i < kPairBatch) ? (_total - i) : kPairBatch;
          for (std::size_t j = 0U; j < cnt; ++j) {
            vals[j * 2U] = std::get<0>(data[i + j]);
            vals[j * 2U + 1U] = std::get<1>(data[i + j]);
          }
          if (!_w.write_compact_f64_pairs(vals, cnt, i != 0U)) return false;
          i += cnt;
        }
        return true;
      }
    } else if constexpr (std::is_same_v<ElemType, double> &&
                         requires(const W& w, const double* p, std::size_t n) {
                           { w.is_compact() } -> std::convertible_to<bool>;
                           { w.write_compact_f64_array(p, n) }
                               -> std::convertible_to<bool>;
                         }) {
      if constexpr (internal::has_write_reflector<double> ||
                    is_custom_batch_writer<double>()) {
        return false;
      } else {
        if (!_w.is_compact()) [[unlikely]] {
          return false;
        }
        hint_batched_reserve(_w, _total, 18U);
        return _w.write_compact_f64_array(_vec.data(), _total);
      }
    } else if constexpr (std::is_same_v<ElemType, float> &&
                         requires(const W& w, const float* p, std::size_t n) {
                           { w.is_compact() } -> std::convertible_to<bool>;
                           { w.write_compact_f32_array(p, n) }
                               -> std::convertible_to<bool>;
                         }) {
      if constexpr (internal::has_write_reflector<float> ||
                    is_custom_batch_writer<float>()) {
        return false;
      } else {
        if (!_w.is_compact()) [[unlikely]] {
          return false;
        }
        hint_batched_reserve(_w, _total, 16U);
        return _w.write_compact_f32_array(_vec.data(), _total);
      }
    } else if constexpr (std::is_same_v<ElemType, std::int64_t> &&
                         requires(const W& w, const std::int64_t* p,
                                  std::size_t n) {
                           { w.is_compact() } -> std::convertible_to<bool>;
                           { w.write_compact_i64_array(p, n) }
                               -> std::convertible_to<bool>;
                         }) {
      if constexpr (internal::has_write_reflector<std::int64_t> ||
                    is_custom_batch_writer<std::int64_t>()) {
        return false;
      } else {
        if (!_w.is_compact()) [[unlikely]] {
          return false;
        }
        hint_batched_reserve(_w, _total, 12U);
        return _total >= 4U && _w.write_compact_i64_array(_vec.data(), _total);
      }
    } else if constexpr (std::is_same_v<ElemType, std::uint64_t> &&
                         requires(const W& w, const std::uint64_t* p,
                                  std::size_t n) {
                           { w.is_compact() } -> std::convertible_to<bool>;
                           { w.write_compact_u64_array(p, n) }
                               -> std::convertible_to<bool>;
                         }) {
      if constexpr (internal::has_write_reflector<std::uint64_t> ||
                    is_custom_batch_writer<std::uint64_t>()) {
        return false;
      } else {
        if (!_w.is_compact()) [[unlikely]] {
          return false;
        }
        hint_batched_reserve(_w, _total, 12U);
        return _total >= 4U && _w.write_compact_u64_array(_vec.data(), _total);
      }
    } else if constexpr (std::is_same_v<ElemType, std::int32_t> &&
                         requires(const W& w, const std::int32_t* p,
                                  std::size_t n) {
                           { w.is_compact() } -> std::convertible_to<bool>;
                           { w.write_compact_i32_array(p, n) }
                               -> std::convertible_to<bool>;
                         }) {
      if constexpr (internal::has_write_reflector<std::int32_t> ||
                    is_custom_batch_writer<std::int32_t>()) {
        return false;
      } else {
        if (!_w.is_compact()) [[unlikely]] {
          return false;
        }
        hint_batched_reserve(_w, _total, 10U);
        return _total >= 4U && _w.write_compact_i32_array(_vec.data(), _total);
      }
    } else if constexpr (std::is_same_v<ElemType, std::uint32_t> &&
                         requires(const W& w, const std::uint32_t* p,
                                  std::size_t n) {
                           { w.is_compact() } -> std::convertible_to<bool>;
                           { w.write_compact_u32_array(p, n) }
                               -> std::convertible_to<bool>;
                         }) {
      if constexpr (internal::has_write_reflector<std::uint32_t> ||
                    is_custom_batch_writer<std::uint32_t>()) {
        return false;
      } else {
        if (!_w.is_compact()) [[unlikely]] {
          return false;
        }
        hint_batched_reserve(_w, _total, 10U);
        return _total >= 4U && _w.write_compact_u32_array(_vec.data(), _total);
      }
    } else {
      return false;
    }
  }


  static constexpr bool treat_as_map() {
    return detail::treat_as_map<VecType, ProcessorsType>();
  }
};

}  // namespace parsing
}  // namespace rfl

#endif
