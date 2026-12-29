#!/usr/bin/env python3
"""Reproducible typed JSON benchmarks. See README.md for the runner interface."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import os
import platform
import statistics
import subprocess
import sys
import time
from pathlib import Path

from fixtures import CASES, LINES, generate


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate(result, fixture, rounds):
    for key in ("case", "rows", "digest"):
        require(result.get(key) == fixture[key], f"{key} mismatch: {result.get(key)} != {fixture[key]}")
    samples = result["samples_ns"]
    require(isinstance(samples, list) and len(samples) == rounds and
            all(type(t) is int and t > 0 for t in samples), "bad elapsed times")
    for stage, values in result.get("stages_ns", {}).items():
        require(isinstance(values, list) and len(values) == rounds and
                all(type(t) is int and t >= 0 for t in values), f"bad stage {stage}")
    peak = result.get("peak_device_bytes", 0)
    require(type(peak) is int and peak >= 0, "bad peak device memory")
    median = statistics.median(samples)
    return dict(median_ms=median / 1e6,
                mad_ms=statistics.median(abs(t - median) for t in samples) / 1e6,
                p95_ms=sorted(samples)[math.ceil(.95 * rounds) - 1] / 1e6,
                GB_s=fixture["bytes"] / median, rows_s=fixture["rows"] * 1e9 / median)


def measure(exe, fixture, threads, args):
    path = Path(fixture["path"])
    case = fixture["case"]
    env = dict(os.environ)
    if threads:
        env["JSON_GPU_THREADS"] = str(threads)

    def invoke(file, warmups, rounds):
        return subprocess.run([exe, case, file, str(warmups), str(rounds)], env=env,
                              capture_output=True, text=True, timeout=args.timeout)

    proc = invoke(path, args.warmups, args.rounds)
    if proc.returncode == 77 and threads == 0:
        require(proc.stderr.strip(), "unsupported case needs a reason")
        return dict(status="unsupported", reason=proc.stderr.strip())
    require(proc.returncode == 0, f"{exe} exited {proc.returncode}: {proc.stderr}")
    result = json.loads(proc.stdout)
    summary = validate(result, fixture, args.rounds)

    # Reject a late syntax error even when the expected row count is already known.
    # Restore the original byte before any other runner sees the fixture.
    with path.open("r+b") as f:
        f.seek(-1, os.SEEK_END)
        last = f.read(1)
        try:
            f.seek(-1, os.SEEK_END)
            f.write(b"!")
            f.flush()
            invalid = invoke(path, 0, 1)
        finally:
            f.seek(-1, os.SEEK_END)
            f.write(last)
    require(invalid.returncode == 2, f"{exe} failed malformed-input control (rc={invalid.returncode})")
    return dict(status="ok", **summary, raw=result, runner_log=proc.stderr)


def masks(fixture, args):
    p = subprocess.run([args.masks.resolve(), fixture["path"], str(args.warmups), str(args.rounds)],
                       text=True, capture_output=True, timeout=args.timeout)
    require(p.returncode == 0, f"classification failed: {p.stderr}")
    raw = [json.loads(line) for line in p.stdout.splitlines()]
    require(len(raw) == args.rounds, "incomplete mask samples")
    for row in raw:
        require(row["mask_bytes"] == 12 * ((fixture["bytes"] + 31) // 32), "wrong mask size")
        require(row["gpu_ns"] >= row["h2d_ns"] + row["kernel_ns"] + row["d2h_ns"] > 0,
                "inconsistent transfer timings")
    times = {key: statistics.median(r[key] for r in raw)
             for key in ("cpu_ns", "gpu_ns", "h2d_ns", "kernel_ns", "d2h_ns")}
    with (args.out / "classification.jsonl").open("a") as stream:
        print(json.dumps(dict(**fixture, medians=times, raw=raw, device=p.stderr)), file=stream)
    print(f"{fixture['case']:12} {fixture['rows']:>10}  masks only       "
          f"CPU {times['cpu_ns']/1e6:.4f} ms  GPU incl. copies {times['gpu_ns']/1e6:.4f} ms")


def positive(arg):
    n = int(arg)
    if n < 1:
        raise argparse.ArgumentTypeError("must be >= 1")
    return n


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="new directory for inputs and receipts")
    parser.add_argument("--canada", type=Path, help="pinned reflect-cpp benchmarks/data/canada.json")
    parser.add_argument("--cases", nargs="+", choices=CASES, default=CASES)
    parser.add_argument("--rows", nargs="+", type=positive, default=[1024, 65536])
    parser.add_argument("--cpu", type=Path, help="path to json-gpu-cpu executable")
    parser.add_argument("--masks", type=Path, help="optional CUDA classification microbenchmark")
    parser.add_argument("--threads", nargs="+", type=positive, default=[1], help="JSONL CPU worker counts")
    parser.add_argument("--runner", action="append", default=[], metavar="NAME=PATH",
                        help="additional typed executable, e.g. cuda=/path/to/gpu")
    parser.add_argument("--generate-only", action="store_true")
    parser.add_argument("--warmups", type=int, default=2)
    parser.add_argument("--rounds", type=positive, default=9)
    parser.add_argument("--timeout", type=positive, default=600, help="seconds per subprocess")
    args = parser.parse_args()
    if "geojson" in args.cases and not args.canada:
        parser.error("--canada required for geojson")
    if not 0 <= args.warmups <= 1000 or args.rounds > 10000 or max(args.threads) > 256:
        parser.error("max 1000 warmups, 10000 rounds, 256 threads")
    engines = {}
    if args.cpu:
        for t in dict.fromkeys([1] + args.threads):
            engines[f"v3-{t}"] = (args.cpu.resolve(), t)
    for spec in args.runner:
        name, sep, path = spec.partition("=")
        if not name or not sep or not path or name in engines:
            parser.error("each runner needs a unique NAME=PATH")
        engines[name] = (Path(path).absolute(), 0)
    if not engines and not args.generate_only and not args.masks:
        parser.error("select --cpu, --runner, --masks or --generate-only")
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=False)
    info = dict(platform=platform.platform(), utc=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
                argv=sys.argv, warmups=args.warmups, rounds=args.rounds,
                engines={key: dict(executable=str(path), sha256=hashlib.sha256(path.read_bytes()).hexdigest())
                         for key, (path, _) in engines.items()})
    for engine, (exe, threads) in engines.items():
        ptx = exe.resolve().with_name("domain.ptx" if exe.name in ("gpu-refl", "gpu-pod", "gpu-pinned") else "device.ptx")
        if not threads and ptx.exists():
            info["engines"][engine]["adjacent_ptx_sha256"] = hashlib.sha256(ptx.read_bytes()).hexdigest()
    if args.masks:
        info["classification"] = {str(f): hashlib.sha256(f.read_bytes()).hexdigest()
                                  for f in (args.masks.resolve(), args.masks.resolve().with_name("device.ptx"))}
    (args.out / "run.json").write_text(json.dumps(info, indent=2) + "\n")
    fields = "case requested_rows rows bytes engine status median_ms mad_ms p95_ms GB_s rows_s".split()
    with (args.out / "fixtures.jsonl").open("w") as manifest, \
         (args.out / "results.jsonl").open("w") as results, \
         (args.out / "summary.csv").open("w", newline="") as output:
        csvout = csv.DictWriter(output, fields, extrasaction="ignore")
        csvout.writeheader()
        for case in dict.fromkeys(args.cases):
            for n in dict.fromkeys(args.rows):
                path = args.out / f"{case}-{n}.{'jsonl' if case in LINES else 'json'}"
                fixture = generate(path, case, n, args.canada)
                print(json.dumps(fixture), file=manifest, flush=True)
                if args.generate_only:
                    continue
                if args.masks:
                    masks(fixture, args)
                for name, (exe, threads) in engines.items():
                    if threads > 1 and case not in LINES:
                        continue
                    data = measure(exe, fixture, threads, args)
                    row = dict(**fixture, engine=name, **data)
                    print(json.dumps(row), file=results, flush=True)
                    csvout.writerow(row)
                    output.flush()
                    message = (f"{row['median_ms']:.4f} ms  {row['GB_s']:.3f} GB/s"
                               if row["status"] == "ok" else f"unsupported: {row['reason']}")
                    print(f"{case:12} {fixture['rows']:>10}  {name:16} {message}", flush=True)


if __name__ == "__main__":
    main()
