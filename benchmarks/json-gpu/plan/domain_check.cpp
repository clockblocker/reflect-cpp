// Experiment 2 correctness, reflection-eligibility & hostile-input test suite.
// Proves:
//   1. Compile-time reflection (`ReflectPlan<T>`) derives schemas for Particle,
//      Trade, Event, Example, and RenamedParticle, while rejecting structs with
//      custom Parsers (`Note`), custom `rfl::Reflector`, or unsupported fields
//      at compile time with ZERO GPU attempts.
//   2. Hostile inputs on ALL 5 domains (escaped keys, unexpected string values
//      containing `{`/`}`/`[`/`]`/`,`/`\"`, reordered keys, extra fields,
//      malformed suffixes, invalid UTF-8, unpaired surrogates, control bytes,
//      leading zeros, fake GeoJSON pairs inside `properties.name`) cleanly
//      decline (host untouched!) and match canonical V3 `rfl::json::read`.
//   3. Exact FNV-1a digest & bit-for-bit agreement on real Canada GeoJSON
//      (including its 46 pure-integer coordinates!) and all 4 synthetic domains.

#include "domain_exec.hpp"
#include "models.hpp"

#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

using namespace moon::domain;
using namespace moon::refl;

namespace {

struct RenamedParticle {
  rfl::Rename<"id", U64> pid;
  rfl::Rename<"position", Vec3> pos;
  rfl::Rename<"velocity", Vec3> vel;
  rfl::Rename<"mass", double> m;
};

struct WithCustomParser {
  U64 id;
  sample::Note note;
};

struct CustomBox {
  int v;
};

struct WithReflector {
  U64 id;
  CustomBox box;
};

struct WithOptional {
  U64 id;
  std::optional<double> opt;
};

struct CustomTop {
  U64 id;
};

}  // namespace

namespace rfl::parsing {
template <class R, class W, class P>
struct Parser<R, W, CustomTop, P> {
  static Result<CustomTop> read(const R&, const typename R::InputVarType&) {
    return CustomTop{42};
  }
};
}  // namespace rfl::parsing

namespace rfl {
template <>
struct Reflector<CustomBox> {
  struct ReflType {
    int v;
  };
  static CustomBox to(const ReflType& r) noexcept { return {r.v}; }
};
}  // namespace rfl

static_assert(ReflectPlan<Particle>::eligible, "Particle eligible");
static_assert(ReflectPlan<RenamedParticle>::eligible, "RenamedParticle eligible");
static_assert(ReflectPlan<Trade>::eligible, "Trade eligible");
static_assert(ReflectPlan<Event>::eligible, "Event eligible");
static_assert(ReflectPlan<Example>::eligible, "Example eligible");
static_assert(!ReflectPlan<WithCustomParser>::eligible,
              "Field-level custom Parser must disable GPU at compile time");
static_assert(!ReflectPlan<CustomTop>::eligible,
              "Top-level custom Parser must disable GPU at compile time");
static_assert(!ReflectPlan<WithReflector>::eligible,
              "Custom Reflector must disable GPU at compile time");
static_assert(!ReflectPlan<WithOptional>::eligible,
              "Unsupported optional field must disable GPU at compile time");

