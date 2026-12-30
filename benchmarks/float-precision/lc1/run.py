#!/usr/bin/env python3
"""Replay LC1 world saves, including validation, staging and published files."""
import argparse
import hashlib
import itertools
import json
import statistics
import subprocess
import tempfile
from pathlib import Path

DEFAULT = Path(__file__).resolve().parents[3] / ".work/lc1-float"
WRITERS = ("pr814", "format", "candidate", "compact")


def run(root, scratch, name, mode, repetitions):
    directory = "runtime/server" if mode == "world" else "tests/fixtures"
    seed = root / "lc1" / directory / "saves/01"
    output = scratch / mode / name
    # LC1 can finish interrupted saves on open. Never pass an unfinished seed.
    if (seed / ".save-ready").exists():
        raise RuntimeError(f"unfinished seed {seed}")
    command = [root / "build" / name, seed, output, mode, str(repetitions)]
    rows = subprocess.check_output(command, text=True).splitlines()
    if len(rows) != repetitions:
        raise RuntimeError(f"unexpected output from {name}: {rows}")
    times = []
    for row in rows:
        save, load, people, parties, before, after, same = row.split()
        counts = (int(people), int(parties))
        if counts != ((454, 27) if mode == "world" else (7, 2)):
            raise RuntimeError(f"unexpected {mode} fixture: {counts}")
        if name == "control":
            if int(before) - int(after) != 1 or same != "0":
                raise RuntimeError("unpatched 0.25 did not reproduce LC1's one-ULP loss")
        elif before != after or same != "1":
            raise RuntimeError(f"{name} changed the {mode} fixture: {row}")
        times.append([float(save), float(load)])
    files = sorted(output.iterdir())
    if len(files) != 8 or any(p.suffix not in (".yaml", ".bin") for p in files):
        raise RuntimeError(f"incomplete save: {files}")
    digest = hashlib.sha256()
    for path in files:
        digest.update(path.name.encode())
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    return times, {
        "bytes": sum(p.stat().st_size for p in files),
        "digest": digest.hexdigest(),
        "height_bits": [int(before), int(after)],
    }


def summarize(results, variants):
    rounds = results["rounds"]
    for name in variants:
        pairs = [p for block in rounds for p in block[name]]
        print(name, f"n={len(pairs)}", results["world"][name]["bytes"], "bytes")
        for label, measure in [("save", lambda p: p[0]), ("reload", lambda p: p[1]), ("pair", sum)]:
            median = statistics.median(map(measure, pairs))
            print(f"  {label} median {median:.3f} ms")
            if name == variants[-1]:
                for other in variants[:-1]:
                    wins = sum(statistics.median(map(measure, block[name])) <
                               statistics.median(map(measure, block[other])) for block in rounds)
                    print(f"    faster than {other} in {wins}/{len(rounds)} rounds")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=DEFAULT)
    parser.add_argument("--cycles", type=int, default=1, help="repeat all permutations of the selected writers")
    parser.add_argument("--reps", type=int, default=2, help="timed pairs per process")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if min(args.cycles, args.reps) < 1:
        parser.error("cycles and reps must be positive")
    root = args.root.resolve()
    variants = WRITERS
    results = {"stair": {}, "world": {}, "rounds": []}
    with tempfile.TemporaryDirectory(dir=root) as work:
        for name in ("control", *variants):
            _, info = run(root, Path(work), name, "stair", 1)
            results["stair"][name] = info
            print(name, "stair height bits:", info["height_bits"], flush=True)

        # Each variant runs first and last equally often, in both directions.
        for order in list(itertools.permutations(variants)) * args.cycles:
            block = {}
            for name in order:
                pairs, info = run(root, Path(work), name, "world", args.reps + 1)
                if info != results["world"].setdefault(name, info):
                    raise RuntimeError(f"{name} save bytes changed across rounds")
                block[name] = pairs[1:]  # first write + reload warms each process
            results["rounds"].append(block)
            print("round", len(results["rounds"]), " ".join(order), flush=True)

    summarize(results, variants)
    path = args.out or root / "all-writers.json"
    path.write_text(json.dumps(results, indent=2) + "\n")


if __name__ == "__main__":
    main()
