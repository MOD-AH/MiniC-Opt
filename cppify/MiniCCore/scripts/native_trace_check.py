#!/usr/bin/env python3
"""Roadmap 9.2: the native engine as the app sees it.

For each program, `--trace-json --trace-native` must report a native run whose
output and exit code equal the optimized interpreter run in the same trace,
and must carry the arm64 text the Assembly view shows. One `--bench-engines`
run must report a native time and agree.

Usage: scripts/native_trace_check.py <minic> <file.c>...
A program's stdin is its .in file, if it has one, as in run_all.sh.
"""
import json
import os
import subprocess
import sys


def trace(minic, path):
    inp = path[:-2] + ".in"
    data = open(inp, "rb").read() if os.path.exists(inp) else b""
    r = subprocess.run([minic, "--preset=optimized", "--trace-json", "--trace-native", path],
                       input=data, capture_output=True, timeout=60)
    # The trace can hold bytes that are not UTF-8 (a program printing char 200,
    # say); the app decodes with replacement, so this does too.
    return json.loads(r.stdout.decode("utf-8", "replace"))


def main():
    minic, files = sys.argv[1], sys.argv[2:]
    problems, checked = [], 0
    for f in files:
        d = trace(minic, f)
        if not d.get("ok"):
            continue
        checked += 1
        e = d["engines"]
        if "native" not in e:
            problems.append(f"{f}: no native run ({e.get('nativeError')})")
            continue
        nat, opt = e["native"], d["run"]["optimized"]
        if (nat["output"], nat["exitCode"]) != (opt["output"], opt["exitCode"]):
            problems.append(f"{f}: native printed {nat['output'][-60:]!r}, the interpreter {opt['output'][-60:]!r}")
        if "arm64" not in d:
            problems.append(f"{f}: no arm64 text ({d.get('arm64Error')})")

    b = subprocess.run([minic, "--preset=optimized", "--bench-engines=3", files[0]],
                       capture_output=True, timeout=120)
    bench = json.loads(b.stdout)
    if "nativeMs" not in bench or not bench["agree"]:
        problems.append(f"--bench-engines on {files[0]}: {bench}")

    for p in problems:
        print("  " + p)
    print(f"native in --trace-json: {checked} programs, {len(problems)} problems; --bench-engines reports nativeMs")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
