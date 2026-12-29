# JSON ingestion benchmarks for V3 and CUDA

Measure the time from JSON bytes in host memory to owned typed data on the host. A separate microbenchmark isolates the cost of offloading a byte scan. The CPU baseline uses the public V3 C++20 reader. No change to reflect-cpp is required.

| Case | Input | A row represents |
|---|---|---|
| geojson | Pinned Canada GeoJSON, original number spellings | One longitude/latitude pair inside a polygon ring |
| simulation | JSON array of particles with mass, position and velocity | One particle with seven binary64 fields, including exponents and negative zero |
| market | JSONL trades | One timestamp in nanoseconds, symbol, integer tick price, quantity and side |
| logs | JSONL application events | One record with varied string lengths, escapes and UTF-8 |
| ml | JSONL training examples | One variable-length vector of token IDs and a label |
| pairs | Compact JSON array with six fractional digits | One fixed-width pair for a controlled CPU SIMD / GPU comparison |

Only Canada uses a real corpus. To preserve its precision and nesting the generator repeats entire features, rounding the requested point count up to a multiple of 55,563. The other cases are deterministic synthetic workloads. The ML case measures ingestion of tokenized data, excluding tokenization and training.

## CPU quick start

Run from this checkout's root with Python 3, CMake 3.20+, Ninja and Clang. Use a fresh build directory.

```bash
src="$PWD"
suite="$PWD/benchmarks/json-gpu"
b="$PWD/build/json-gpu"
cmake -S "$suite" -B "$b" -G Ninja -DRFL_SOURCE="$src" \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O3 -march=native -DNDEBUG"
cmake --build "$b" --target json-gpu-cpu
python3 "$suite/run.py" --out "$b/cpu" --cpu "$b/json-gpu-cpu" \
  --canada "$src/benchmarks/data/canada.json" --threads 1 2 --rows 1024 65536
python3 -m unittest discover -s "$suite" -v
```

Use a fresh output directory for each run. Omit `--canada` when selecting only synthetic cases with `--cases`. Use `--generate-only` to verify inputs or estimate disk use. The generator streams data but retains each file. Runners hold one whole input and its result in memory. Start small before trying millions of rows, especially for ML.

## Five-domain reflection prototype

The opt-in plan under [plan](plan) derives fixed-layout descriptions from C++ records. CPU and CUDA runners consume those descriptions. GeoJSON has a separate, specialized recognizer. These experiments support the supplied fixtures and a restricted subset of JSON. Run the checks before interpreting timing data. The ordinary library reader stays on the CPU.

Use Linux or WSL on x86-64 with AVX2 and PCLMUL, Clang with NVPTX, and an NVIDIA driver. Set `SM` for the target GPU. From the CPU setup above, run

```bash
cmake -S "$suite" -B "$b" -DJSON_GPU_PLAN=ON -DJSON_GPU_CUDA=ON -DSM=sm_86
cmake --build "$b" --target domain-check-cpu domain-check cpu-plan-1 gpu-refl json-gpu-cpu
"$b/domain-check-cpu"
"$b/domain-check"
python3 "$suite/run.py" --out "$b/plan-run" --cpu "$b/json-gpu-cpu" \
  --runner cpu-plan-1="$b/cpu-plan-1" --runner gpu-pinned="$b/gpu-pinned" \
  --canada "$src/benchmarks/data/canada.json" --rows 1024 \
  --cases geojson simulation market logs ml
```

For a CPU-only check set `JSON_GPU_CUDA=OFF` and build only `domain-check-cpu` and `cpu-plan-1`. The latter also produces `cpu-plan-4`. The GPU build produces `gpu-refl`, `gpu-pinned` and `gpu-pod`. Keep `domain.ptx` next to these binaries. An unsupported layout returns exit code 77. The prototype is designed for experiments with trusted fixtures.

## CUDA and matched SIMD comparison

CUDA needs an NVIDIA Linux/WSL driver and a Clang with NVPTX support. The optional target compiles PTX without CUDA SDK headers and loads it next to the executable. Pick `SM` for your device. The SIMD control requires SSSE3 and SSE4.1 on x86. Each flag can be enabled separately. The fixed-layout controls use V3's internal Clinger helper and require its default floating-point configuration.

