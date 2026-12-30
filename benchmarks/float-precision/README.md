# Floating-point conversion in YAML, XML and environment variables

This experiment compares [the precision fix in upstream PR 814](https://github.com/munich-data-engineering/reflect-cpp/pull/814) at [d88dc8c8](https://github.com/munich-data-engineering/reflect-cpp/commit/d88dc8c8255cbb739f38e51f4a2a6311c249b2e6) with [the reference implementation](https://github.com/clockblocker/reflect-cpp/commit/5d6f1e8a16b11a93e1c45e05927e49cf77f24ab9). Both start from `7dd57e71`.

## What to try first

Start with the [formatter](../../include/rfl/internal/float_to_string.hpp). For a finite number, ask `std::to_chars` for the shortest round-tripping representation in the chosen notation. Pad simple decimals to six places and add a decimal point before the exponent when needed. This avoids formatting, parsing back and retrying with more digits on the fast path.

The [reader changes](../../include/rfl/internal/parse_float.hpp) address a separate issue. Some parsers reject subnormals or interpret decimals using the process locale. For example, on this Linux host the XML reader using `std::stod` rejected `5.0e-324`. Check the readers before enabling subnormal output. If exact historical strings matter, evaluate the notation policy separately.

## Writer results

[writers.cpp](writers.cpp) times one public write of a struct containing 200,000 doubles, including creation of the output string. The two versions produced equal byte counts on each of these four workloads. Each cell gives median milliseconds and the observed minimum and maximum across three processes per version.

| Writer and data | PR 814 | Reference | Ratio of medians |
| --- | ---: | ---: | ---: |
| YAML, quarter steps | 435.81 (404.19–451.48) | 388.20 (386.88–494.31) | 1.12× |
| XML, quarter steps | 101.25 (100.83–104.83) | 58.12 (57.48–67.46) | 1.74× |
| YAML, full precision | 748.21 (733.96–819.94) | 573.40 (560.53–581.91) | 1.30× |
| XML, full precision | 275.35 (270.26–288.31) | 52.61 (51.33–58.43) | 5.23× |

The first row has overlapping ranges. Treat the simple YAML result as inconclusive. These short runs characterize this host only. No timing was taken for environment variable writes.

## Formatter results

[formatter.cpp](formatter.cpp) times only the shared conversion helper for the same number of doubles. It excludes data generation, parsing, and the format libraries.

| Data | PR 814, ms | Reference, ms | Ratio of medians |
| --- | ---: | ---: | ---: |
| Multiples of 0.25 | 51.58 (51.17–63.71) | 10.20 (9.92–10.23) | 5.06× |
| Uniform in [-1000, 1000) | 230.07 (220.60–238.77) | 12.22 (11.70–12.23) | 18.83× |
| Log-uniform from 1e-300 to 1e-7 | 299.86 (292.74–300.64) | 10.70 (10.60–11.64) | 28.02× |
| Log-uniform from 1e100 to 1e300 | 1749.18 (1716.50–1767.24) | 10.03 (10.03–10.18) | 174.33× |

The last row includes a change in output size. Scientific notation reduced the total from 41,436,541 to 4,474,256 bytes. The other three workloads produced equal total byte counts.

## Round trips and compatibility

- The formatter check generates one million bit patterns per type with seed 814, skips nonfinite inputs and compares bits after parsing with `strtof` and `strtod` in the C locale. Both versions preserved all sampled normal values. Of the 1,995,593 finite samples, PR 814 rounded 3,864 float and 483 double subnormals to zero, consistent with its stated policy. The reference preserved all sampled values.
- With `LC_NUMERIC=en_DK.utf8`, a record containing `1.25` and `1e-7` round-tripped through all three public formats on the reference. PR 814 emitted `1,250000` for the first field and `1.0e-07` for the second and failed to round-trip the pair in each format.
- The fast path keeps `1.500000` and uses scientific notation below magnitude 1e-6 (except zero) or from 1e15. Other spellings may change even if the old text represented the same value. The XML reader also rejects trailing junk and the environment reader rejects empty numeric values.
- The branch includes a classic-locale stream fallback for older Apple deployment targets and for libc++ long double. The measurements cover the Linux charconv path. Native macOS and Windows still need verification.

## Reproduce

Run from the root of this draft branch. The writer probe requires yaml-cpp and pugixml headers and libraries. The commands below assume both are on the compiler's default search paths. The original run used Linux x86-64 on a Ryzen 5 5600X under virtualization, GCC 13.4.0, libstdc++, C++20, `-O2`, yaml-cpp 0.8.0 and pugixml 1.16.

```bash
tmp=$(mktemp -d)
bench=benchmarks/float-precision
git fetch --no-tags https://github.com/munich-data-engineering/reflect-cpp.git refs/pull/814/head
mkdir "$tmp/814" "$tmp/reference"
git archive d88dc8c8255cbb739f38e51f4a2a6311c249b2e6 | tar -x -C "$tmp/814"
git archive 5d6f1e8a16b11a93e1c45e05927e49cf77f24ab9 | tar -x -C "$tmp/reference"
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
