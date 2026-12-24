#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <rfl.hpp>
#include <rfl/effect.hpp>
#include <rfl/json.hpp>
#include <rfl/msgpack/native.hpp>
#include <rfl/rpc.hpp>
#include <rfl/rpc/compat.hpp>
#include <rfl/rpc/effect_typescript.hpp>
#include <rfl/rpc/jsonrpc.hpp>
#include <string>
#include <vector>

struct Amount {
  std::int64_t delta;
  std::uint64_t total;
};
struct Sample {
  Amount value;
  std::vector<std::uint64_t> history;
  std::optional<std::int64_t> previous;
  std::string label;
  std::uint32_t count;
  rfl::Validator<std::uint64_t, rfl::Minimum<9007199254740993ULL>> high;
};
struct Limits {
  rfl::Validator<std::int64_t, rfl::Minimum<-21>, rfl::Maximum<13>> bounded;
  rfl::Validator<std::int64_t, rfl::ExclusiveMaximum<INT64_MIN>> empty;
  rfl::Validator<std::uint64_t, rfl::ExclusiveMinimum<UINT64_MAX>> impossible;
  rfl::Validator<std::uint64_t, rfl::EqualTo<UINT64_MAX>> exact;
  rfl::Validator<std::int64_t, rfl::NotEqualTo<INT64_MIN>> other;
};
struct Denied {
  std::uint64_t id;
};
using Echo = rfl::rpc::Procedure<"Echo", Sample, Sample, Denied>;
using Policy = rfl::Int64AsString;

int main(int argc, char**) {
  if (argc > 1) {
    namespace mp = rfl::msgpack::native;
    const auto bytes = mp::write<Policy>(UINT64_MAX);
    const auto n = mp::read<std::uint64_t, Policy>(bytes);
    if (!n || *n != UINT64_MAX || bytes != mp::write(UINT64_MAX)) return 1;
    const auto manifest = rfl::rpc::to_manifest<Echo, Policy>();
    const auto change = rfl::rpc::check_manifest_compatibility(
        rfl::rpc::to_manifest<Echo>(), manifest);
    const auto same =
        rfl::rpc::check_manifest_compatibility(manifest, manifest);
    if (!same || !same->ok() || !change || !change->has_breaking()) return 2;
    std::ofstream("manifest.json") << manifest;
    std::ofstream("limits.json") << rfl::json::to_schema<Limits, Policy>();
    std::ofstream("schema.json") << rfl::json::to_schema<Sample, Policy>();
    auto ts = rfl::rpc::effect::generate_typescript<Echo, Policy>(
        "effect.ts", {.validators = true});
    if (!ts) std::cerr << ts.error().what() << '\n';
    return !ts;
  }

  rfl::rpc::Router<Policy> router;
  router.add<Echo>([](const Sample& s) -> rfl::rpc::Outcome<Sample, Denied> {
    if (s.label == "deny") return Denied{s.value.total};
    return s;
  });
  std::string line;
  while (std::getline(std::cin, line)) {
    const auto reply = rfl::rpc::jsonrpc::handle_frame(line, router);
    if (reply) std::cout << *reply << std::endl;
  }
}
