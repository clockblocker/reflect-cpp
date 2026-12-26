#ifndef RFL_SCHEMA_OVERRIDE_HPP_
#define RFL_SCHEMA_OVERRIDE_HPP_

namespace rfl {

/// Specialize to supply a codec-free schema for a custom type `T` without
/// instantiating any Reader or Writer.
///
/// Consulted by `rfl::schema::make<T, Ps...>()` and all schema generators
/// (`rfl::json::to_schema`, `rfl::avro::to_schema`, `rfl::capnproto::to_schema`,
/// and `rfl::parsing::schema::make`).
///
/// Supported signatures:
/// 1. Simple:
///    ```cpp
///    template <class ProcessorsType>
///    static parsing::schema::Type to_schema(
///        std::map<std::string, parsing::schema::Type>* _definitions);
///    ```
/// 2. Policy + recursive-builder aware (for container/composite custom types):
///    ```cpp
///    template <parsing::schema::Policy Pol, class ProcessorsType, class Build>
///    static parsing::schema::Type to_schema(
///        std::map<std::string, parsing::schema::Type>* _definitions,
///        Build&& _build);
///    ```
template <class T>
struct SchemaOverride {
  static constexpr bool enabled = false;
};

}  // namespace rfl

#endif
