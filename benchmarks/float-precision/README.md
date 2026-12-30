# Floating-point conversion in YAML, XML and environment variables

This experiment compares [the precision fix in upstream PR 814](https://github.com/munich-data-engineering/reflect-cpp/pull/814) at [d88dc8c8](https://github.com/munich-data-engineering/reflect-cpp/commit/d88dc8c8255cbb739f38e51f4a2a6311c249b2e6) with [the padded reference](https://github.com/clockblocker/reflect-cpp/commit/1f05ef433bdbf7ede898d084dfbf3b8f1b4cd603). Both start from `7dd57e71`.

## Four-way formatter comparison

[The driver](compare.py) builds [the same benchmark](formatter.cpp) four times. Each process converts 200,000 finite doubles per workload. The compact executable explicitly selects `float_to_string<T, false>` for both timing and bit checks. The default call would measure the padded path even on this branch. The LC1 column measures `std::format("{}", value)` alone.

[Raw measurements](formatter-results.json) list timings in process order. Each of the 24 orders ran once on CPU 4 of a Ryzen 5 5600X under WSL2 Linux, GCC 13.4.0, libstdc++ 13, C++20 and `-O2`. Cells show median milliseconds ± median absolute deviation over 24 runs. Speedup divides upstream time by compact time. Wins count orders where compact beat padded.

| Workload | PR 814 | Padded | Compact | LC1 | Speedup | Wins |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Simple decimals | 53.58 ± 1.31 | 10.28 ± 0.18 | 9.52 ± 0.13 | 13.58 ± 0.31 | 5.6× | 22/24 |
| Full precision | 233.84 ± 8.53 | 12.28 ± 0.18 | 12.20 ± 0.34 | 16.36 ± 0.23 | 19.2× | 12/24 |
| Small magnitudes | 306.26 ± 6.42 | 11.02 ± 0.23 | 11.09 ± 0.10 | 15.55 ± 0.26 | 27.6× | 10/24 |
| Large magnitudes | 1775.21 ± 30.79 | 10.38 ± 0.14 | 10.36 ± 0.14 | 14.80 ± 0.33 | 171.4× | 13/24 |

For 200,000 doubles, compact formatting was **5.6× to 171.4× faster** than PR 814 across the four workloads. Against the padded commit, the clear improvement was on simple decimals (9.52 vs 10.28 ms, 22 of 24 rounds). The other three differences were within run-to-run variation. All 1,995,593 finite samples round-tripped on both versions.

Only the simple workload changed byte count between the two reference versions, dropping from 2,355,560 to 1,455,560. On small magnitudes the padded median was slightly lower (11.02 vs 11.09 ms). Both versions use the same scientific notation for these inputs.

LC1 also passed the finite bit check. This check parses numbers as their original type and excludes infinity and NaN. The game replay and YAML scalar checks in the next commit cover other behavior such as signed zero through `rfl::Generic`.

Run from a full checkout of the draft. The driver extracts pinned headers from Git. Replace CPU 4 with an available CPU on your host.

```bash
git fetch --no-tags https://github.com/munich-data-engineering/reflect-cpp.git d88dc8c8255cbb739f38e51f4a2a6311c249b2e6
CXX=g++-13 taskset -c 4 python3 benchmarks/float-precision/compare.py --out /tmp/formatter-results.json
```

## Original two-way comparison

The remaining sections report the original three-process measurements against the padded implementation. The library sources for that run match the padded commit linked above. Compare medians within a table because host load varied across runs.

### What to try first

Start with the [formatter](../../include/rfl/internal/float_to_string.hpp). For a finite number, ask `std::to_chars` for the shortest round-tripping representation in the chosen notation. Pad simple decimals to six places and add a decimal point before the exponent when needed. This avoids formatting, parsing back and retrying with more digits on the fast path.

The [reader changes](../../include/rfl/internal/parse_float.hpp) address a separate issue. Some parsers reject subnormals or interpret decimals using the process locale. For example, on this Linux host the XML reader using `std::stod` rejected `5.0e-324`. Check the readers before enabling subnormal output. If exact historical strings matter, evaluate the notation policy separately.

### Writer results

[writers.cpp](writers.cpp) times one public write of a struct containing 200,000 doubles, including creation of the output string. The two versions produced equal byte counts on each of these four workloads. Each cell gives median milliseconds and the observed minimum and maximum across three processes per version.

| Writer and data | PR 814 | Reference | Ratio of medians |
| --- | ---: | ---: | ---: |
| YAML, quarter steps | 435.81 (404.19–451.48) | 388.20 (386.88–494.31) | 1.12× |
| XML, quarter steps | 101.25 (100.83–104.83) | 58.12 (57.48–67.46) | 1.74× |
| YAML, full precision | 748.21 (733.96–819.94) | 573.40 (560.53–581.91) | 1.30× |
| XML, full precision | 275.35 (270.26–288.31) | 52.61 (51.33–58.43) | 5.23× |

The first row has overlapping ranges. Treat the simple YAML result as inconclusive. These short runs characterize this host only. No timing was taken for environment variable writes.

### Formatter results

[formatter.cpp](formatter.cpp) times only the shared conversion helper for the same number of doubles. It excludes data generation, parsing, and the format libraries.

| Data | PR 814, ms | Reference, ms | Ratio of medians |
| --- | ---: | ---: | ---: |
| Multiples of 0.25 | 51.58 (51.17–63.71) | 10.20 (9.92–10.23) | 5.06× |
| Uniform in [-1000, 1000) | 230.07 (220.60–238.77) | 12.22 (11.70–12.23) | 18.83× |
| Log-uniform from 1e-300 to 1e-7 | 299.86 (292.74–300.64) | 10.70 (10.60–11.64) | 28.02× |
| Log-uniform from 1e100 to 1e300 | 1749.18 (1716.50–1767.24) | 10.03 (10.03–10.18) | 174.33× |

The last row includes a change in output size. Scientific notation reduced the total from 41,436,541 to 4,474,256 bytes. The other three workloads produced equal total byte counts.

### Round trips and compatibility

- The formatter check generates one million bit patterns per type with seed 814, skips nonfinite inputs and compares bits after parsing with `strtof` and `strtod` in the C locale. Both versions preserved all sampled normal values. Of the 1,995,593 finite samples, PR 814 rounded 3,864 float and 483 double subnormals to zero, consistent with its stated policy. The reference preserved all sampled values.
- With `LC_NUMERIC=en_DK.utf8`, a record containing `1.25` and `1e-7` round-tripped through all three public formats on the reference. PR 814 emitted `1,250000` for the first field and `1.0e-07` for the second and failed to round-trip the pair in each format.
- The padded fast path keeps `1.500000` and uses scientific notation below magnitude 1e-6 (except zero) or from 1e15. Other spellings may change even if the old text represented the same value. The XML reader also rejects trailing junk and the environment reader rejects empty numeric values.
- The reference includes a classic-locale stream fallback for older Apple deployment targets and for libc++ long double. The measurements cover the Linux charconv path. Native macOS and Windows still need verification.

### Reproduce

Run from the root of this draft branch. The writer probe requires yaml-cpp and pugixml headers and libraries. The commands below assume both are on the compiler's default search paths. The original run used Linux x86-64 on a Ryzen 5 5600X under virtualization, GCC 13.4.0, libstdc++, C++20, `-O2`, yaml-cpp 0.8.0 and pugixml 1.16.

```bash
tmp=$(mktemp -d)
bench=benchmarks/float-precision
git fetch --no-tags https://github.com/munich-data-engineering/reflect-cpp.git d88dc8c8255cbb739f38e51f4a2a6311c249b2e6
mkdir "$tmp/814" "$tmp/reference"
git archive d88dc8c8255cbb739f38e51f4a2a6311c249b2e6 | tar -x -C "$tmp/814"
git archive 1f05ef433bdbf7ede898d084dfbf3b8f1b4cd603 | tar -x -C "$tmp/reference"
for side in 814 reference; do
  src="$tmp/$side"
  g++-13 -O2 -std=c++20 -I"$src/include" "$bench/formatter.cpp" -o "$tmp/formatter-$side"
  g++-13 -O2 -std=c++20 -I"$src/include" -I"$src/include/rfl/thirdparty" \
    "$bench/writers.cpp" "$src/src/reflectcpp_yaml.cpp" "$src/src/reflectcpp_xml.cpp" \
    -lpugixml -lyaml-cpp -pthread -o "$tmp/writers-$side"
done
"$tmp/formatter-reference" --check
# A nonzero exit means at least one mismatched finite value.
"$tmp/formatter-814" --check || echo "See mismatch counts above"
for probe in writers formatter; do
  for side in reference 814 814 reference reference 814; do
    echo "$side"
    "$tmp/$probe-$side"
  done
done
```

Each timing row prints the workload, milliseconds and total output bytes. The probes are standalone and are excluded from the standard CMake build.
