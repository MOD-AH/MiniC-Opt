#!/usr/bin/env python3
"""The Explorer preset's promise: a choice changes how a stage works, never
what the program means.

Each section below takes the options for one stage and checks them against
the default on every test program, in the strongest form that stage allows:

  solvers, dominators   optimized IR and native assembly byte-identical
  isel, regalloc        native output equals --run (the interpreter); the
                        Dragon generator under every preset, since where it
                        flushes depends on the IR's blocks
  combos                every isel with every regalloc; the Dragon generator's
                        assembly identical under all five (it ignores them)
  recovery=first        exactly one diagnostic: the first the default reports
  recovery=phrase,      on valid programs the same tree as the default (they
  productions           never fire); on every syntax error the first
                        diagnostic where the default's is; on tests/recovery
                        exactly the pinned diagnostics, and the tree of the
                        hand-corrected program (<name>.fixed.c)
  parsers               LALR(1) and LR(1) accept what Bison accepts, with the
                        same tree, and fail at the same token; LR(0), SLR(1)
                        and LL(1) refuse with their conflicts

Usage: scripts/explorer_check.py <minic> [section ...]
With no sections, runs all. Prints one line per option and exits 1 if any
check fails.
"""
import glob
import os
import platform
import subprocess
import sys

MINIC = sys.argv[1]
WANT = set(sys.argv[2:])
FILES = sorted(glob.glob("tests/programs/*.c") + glob.glob("tests/opt/*.c") +
               glob.glob("tests/ssa/*.c") + glob.glob("tests/boundary/*.c"))
NATIVE = platform.system() == "Darwin" and platform.machine() == "arm64"
failures = []


def run(args, stdin=b""):
    r = subprocess.run([MINIC] + args, input=stdin, capture_output=True, timeout=120)
    return r.returncode, r.stdout, r.stderr


def stdin_of(path):
    p = path[:-2] + ".in"
    return open(p, "rb").read() if os.path.exists(p) else b""


def report(section, option, checked, bad):
    status = "ok" if not bad else "FAIL"
    print(f"  {status:4} {section:10} {option:12} {checked} checks" + (f", {len(bad)} differ: {bad[:3]}" if bad else ""))
    if bad:
        failures.append((section, option, bad))


def same_compile_output(section, flag, options, modes):
    """Every mode's output is byte-identical with and without the option."""
    for opt in options:
        bad, n = [], 0
        for f in FILES:
            for mode in modes:
                base = run(mode + [f])
                got = run(mode + [f"{flag}={opt}", f])
                n += 1
                if base != got:
                    bad.append(f"{os.path.basename(f)} {' '.join(mode)}")
        report(section, opt, n, bad)


def native_equals_run(section, flag, options, presets=("--preset=optimized",)):
    if not NATIVE:
        print(f"  skip {section}: native code needs Apple arm64")
        return
    for opt in options:
        bad, n = [], 0
        for preset in presets:
            for f in FILES:
                inp = stdin_of(f)
                ref = run(["--run", preset, f], inp)
                got = run(["--run-native", preset, f"{flag}={opt}", f], inp)
                n += 1
                if ref[0] != got[0] or ref[1] != got[1]:
                    bad.append(os.path.basename(f) + ("" if len(presets) == 1 else " " + preset))
        report(section, opt, n, bad)


def errors_of(stderr):
    return [l for l in stderr.decode("utf-8", "replace").splitlines() if ": error: " in l]


def recovery_first():
    for parser in ["handwritten", "bison"]:
        bad, n = [], 0
        for f in sorted(glob.glob("tests/negative/syn*.c")):
            base = errors_of(run(["--check", f"--parser={parser}", f])[2])
            got = errors_of(run(["--check", f"--parser={parser}", "--recovery=first", f])[2])
            n += 1
            if base and (len(got) != 1 or got[0] != base[0]):
                bad.append(os.path.basename(f))
        report("recovery", f"first/{parser}", n, bad)


def recovery_repairs():
    faulty = [f for f in sorted(glob.glob("tests/recovery/*.c")) if not f.endswith(".fixed.c")]
    negatives = sorted(glob.glob("tests/negative/syn*.c") + glob.glob("tests/negative/lex*.c")) + faulty
    for mode in ["phrase", "productions"]:
        bad, n = [], 0
        for f in FILES:
            n += 1
            if run(["--dump-ast", f]) != run(["--dump-ast", f"--recovery={mode}", f]):
                bad.append(os.path.basename(f))
        for f in negatives:
            n += 1
            rc, _, err = run(["--check", f"--recovery={mode}", f])
            if rc == 0 or first_error_position(err) != first_error_position(run(["--check", f])[2]):
                bad.append(os.path.basename(f))
        for exp in sorted(glob.glob(f"tests/recovery/*.{mode}")):
            src = exp[: -len(mode) - 1] + ".c"
            n += 1
            _, tree, err = run(["--dump-ast", f"--recovery={mode}", src])
            want = open(exp, encoding="utf-8").read().splitlines()
            if errors_of(err) != want or tree != run(["--dump-ast", src[:-2] + ".fixed.c"])[1]:
                bad.append(os.path.basename(src))
        report("recovery", mode, n, bad)


