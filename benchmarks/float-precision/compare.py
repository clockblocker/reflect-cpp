"""Compare the four finite-value formatter paths in all 24 execution orders."""
import argparse
import itertools
import json
import os
from pathlib import Path
from statistics import median
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
PINS = {
    "upstream": "d88dc8c8255cbb739f38e51f4a2a6311c249b2e6",
    "padded": "1f05ef433bdbf7ede898d084dfbf3b8f1b4cd603",
    "compact": "65aef84ca8ed1279e5176a720d451991a2380868",
    "lc1": None,
}
FLAGS = {"compact": ["-DCOMPACT_YAML"], "lc1": ["-DLC1_FORMAT"]}
WORKLOADS = ("simple", "full", "tiny", "huge")


def compile_probe(tmp, name, revision):
    root = tmp / name
    root.mkdir()
    if revision:
        for header in ["float_to_string.hpp", "parse_float.hpp"]:
            if name == "upstream" and header == "parse_float.hpp":
                continue
            path = Path("include/rfl/internal") / header
            (root / path).parent.mkdir(parents=True, exist_ok=True)
            data = subprocess.check_output(["git", "show", f"{revision}:{path}"], cwd=REPO)
            (root / path).write_bytes(data)
    exe = root / "probe"
    subprocess.run([os.environ.get("CXX", "g++-13"), "-std=c++20", "-O2",
                    *FLAGS.get(name, []), "-I", root / "include", HERE / "formatter.cpp",
                    "-o", exe], check=True)
    return exe


def summarize(results):
    for case in WORKLOADS:
        rows = [r[case] for r in results["rounds"]]
        for name in PINS:
            times = [r[name] for r in rows]
            wins = sum(r["compact"] < t for r, t in zip(rows, times))
            print(case, name, f"{median(times):.3f} ms",
                  f"compact faster in {wins}/{len(times)}" if name != "compact" else "")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("formatter-results.json"))
    args = parser.parse_args()
    results = {"checks": {}, "bytes": {}, "rounds": []}
    with tempfile.TemporaryDirectory() as work:
        probes = {n: compile_probe(Path(work), n, rev) for n, rev in PINS.items()}
        for name, exe in probes.items():
            check = subprocess.run([exe, "--check"], capture_output=True, text=True)
            if check.returncode != (1 if name == "upstream" else 0):
                raise RuntimeError(f"{name}: {check.stdout} {check.stderr}")
            results["checks"][name] = check.stdout.splitlines()
        for order in itertools.permutations(probes):
            block = {case: {} for case in WORKLOADS}
            for name in order:
                lines = subprocess.check_output([probes[name]], text=True).splitlines()
                counts = {}
                for line in lines:
                    case, ms, size = line.split()
                    block[case][name] = float(ms)
                    counts[case] = int(size)
                if tuple(counts) != WORKLOADS or counts != results["bytes"].setdefault(name, counts):
                    raise RuntimeError(f"Inconsistent output from {name}")
            results["rounds"].append(block)
            print(len(results["rounds"]), *order, flush=True)
    args.out.write_text(json.dumps(results, indent=2) + "\n")
    summarize(results)


if __name__ == "__main__":
    main()
