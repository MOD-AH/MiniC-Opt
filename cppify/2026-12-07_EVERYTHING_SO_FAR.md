# MiniC-Opt and Cppify: everything done so far

Written 7 Dec 2026, from the status files, the git history and the test logs. The day-by-day detail is in the dated files in this folder:

- `2026-11-19_STATUS.md`
- `2026-11-19_WORKFLOW_AND_PLAN.md`
- `2026-11-19_ROADMAP_ANALYSIS.md`
- `2026-11-26_EXPLORER_PROGRESS.md`
- `2026-11-26_STATUS.md`

The plan itself is `ROADMAP.md`.

---

## 0. Where things stand today

| | |
|---|---|
| GitHub (`MOD-AH/MiniC-Opt`) | Last pushed 30 Oct 2026 (v1.0 of Cppify). **Everything from 5 Nov onward is local and not committed**, by your request. |
| Root compiler (`src/`, `include/`, `tests/`, `scripts/`, `docs/` at the repo root) | The graded course compiler. **Untouched** since 30 Oct. All new work is in `cppify/MiniCCore` (the compiler fork) and `cppify/Cppify` (the app). |
| Latest full test run | `MiniCCore/scripts/run_all.sh` on the real tree after the 3 Dec work: **1,249 passed, 0 failed, exit 0**. |
| Cppify.app | Has the 26 Nov compiler (you rebuilt it on 26 Nov at 21:28). It does **not** yet have the 3 Dec back-end work: quit Cppify, then run `bash build-app.sh` from `cppify/`. |
| Open roadmap items | 10.2 freeing native memory: design note plus a first failing test, not implemented. 10.3 native string functions: not started. 9.3 CI check: waits for a push. Smaller leftovers in section 9. |

The latest test run finished after we stopped on 3 Dec; its log was last written at 02:37 on 4 Dec. Line 78 of `2026-11-26_STATUS.md` still has the placeholder `RUNALL_REAL_RESULT`. It should read **1,249 passed, 0 failed**.

---

## 1. Timeline

| Date | What happened |
|---|---|
| 19 Aug | Repo started: project skeleton, grammar, lexical analyser. |
| 16 Sep | Review 2 and Review 3 work: parser, semantic analysis, IR (quadruples), CFG, data-flow analyses, optimizer passes P1–P9, back-end emitter, metrics. |
| 7–11 Oct | Bug fixes and test infrastructure:<br>• CFG entry block, interpreter errors, Sema checks, compound assignment, DCE never deleting a store to a global.<br>• Bounded parser recursion.<br>• Boundary and negative suites; 60 benchmarks; a unit-test framework with 212 cases; golden-IR and performance suites; the unit tests in CI. |
| 15 Oct | Cppify added: a native macOS IDE (SwiftUI) built on the compiler. |
| 30 Oct | Repo deleted and re-created clean, with no Claude attribution in its history. MiniCCore, its suites and the app pushed; PR #1 merged; **release v1.0** (`Cppify-v1.0-macOS-arm64.zip`, Apple Silicon, macOS 26+, ad-hoc signed). A broken `max_subarray.c` test was restored. Roadmap Phases 0–5 were done and pushed by this point. |
| 5 Nov | Vivas over. Roadmap section 3b, Phases 6–9 (a real ARM64 back end), planned. Phases 6 and 7 built. |
| 18 Nov | Phase 8: register allocation. |
| 19 Nov | Phase 8 follow-ups 8.5–8.7; the Sema array-initializer fix; Phase 9.1 and 9.2 (integration into the registry and the app). |
| 26 Nov | The Explorer preset (43 of 43 textbook alternatives); a crash in the app found and fixed; then roadmap items 10.1, 11.1–11.5, 12.1–12.3, 12.5, 13.5 and 14.2. |
| 3 Dec | Fuzz rerun; 13.2 (call arguments in registers); immediate shift counts; the 10.2 design note and its first failing test. Stopped just before midnight at your request. |

---

## 2. Roadmap Phases 0–5 (done and pushed by 30 Oct)

- **Phase 0, correctness floor.**
  - C integer widths: char 8, short 16, int 32, long 64, with wrapping that matches clang.
  - A clang oracle that compares every positive test program's output and exit code with clang's.
  - One primary error per parse fault.
  - CI.
  - `docs/supported-c-subset.md`.
