#ifndef RFL_CAPNPROTO_NUMERICLISTPARSER_HPP_
#define RFL_CAPNPROTO_NUMERICLISTPARSER_HPP_

#include <capnp/dynamic.h>
#include <capnp/list.h>
#include <capnp/schema.h>
#include <kj/exception.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <type_traits>
#include <vector>

#include "../Result.hpp"
#include "../parsing/Parent.hpp"
#include "../parsing/Parser.hpp"
#include "../parsing/ParserArray.hpp"
#include "../parsing/VectorParser.hpp"
#include "Reader.hpp"
#include "Writer.hpp"

namespace rfl::internal::capnproto {

template <class T>
inline constexpr bool is_exact_capnp_scalar_v =
    std::is_same_v<T, bool> || std::is_same_v<T, std::int32_t> ||
    std::is_same_v<T, std::uint32_t> || std::is_same_v<T, std::int64_t> ||
    std::is_same_v<T, std::uint64_t> || std::is_same_v<T, float> ||
    std::is_same_v<T, double>;

template <class T>
inline bool matches_capnp_scalar_type(const capnp::Type& _type) {
  if constexpr (std::is_same_v<T, bool>) {
    return _type.isBool();
  } else if constexpr (std::is_same_v<T, std::int32_t>) {
    return _type.isInt32();
  } else if constexpr (std::is_same_v<T, std::uint32_t>) {
    return _type.isUInt32();
  } else if constexpr (std::is_same_v<T, std::int64_t>) {
    return _type.isInt64();
  } else if constexpr (std::is_same_v<T, std::uint64_t>) {
    return _type.isUInt64();
  } else if constexpr (std::is_same_v<T, float>) {
    return _type.isFloat32();
  } else if constexpr (std::is_same_v<T, double>) {
    return _type.isFloat64();
  } else {
    return false;
  }
}

}  // namespace rfl::internal::capnproto

namespace rfl::parsing {

template <class T, class ProcessorsType>
  requires rfl::internal::capnproto::is_exact_capnp_scalar_v<T>
struct Parser<capnproto::Reader, capnproto::Writer, std::vector<T>,
              ProcessorsType>
    : VectorParser<capnproto::Reader, capnproto::Writer, std::vector<T>,
                   ProcessorsType> {
  using R = capnproto::Reader;
  using W = capnproto::Writer;
  using Type = std::vector<T>;
  using Base = VectorParser<R, W, Type, ProcessorsType>;

  static Result<Type> read(const R& _r,
                           const typename R::InputVarType& _var) noexcept {
    if (_var.val_.getType() != capnp::DynamicValue::LIST) {
      return error("Could not cast to a list.");
    }
    try {
      const auto dyn_list = _var.val_.as<capnp::DynamicList>();
      if (!rfl::internal::capnproto::matches_capnp_scalar_type<T>(
              dyn_list.getSchema().getElementType())) [[unlikely]] {
        return Base::read(_r, _var);
      }
      const auto typed = dyn_list.as<capnp::List<T>>();
      const auto n = typed.size();
      Type res;
      res.resize(n);
      for (unsigned int i = 0; i < n; ++i) {
        res[i] = typed[i];
      }
      return res;
    } catch (const kj::Exception& e) {
      return error(e.getDescription().cStr());
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown Cap'n Proto error.");
    }
  }

  template <class ParentType>
  static void write(const W& _w, const Type& _vec, const ParentType& _parent) {
    auto arr = Parent<W>::add_array(_w, _vec.size(), _parent);
    if (rfl::internal::capnproto::matches_capnp_scalar_type<T>(
            arr.val_.getSchema().getElementType())) [[likely]] {
      auto typed = arr.val_.template as<capnp::List<T>>();
      const auto n = typed.size();
      for (unsigned int i = 0; i < n; ++i) {
        typed.set(i, _vec[i]);
      }
    } else {
      const auto new_parent = typename Parent<W>::Array{&arr};
      for (const T v : _vec) {
        Parser<R, W, T, ProcessorsType>::write(_w, v, new_parent);
      }
    }
    _w.end_array(&arr);
  }
};

template <class T, std::size_t N, class ProcessorsType>
  requires rfl::internal::capnproto::is_exact_capnp_scalar_v<T>
struct Parser<capnproto::Reader, capnproto::Writer, std::array<T, N>,
              ProcessorsType>
    : ParserArray<capnproto::Reader, capnproto::Writer, T, N, ProcessorsType> {
  using R = capnproto::Reader;
  using W = capnproto::Writer;
  using Type = std::array<T, N>;
  using Base = ParserArray<R, W, T, N, ProcessorsType>;

  static Result<Type> read(const R& _r,
                           const typename R::InputVarType& _var) noexcept {
    if (_var.val_.getType() != capnp::DynamicValue::LIST) {
      return error("Could not cast to a list.");
    }
    try {
      const auto dyn_list = _var.val_.as<capnp::DynamicList>();
      if (!rfl::internal::capnproto::matches_capnp_scalar_type<T>(
              dyn_list.getSchema().getElementType())) [[unlikely]] {
        return Base::read(_r, _var);
      }
      const auto n = dyn_list.size();
      if (static_cast<std::size_t>(n) != N) {
        return error("Expected " + std::to_string(N) + " elements, got " +
                     std::to_string(n) + ".");
      }
      Type res{};
      if constexpr (N != 0) {
        const auto typed = dyn_list.as<capnp::List<T>>();
        for (std::size_t i = 0; i < N; ++i) {
          res[i] = typed[static_cast<unsigned int>(i)];
        }
      }
      return res;
    } catch (const kj::Exception& e) {
      return error(e.getDescription().cStr());
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown Cap'n Proto error.");
    }
  }

  template <class ParentType>
  static void write(const W& _w, const Type& _arr, const ParentType& _parent) {
    auto arr = Parent<W>::add_fixed_array(_w, N, _parent);
    if constexpr (N != 0) {
      if (rfl::internal::capnproto::matches_capnp_scalar_type<T>(
              arr.val_.getSchema().getElementType())) [[likely]] {
        auto typed = arr.val_.template as<capnp::List<T>>();
        for (std::size_t i = 0; i < N; ++i) {
          typed.set(static_cast<unsigned int>(i), _arr[i]);
        }
      } else {
        const auto new_parent = typename Parent<W>::Array{&arr};
        for (const T v : _arr) {
          Parser<R, W, T, ProcessorsType>::write(_w, v, new_parent);
        }
      }
    } else {
      static_cast<void>(_arr);
    }
    _w.end_array(&arr);
  }
};

}  // namespace rfl::parsing

#endif
