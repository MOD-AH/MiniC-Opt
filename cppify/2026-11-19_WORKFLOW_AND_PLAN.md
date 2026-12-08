# Cppify: workflow and future plan

Written 18 Nov 2026, updated 19 Nov (Phase 8 follow-ups 8.5–8.7). For the current state (what is done, what passes, what is uncommitted), see `2026-11-19_STATUS.md`. For the phase-by-phase history, see `ROADMAP.md` §5 (progress log).

---

## 1. What the project is

| Part | Where | What it is |
|---|---|---|
| **MiniC-Opt** (graded) | repo root: `src/`, `include/`, `tests/`, `scripts/`, `docs/` | The course compiler: lexer → parser → sema → quad IR → CFG/dataflow → P1–P9 optimizer → pseudo-asm. **Never modify it.** |
| **MiniCCore** | `cppify/MiniCCore/` | Fork of the root compiler, where all new compiler work goes. It adds a re2c lexer, a Bison parser, SSA, SCCP/GVN/LICM, an AST interpreter, a bytecode VM, and since Phase 6 a **native ARM64 back end**. |
| **Cppify app** | `cppify/Cppify/` | A SwiftUI macOS IDE that drives `minic-trace` (MiniCCore built for the app) and shows every stage. |

Pipeline today:

```
source → preprocessor → lexer (re2c) → parser → sema → IRGen (quads + value kinds)
       → optimizer (preset) → { interpreter | AST interp | VM | native ARM64 → cc → executable }
```

---

## 2. Daily workflow

All commands run from `cppify/MiniCCore` unless noted.

```bash
cd "/Users/modassirahmad/Desktop/look/compiler design project/MiniC-Opt/cppify/MiniCCore"
```

### 2.1 Build

CMake isn't installed on this Mac, so build directly. `run_all.sh` does the same automatically when there's no cmake; CI uses cmake.

The compiler:

```bash
c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude $(find src -name '*.cpp' | sort) -o build/minic
```

The native runtime library. It's needed by `--build-native` and `--run-native`, and has to be rebuilt after changing `runtime/` or `src/interp/`:

```bash
mkdir -p build/rt && for s in runtime/minic_rt.cpp src/interp/interp.cpp src/ir/quad.cpp; do c++ -std=c++17 -O2 -Iinclude -c "$s" -o "build/rt/$(basename "$s" .cpp).o"; done && ar rcs build/libminicrt.a build/rt/*.o
```

`runtime/` lives outside `src/` on purpose. It has its own `main()`, so it must never be globbed into the `minic` binary.

### 2.2 Use the compiler

| Command | What it does |
|---|---|
| `build/minic --run prog.c` | Interpret the IR (the reference). Prints the program's output, then main's return value. |
| `build/minic --run-native prog.c` | Build a real ARM64 executable and run it. Must print exactly what `--run` prints. |
| `build/minic --build-native=out prog.c` | Write the executable to `out`. |
| `build/minic --emit-arm64 prog.c` | Print the ARM64 assembly, with `// line N` markers. |
| `build/minic --trace-json --trace-native prog.c` | What the app runs: the full trace, plus the native run (`engines.native`) and the assembly (`arm64`). |
| `build/minic --bench-engines=9 prog.c` | Median times of every engine, native included (timed inside the executable). |
| `build/minic --dump-ir --preset=optimized prog.c` | Print the optimized IR. |
| `--no-opt`, `--preset=classic`, `--preset=balanced`, `--preset=optimized` | Choose the optimization pipeline (works with every mode above). |

### 2.3 Test: what to run, and when

| When | Run | Expect |
|---|---|---|
| After any change | `bash scripts/run_all.sh` (about 8 min; the native section is most of it) | `N passed, 0 failed` |
| After touching the optimizer or the back end | `python3 scripts/fuzz.py --count 200 --seed <new number>` | `0 mismatched` |
| After touching the back end | `python3 scripts/bench_native.py --runs 5` | Outputs agree with clang; compare the timings with the last row in `ROADMAP.md` §5 |
| After intentionally changing `--emit-asm` output | Regenerate the file in `tests/golden/asm/`, **after reading the diff** | — |
| After touching an Explorer option (added 26 Nov) | `python3 scripts/explorer_check.py build/minic [section ...]` (sections: solvers, dominators, isel, regalloc, recovery, parsers, engines, combos) | `every option agrees with the default` |
| After flipping a registry entry's status | `build/minic --list-techniques > registry.json` | `run_all` checks it |
| After editing `parser_bison.y` or the lexer rule list | `python3 scripts/extract_grammar.py > src/parser/grammar_tables.cpp`; `python3 scripts/gen_lexers.py` | `run_all` checks both are current |
| After changing a recovery repair or production on purpose | Regenerate the `tests/recovery/*.phrase` / `*.productions` files (the `: error:` lines of `--dump-ast --recovery=<mode>`), **after reading the diff** | each tree still equals its `.fixed.c` |