```bash
cmake -S "$suite" -B "$b" -DJSON_GPU_CUDA=ON -DSM=sm_86 -DJSON_GPU_SIMD=ON
cmake --build "$b" --target json-gpu-cpu json-gpu-masks json-pairs-cuda json-pairs-simd
runners=(--cpu "$b/json-gpu-cpu" --masks "$b/json-gpu-masks"
         --runner simd="$b/json-pairs-simd" --runner cuda="$b/json-pairs-cuda"
         --canada "$src/benchmarks/data/canada.json")
python3 "$suite/run.py" "${runners[@]}" --threads 1 2 --rows 1024 65536 --out "$b/standard"
python3 "$suite/run.py" "${runners[@]}" --cases pairs geojson --rows 1000000 \
  --warmups 3 --rounds 13 --out "$b/large"
python3 "$suite/report.py" "$b/standard" "$b/large" --out "$b/report.html"
```

Open the report in a browser and select the input and size. For consistent comparisons use identical CPU affinity, compilers, clock settings and GPU load. Repeat with the order of the runners reversed before making a performance claim. The suite runs typed engines in separate processes in a fixed order.

## What the clock includes

* **Typed CPU** includes JSON processing, allocations and construction. JSONL includes line splitting, worker creation and joining. Output is ordered shards, with no flattening copy. Only JSONL uses `--threads`. A single worker is always measured.
* **The fixed-layout CUDA and SIMD controls** only support `pairs`. Both check each byte of a restricted 24-byte layout, extract integer significands, use the same host conversion and return an owned vector of double pairs. CUDA includes upload, kernel launch, synchronization, download and host work. These controls demonstrate specialization on regular data. They cannot read arbitrary GeoJSON. Their input limit is below 1 GiB.
* **Classification** on all cases returns three 32-bit masks per 32 input bytes for punctuation, quotes and backslashes. Both sides are checked against an independent scalar scan on every round, including the final partial word. CPU and GPU order alternates. The GPU total includes both copies and synchronization. This stage does no grammar validation, string unescaping or number conversion. Its input limit is just under 4 GiB.
* File reads, CUDA context creation, reusable device and transfer buffers, correctness checks and destruction of the final result are outside the clock. Setup cost appears in the device log. Cold starts and GPU-resident outputs require separate experiments.

## Evidence and adding a runner

`run.json` records the invocation, platform and binary hashes. `fixtures.jsonl` records actual counts, input SHA-256 and typed digests. `summary.csv` contains median and median absolute deviation, nearest-rank p95, decimal GB/s and rows/s. `results.jsonl` includes individual typed samples, stage timings and unsupported reasons. `classification.jsonl` contains the independent scan results. Short runs give exploratory p95 estimates. For longer tests raise `--rounds` and, if needed, `--timeout` in seconds per process.

Pass `--runner NAME=/path/to/executable` for each additional engine. The harness invokes `executable CASE INPUT_PATH WARMUPS ROUNDS`. Return one JSON object on stdout, logs on stderr. Required fields are `case`, `rows`, `digest` and `samples_ns` (one positive integer per measured round). Optional `stages_ns` maps names to arrays of nonnegative nanoseconds. `peak_device_bytes` records allocated device buffers. The report shows a breakdown when `h2d`, `kernel`, `d2h` and `host_remaining` are all present.

Compute the digest outside timing on every round. Use 64-bit FNV-1a over fields in schema order, with little-endian 64-bit integers, binary64 bit patterns, single-byte booleans and length-prefixed UTF-8. Include lengths for nested variable-size arrays. See `fixtures.py` for exact encodings. Unstable results or disagreement with the independent generator fail the run.

Exit 77 with a reason for unsupported cases and 2 for invalid input. Other errors must fail the process. Each successful typed run is followed by a separate check that replaces the last byte with `!`, expects rejection and restores the original byte. This catches readers that ignore a late error. It is a smoke test, with full parser conformance left to the library tests.