namespace {

unsigned g_checks = 0, g_failures = 0;

void verify(bool ok, const std::string& tag) {
  ++g_checks;
  if (!ok && ++g_failures <= 30) {
    std::cerr << "FAIL: " << tag << '\n';
  }
}

template <class T>
std::pair<bool, U64> v3_reference(std::string_view input, bool is_array) {
  DigestCheck chk;
  if (is_array) {
    auto r = rfl::json::read<std::vector<T>>(input);
    if (!r) return {false, 0};
    chk.add(*r);
    return {true, chk.hash};
  }
  if (input.empty()) return {false, 0};
  std::vector<T> rows;
  while (!input.empty()) {
    const auto nl = input.find('\n');
    auto r = rfl::json::read<T>(input.substr(0, nl));
    if (!r) return {false, 0};
    rows.emplace_back(std::move(*r));
    if (nl == input.npos) break;
    input.remove_prefix(nl + 1U);
  }
  chk.add(rows);
  return {true, chk.hash};
}

template <class T>
void check_records_case(const std::string& label, std::string_view input,
                        bool is_array, bool expect_fast_commit) {
  const auto [v3_ok, v3_hash] = v3_reference<T>(input, is_array);

  auto check_backend = [&](const std::string& bname, auto&& fn) {
    std::vector<T> out;
    out.reserve(4);
    const auto cap_before = out.capacity();
    const bool committed = fn(out);
    verify(committed == expect_fast_commit,
           label + " " + bname + " commit=" + std::to_string(committed));
    if (committed) {
      verify(v3_ok, label + " " + bname + " committed on invalid JSON!");
      DigestCheck chk;
      chk.add(out);
      verify(chk.hash == v3_hash, label + " " + bname + " digest mismatch");
    } else {
      // Non-destructive decline invariant: `out` untouched!
      verify(out.empty() && out.capacity() == cap_before,
             label + " " + bname + " mutated out on decline");
    }
  };

  check_backend("cpu1", [&](std::vector<T>& out) {
    return cpu_extract_records<T>(input, is_array, 1U, out);
  });
  check_backend("cpu4", [&](std::vector<T>& out) {
    return cpu_extract_records<T>(input, is_array, 4U, out);
  });
#ifdef WITH_DOMAIN_GPU
  check_backend("gpu-devf64", [&](std::vector<T>& out) {
    RunStats st{};
    return gpu_extract_records<T, true, false>(input, is_array, out, st);
  });
  check_backend("gpu-pod", [&](std::vector<T>& out) {
    RunStats st{};
    return gpu_extract_records<T, false, false>(input, is_array, out, st);
  });
  check_backend("gpu-pinned", [&](std::vector<T>& out) {
    RunStats st{};
    return gpu_extract_records<T, true, true>(input, is_array, out, st);
  });
#endif
}

void check_geojson_case(const std::string& label, std::string_view input,
                        bool expect_fast_commit) {
  auto v3 = rfl::json::read<Collection>(input);
  U64 v3_hash = 0;
  if (v3) {
    DigestCheck chk;
    chk.add(*v3);
    v3_hash = chk.hash;
  }

  auto check_backend = [&](const std::string& bname, auto&& fn) {
    Collection out;
    out.type = "SENTINEL";
    const bool committed = fn(out);
    verify(committed == expect_fast_commit,
           label + " " + bname + " commit=" + std::to_string(committed));
    if (committed) {
      verify(v3.has_value(), label + " " + bname + " committed on invalid JSON");
      DigestCheck chk;
      chk.add(out);
      verify(chk.hash == v3_hash, label + " " + bname + " digest mismatch");
    } else {
      verify(out.type == "SENTINEL",
             label + " " + bname + " mutated out on decline");
    }
  };

  check_backend("cpu1", [&](Collection& out) {
    return cpu_extract_geojson(input, 1U, out);
  });
  check_backend("cpu4", [&](Collection& out) {
    return cpu_extract_geojson(input, 4U, out);
  });
#ifdef WITH_DOMAIN_GPU
  check_backend("gpu-devf64", [&](Collection& out) {
    RunStats st{};
    return gpu_extract_geojson<true, false>(input, out, st);
  });
  check_backend("gpu-pod", [&](Collection& out) {
    RunStats st{};
    return gpu_extract_geojson<false, false>(input, out, st);
  });
  check_backend("gpu-pinned", [&](Collection& out) {
    RunStats st{};
    return gpu_extract_geojson<true, true>(input, out, st);
  });
#endif
}

}  // namespace