**The rule that keeps this honest:** a change is "done" only when the native output, the interpreter's output and clang's output all agree on every positive program. "It ran" isn't "it works".

When you add a test program, put it in `tests/programs/x.c` with a `x.expected` (generate it with `build/minic --run x.c > x.expected`, then check it by hand against `clang`). `run_all` then picks it up for every engine and the clang oracle automatically.

### 2.4 Commit, push, release (you do these yourself)

1. **Work on a branch:**
   ```bash
   git checkout -b native-backend
   ```
2. **Commit one area at a time**, for example:
   - IR kinds: `include/ir.h`, `include/irgen.h`, `src/ir/irgen.cpp`, `src/main.cpp`
   - back end (Phases 6–7): `include/arm64.h`, `src/backend/`
   - register allocation (Phase 8) and 8.5–8.7: already inside `src/backend/arm64.cpp` and `include/arm64.h`, so they go into the back-end commit unless you split those files' changes with `git add -p`
   - **the Sema fix, on its own**: `src/sema/sema.cpp` + `tests/programs/array_init_widths.*`. It's a front-end bug fix that has nothing to do with the back end, so a separate commit keeps it easy to find and to revert.
   - runtime: `runtime/`, `CMakeLists.txt`
   - Phase 9, compiler side: `src/main.cpp` (`--trace-native`, the native engine in `--bench-engines`), `src/opt/pipeline.cpp` + `include/pipeline.h` + `registry.json` (stage 8). `src/main.cpp` and `src/backend/arm64.cpp` also carry Phase 6–8 changes, so they go with the back-end commit unless you split them with `git add -p`.
   - **Phase 9, app (its own commit):** `Cppify/Sources/Cppify/` (8 files), `Cppify/Package.swift`, `build-app.sh`, `.gitignore`, and `README.md` (its claims about native code are now true).
   - tests: `tests/golden/asm`, `tests/programs/native_abi_mix.*`, `tests/programs/native_regpressure.*`, `tests/programs/native_pow2div.*`, `tests/programs/native_zero_init.*`, `tests/unit/test_regalloc.cpp`, `scripts/run_all.sh`, `scripts/fuzz.py`, `scripts/native_trace_check.py`
   - benchmarks: `bench/native`, `scripts/bench_native.py`
   - docs: `ROADMAP.md`, these two files, and `MiniCCore/docs/supported-c-subset.md` (its "no native code" line is corrected)

   Check each commit with `git status --short` before and after. No attribution lines in messages.
3. **Push and open a PR:**
   ```bash
   git push -u origin native-backend
   ```
   ```bash
   gh pr create --base main --head native-backend
   ```
   Wait for CI. The macOS job now runs the native section; Ubuntu skips it.
4. **Merge** once CI is green (this time, don't merge while it's red).
5. **App release** (only when the app itself changed):
   ```bash
   ./build-app.sh
   ```
   ```bash
   ditto -c -k --keepParent Cppify.app Cppify-vX.Y-macOS-arm64.zip
   ```
   ```bash
   gh release create vX.Y Cppify-vX.Y-macOS-arm64.zip -R MOD-AH/MiniC-Opt --target main
   ```
   Then delete the zip.

If `gh` is "command not found", run `echo 'eval "$(/opt/homebrew/bin/brew shellenv)"' >> ~/.zprofile`, then open a new terminal.

---

## 3. Future plan

The order matters: each step is measured against the one before it.

### Phase 8: register allocation (DONE 18 Nov)

What was built, the measurements, and where the build departs from the plan are in `ROADMAP.md` §3b (the Phase 8 notes) and §5 (the 2026-11-18 row). In short:
- linear scan over hull intervals;
- values live across a call take callee-saved registers only, so nothing is saved around calls;
- stack loads and stores −53%;
- speed-up 1.1–1.7× on four benchmarks; collatz is flat because it's bound by `sdiv`.

### Phase 8 follow-ups 8.5–8.7 (DONE 19 Nov)

Measured A/B against the Phase 8 compiler; the details are in `ROADMAP.md` §5 (the 2026-11-19 row).