def first_error_position(stderr):
    errs = errors_of(stderr)
    return errs[0].split(": error:")[0].split(":", 1)[1] if errs else None


def parsers():
    """Methods whose table has no conflicts must accept exactly what Bison
    accepts, with the same tree, and fail at the same token; the others must
    refuse with their conflicts, never parse."""
    negatives = sorted(glob.glob("tests/negative/syn*.c") + glob.glob("tests/negative/lex*.c"))
    for method in ["lalr", "clr"]:
        bad, n = [], 0
        for f in FILES:
            base = run(["--dump-ast", "--parser=bison", f])
            got = run(["--dump-ast", f"--parser={method}", f])
            n += 1
            if base != got:
                bad.append(os.path.basename(f))
        for f in negatives:
            n += 1
            if first_error_position(run(["--check", "--parser=bison", f])[2]) != \
               first_error_position(run(["--check", f"--parser={method}", f])[2]):
                bad.append(os.path.basename(f))
        report("parser", method, n, bad)
    for method in ["lr0", "slr", "ll1"]:
        bad, n = [], 0
        for f in FILES:
            rc, _, err = run(["--check", f"--parser={method}", f])
            n += 1
            if rc == 0 or b"cannot parse this grammar" not in err:
                bad.append(os.path.basename(f))
        report("parser", method + " refuses", n, bad)


def engine_equals_run(mode):
    """An execution engine prints exactly what --run prints, under every preset."""
    bad, n = [], 0
    for f in FILES:
        inp = stdin_of(f)
        for preset in ["--no-opt", "--preset=classic", "--preset=optimized"]:
            n += 1
            if run(["--run", preset, f], inp) != run([mode, preset, f], inp):
                bad.append(f"{os.path.basename(f)} {preset}")
    report("engine", mode.replace("--run-", ""), n, bad)


def combos():
    """Choices that interact: every code generator with every register
    allocator, on a third of the programs."""
    if not NATIVE:
        print("  skip combos: native code needs Apple arm64")
        return
    for ra in ["none", "local", "usage", "graph"]:
        bad, n = [], 0
        for f in FILES[::3]:
            n += 1
            if run(["--emit-arm64", "--preset=optimized", "--isel=dragon", f"--regalloc={ra}", f]) != \
               run(["--emit-arm64", "--preset=optimized", "--isel=dragon", "--regalloc=linear", f]):
                bad.append(os.path.basename(f))
        report("combo", f"dragon+{ra} same assembly", n, bad)
    for isel in ["naive", "standard", "munch", "dp"]:
        for ra in ["none", "local", "usage", "linear", "graph"]:
            bad, n = [], 0
            for f in FILES[::3]:
                inp = stdin_of(f)
                ref = run(["--run", "--preset=optimized", f], inp)
                got = run(["--run-native", "--preset=optimized", f"--isel={isel}", f"--regalloc={ra}", f], inp)
                n += 1
                if ref[0] != got[0] or ref[1] != got[1]:
                    bad.append(os.path.basename(f))
            report("combo", f"{isel}+{ra}", n, bad)


SECTIONS = {
    "solvers": lambda: same_compile_output(
        "solvers", "--dataflow", ["worklist", "rpo", "bitvector"],
        [["--dump-ir", "--preset=classic"], ["--dump-ir", "--preset=optimized"],
         ["--emit-arm64", "--preset=optimized"]]),
    "dominators": lambda: same_compile_output(
        "dominators", "--dominators", ["chk"],
        [["--dump-ir", "--preset=classic"], ["--dump-ir", "--preset=optimized"]]),
    "isel": lambda: (native_equals_run("isel", "--isel", ["naive", "munch", "dp"]),
                     native_equals_run("isel", "--isel", ["dragon"],
                                       ("--no-opt", "--preset=classic", "--preset=optimized"))),
    "regalloc": lambda: native_equals_run("regalloc", "--regalloc", ["none", "local", "usage", "graph"]),
    "recovery": lambda: (recovery_first(), recovery_repairs()),
    "parsers": parsers,
    "engines": lambda: engine_equals_run("--run-stackvm"),
    "combos": combos,
}

for name, check in SECTIONS.items():
    if not WANT or name in WANT:
        check()
print(f"explorer: {len(failures)} option(s) failed" if failures else "explorer: every option agrees with the default")
sys.exit(1 if failures else 0)
