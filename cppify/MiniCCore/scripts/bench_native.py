#!/usr/bin/env python3
"""Native code benchmark (roadmap 7.x / 8.4).

Builds every bench/native/*.c four ways (Cppify native, unoptimized and with
the optimized preset; clang -O0 and -O2), checks that all four print the same
thing (Cppify prints main's return value where clang exits with it), then
reports the median wall time of N runs of each executable.

The programs in bench/programs finish in a few milliseconds, which is mostly
process start-up (an empty program takes about 4 ms), so they cannot show a
code-generation change. These run for tenths of a second.

Usage: scripts/bench_native.py [--runs N] [--json PATH]
Apple ARM64 only, like the back end.
"""
import argparse
import glob
import json
import os
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "build", "minic")
BUILDS = [("cppify -O0", ["--no-opt"]), ("cppify opt", ["--preset=optimized"]),
          ("clang -O0", "-O0"), ("clang -O2", "-O2")]


def build(kind, flags, src, exe):
    if kind.startswith("cppify"):
        cmd = [BIN, "--build-native=" + exe] + flags + [src]
    else:
        cmd = ["clang", "-std=c17", "-w", flags, src, "-o", exe]
    subprocess.run(cmd, check=True, capture_output=True)


def output(kind, exe):
    p = subprocess.run([exe], capture_output=True, text=True, timeout=120)
    return p.stdout if kind.startswith("cppify") else p.stdout + str(p.returncode) + "\n"


def median_time(exe, runs):
    ts = []
    for _ in range(runs):
        t = time.perf_counter()
        subprocess.run([exe], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        ts.append(time.perf_counter() - t)
    return statistics.median(ts)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--json")
    args = ap.parse_args()
    results = {}
    with tempfile.TemporaryDirectory() as tmp:
        for src in sorted(glob.glob(os.path.join(ROOT, "bench", "native", "*.c"))):
            name = os.path.basename(src)[:-2]
            outs, times = {}, {}
            for kind, flags in BUILDS:
                exe = os.path.join(tmp, name + "_" + kind.replace(" ", "_"))
                build(kind, flags, src, exe)
                outs[kind] = output(kind, exe)
                times[kind] = median_time(exe, args.runs)
            if len(set(outs.values())) != 1:
                print(f"{name}: OUTPUTS DIFFER: {outs}")
                return 1
            results[name] = times
    head = "program".ljust(16) + "".join(k.rjust(13) for k, _ in BUILDS)
    print(head)
    for name, t in results.items():
        print(name.ljust(16) + "".join(f"{t[k] * 1000:10.1f} ms" for k, _ in BUILDS))
    if args.json:
        with open(args.json, "w") as f:
            json.dump({"runs": args.runs, "seconds": results}, f, indent=2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