| # | Work | Result |
|---|---|---|
| 8.5 | **Operand forwarding.** A quad reads its operands from their home registers and writes its result into its home register, instead of copying through `x9`/`x10`/`d0`. | Static `mov`/`fmov` −40%, instructions −18%. nbody **1.95×**: on this M1 Pro a dependent `fmov` costs 2 cycles (it isn't eliminated at rename), while an integer `mov` costs about 0.8. The plan's note "Apple cores eliminate moves, so expect little speed-up" was right for integers only. |
| 8.6 | **Division and modulo by a constant 2^k** become `asr`/`add`/`asr` (signed) or `lsr`/`and` (unsigned): the same result as `sdiv`/`udiv` for every 64-bit value. | collatz **1.61×**; its loop has no division left. |
| 8.7 | **`madd`/`msub`** for an integer multiply whose only use is the next ADD/SUB, at the same type. Floats are excluded: a fused `fmadd` rounds once, so its result would differ from the interpreter's. | 12 → 43 static `madd`/`msub` (the 12 were already from `%`). matmul 1.3× together with 8.5. |

Found while testing 8.6: **array initializers were converted to 32-bit `int`** whatever the element type (`long long a[] = {5000000000LL}` held 705032704). This was a Sema bug, so the interpreter and native code were wrong in the same way and no differential check could see it. It's fixed in `src/sema/sema.cpp`, and `tests/programs/array_init_widths.c` pins it.

Possible next small items (not measured yet, so not promised):
- Arguments still go through the PARAM stack slots and back into `x0`–`x7` (the stack `ldr`/`str` count didn't move: 2,005). Passing them straight in registers is the next likely win for call-heavy code like fib.
- A shift by a constant still loads the count into a register.

### Phase 9: integration (9.1 and 9.2 DONE 19 Nov; 9.3 waits for your push)

| # | Work | State |
|---|---|---|
| 9.1 | Registry: `engine.native` (stage 7), plus stage 8 with `codegen.arm64` and `regalloc.linear-scan`. | Done. No allocator choice: there is only one allocator (see `ROADMAP.md` §3b). |
| 9.2 | App: an **Assembly** view with `// line N` links to the editor, native as an engine in Compare, native timings in Benchmark, and an honest production-compiler card. `build-app.sh` bundles `libminicrt.a`. | Done, and checked by hand in the running app on the gcd sample. |
| 9.3 | CI: `run_all.sh` already runs on `macos-latest`. | **After you push**, check that it's green. CI builds with cmake, and that path (the `minicrt` target, `unit_tests`) has never run, because there's no cmake on this Mac. |
| 9.4 | *(Optional)* an x86-64 System V target behind a target interface. | Not started. |

What's next is up to you. Candidates, none measured yet:
- pass call arguments in registers;
- fix the two older UI and JSON bugs listed below;
- 9.4.

### Known gaps to close (from Phases 6–7)

| Gap | Why it exists | Fix |
|---|---|---|
| No bounds checks in native loads and stores (only NULL) | It would need a lookup per access | Allocation bounds in a side table, checked only in a `--native-checks` mode. |
| The native arena never frees memory | C lets a function return a string literal it created, and the interpreter keeps it alive | Hoist string literals to globals at IRGen; then local arrays can be freed on return. |
| Library calls copy whole arrays in and out | That's what reusing the interpreter's library costs | Write native versions of the hot ones (`strlen`, `memcpy`, `printf` `%d`). |
| The app's AST and SSA views centre their text (found 19 Nov) | A `ScrollView` that also scrolls sideways centres content narrower than itself | What the Assembly view does: scroll vertically only, or give the content `minWidth` equal to the view's width. |
| `--trace-json` can contain bytes that aren't valid UTF-8 (found 19 Nov) | `writeJsonString` copies bytes ≥ 0x80 through as they are, for example from a program printing `char` 200 | Escape bytes that aren't valid UTF-8 as `\u00XX`. The app tolerates them today; strict parsers such as Python's don't. |

### Older open items (still true)

- C features not supported: `union`, function pointers, file I/O.
- XCTest coverage for the app's `TraceModel` and `DiagnosticParser`.
- The **root** compiler has 5 known optimizer bugs (in P2, P3, P7 and two in P8). The same bugs were fixed in MiniCCore, but the root is graded and stays untouched. They're documented, not fixed.

### Not planned (and why)

- **LLVM IR export, JIT, vectorization, PGO:** each one is a project of its own; the simple code generator comes first.
- **Rewriting the app in Tauri/React:** it would replace a working app for no capability gain.
