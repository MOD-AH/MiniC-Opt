#!/usr/bin/env python3
"""Checks Dry Run (--dry-run) against the run it records (roadmap Phase C).

For every program the engines check runs, with its .in file as stdin:
  - the events are well formed: seq counts 0, 1, 2, ...; run_start first;
    exactly one end, last; calls and returns nest, and each step's func and
    depth are the top of that call stack; end.steps counts the steps;
  - recording does not change the run: the output events, then main's value,
    are exactly what --run-ast prints, and a runtime error is the same error.
A run the limit stops ("truncated") can only be checked as a prefix; the
summary says how many there were.

Also checks three cases no test program reaches: statements a goto jumps
over produce no step; a runtime error ends the run with the same error and
output as --run-ast; and a program that never ends stops at the limit.

Usage: scripts/dryrun_check.py [--bin build/minic] [--limit N] [--jobs N]
"""
import argparse
import glob
import json
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIRS = ["tests/programs", "tests/opt", "tests/boundary", "tests/ssa"]


def run(cmd, stdin_path, timeout=30):
    with open(stdin_path, "rb") as fin:
        p = subprocess.run(cmd, stdin=fin, capture_output=True, timeout=timeout)
    return p.returncode, p.stdout, p.stderr


def fmt_value(v):
    # --run-ast prints main's value with C++'s default stream format, %g.
    return str(v) if isinstance(v, int) else "%g" % v


def check_events(events):
    """Returns (problem or None, output text, end event)."""
    if not events:
        return "no events", "", None
    for i, e in enumerate(events):
        if e.get("seq") != i:
            return f"event {i} has seq {e.get('seq')}", "", None
    if events[0]["kind"] != "run_start":
        return "first event is not run_start", "", None
    ends = [i for i, e in enumerate(events) if e["kind"] == "end"]
    if ends != [len(events) - 1]:
        return f"end events at {ends}, expected only the last", "", None
    stack, steps, out = [], 0, []
    for e in events[1:-1]:
        k = e["kind"]
        if k == "call":
            stack.append(e["func"])
            if e["depth"] != len(stack):
                return f"call {e['func']} at depth {e['depth']}, stack is {len(stack)}", "", None
        elif k == "return":
            if not stack or stack[-1] != e["func"] or e["depth"] != len(stack):
                return f"return from {e['func']} at depth {e['depth']} does not match the stack {stack}", "", None
            stack.pop()
        elif k == "step":
            steps += 1
            if not stack or e["func"] != stack[-1] or e["depth"] != len(stack):
                return f"step in {e['func']} at depth {e['depth']}, stack is {stack}", "", None
            if e["line"] <= 0:
                return f"step without a line (seq {e['seq']})", "", None
        elif k == "output":
            out.append(e["text"])
        elif k not in ("branch", "error"):
            return f"unknown event kind {k}", "", None
    end = events[-1]
    if end["steps"] != steps:
        return f"end says {end['steps']} steps, {steps} recorded", "", None
    if end["status"] == "finished" and stack:
        return f"finished with calls still open: {stack}", "", None
    return None, "".join(out), end


def check_program(binary, limit, path):
    name = os.path.relpath(path, ROOT)
    stdin = path[:-2] + ".in"
    if not os.path.exists(stdin):
        stdin = os.devnull
    rc, ref_out, ref_err = run([binary, "--run-ast", path], stdin)
    drc, raw, derr = run([binary, "--dry-run", f"--dry-run-limit={limit}", path], stdin)
    if drc != 0:
        return name, f"--dry-run exited {drc}: {derr.decode(errors='replace').strip()}", False
    try:
        events = [json.loads(line) for line in raw.decode().splitlines()]
    except (UnicodeDecodeError, json.JSONDecodeError) as ex:
        return name, f"not one JSON object per line: {ex}", False
    problem, text, end = check_events(events)
    if problem:
        return name, problem, False
    ref = ref_out.decode(errors="replace")
    status = end["status"]
    if status == "truncated":
        if not ref.startswith(text):
            return name, "output so far is not a prefix of --run-ast's", True
        return name, None, True
    if status == "finished":
        got = text + fmt_value(end["value"]) + "\n"
        if rc != 0 or got != ref:
            return name, f"prints {got[-60:]!r}, --run-ast prints {ref[-60:]!r} (exit {rc})", False
        return name, None, False
    # error: the same output, then the same message
    err = events[-2]
    want = "minic: runtime error: " + err["message"]
    if rc != 1 or text != ref or ref_err.decode(errors="replace").strip() != want:
        return name, f"error {err['message']!r} does not match --run-ast (exit {rc}, {ref_err[:80]!r})", False
    return name, None, False


