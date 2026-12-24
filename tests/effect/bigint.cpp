// Emit both contracts, then run as an echo server for the generated client.
#include <cstdint>
#include <iostream>
#include <rfl/Bytestring.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/effect.hpp>
#include <rfl/msgpack/native.hpp>
#include <rfl/rpc/effect_msgpack.hpp>
#include <rfl/rpc/effect_typescript.hpp>
#include <string_view>

struct Numbers {
  std::int64_t delta;
  std::uint64_t total;
  rfl::Validator<std::uint64_t, rfl::Minimum<9007199254740993ULL>> high;
  rfl::Validator<std::int64_t, rfl::Maximum<-9007199254740993LL>> low;
  std::uint32_t count;
  double ratio;
  rfl::Bytestring bytes;
};
using Echo = rfl::rpc::Procedure<"Echo", Numbers, Numbers>;

int main(int argc, char**) {
  if (argc > 1) {
    namespace mp = rfl::msgpack::native;
    if (mp::read<std::int64_t>(mp::write(UINT64_MAX)) ||
        mp::read<std::uint64_t>(mp::write(-1)) ||
        mp::read<decltype(Numbers::high)>(mp::write(9007199254740992ULL)) ||
        mp::read<decltype(Numbers::low)>(mp::write(-9007199254740992LL))) {
      std::cerr << "Native reader accepted an out-of-range value\n";
      return 1;
    }
    auto schema = rfl::effect::generate_typescript<Numbers>("numbers.ts",
                                                            {.bigint = true});
    auto api = rfl::rpc::effect::generate_typescript<Echo>(
        "api.ts", {.msgpack = true, .validators = true, .bigint = true});
    if (!schema) std::cerr << schema.error().what() << '\n';
    if (!api) std::cerr << api.error().what() << '\n';
    return !(schema && api);
  }
  rfl::rpc::MsgPackRouter<> router;
  router.add<Echo>([](const Numbers& values) { return values; });
  rfl::rpc::effect::msgpack::StreamDecoder decoder;
  char c;
  while (std::cin.get(c)) {
    const auto result = decoder.feed_and_dispatch(
        std::string_view(&c, 1), router, [](const rfl::Bytestring& bytes) {
          std::cout
              .write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()))
              .flush();
        });
    if (!result) {
      std::cerr << result.error().what() << '\n';
      return 1;
    }
  }
  return std::cin.bad() || decoder.buffered_size() != 0;
}
