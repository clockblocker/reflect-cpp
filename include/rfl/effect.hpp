#ifndef RFL_EFFECT_HPP_
#define RFL_EFFECT_HPP_

#include <string>
#include <utility>

#include "Processors.hpp"
#include "Result.hpp"
#include "UnqualifiedSchemaNames.hpp"
#include "effect/StringEnums.hpp"
#include "effect/internal/TypeScript.hpp"
#include "internal/default_if_missing_v.hpp"
#include "json/Parser.hpp"
#include "parsing/make_type_name.hpp"

namespace rfl::effect {

namespace internal {
template <class T, class P>
void add_root(TypeScript& module) {
  auto root = json::Parser<T, P>::to_schema(&module.definitions);
  // Aggregates already register themselves. Inline roots such as enums and
  // arrays need a public definition too.
  if (!rfl::get_if<TypeScript::Type::Reference>(&root.variant_)) {
    const auto name = parsing::make_type_name<T, P>();
    module.definitions.try_emplace(parsing::definition_key<T, P>(name),
                                   std::move(root));
  }
}
}  // namespace internal

/// Export one or more C++ roots and their dependencies as Effect v4 codecs.
template <class T, class... Ts, class... Ps>
Result<std::string> to_typescript(const StringEnums& enums = {},
                                  Processors<Ps...> = {}) {
  using P = Processors<UnqualifiedSchemaNames, Ps...>;
  internal::TypeScript module;
  module.default_if_missing = rfl::internal::default_if_missing_v<P>;
  internal::add_root<T, P>(module);
  (internal::add_root<Ts, P>(module), ...);
  const auto status = module.finalize();
  if (!status) return error(status.error());
  return module.render_schemas(enums);
}

template <class T, class... Ts, class... Ps>
Result<std::string> to_typescript(Processors<Ps...> processors) {
  return to_typescript<T, Ts...>({}, processors);
}

/// Contract errors leave the destination intact.
template <class T, class... Ts, class... Ps>
Result<Nothing> generate_typescript(const std::string& path,
                                    const StringEnums& enums = {},
                                    Processors<Ps...> processors = {}) {
  return internal::save_typescript(path,
                                   to_typescript<T, Ts...>(enums, processors));
}

template <class T, class... Ts, class... Ps>
Result<Nothing> generate_typescript(const std::string& path,
                                    Processors<Ps...> processors) {
  return generate_typescript<T, Ts...>(path, {}, processors);
}

}  // namespace rfl::effect

#endif
