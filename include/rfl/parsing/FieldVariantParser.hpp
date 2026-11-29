#ifndef RFL_PARSING_FIELD_VARIANT_PARSER_HPP_
#define RFL_PARSING_FIELD_VARIANT_PARSER_HPP_

#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../NamedTuple.hpp"
#include "../Result.hpp"
#include "../Tuple.hpp"
#include "../Variant.hpp"
#include "../internal/max_depth.hpp"
#include "../internal/no_duplicate_field_names.hpp"
#include "../internal/to_ptr_field.hpp"
#include "../internal/variants_as_one_of_v.hpp"
#include "../make_named_tuple.hpp"
#include "FieldVariantReader.hpp"
#include "Parser_base.hpp"
#include "schema/Type.hpp"

namespace rfl::parsing {

/// Namespace-scope visitor for writing one externally tagged field alternative,
/// parameterized only by `(R, W, ProcessorsType, P)` and the active `FieldType`
/// — never the enclosing `FieldTypes...` pack.
template <class R, class W, class ProcessorsType, class P>
struct FieldVariantWriter {
  const W& w_;
  const P& parent_;

  template <class FieldType>
  void operator()(const FieldType& _field) const {
    const auto named_tuple = make_named_tuple(internal::to_ptr_field(_field));
    using NamedTupleType = std::remove_cvref_t<decltype(named_tuple)>;
    Parser<R, W, NamedTupleType, ProcessorsType>::write(w_, named_tuple,
                                                        parent_);
  }
};

/// Namespace-scope schema builder for one externally tagged field alternative,
/// parameterized only by `(R, W, FieldType, ProcessorsType)`.
template <class R, class W, class FieldType, class ProcessorsType>
inline schema::Type field_variant_alternative_to_schema(
    std::map<std::string, schema::Type>* _definitions) noexcept {
  using NamedTupleType = NamedTuple<std::remove_cvref_t<FieldType>>;
  return Parser<R, W, NamedTupleType, ProcessorsType>::to_schema(_definitions);
}

/// To be used when all options of the variants are rfl::Field. Essentially,
/// this is an externally tagged union.
template <class R, class W, class ProcessorsType, class... FieldTypes>
  requires AreReaderAndWriter<R, W, rfl::Variant<FieldTypes...>>
struct FieldVariantParser {
  using FieldVariantType = rfl::Variant<FieldTypes...>;
  using ResultType = Result<FieldVariantType>;

 public:
  using InputObjectType = typename R::InputObjectType;
  using InputVarType = typename R::InputVarType;

  /**
   * @brief Reads a field variant from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed field variant or an error.
   */
  static ResultType read(const R& _r, const InputVarType& _var) noexcept {
    static_assert(
        internal::no_duplicate_field_names<rfl::Tuple<FieldTypes...>>(),
        "Externally tagged variants cannot have duplicate field "
        "names.");

    auto obj = _r.to_object(_var);
    if (!obj) [[unlikely]] {
      return error(std::move(obj).error());
    }
    if constexpr (internal::max_depth_v<ProcessorsType> > 0) {
      const internal::ParseDepthGuard<internal::max_depth_v<ProcessorsType>>
          depth_guard;
      if (depth_guard.exceeded()) [[unlikely]] {
        return error(depth_guard.make_error());
      }
      return read_object_impl(_r, *obj);
    } else {
      return read_object_impl(_r, *obj);
    }
  }

 private:
  static ResultType read_object_impl(const R& _r,
                                     const auto& _obj) noexcept {
    auto field_variant = std::optional<Result<FieldVariantType>>();
    const auto reader =
        FieldVariantReader<R, W, ProcessorsType, FieldTypes...>(&_r,
                                                                &field_variant);
    auto err = _r.read_object(reader, _obj);
    if (err) {
      return error(std::move(*err));
    }
    if (!field_variant) {
      return error(
          "Could not parse: Expected the object to have "
          "exactly one field, but found none.",
          ErrorKind::invalid_value);
    }
    return std::move(*field_variant);
  }

 public:

  /**
   * @brief Writes a field variant to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _v The field variant to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const rfl::Variant<FieldTypes...>& _v,
                    const P& _parent) {
    static_assert(
        internal::no_duplicate_field_names<rfl::Tuple<FieldTypes...>>(),
        "Externally tagged variants cannot have duplicate field "
        "names.");

    _v.visit(FieldVariantWriter<R, W, ProcessorsType, P>{_w, _parent});
  }

  /**
   * @brief Generates the schema for the field variant.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    std::vector<schema::Type> types;
    types.reserve(sizeof...(FieldTypes));
    (types.emplace_back(
         field_variant_alternative_to_schema<R, W, FieldTypes, ProcessorsType>(
             _definitions)),
     ...);
    return schema::Type{schema::Type::AnyOf{
        .types_ = std::move(types),
        .mutually_exclusive_ = internal::variants_as_one_of_v<ProcessorsType>}};
  }
};
}  // namespace rfl::parsing

#endif