int main() {
  // 1. Simulation (Particle): valid fast path + hostile string/escape/reorder/suffix!
  const std::string sim_ok =
      R"([{"id":0,"position":[1013.904223,-0.0,0.0],"velocity":[1e-12,-0.0,-1.013904223e-08],"mass":1.013904224e+30},{"id":1,"position":[3668.339984,-0.0009765625,0.125],"velocity":[2e-12,-0.0,-3.668339984e-08],"mass":3.668339985e+30}])";
  check_records_case<Particle>("sim-valid", sim_ok, true, true);

  // Same JSON wire parsed into a DIFFERENT reflected C++ type (RenamedParticle)!
  {
    std::vector<RenamedParticle> rp;
    verify(cpu_extract_records<RenamedParticle>(sim_ok, true, 1U, rp) &&
               rp.size() == 2 && rp[1].pid.get() == 1U,
           "RenamedParticle cpu reflection");
#ifdef WITH_DOMAIN_GPU
    std::vector<RenamedParticle> rp_gpu;
    RunStats st{};
    verify(gpu_extract_records<RenamedParticle, true, false>(sim_ok, true,
                                                             rp_gpu, st) &&
               rp_gpu.size() == 2 && rp_gpu[1].pid.get() == 1U &&
               rp_gpu[0].m.get() == rp[0].m.get(),
           "RenamedParticle gpu reflection");
#endif
  }

  // Hostile Simulation inputs (Mission Control explicit requirement):
  // - Escaped key `\u0069d`
  check_records_case<Particle>(
      "sim-escaped-key",
      R"([{"\u0069d":0,"position":[1.0,2.0,3.0],"velocity":[1.0,2.0,3.0],"mass":1.0}])",
      true, false);
  // - Unexpected string value containing delimiters `{`, `}`, `[`, `]`, `,`, `\"`
  check_records_case<Particle>(
      "sim-string-delims",
      R"([{"id":0,"position":[1.0,2.0,3.0],"velocity":[1.0,2.0,3.0],"mass":1.0,"extra":"a},{b\"[1]"}])",
      true, false);
  check_records_case<Particle>(
      "sim-string-in-num",
      R"([{"id":0,"position":["{not_num}",2.0,3.0],"velocity":[1.0,2.0,3.0],"mass":1.0}])",
      true, false);
  // - Reordered keys
  check_records_case<Particle>(
      "sim-reordered-keys",
      R"([{"mass":1.0,"id":0,"position":[1.0,2.0,3.0],"velocity":[1.0,2.0,3.0]}])",
      true, false);
  // - Malformed suffix, trailing garbage, leading zero, bad exponent
  check_records_case<Particle>("sim-bad-suffix", sim_ok.substr(0, sim_ok.size() - 1) + "!", true, false);
  check_records_case<Particle>("sim-trailing-junk", sim_ok + " ", true, false);
  check_records_case<Particle>(
      "sim-leading-zero",
      R"([{"id":01,"position":[1.0,2.0,3.0],"velocity":[1.0,2.0,3.0],"mass":1.0}])",
      true, false);
  // - Pure integer in double field: Mode A (DecPod) handles via host
  //   convert_integer_to_float; Mode B (devf64) declines cleanly to host!
  {
    const std::string sim_int_mass =
        R"([{"id":0,"position":[1.0,2.0,3.0],"velocity":[1.0,2.0,3.0],"mass":7}])";
    std::vector<Particle> out_cpu;
    verify(cpu_extract_records<Particle>(sim_int_mass, true, 1U, out_cpu) &&
               out_cpu.size() == 1 && out_cpu[0].mass == 7.0,
           "sim-int-mass cpu");
#ifdef WITH_DOMAIN_GPU
    std::vector<Particle> out_pod, out_dev;
    RunStats st{};
    verify(gpu_extract_records<Particle, false, false>(sim_int_mass, true,
                                                       out_pod, st) &&
               out_pod[0].mass == 7.0,
           "sim-int-mass gpu-pod");
    verify(!gpu_extract_records<Particle, true, false>(sim_int_mass, true,
                                                       out_dev, st) &&
               out_dev.empty(),
           "sim-int-mass gpu-devf64 declines pure int cleanly");
#endif
  }

  // 2. Market (Trade JSONL): valid + hostile
  const std::string mkt_ok =
      "{\"ts_ns\":1770000000000000000,\"symbol\":\"ABC\",\"price_ticks\":181234,\"quantity\":50,\"buy\":true}\n"
      "{\"ts_ns\":1770000000000000139,\"symbol\":\"INDEX-1\",\"price_ticks\":180001,\"quantity\":999,\"buy\":false}\n";
  check_records_case<Trade>("market-valid", mkt_ok, false, true);
  check_records_case<Trade>(
      "market-escaped-key",
      "{\"ts_ns\":1,\"\\u0073ymbol\":\"ABC\",\"price_ticks\":1,\"quantity\":1,\"buy\":true}\n",
      false, false);
  check_records_case<Trade>(
      "market-reordered",
      "{\"buy\":true,\"ts_ns\":1,\"symbol\":\"ABC\",\"price_ticks\":1,\"quantity\":1}\n",
      false, false);
  check_records_case<Trade>("market-bad-suffix",
                            mkt_ok.substr(0, mkt_ok.size() - 1) + "!", false,
                            false);

  // 3. Logs (Event JSONL with escapes, backslashes & multi-byte UTF-8): valid + hostile
  const std::string logs_ok =
      "{\"id\":0,\"service\":\"api\",\"message\":\"queued \\\"job\\\"\",\"ok\":true}\n"
      "{\"id\":1,\"service\":\"worker\",\"message\":\"status=✓ 水\",\"ok\":true}\n"
      "{\"id\":2,\"service\":\"db\",\"message\":\"a\\tb\\nc\\\\d\\uD83D\\uDE00\",\"ok\":false}\n";
  check_records_case<Event>("logs-valid", logs_ok, false, true);
  // Invalid UTF-8, unpaired surrogate, unescaped control char in string:
  check_records_case<Event>(
      "logs-bad-utf8",
      std::string("{\"id\":0,\"service\":\"api\",\"message\":\"\xED\xA0\x80\",\"ok\":true}\n"),
      false, false);
  check_records_case<Event>(
      "logs-bad-surrogate",
      "{\"id\":0,\"service\":\"api\",\"message\":\"\\uD800\",\"ok\":true}\n",
      false, false);
  check_records_case<Event>(
      "logs-raw-ctrl",
      std::string("{\"id\":0,\"service\":\"api\",\"message\":\"a\x01b\",\"ok\":true}\n"),
      false, false);
  check_records_case<Event>("logs-bad-suffix",
                            logs_ok.substr(0, logs_ok.size() - 1) + "!", false,
                            false);

  // 4. ML (Example JSONL with variable-length vector<uint32_t>): valid + empty vec + hostile
  const std::string ml_ok =
      "{\"id\":0,\"tokens\":[1,42,999,2],\"label\":3}\n"
      "{\"id\":1,\"tokens\":[],\"label\":0}\n"
      "{\"id\":2,\"tokens\":[1,50000,12345,6789,2],\"label\":7}\n";
  check_records_case<Example>("ml-valid", ml_ok, false, true);
  check_records_case<Example>(
      "ml-overflow-u32",
      "{\"id\":0,\"tokens\":[4294967296],\"label\":0}\n", false, false);
  check_records_case<Example>(
      "ml-reordered",
      "{\"label\":0,\"id\":0,\"tokens\":[1,2]}\n", false, false);
  check_records_case<Example>("ml-bad-suffix",
                              ml_ok.substr(0, ml_ok.size() - 1) + "!", false,
                              false);

  // 5. GeoJSON (real pinned Canada 2.25 MB + hostile fake pair in properties.name + bad suffix!)
  {
    std::ifstream in(CANADA_PATH, std::ios::binary);
    verify(bool(in), "open canada.json");
    std::string canada((std::istreambuf_iterator<char>(in)), {});
    check_geojson_case("geojson-canada-real", canada, true);

    std::string bad = canada;
    bad.back() = '!';
    check_geojson_case("geojson-canada-bad-suffix", bad, false);

    // Hostile: fake coordinate pair inside `properties.name`, escaped key, and
    // pure integer coordinates `[[-75,47]]`!
    const std::string hostile_geo =
        R"({"type":"FeatureCollection","features":[{"type":"Feature","properties":{"name":"[-1,2] Can\u0061da"},"geometry":{"type":"Polygon","coordinates":[[[-75,47],[-65.625,43.421379]]]}}]})";
    check_geojson_case("geojson-fake-pair-in-name-and-int-coord", hostile_geo,
                       true);
  }

  std::cout << "domain_check checks=" << g_checks
            << " failures=" << g_failures
#ifdef PROBE
            << " attempts=" << g_attempts << " committed=" << g_committed
            << " declined=" << g_declined
#endif
            << '\n';
  return g_failures != 0;
}
