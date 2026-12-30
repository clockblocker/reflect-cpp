# Compact YAML on LC1 saves

[LC1's save writer](https://github.com/ShelpAm/lc1/blob/a0c829bebd89242c9046f9a69d60550ab53abb85/liblc1/src/game/session/save.cpp#L30-L51) uses `std::format` so that players reload at the exact height of a stair. With unmodified reflect-cpp 0.25.0, `std::nextafter(2.7F, 3.F)` is written as `2.700000` and comes back one float step lower.

## World replay

The [raw results](all-writers.json) contain 48 timed pairs per writer. Times in milliseconds show the median ± median absolute deviation. The paired column takes the median after adding each save to its own reload. Bytes include the seven YAML files and the binary terrain file.

| Writer | Save | Warm reload | Paired | Bytes |
| --- | ---: | ---: | ---: | ---: |
| [Upstream PR 814](https://github.com/munich-data-engineering/reflect-cpp/pull/814) | 118.0 ± 2.5 | 172.2 ± 4.5 | 290.4 ± 6.8 | 1,078,050 |
| [Padded](https://github.com/clockblocker/reflect-cpp/commit/1f05ef433bdbf7ede898d084dfbf3b8f1b4cd603) | 108.2 ± 2.6 | 172.4 ± 4.3 | 281.3 ± 9.1 | 1,078,054 |
| LC1 `std::format` on the padded library | 95.7 ± 1.6 | 151.4 ± 4.6 | 248.7 ± 7.9 | 956,611 |
| Compact YAML | 94.6 ± 1.3 | 167.7 ± 5.0 | 264.8 ± 7.6 | 984,905 |

The [build script](build.sh) pins upstream to `d88dc8c8`, padded to `1f05ef43` and compact to `65aef84c`. The recorded replay used the same library sources before the commits were reorganized. The `format` executable compiles LC1's own save code with the padded library. The other executables replace only the custom writer class with an alias to the library writer. All four passed the [stair regression](https://github.com/ShelpAm/lc1/blob/a0c829bebd89242c9046f9a69d60550ab53abb85/tests/save.cpp#L455-L485). The unmodified 0.25.0 control reproduced the one-step loss.

- [Replay](replay.cpp) loads the [shipped world](https://github.com/ShelpAm/lc1/tree/a0c829bebd89242c9046f9a69d60550ab53abb85/runtime/server/saves/01) with 454 characters and 27 parties. It times [Save::write](https://github.com/ShelpAm/lc1/blob/a0c829bebd89242c9046f9a69d60550ab53abb85/liblc1/src/game/session/save.cpp#L360-L426), including staging and publication, then immediately reloads and validates the save from a warm filesystem cache. LC1 does not call `fsync`.
- After timing, the replay compares the complete typed worlds through JSON, accounting for LC1's inventory ordering. The [runner](run.py) checks height bits, file counts and stable digests. A separate seven-character fixture exercises the stair regression.
- Each of the 24 orders runs once. Each process discards one warm-up pair and measures two pairs. A round win means the two-sample median was lower in that order. The recorded run used an AMD Ryzen 5 5600X on WSL2 Linux, CPU 4, Clang 23.1.6, C++23, `-O2`, libstdc++ 13 and yaml-cpp 0.8.0 built with GCC 13. Results apply to this host and fixture.

## Scalar checks

[scalars.cpp](scalars.cpp) inserts each value into an array using each writer, including the actual overload extracted from LC1. A case passes if both a typed double and a double held by `rfl::Generic` survive, including the sign of zero. NaNs are checked by classification.

| Writer | Cases passed | Observed failure |
| --- | ---: | --- |
| Upstream | 9/10 | The smallest positive subnormal became zero. |
| Padded | 10/10 | None |
| LC1 | 4/10 | Generic lost the double type for `0`, `-0` and `42`. Typed reads also failed for `inf`, `-inf` and `nan`. |
| Compact | 10/10 | None |

## Reproduce

Run from the root of the draft checkout on Linux. Use Bash, Git, curl, tar, sha256sum, Python 3.9+, CMake 3.23+, Ninja and a C++23 library with `std::format` and `std::views::zip`. Set `YAML_PREFIX` to an existing yaml-cpp 0.8.0 installation to reuse it. Otherwise the script builds yaml-cpp. The build downloads pinned sources into the chosen scratch directory.

```bash
bench=benchmarks/float-precision/lc1
work=$(mktemp -d)
CC=clang CXX=clang++ JOBS=4 "$bench/build.sh" "$work"
python3 "$bench/run.py" --root "$work" --cycles 1 --reps 2
for writer in pr814 candidate format compact; do
  echo "$writer"
  "$work/build/${writer}_scalars" || echo "See failed cases above"
done
```

The runner writes `$work/all-writers.json`. To pin the replay to CPU 4, prefix the Python command with `taskset -c 4`. The scalar executables return nonzero for any failed case. The timing runner has no speed threshold.