GOTO_PROGRAM = """int main() {
    int x = 1;
    goto skip;
    x = 2;
    x = 3;
skip:
    x = x + 10;
    goto inside;
    while (x < 0) {
        x = 0;
inside:
        x = x + 1;
    }
    return x;
}
"""


def check_goto(binary):
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as f:
        f.write(GOTO_PROGRAM)
        path = f.name
    try:
        _, raw, _ = run([binary, "--dry-run", path], os.devnull)
    finally:
        os.unlink(path)
    lines = [e["line"] for e in map(json.loads, raw.decode().splitlines()) if e["kind"] == "step"]
    if lines != [2, 3, 7, 8, 12, 14]:
        return f"steps on lines {lines}; a goto runs none of the lines it jumps over (4, 5, 10) or into (9)"
    return None


ERROR_PROGRAM = """int main() {
    int z = 0;
    printf("before\\n");
    return 5 / z;
}
"""

FOREVER_PROGRAM = """int main() {
    int x = 0;
    while (1) { x = x + 1; }
    return x;
}
"""


def check_inline(binary, source, limit):
    """check_program on `source`; also returns the last event's status."""
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as f:
        f.write(source)
        path = f.name
    try:
        _, why, _ = check_program(binary, limit, path)
        _, raw, _ = run([binary, "--dry-run", f"--dry-run-limit={limit}", path], os.devnull)
        events = raw.decode().splitlines()
        return why, json.loads(events[-1])["status"], len(events)
    finally:
        os.unlink(path)


def check_error_and_limit(binary):
    why, status, _ = check_inline(binary, ERROR_PROGRAM, 1000)
    if why or status != "error":
        return f"division by zero: {why or 'status ' + status}"
    # run --run-ast on FOREVER_PROGRAM would never return; only its prefix is
    # checked, so give check_program nothing to compare it with.
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as f:
        f.write(FOREVER_PROGRAM)
        path = f.name
    try:
        _, raw, _ = run([binary, "--dry-run", "--dry-run-limit=500", path], os.devnull, timeout=10)
    finally:
        os.unlink(path)
    events = [json.loads(line) for line in raw.decode().splitlines()]
    problem, _, end = check_events(events)
    if problem or end["status"] != "truncated" or len(events) != 501:
        return f"endless loop: {problem or end['status']}, {len(events)} events (want 500 then end)"
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", default=os.path.join(ROOT, "build", "minic"))
    ap.add_argument("--limit", type=int, default=500000)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    files = sorted(p for d in DIRS for p in glob.glob(os.path.join(ROOT, d, "*.c")))
    with ThreadPoolExecutor(a.jobs) as pool:
        results = list(pool.map(lambda p: check_program(a.bin, a.limit, p), files))
    bad = [(n, why) for n, why, _ in results if why]
    truncated = sum(1 for _, why, t in results if t and not why)
    for n, why in bad:
        print(f"MISMATCH {n}: {why}")
    special = [p for p in (check_goto(a.bin), check_error_and_limit(a.bin)) if p]
    for p in special:
        print(f"MISMATCH {p}")
    print(f"dry run: {len(files)} programs, {len(bad)} differ, {truncated} stopped by the limit"
          f" ({a.limit} events) and checked as a prefix; goto, runtime error and endless loop: "
          f"{'FAIL' if special else 'as expected'}")
    sys.exit(1 if bad or special else 0)


if __name__ == "__main__":
    main()
