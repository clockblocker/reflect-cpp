#ifndef RFL_PARSING_RECORDPOLICY_HPP_
#define RFL_PARSING_RECORDPOLICY_HPP_

#include <type_traits>

#include "../Field.hpp"
#include "../NamedTuple.hpp"
#include "../internal/no_field_names_v.hpp"
#include "../internal/no_optionals_v.hpp"
#include "AreReaderAndWriter.hpp"
#include "Parser_base.hpp"

namespace rfl::parsing {

struct RecordPolicyValues {
  bool ignore_empty_containers = false;
  bool all_required = false;
  bool no_field_names = false;
  bool default_named_tuple_dispatch = false;
};

namespace detail {

// Private unnameable probe leaf used solely to read codec-wide
// `Parser<R, W, NamedTuple<FieldTypes...>, ProcessorsType>` policy flags once
// per `(R, W, ProcessorsType)` without ever matching user specializations of
// `Parser<R, W, NamedTuple<>, P>` or concrete/single-field `NamedTuple`s.
struct RecordPolicyProbeLeaf {};
using RecordPolicyProbeNT =
    NamedTuple<Field<"__rfl_policy_probe_0__", RecordPolicyProbeLeaf>,
               Field<"__rfl_policy_probe_1__", RecordPolicyProbeLeaf>>;

template <class R, class W, class ProcessorsType>
consteval RecordPolicyValues probe_named_tuple_parser_policy() noexcept {
  constexpr bool kDefAllReq = internal::no_optionals_v<ProcessorsType>;
  constexpr bool kDefNoFieldNames =
      internal::no_field_names_v<ProcessorsType>;
  if constexpr (AreReaderAndWriter<R, W, RecordPolicyProbeNT>) {
    using ProbeNTP = Parser<R, W, RecordPolicyProbeNT, ProcessorsType>;
    constexpr bool kIsDefaultDispatch = []() consteval {
      if constexpr (requires {
                      typename ProbeNTP::DefaultNamedTupleDispatch;
                    }) {
        return std::is_same_v<typename ProbeNTP::DefaultNamedTupleDispatch,
                              ProbeNTP>;
      } else {
        return false;
      }
    }();
    if constexpr (requires {
                    typename std::bool_constant<
                        static_cast<bool>(ProbeNTP::ignore_empty_containers_)>;
                    typename std::bool_constant<
                        static_cast<bool>(ProbeNTP::all_required_)>;
                    typename std::bool_constant<
                        static_cast<bool>(ProbeNTP::no_field_names_)>;
                  }) {
      return RecordPolicyValues{
          .ignore_empty_containers =
              static_cast<bool>(ProbeNTP::ignore_empty_containers_),
          .all_required = static_cast<bool>(ProbeNTP::all_required_),
          .no_field_names = static_cast<bool>(ProbeNTP::no_field_names_),
          .default_named_tuple_dispatch = kIsDefaultDispatch,
      };
    } else {
      return RecordPolicyValues{
          .ignore_empty_containers = false,
          .all_required = kDefAllReq,
          .no_field_names = kDefNoFieldNames,
          .default_named_tuple_dispatch = false,
      };
    }
  } else {
    return RecordPolicyValues{
        .ignore_empty_containers = false,
        .all_required = kDefAllReq,
        .no_field_names = kDefNoFieldNames,
        .default_named_tuple_dispatch = false,
    };
  }
}

}  // namespace detail

/// Direct codec/processor policy trait for aggregate and NamedTuple record
/// reading. Resolves `(ignore_empty_containers, all_required, no_field_names,
/// default_named_tuple_dispatch)` once per `(R, W, ProcessorsType)` from the
/// codec's variadic `Parser<R, W, NamedTuple<FieldTypes...>, ProcessorsType>`
/// via an unnameable private probe, insulating unrelated aggregates from user
/// specializations of `Parser<R, W, NamedTuple<>, P>` or concrete `NamedTuple`
/// parser overrides while remaining compatible with all built-in and
/// third-party format specializations.
template <class R, class W, class ProcessorsType>
struct RecordReaderPolicy {
 private:
  static constexpr RecordPolicyValues kValues =
      detail::probe_named_tuple_parser_policy<R, W, ProcessorsType>();

 public:
  static constexpr bool ignore_empty_containers =
      kValues.ignore_empty_containers;
  static constexpr bool all_required = kValues.all_required;
  static constexpr bool no_field_names = kValues.no_field_names;
  static constexpr bool default_named_tuple_dispatch =
      kValues.default_named_tuple_dispatch;
};

}  // namespace rfl::parsing

#endif