- **Phase 1, pipeline infrastructure.**
  - An IR verifier.
  - A cached `AnalysisManager`.
  - The technique registry `registry.json`, printed by `minic --list-techniques`.
  - Presets and `--config`.
  - Per-stage timing in the trace.
- **Phase 2, the optimizing back half.**
  - SSA construction (Cytron) and out-of-SSA.
  - SCCP, GVN, SSA dead-code elimination.
  - Basic alias analysis.
  - LICM and strength reduction on SSA.
  - A benchmark protocol.
- **Phase 3, independent engines.** An AST reference interpreter and a register bytecode VM. An IRGen bug can no longer hide behind "both runs of the same interpreter agree".
- **Phase 4, front-end alternatives.** An re2c DFA lexer and a Bison LALR(1) parser that build the same AST, checked token for token and tree for tree.
- **Phase 5, the app.**
  - Pipeline tab.
  - Tokens, AST, CFG, SSA, Compare and Benchmark views.
  - Build states.
  - Stable error codes with click-to-jump.
  - `sizeof` and `char` fixes.

---

## 3. Phases 6–9: a real ARM64 back end (5–19 Nov)

Before this, "running" a program meant interpreting its IR. These phases make `minic` produce real Apple-Silicon machine code.

### Phase 6: the simplest correct native code
- `--emit-arm64`, `--build-native=OUT`, `--run-native`. The code is in `src/backend/arm64.cpp`, `include/arm64.h` and `runtime/minic_rt.cpp`.
- Every value lives in memory, at a fixed frame offset.
- **Pointers are slot indices into one mmap'd arena**, with its base in `x28`. That keeps native pointer behaviour identical to the interpreter's.
- Library calls (`printf`, `strlen`, …) are bridged to the interpreter's own built-ins through `_minic_rt_call`, so they behave exactly as under `--run`.
- Integer widths, control flow, calls (including Apple's rule that variadic arguments go on the stack), arrays, globals and floats are all covered.
- **Check:** native output equals `--run` on all 125 programs, under 4 presets. The fuzzer has native configurations. A golden test pins `--emit-asm`; it caught integer constants being printed as `""` in the fork.

### Phase 7: instruction selection
- Immediate operands.
- Compare fused with the branch.
- A peephole that drops a store followed by a reload of the same slot.
- No trap test when a divisor or shift count is constant.
- `scripts/bench_native.py` and `bench/native/`. collatz went from 854 to 449 ms; the others were memory-bound and unchanged.

### Phase 8: register allocation (18 Nov)
- `liveIntervals()` builds intervals from the existing liveness analysis.
- Linear scan, one per register class.
- A value live across a call gets only callee-saved registers, so call sites need no saves.
- **Tests:** `tests/unit/test_regalloc.cpp` and `tests/programs/native_regpressure.c`, both checked against deliberately broken versions.
- **Speed (same-session A/B against Phase 7):** fib 1.74×, sieve and matmul about 1.28×, nbody 1.10×.

### 8.5–8.7 (19 Nov)
- **8.5:** forwarding operands instead of copying them.
- **8.6:** division and modulo by a constant power of two as shifts.
- **8.7:** integer `madd`/`msub`.
- **A/B against Phase 8:**

  | Program | Speed-up |
  |---|---|
  | nbody | **1.95×** |
  | collatz | **1.61×** |
  | matmul | 1.3× |
  | fib | 1.2× |
  | sieve | flat |

- **Static counts:** instructions −18.4%, moves −40.5%.
- **Why nbody gained most:** a microbenchmark showed that on the M1 Pro `fmov` costs about 2 cycles and is not eliminated, while an integer `mov` costs about 0.8.

### Sema fix (19 Nov)
`long long a[] = {5e9}` held 705032704: the array initializer's element type dropped its width and signedness. Fixed in `src/sema/sema.cpp`, with the test `tests/programs/array_init_widths.c`.

### Phase 9: integration (19 Nov)
- **9.1:** the registry gained `engine.native` and stage 8 (`codegen.arm64`, `regalloc.linear-scan`).
- **9.2:**
  - `// line N` markers in the assembly.
  - Assembly in `--trace-json`; `--trace-native`; `nativeMs` in `--bench-engines`.
  - The app's **Assembly tab**, a native column in Compare and a native row in Benchmark, a stage-8 chip, and an honest production-compiler card counting native instructions against clang's.
  - `build-app.sh` bundles `libminicrt.a`.
- **Fixed on the way:** the zero-fill stores after an array allocation are skipped, because fresh mmap memory is already zero. matmul's assembly went from 768,214 lines to 211, and its build from 15.2 s to 0.11 s.
- **Verified:** run_all **1,146 / 0**; fuzz 183 programs, 0 mismatched.

---

## 4. 26 Nov: the Explorer preset

A fifth preset beside Correctness, Balanced, Classic and Optimized. Every stage offers its textbook alternatives, and each is also a command-line flag. The rule: a choice changes *how* a stage works, never what the program means. `scripts/explorer_check.py` checks every option against the default on every test program.

| Stage | Alternatives |
|---|---|
| Lexer | re2c, hand-written, flex, Thompson NFA → subset construction → Hopcroft, direct DFA (followpos). The two DFAs minimize to the same 193 states. |
| Parser | hand-written, Bison, LALR(1), canonical LR(1); LR(0), SLR(1) and LL(1), which refuse MiniC's grammar and show their conflicts (264, 2, 10) |
| Error recovery | panic mode, phrase-level, error productions, Bison's error rules, first error only. Checked on 18 faulty programs with pinned diagnostics in `tests/recovery`. |
| IR view | quadruples, triples, indirect triples, DAG per block, SSA |
| Scopes | `--dump-scopes` and Views → Scopes |
| Data-flow solver | round-robin, worklist, reverse postorder, bit vectors (byte-identical output) |
| Dominators | iterative, Cooper–Harvey–Kennedy |
| Execution | quad interpreter, register VM, AST interpreter, stack VM, native |
| Code generation | standard, naive, Dragon book (descriptors, liveness-aware stores at block ends), maximal munch, DP tiling |
| Register allocation | linear scan, none, local, usage counts, graph colouring |

**Every check was also run against a deliberately broken version of the code, to show it can fail.** For example, Dragon with no block-end stores: 77 of 130 programs differ, 49 hang.

**Verified:** run_all **1,222 / 0**; fuzz with four Explorer configurations, 185 programs, 0 mismatched.

**A finding about phase ordering.** DP tiling is optimal for its own cost model, not for the final code. Its tiles keep more values alive at once, which pushes a value into a callee-saved register. That is why munch can beat it on a whole function: instruction selection runs before register allocation and can't see register pressure.

### The crash, found and fixed
- **Symptom:** changing an Explorer option sometimes quit the app. The exception was "more Update Constraints passes than views", thrown while a pop-up menu was open.
- **Cause:** a background animation that repeated forever kept SwiftUI asking for frames. Inside a menu's tracking loop, under CPU load, AppKit threw.
- **Reproduced** in a separate copy of the app under load.
- **Fix:** the background moves only when the compiler's state changes, and the glass around menus is non-interactive.
- **Verified:** the fixed build survived three rounds of the same test.
- **Rule since:** no perpetual animations in Cppify.

### 26 Nov evening: the rest of the roadmap
| Item | What it does |
|---|---|
| 12.1 | Unsaved-changes prompts (Save / Don't Save / Cancel); failed saves show an alert; find and replace (⌘F) |
| 12.2 | Open Recent (10 files); preset, Explorer choices and checks remembered across launches |
| 12.3 | A status dot on each pipeline stage (done / failed here / not reached), and click to open its output |
| 12.5 | Stop (⌘.): ends the compile, the program and the clang comparison |
| 11.1 | CFG: click a block to mark its predecessors and successors |
| 11.2 | Def-use: click a line in the IR to see where a value is defined and used |
| 11.3 | Benchmark → Compare presets: IR size and instructions executed per preset |
| 11.4 | Registers tab: every live interval and its register |
| 11.5 | Source → assembly: the cursor's line marks its instructions |
| 10.1 | `--native-checks`: native array bounds checks. Each allocation has a length header and a shadow table, checked inline. Tested in `tests/native_checks`; the off-by-one mutant is caught. |
| 13.5 | A dead-store elimination pass, `dse` (not in any preset) |
| 14.2 | `MiniCCore/docs/architecture.md`, `APP_GUIDE.md` |
| Fixes | `--dump-ir` printed `~x` as `x ?`; the AST and SSA listings were centred |

**Verified:** run_all **1,229 / 0**.

---

## 5. 3 Dec: Phase 13 and the fuzz

### Fuzz
The run stopped on 26 Nov was repeated in full: `fuzz.py --count 200 --seed 93119` gave **187 programs, 0 mismatched** against clang.

### 13.2: call arguments in registers
- **Before:** each argument was stored by its `PARAM` into a frame slot, and the `CALL` loaded it back into `x0`–`x7` / `d0`–`d7`.
- **Now:** the call builds each argument straight into its register, or onto the stack past eight.
- **When it's safe** (`directArgs()` in `src/backend/arm64.cpp`):
  - Only plain computations and the call's own `PARAM`s lie between the `PARAM` and the `CALL`: no label, branch, return, other call, array allocation or block copy.
  - Nothing in between reassigns the operand.
  - The register allocator then keeps the operand alive up to the call.
- **Arguments still queued in a frame slot:**
  - one evaluated before a nested call, as in `f(a, g(b))`;
  - one whose variable changes before the call, as in `f(x, x++)`.
- Library calls read their arguments the same way.
- **Also:**
  - Queued slots are no longer zeroed at function entry.
  - The outgoing area holds only stack-passed arguments.
- **Not applied** under `--isel=naive` (one quad at a time on purpose) or `--isel=dragon` (it has its own register model).
- **Tests:**
  - `tests/programs/native_args_direct.c` covers computed and nested arguments, 20 mixed parameters, branches inside arguments, struct copies, recursion with stack arguments, and a crowded frame.
  - `tests/programs/native_args_order.c` checks MiniC's left-to-right argument order. C leaves that order unspecified, so this test is excluded from the clang comparison through the new `tests/clang_oracle_exclusions.txt`.
  - Both match `--run` natively in 24 configurations.
- **Mutation checks, all caught:**

  | Deliberate bug | Runs that differ |
  |---|---|
  | No redefinition check | 4 |
  | No live-interval extension | 16 |
  | Outgoing area of 0 bytes | 12 (only after the test gained a function with no `printf`, whose own outgoing area had been hiding the bug) |
  | Inner call not treated as a barrier | 24 |
  | Queue depth ignoring direct arguments | 24 |

- Recursive `fib`: the prologue went from 11 instructions to 4, and each argument from 3 instructions to 1.

### Immediate shift counts
A shift by a constant now becomes `lsl`/`lsr`/`asr #k` under the standard and Dragon selectors too; before, only munch and DP tiling did this. A variable shift count keeps its register and its bad-count trap.

### Benchmark (same session, best of 5, measured by the runtime's own timer)
- **The five `bench/native` programs: unchanged within ±2%.**

  | Program | Before | After |
  |---|---|---|
  | fib_rec_30 | 8.0 ms | 8.2 ms |
  | matmul_160 | 9.3 ms | 9.2 ms |
  | sieve_5m | 96.0 ms | 95.7 ms |
  | nbody | 29.9 ms | 29.9 ms |
  | collatz | 413.6 ms | 413.9 ms |

- **fib(35):** 45.0 → 44.8 ms. Far fewer instructions per call, but the M1's out-of-order core was already hiding the store and reload.
- **50 million three-argument calls:** 111.8 → 99.3 ms (**−11%**).

The honest summary: the change removes a lot of instructions, but on these programs the CPU was already hiding most of their cost.

### 10.2, freeing native memory: design, then a first step
- **The problem.** The native arena only grows. Every local array, string literal used as a value, struct copy and `malloc` gets fresh memory, and none is given back. A function with `int buf[1000];` called 100,000 times touches 800 MB.
- **The design** (`MiniCCore/docs/native_memory.md`). A whole-program escape analysis computes three flags per function to a fixed point:
  - `returnsNew`: it returns memory allocated during the call;
  - `storesArgs`: it stores a value derived from a parameter;
  - `persists`: it stores new memory where it outlives the call.

  A function that persists nothing and returns nothing new saves the arena top at entry and restores it at return. In the runtime, reused memory must be zeroed, and the allocation map is trimmed lazily. Rejected alternatives: a free list driven by `free()`, hoisting string literals to static storage, and reference counting.
- **The first step (23:40).** A failing test and a test-only cap, `MINIC_RT_ARENA_SLOTS`.

  | Run | Result |
  |---|---|
  | `--run` | prints 99900000 |
  | Native | prints 99900000, but peaks at 595 MB resident |
  | Native, capped at 1,000,000 slots | `out of memory (native arena exhausted)` |

  10.2 is done when the capped run passes. These files are **outside the repo**, in `compiler design project/4-backups-and-tools/10.2-wip-2026-12-03/`: a README, the test and the runtime diff (it applies cleanly with `patch -p0` from `cppify/`).

### 10.3, native `strlen` / `memcpy` / `printf %d`
Not started. The plan is to measure the library-call cost first.

### Verified
- On a scratch copy: run_all **1,229 / 0**.
- On the real tree, with the two new tests: run_all **1,249 passed, 0 failed**.
- The clang oracle: 132 match, 0 mismatch, 1 excluded (the order test, as intended).

---

## 6. How everything is checked

`MiniCCore/scripts/run_all.sh` runs it all; the latest run gave 1,249 passed, 0 failed.

- Positive and negative test programs against their `.expected` output.
- 303 unit tests.
- Golden IR for all 9 passes, and golden `--emit-asm`.
- Timing budgets.
- The differential gate: the unoptimized program, the full P1–P9 pipeline and each pass alone must all agree.
- The clang oracle.
- Random programs against clang (`fuzz.py`), and a lexer fuzzer.
- The native engine against `--run` under every preset, with and without `--native-checks`.
- The trace and benchmark paths the app uses.
- `explorer_check.py`, for every Explorer option.
- The registry and the generated files are current.

Working rules that came out of this:
- **Mutation testing.** Every new check is also run against a deliberately broken compiler, to prove it can fail.
- **Same-session A/B.** Benchmarks from different days don't compare; clang's own time on matmul doubled between days.
- **Separate test copies of the app.** UI testing happens only in a copy with its own bundle id, never in your open Cppify.

---

## 7. Uncommitted changes

Under `cppify/` only: 51 modified files and 58 new entries (`git status -- cppify`). Suggested commits, when you choose to make them:
1. Phases 6–9.
2. The Sema array-initializer fix.
3. The Explorer preset.
4. The 26 Nov evening items.

The 3 Dec code change is in `src/backend/arm64.cpp`, which is itself new since the last commit, so it goes in with (1) unless you split that file by hand. Commit and push are yours.

Backups (outside the repo) are in `compiler design project/4-backups-and-tools/`:
- `phase6-7-uncommitted-2026-11-18/`
- `phase9-wip-2026-11-19/`
- `explorer-start-2026-11-26/`
- `explorer-and-after-stop-2026-11-26/`
- `10.2-wip-2026-12-03/`
- the 30 Oct GitHub bundle

---

## 8. To pick up next time

1. Put `RUNALL_REAL_RESULT` (line 78 of `2026-11-26_STATUS.md`) as **1,249 passed, 0 failed**.
2. Quit Cppify and run `bash build-app.sh` from `cppify/`, so the app gets the 3 Dec back end.
3. 10.2: apply the diff from `10.2-wip-2026-12-03/`, add the test to the suite, then build the escape analysis and the save/restore of the arena top from the design note, until the capped run passes.
4. 10.3: measure the library-call cost first.
5. When you decide to: commit, push, and check CI (9.3). The cmake build of `minicrt` and `unit_tests` has never run anywhere.

## 9. Known gaps not yet addressed

- **Assembly view:** copy, save, jump-to and line numbers.
- **Benchmark view:** min/max and a clang table.
- **Open folder.**
- **Bracket matching.**
- **XCTest contract tests.**
- **Missing toolchain:** an untested path for when the Xcode command-line tools are missing.
- **Trace JSON:** can carry bytes that aren't valid UTF-8, e.g. from a program that prints `char` 200.
- **Optimizer:** the three planned passes `inline`, `loop-unroll` and `vectorize` are not built.
- **9.4:** an x86-64 back end (optional) is not started.
