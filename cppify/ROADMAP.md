# Cppify roadmap

Source documents: `compiler design project/2-design-docs/CPPIFY_Full_Documents/` (outside the repo) (Build Plan, Seven-Stage Technique Catalog).
Written 28 Oct 2026 against the code in `cppify/MiniCCore` at commit 3514fd7.

## 1. Where we are (measured, not assumed)

| Stage | What exists today | Status |
|---|---|---|
| 1 Lexer | Hand-written scanner (`src/lexer/lexer.cpp`, 455 lines) + `#define` | Available |
| 2 Parser | Recursive descent + Pratt expressions (`src/parser/parser.cpp`) | Available, but one fault cascades into several errors |
| 3 Semantic | Scoped symbol table, typed AST, format-string checks | Available, but integer widths are wrong (see 0.1) |
| 4 IR | Untyped quadruple TAC, no SSA | Available (TAC only) |
| 5 Analysis | CFG, reaching defs, available exprs, liveness, dominators, natural loops | Available; recomputed by every pass, no caching |
| 6 Optimizer | P1–P9, fixed point (cap 32 sweeps), per-edit trace | Available |

*(Snapshot as of 28 Oct, before Phase 0. For the current state, see the progress log in section 5. Phases 0–2 are done there.)*
| 7 Execution | One quad interpreter run twice (unoptimized vs optimized IR) | Available, but not an independent oracle |

Known defects found on 28 Oct:

- `unsigned char c = 255; c = c + 1;` gives 256 (clang: 0).
- `int` overflows at 2^63, not 2^31.
- `short` 32767 + 1 gives 32768 (clang: -32768).
- A missing `return` expression produces 3 errors; only the first is real.
- CI (`.github/workflows/ci.yml`) never builds or tests `cppify/`.

## 2. Two corrections to the documents before we start

**The "most optimised default path" note.** The note asks for a direct-coded DFA lexer and an LALR(1)/IELR(1) parser as defaults, on the grounds that they are the most optimised. Stages 1 and 2 only change how fast Cppify *compiles*. They do not change how fast the *compiled program* runs. That is decided entirely by stages 4–7: SSA, SCCP, GVN, LICM, and the VM.

GCC and Clang both use hand-written recursive descent. We still build the re2c lexer and the Bison parser as real, selectable backends, because the catalog asks for genuine alternatives. Either one becomes the default only after it produces byte-identical tokens or ASTs on every test program (the Build Plan's definition of done, §15).

**The Tauri + React + Monaco stack.** The Build Plan itself says "if CPPIFY already has a functioning desktop shell, retain it". The SwiftUI app stays. What we take from the plan is the separation it insists on: a versioned JSON request/response between the app and `minic-trace`.

## 3. Phases

Each item lists what "done" means. An item is marked Available in the app only when it meets the Build Plan's definition of done: compiled in, tested, has correct unsupported-behaviour, and documented.

### Phase 0: correctness floor (do first; everything later is measured against it)

| # | Work | Done when |
|---|---|---|
| 0.1 | C integer widths: char 8, short 16, int 32, long 64; signed wraps the way clang does in practice, unsigned wraps mod 2^n. A narrowing op is inserted by IRGen; folding mirrors it. | A width test set matches clang byte for byte; all existing suites still pass. |
| 0.2 | Clang oracle: `scripts/clang_oracle.sh` compiles every positive test program with clang and compares stdout and exit code against Cppify. Programs using undefined behaviour or non-C built-ins are listed as excluded, each with a reason. | 0 unexplained mismatches. |
| 0.3 | Parser recovery: one primary error per fault, with downstream errors suppressed. (Stable codes such as `CPPIFY-PARSE-004` moved to 5.4.) | The factorial example gives 1 error. |
| 0.4 | CI builds `cppify/MiniCCore` and runs `run_all`, `differential`, `golden`, the unit tests and the clang oracle. | The workflow is green on GitHub. |
| 0.5 | `docs/supported-c-subset.md`: syntax, types, library calls, undefined and implementation-defined cases. | Every claim in it has a test. |

### Phase 1: pipeline infrastructure (M1 + M3)

| # | Work | Done when |
|---|---|---|
| 1.1 | IR verifier: every block ends in a terminator, branch targets exist, no use before definition on any path, and SSA dominance when SSA is on. It runs after every pass in tests. | Deliberately broken IR is rejected; all suites pass with verify-after-each-pass. |
| 1.2 | `AnalysisManager`: `get<Liveness>(fn)`, cached per IR revision and invalidated by passes that report what they changed. | The same outputs, with analysis recomputations counted and reduced. |
| 1.3 | Technique registry (`registry.json`): id, stage, kind, status, requires, conflictsWith. This is the single source the app reads. | `--list-techniques` prints it; every Available entry has a test. |
| 1.4 | `--config pipeline.json` plus presets: correctness, balanced (-O1), optimized (-O2), and custom. Dependencies are resolved by the backend, which also prints the effective pass order. | Ordered passes, including repeats, run exactly as configured; a bad configuration is rejected with a reason. |
| 1.5 | Trace reports per-stage timing, the effective configuration and the pass order. | The app shows them. |

### Phase 2: the optimizing back half (M4). This is the user's "most optimised path"

| # | Work | Done when |
|---|---|---|
| 2.1 | SSA construction (dominance frontiers, Cytron et al.) for scalars that are not address-taken, plus out-of-SSA (copy insertion) before execution. | Verifier passes and differential tests are green with SSA in and out and no other passes. |
| 2.2 | SCCP (Wegman–Zadeck) on SSA. | It subsumes P1 + P2 + P6 on the benchmark suite; differential tests and the oracle are green. |
| 2.3 | GVN, dominator-scoped hash of values (replaces block-local P4). | It finds cross-block redundancies that P4 misses (shown on a test). |
| 2.4 | SSA DCE (mark-sweep from side effects). | It removes dead code P5 leaves. |
| 2.5 | Basic alias analysis: distinct array bases, address-taken set, calls clobber all. | LICM and DCE use it; a must-not-move test passes. |
| 2.6 | LICM and strength reduction on SSA with alias facts. | It hoists loads that P8 refuses today, safely. |
| 2.7 | Benchmark protocol: median of N runs, separate compile and run time, and the reproducible configuration saved with the results. | The -O2 preset is compared with the P1–P9 preset on all 72 programs. |

### Phase 3: two independent engines (Stage 7)

| # | Work | Done when |
|---|---|---|
| 3.1 | AST reference interpreter: runs the typed AST directly, so an IRGen bug can no longer hide behind "both runs agree". | Matches the quad interpreter and clang on all positive programs. |
| 3.2 | Register bytecode VM compiled from optimized IR, with switch dispatch. This is the "optimized VM". | Same output as the reference interpreter; faster per the benchmark protocol (measured, not claimed). |

### Phase 4: front-end alternatives (the default path, stages 1–2)

| # | Work | Done when |
|---|---|---|
| 4.1 | A direct-coded DFA lexer generated by re2c 4.6. The generated `.cpp` is committed so builds don't need re2c. | Identical token stream to the hand-written lexer on every test file, including error tokens. |
| 4.2 | An LALR(1)/IELR(1) parser generated by Bison 3.8 that builds the same AST classes. The typedef-name problem is solved by lexer feedback from the symbol table. | Identical `--dump-ast` output on every program; diagnostics at the same line and column. |
| 4.3 | Make them the default if and only if 4.1 and 4.2 pass. Report the compile-time difference honestly. | The registry marks both Available. |

*(Phases 3 and 4 are done; see the progress log. Outcome of 4.3: the re2c lexer became the default; the Bison parser did not.)*

*(Phase 5 is done; see the progress log. All five phases of this roadmap are now complete.)*

### Phase 5: the app (M5)

| # | Work |
|---|---|
| 5.1 | Pipeline tab: the seven stages as chips, one implementation per stage, multi-select analyses with prerequisites added automatically, an ordered pass list, presets, and Reset to Safe Defaults. |
| 5.2 | New views: Tokens, AST, CFG (graph), SSA IR, Compare (two engines), Benchmark. |
| 5.3 | Build states: Compilation failed, Execution failed, Validation mismatch, Unsupported feature, Success. |
| 5.4 | Problems: stable error codes (`CPPIFY-PARSE-004`), primary versus secondary, and click to jump. |
| 5.5 | Close the known gaps listed in `docs/supported-c-subset.md`: `sizeof(double)` = 8, `sizeof` typed as `size_t`, and signed `char` bytes in string literals. |

## 3b. Phases 6–9: a real machine-code back end

*Added 5 Nov 2026.* Today the last stage is `--emit-asm`: slot-addressed **pseudo**-assembly that no CPU can run. Every program is executed by interpreting IR. These phases make Cppify produce a native executable.

Each phase is "done" only if the native binary's output **and** exit code match the reference interpreter **and** clang on every positive program. That gives the back end the same differential gate the optimizer has, which the pseudo-assembly never had.

**Target:** AArch64 (ARM64) on macOS (Apple's ABI: Mach-O, `_` symbol prefix, `x29`/`x30` frame, variadic args on the stack). Why this target:
- It's the machine you develop on.
- `macos-latest` CI runners are also ARM64, so the CI tests run on real hardware.
- x86-64 is a possible second target (9.4), not the first.

### Phase 6: the simplest correct native code ("every value lives in memory")

| # | Work | Done when |
|---|---|---|
| 6.0 | Golden test for the existing `--emit-asm`. Integer constants printed as `""` in the Cppify fork until 5 Nov, and no test caught it. | A golden file pins the pseudo-asm output of 5 programs. |
| 6.1 | Frame layout: every variable, temporary and array gets a fixed offset from `x29`. The prologue and epilogue save `x29`/`x30` and keep `sp` 16-byte aligned. | `int main(){return 42;}` builds with `cc`, runs, and exits 42. |
| 6.2 | Lower integer quads (ADD…SHR, NEG, NOT, COPY, compares → `cset`) using load → op → store. Width comes from `Quad::ty`: `w` registers for 32-bit, `x` for 64-bit, `sxtb`/`uxtb`/`sxth`/`uxth` for narrowing. | `int_widths.c` matches clang. |
| 6.3 | Control flow: LABEL, GOTO, IF_FALSE (`cbz`). | All loop and switch programs match. |
| 6.4 | Calls: arguments in `x0`–`x7`, return value in `x0`, and `printf`/`scanf` through libc with **variadic arguments on the stack**. That last rule is Apple-specific and the most common ARM64 bug. | Recursive and printf programs match. |
| 6.5 | Arrays, pointers, globals: `adrp`/`add` with `@PAGE`/`@PAGEOFF`; LOAD_INDEX and STORE_INDEX with element-size scaling; COPY_BLOCK. | Array, pointer and struct programs match. |
| 6.6 | Floats: `d` registers, `fadd` and friends, `scvtf`/`fcvtzs` for TO_FLOAT and TO_INT, and float constants from a literal pool. | Float programs match. |
| 6.7 | `--emit-asm=arm64` (prints `.s`) and `--compile -o out` (calls `cc`). A `native` engine in `run_all` compares native output against the interpreter on every positive program. | Native vs interpreter: N matched, 0 mismatched, with nothing excluded except programs that are documented as excluded. |

### Phase 7: instruction selection that isn't naive

| # | Work | Done when |
|---|---|---|
| 7.1 | Immediate operands (`add w0, w0, #2` instead of a load plus `mov`), with range checks: 12-bit add immediates, and logical-immediate encoding. | Same results; the instruction count on the benchmarks drops, and the drop is measured. |
| 7.2 | Compare and branch fused (`cmp` + `b.lt`, without materialising a 0/1). | Same; loop benchmarks get faster, measured. |
| 7.3 | Peephole on the machine code: drop a store followed by a reload of the same slot, and `mul`+`add` → `madd`. | Same results; before-and-after listings shown in the app. |

### Phase 8: register allocation

| # | Work | Done when |
|---|---|---|
| 8.1 | Live intervals from the existing liveness analysis over a linear block order. | Unit test: the intervals for 3 hand-checked functions. |
| 8.2 | Linear-scan allocation (Poletto & Sarkar 1999) over `x9`–`x15` and `x19`–`x28`; spill the interval that ends furthest away. | Native output is unchanged on every program; spill count is reported per function. |
| 8.3 | Calling convention: caller-saved registers are saved around calls, and callee-saved registers used by the function are saved in its prologue. | Deep-recursion programs match. |
| 8.4 | Benchmark: Phase 6 code vs Phase 8 code vs `clang -O0` vs `clang -O2`, using the 2.7 protocol. | A table with honest numbers. Cppify is not expected to beat `-O2`. |

**Done on 18 Nov 2026.** Where the build departs from the table above, and why:
- **8.2 pools.** The integer pool is `x12`–`x14` and `x19`–`x27`; the float pool is `d8`–`d15` and `d17`–`d31`. `x9`–`x11`, `x15`–`x17`, `d0`/`d1`/`d7`/`d16` stay out because Phase 6–7 code uses them as scratch. `x28` holds the arena base and `x18` is reserved by Apple.
- **8.3, simplified.** Nothing is saved around a call. An interval with a call strictly inside it (CALL, ALLOC_ARRAY or COPY_BLOCK) may take only a callee-saved register. That rules out the classic bug, a live value left in a caller-saved register across a call, by construction. The cost is fewer registers for call-heavy code.
- **Emission.** A name with a register is read and written with `mov`/`fmov` in place of `ldr`/`str [sp]`. It has no frame slot at all, so any path that still reaches its memory fails loudly.

*Graph-colouring allocation (Chaitin–Briggs) is the standard alternative. Linear scan is chosen first because it's simpler to get correct and fast enough for this size of program; the comparison can be a later item.*

**Follow-ups 8.5–8.7, done on 19 Nov 2026:**
- **8.5 operand forwarding.** Each quad reads its sources from their home registers and computes into the result's home register. This is safe because two names never share a register at one quad, and every emitted sequence reads all its sources before its last write.
- **8.6 division by a constant 2^k.** Signed: `asr t,a,#63; add t,a,t,lsr #(64-k); asr d,t,#k`, which is exact for every 64-bit `a`. Unsigned: `lsr`, or `and` for `%`.
- **8.7 `madd`/`msub`.** Integers only, at equal types, and only when the product has one use. A float `fmadd` would round once where the interpreter rounds twice.

### Phase 9: integration

| # | Work |
|---|---|
| 9.1 | Registry entries for Stage 8 (codegen) and the allocator; presets choose the allocator. |
| 9.2 | App: an Assembly view (the `.s` with source-line links), a "Run native" engine in Compare, and native timings in the Benchmark view. |
| 9.3 | CI: the macOS job builds and runs the native engine. Ubuntu stays interpreter-only unless 9.4 lands. |
| 9.4 | *(Optional)* An x86-64 System V target, sharing 6.1–6.7 behind a target interface. |

**9.1 and 9.2 done on 19 Nov 2026.** 9.3 waits for a push; 9.4 is not started. Where the build departs from the table above, and why:
- **9.1, no allocator choice.** There is one allocator, so "presets choose it" would be a choice with one option. Presets are IR pipelines, and the allocator belongs to the back end. A choice becomes real only with a second allocator, such as graph colouring.
- **9.2 Compare is opt-in in the compiler.** `--trace-json --trace-native` builds and runs the executable. Linking costs about 0.1 s per Run, so other `--trace-json` users don't pay it; the app passes the flag. The native run gets a 10 s CPU limit (`RLIMIT_CPU`) in the child process, so a runaway program dies even when the app kills `minic-trace` first.
- **9.2 Benchmark times native from inside the executable** (`MINIC_RT_TIMING`), so starting the process is not counted, just as nothing is for the in-process engines. The build time is shown separately.
- **Source-line links** are `// line N` comments in `--emit-arm64` output. The 7.3 peephole looks past them; the static instruction count was unchanged (16,254), so they change no code.
- **Found while integrating:** IRGen zero-fills each element of a new array with its own store, and natively each one cost about 9 instructions. A program with one large array made a multi-megabyte assembly file: matmul_160 took 15.2 s to assemble, more than the app's 10 s Run limit. The back end now skips those stores, because a fresh arena allocation is already zero (new `mmap` memory, never reused). matmul_160 now builds in 0.11 s. `tests/programs/native_zero_init.c` pins it.
- **The production-compiler card** now compares ARM64 instructions with clang's, counted by one rule: program code only, without the runtime's entry stub. It used to compare IR quads with clang's machine instructions, two different units, and on gcd that made it report "comparable" when clang -O2 was 16 instructions against our 54.

### Not planned (and why)

- **LLVM IR export, JIT, vectorization, PGO:** they need a target code generator, and Phases 6–9 build only a simple one. These stay Planned in the registry.
- **Tauri/React rewrite:** replaces a working shell for no capability gain.
- **A "disable type checking" switch:** it isn't correctness-preserving (Build Plan §3).

## 4. Order and time

The order is Phase 0, then 1, 2, 3, 4, 5. Each step depends on the one before:

- SSA needs the verifier and the analysis manager.
- Faster-VM claims need the benchmark protocol.
- Making the new front ends default needs the equivalence tests.

End-semester exams start in early November 2026. Phase 0 is a few sessions of work. Phases 2–4 are winter-break sized.

## 5. Progress log

| Date | Item | Result |
|---|---|---|
| 2026-10-28 | Roadmap written | — |
| 2026-10-28 | 0.1 integer widths | Typed quads (`IntTy` on every quad, `include/int_semantics.h` shared by interpreter and folder). char/short/int/long and unsigned now match clang; `int_widths.c` added. Golden IR unchanged. |
| 2026-10-28 | 0.2 clang oracle | `scripts/clang_oracle.py`, wired into `run_all.sh`: 110 match, 0 mismatch, 0 excluded. Verified it catches the old width bug (pre-fix build: 1 mismatch). |
| 2026-10-28 | 0.3 parser recovery | An error at a block's `}` no longer consumes it; Sema no longer runs after syntax errors. The factorial example gives 1 error (was 3). `syn_rec01-03` pin it. **Not done:** stable error codes (moved to 5.4, with the Problems panel). |
| 2026-10-28 | 0.4 CI | `cppify-core` job (macOS + Ubuntu) runs `run_all.sh`. YAML validated locally; **not yet run on GitHub** (nothing pushed). |
| 2026-10-28 | 0.5 subset doc | `docs/supported-c-subset.md`. Probing for it found two more silent miscompiles, both fixed: `static` locals were re-initialized on every call (`static_locals.c`), and `#ifdef`/`#if` were ignored (`preproc_cond.c`, `lex06`, `lex07`). |
| 2026-10-28 | Phase 0 totals | run_all 769/0 (was 724), differential 1100/0 (was 1070), oracle 110/0, golden 0 mismatched, unit 264/264. |
| 2026-10-28 | 0.2 correction | The oracle's "optimized" run used plain `--run`, which applies no passes, so it had only ever checked unoptimized Cppify. It now runs `--no-opt`, `--preset=classic` and `--preset=optimized`, the last two with the verifier on. |
| 2026-10-28 | 0.4 correction | `CMakeLists.txt` never listed `src/trace/trace_json.cpp`, so a cmake build (which CI prefers when cmake exists, as it does on GitHub runners) would fail to link. All sources are now listed. Still **not run on GitHub**. |
| 2026-10-28 | 1.1 IR verifier | `include/verify.h`: block shape, branch targets, succs/preds consistency, operand shape, temporaries written before read on every path, and in SSA one definition per name with every use dominated. `--verify-each` / `MINIC_VERIFY=1` runs it before the first pass and after every pass; the differential gate, the oracle and the fuzzer all run with it on. Seven unit tests feed it deliberately broken IR. It found a real bug on its first run: P7 rebuilt the induction variable as a temporary, so with a *global* loop counter the mirror started at 0 (`strength_global_iv.c`: 18, should be 30). |
| 2026-10-28 | 1.2 analysis cache | `include/analysis_manager.h`: dominators, reaching definitions and liveness are cached per function and dropped when a pass reports a change; dominators survive passes that declare `preservesCFG()`. `--metrics` and the trace print computed vs. reused. On `worked_example.c` (classic): dominators 1 computed / 7 reused, reaching definitions 7 / 1. Golden IR unchanged. |
| 2026-10-28 | 1.3 registry | `registryJson()` in `src/opt/pipeline.cpp` is the single list (39 techniques, stages 1–7, Available/Planned, requires, conflictsWith, test). `--list-techniques` prints it; `registry.json` is that output, and `run_all` fails if they differ or if an Available entry's test file is missing. |
| 2026-10-28 | 1.4 config + presets | `--preset=correctness\|balanced\|classic\|optimized`, `--config=file.json` (groups of passes, each `"repeat": "fixpoint"` or 1–32), `--print-pipeline`. SSA groups are bracketed by `ssa`/`out-of-ssa` automatically; mixing SSA and TAC passes in a group, an unknown or Planned pass, a bad repeat, or malformed JSON are rejected with the reason (exit 3; six cases in `run_all`). A unit test runs `constprop, fold, constprop` once and checks the report order. |
| 2026-10-28 | 1.5 trace | `--trace-json` adds `pipeline` (the resolved groups and order), `timingsMs` (lex, parse, sema, irgen, optimize, both runs) and `analyses`. The app's inspector now has a P1–P9 / Optimized (SSA) switch and a "Last run" section showing the order, stage times and cache counts. Built and decode-tested against real traces; **not checked by eye** in the running app. |
| 2026-10-28 | 2.1 SSA | `src/ssa/ssa.cpp`. In: Cytron phi placement at iterated dominance frontiers, pruned by liveness (semi-pruned alone left a dead phi naming a never-written temporary, which the verifier caught), then renaming over the dominator tree. Out: Sreedhar method I copies, dead phis dropped first, then Chaitin coalescing over an interference graph; non-interfering classes share a name, and a temporary may merge into a variable. Round trip with no other pass: verifier clean on every program, IR identical on 106 of 111 files (the rest only lose dead code after `return`) before temporary coalescing, and never longer after it. `swap_and_lost_copy.c` covers both classic out-of-SSA traps. |
| 2026-10-28 | 2.2 SCCP | `src/ssa/sccp.cpp`, folding through the shared `foldBinary`/`foldUnary`. After SCCP, P1+P2+P6 find **nothing** on any of the 120 programs (checked in `run_all`), and SCCP alone is never worse than the three together. `sccp_loop_constant.c`: SCCP 5 rewrites, P2 0. |
| 2026-10-28 | 2.3 GVN | `src/ssa/gvn.cpp`, dominator-scoped, folds copies and redundant phis. `gvn_cross_block.c`: GVN 4, P4 0. On the 75 programs it is the busiest pass (921 rewrites). |
| 2026-10-28 | 2.4 SSA DCE | `src/ssa/ssa_dce.cpp`. `dce_dead_cycle.c`: 55 dynamic instructions vs P5's 106. **On the 75 programs it removes nothing** in the optimized preset; GVN's copy folding and SCCP leave no dead SSA values there. |
| 2026-10-28 | 2.5 alias | `src/ssa/alias.h`: per-function allocations, pointers derived by copy or pointer arithmetic, unknown otherwise; calls clobber memory except a read-only builtin list. Not attempted: offsets within one array, global arrays. |
| 2026-10-28 | 2.6 LICM on SSA | `src/ssa/licm_ssa.cpp`. Hoists non-trapping arithmetic, DIV/MOD by a non-zero constant, in-range constant shifts, and loads that no aliasing store or call can change and that cannot trap earlier (constant in-bounds index into a local array that dominates the preheader, or first in the header). `licm_hoists_load.c`: 2 hoisted, P8 0; `licm_must_not_move.c` (aliasing store, store through a derived pointer, out-of-bounds zero-trip load, call writing a global): 0 hoisted. **On the 75 programs it hoists 29 instructions and no loads.** Strength reduction on SSA was not written; P7 runs after out-of-SSA instead and now also matches the one-quad `i = i + C` that coalescing leaves. |
| 2026-10-28 | 2.7 benchmarks | `scripts/bench.py`: N runs per program (default 5), medians, compile and run time separately, instruction counts, outputs-match, saved to `bench/results.json` with commit, binary version, resolved pipelines, platform and date. Optimized vs classic on the 75 programs: dynamic instructions 28,460 vs 30,850 (−7.7%), static 3,576 vs 3,795 (−5.8%), fewer on 54 programs, more on **0**, every output identical. P7 is left out of `optimized`: with every quad costing 1 it adds an instruction per iteration and removes none (measured: 28,521 dynamic with it, 28,460 without). Measuring this exposed one more existing bug: `--metrics` gave the optimized run an already-consumed stdin, so programs using scanf showed false reductions (`stdin_scanf_fgets.c`: 223 → 42 instead of 223 → 214); it now replays stdin like `--trace-json`. Times are ~1 ms per program and only noise-level. |
| 2026-10-28 | Fuzzing | `scripts/fuzz.py`: random programs built by clang, run under 7 configurations with the verifier on. First runs found **four more miscompiles in P2, P3 and P8**, all present in the original root compiler too (confirmed by building it): P8 hoisted an assignment whose variable was live into the loop (`licm_zero_trip.c`), P8 treated a global as invariant in a loop with a call (`licm_call_writes_global.c`), P2 ignored a parameter's entry value, and P3 kept a copy of a global across a call (`constprop_entry_values.c`). All fixed in the fork. After the fixes: 740 programs × 7 configurations, 0 mismatches. `run_all` fuzzes 40 per run. |
| 2026-10-28 | Phases 1–2 totals | run_all 798/0, differential 2040/0 (each pass and preset alone, verifier on), oracle 120 × 3 modes / 0 mismatches, golden 0 mismatched, unit 285/285. The root MiniC-Opt compiler is **unmodified**; it still has the five optimizer bugs listed above. |
| 2026-10-28 | 3.1 AST reference interpreter | `src/astinterp/ast_interp.cpp`, `--run-ast`: walks Sema's typed AST with no IR. Shares only the C library, the arithmetic primitive and the memory model with the quad interpreter. `goto` is handled by re-entering the enclosing statement in a "seeking" mode (`goto_shapes.c`: backwards, out of two loops, into a loop body, inside a switch). It matches `--run` on all positive programs and clang in the oracle and the fuzzer. **Mutation check:** with a planted IRGen bug (`continue` skipping the `for` step), unoptimized and optimized runs agreed on the wrong answer (8) and the differential gate passed; `--run-ast` gave 3, as clang does. |
| 2026-10-28 | 3.2 bytecode VM | `src/vm/vm.cpp`, `--run-vm`: compiles IR once (registers instead of named variables, resolved jump targets, constant pool, callee indices) and runs a switch-dispatch loop. Same semantics as `--run` by construction (shared arithmetic, library, error messages) and by test (run_all, oracle, fuzzer). Measured by `scripts/bench.py` on `bench/programs`: the VM's run time is **3.4–5.0× faster** than the quad interpreter's on optimized IR (see docs/benchmarks.md). Adding `--compile` to time compilation alone showed that IRGen zero-fills a global array element by element (200,000 stores for `int flags[200000]`); not fixed. |
| 2026-10-28 | 4.1 re2c lexer | `src/lexer/lexer_re2c.re` → committed `lexer_re2c.cpp` (re2c 4.6, direct-coded DFA). Directive meaning moved into a shared `Preprocessor`. Identical `--dump-tokens` output on every test file; `scripts/lexfuzz.py`: 10,000 malformed inputs, 0 differences. Getting there fixed two lexer bugs (reading past the end after a trailing `\`; an indented `#endif` lost in a false `#if` region) and one of mine (signed `char` in the re2c spec). |
| 2026-10-28 | 4.2 Bison parser | `src/parser/parser_bison.y` → committed `parser_bison.{cpp,hpp}` (Bison 3.8, IELR(1), `%expect 0`, the typedef "lexer hack"). Declaration semantics moved into a shared `ParseContext`. Identical `--dump-ast` and `--check` output on every file without a syntax error, and on 600 random programs under both lexers. Every syntax-error test reports its first diagnostic at the same line and column; later diagnostics differ in 5 (different recovery). Found a hand-written parser bug: `for (int i = 0; ; i++)` was rejected (`for_decl_empty_cond.c`). |
| 2026-10-28 | 4.3 defaults | **re2c lexer: now the default** (equivalent, and about 30% faster to lex: 4.2 vs 6.0 ms on 16,000 lines). **Bison parser: not the default** (different error recovery, and about 4× slower to parse: 29 vs 7 ms); available as `--parser=bison` and checked on every run. Full account: `MiniCCore/docs/front-ends.md`. |
| 2026-10-28 | Phases 3–4 totals | run_all 951/0 (unit 285, generated front ends up to date, lexers and parsers equivalent, lexfuzz 300/0, fuzz 38/0), clang oracle 123 programs × 6 modes (unoptimized, classic, optimized, AST interpreter, VM, Bison parser + hand-written lexer) / 0 mismatches. |
| 2026-10-28 | 5.1 Pipeline tab | `Panels/PipelinePanel.swift`. The seven stages are chips. Lexer, parser and execution engine are chosen there; semantic and IR show what applies. An ordered pass editor: groups of passes, each to a fixed point or 1–4 sweeps, reorder, add (repeats allowed), remove, SSA and TAC kept apart as the compiler requires. Presets and **Reset to Safe Defaults**. Analyses are not chosen: they are derived from the registry's `requires` of the chosen passes, transitively, and listed with what needs them. A custom pipeline is sent as a `--config` file; problems the compiler would reject (empty group, mixed group) are shown before Run. The inspector now summarizes the pipeline in run order. |
| 2026-10-28 | 5.2 Views | `Panels/ViewsPanel.swift`, fed by new `--trace-json` fields: **Tokens** (even when the build fails; click a token to jump), **AST**, **CFG** (graph per function, unoptimized or optimized: layered by distance from entry, true/false edges coloured, back edges dashed), **SSA IR** (phis highlighted), **Compare** (quad interpreter unoptimized and optimized, VM, AST interpreter side by side), **Benchmark** (`--bench-engines=N`: in-process medians of the three engines). A runtime error now keeps what the program printed before it (it used to replace it). |
| 2026-10-28 | 5.3 Build states | Compilation failed, Unsupported feature (a diagnostic marked unsupported, or the subset advisor's findings), Execution failed (a runtime error), Validation mismatch (unoptimized ≠ optimized, or any engine disagreeing), Build succeeded; each with its own tint, icon and default tab. |
| 2026-10-28 | 5.4 Problems | Stable codes (`CPPIFY-PARSE-001`, …; `src/trace/diag_codes.cpp`, listed in `MiniCCore/docs/diagnostics.md`), a category title, unsupported flag, and primary vs secondary (later parse errors, or any after a lexical error, are marked as possibly consequential and dimmed). Click to jump, as before. `run_all` fails if any negative test produces an unclassified (`-000`) diagnostic. |
| 2026-10-28 | 5.5 Known gaps | `sizeof(double)` is 8 and struct layout follows; `sizeof` has type `size_t`; bytes above 127 in strings, character constants and library-written strings are negative `char` values. `tests/programs/c_gaps_closed.c` matches clang. Still open, and documented in `docs/supported-c-subset.md`: `sizeof(1.5f)` is 8 (the lexer drops `f`), float arithmetic runs in double precision, `\x` escapes. |
| 2026-10-28 | Phase 5: how it was checked | The app builds; the JSON it reads was decoded by its own model types for a successful build, a failed build and a runtime error. The panels were rendered offscreen from real compiler traces (`Cppify --render-snapshots <trace.json> <dir>`, added for this) and inspected: pipeline groups and derived analyses, problems with codes and primary/secondary, the CFG graph, the engine comparison. **Not checked:** clicking through the live app (your older `appy/Cppify.app` was running with the same bundle identity, so I did not drive the UI), and native controls (menus, pickers, buttons) do not appear in offscreen renders. |
| 2026-10-28 | Phase 5 totals | run_all 960 passed, 1 failed: the new diagnostic-code check itself was wrong (under `pipefail` it took `minic`'s expected exit status 1 for a failure). Fixed and re-run on its own: passes. Clang oracle 124 programs × 6 modes, 0 mismatches; unit 285/285; fuzz 38/0; lexfuzz 300/0. |
| 2026-11-05 | Phases 6–9 written | Native ARM64 back end planned (section 3b). Found while planning: the Cppify fork's `--emit-asm` printed every integer constant as `""` (a STRING_CONST case had been inserted above INT_CONST's `return`). Fixed; run_all 961/0. 6.0 adds the missing test. |
| 2026-11-05 | Phase 6 (native back end) | `--emit-arm64`, `--build-native=OUT`, `--run-native` (`src/backend/arm64.cpp`, `runtime/minic_rt.cpp` → `build/libminicrt.a`). Pointers are slot indices into one arena (`[x28, i, lsl #3]`), so IR pointer arithmetic needs no kinds; float-vs-int is rebuilt from names IRGen now records (`IRFunction::floatNames/ptrNames/returnsFloat`) plus inference for pass-created names. Library calls run the interpreter's own `callBuiltin` over copied-in arrays. Native output equals `--run` on all 125 positive programs under no-opt, classic, balanced and optimized; runtime errors (division, modulo, shift, null) give the same message and exit code; fuzz includes two native configurations. 6.0: `tests/golden/asm` pins `--emit-asm`. **Bugs found on the way:** float arguments overwrote each other (scratch register was `d0`, now `d16`; `tests/programs/native_abi_mix.c` pins it), and functions over 1 MiB of code (sieve_200k's initializer) could not branch to their trap stubs (now re-emitted with far branches when measured too large). **Not done:** bounds checks on native loads/stores (only NULL is checked; the interpreter also reports out-of-bounds), freeing memory (the arena only grows, see the runtime's header). |
| 2026-11-05 | Phase 7 (instruction selection) | 7.1 add/sub/cmp immediates; no zero test for a nonzero constant divisor or an in-range constant shift. 7.2 compare + IF_FALSE fused into `cmp` + `b.cond` when the 0/1 value has no other use. 7.3 store-then-reload of the same slot becomes a move. `madd` was **not** done: a multiply and add are separate quads with a store between them, which only register allocation removes. Static instructions over the positive programs: 20,308 → 19,193 (−5.5%). `scripts/bench_native.py` (new, `bench/native/`, median of 5, outputs checked against clang): collatz_1m 854 → 449 ms (clang -O0 484, -O2 150); matmul_160, sieve_5m, nbody_float and fib_rec_30 unchanged within noise, because they are bound by stack-slot loads and stores. Phase 8 targets that. |
| 2026-11-18 | Phase 8 (register allocation) | 8.1 `liveIntervals()` (new, in `include/arm64.h`) builds one hull interval per local name from `computeLiveVariables` plus `readsOf`/`writesOf`. `tests/unit/test_regalloc.cpp` (4 tests) checks 3 hand-worked functions plus "globals get no interval"; it fails when the live-out extension is removed. 8.2 linear scan per register class; spill the interval that ends last. Every function's spill count is a comment in `--emit-arm64` output. 8.3 values live across a call get callee-saved registers only, saved once in the prologue. New `tests/programs/native_regpressure.c` keeps 14 ints and 11 doubles live across calls, forcing spills, plus 40-deep recursion. It matches clang, and it **fails** when live-across-call values are allowed caller-saved registers. Suite 1115 / 0 (native = `--run` on 131 programs × 3 presets; unit 289; oracle 126 / 0); fuzz 200 seeds → 186 programs, 0 mismatched. Static stack loads/stores over the positive programs: 6,097 → 2,882 (−53%); total instructions 19,193 → 19,154, because each removed `ldr`/`str` becomes a `mov`. **Benchmarks**: Phase 7 and Phase 8 binaries were built side by side and run interleaved, median of 9, optimized preset, same output: fib_rec_30 13.3 → 7.7 ms (1.74×), sieve_5m 129.8 → 100.7 (1.29×), matmul_160 15.0 → 11.8 (1.27×), nbody_float 49.5 → 44.9 (1.10×), collatz_1m 437.6 → 452.7 (0.97×, noise). collatz is bound by two `sdiv` per iteration (`x % 2`, `x / 2`), which no register allocator shortens. *Measurement note:* today's `bench_native.py` run gave clang -O0 matmul 23.7 ms against 12 ms on 5 Nov with no clang change, so absolute times from different days aren't comparable. Only same-session A/B numbers are reported here. |
| 2026-11-19 | Phase 8 follow-ups 8.5–8.7 | 8.5 operand forwarding, 8.6 constant power-of-two `/` and `%` as shifts, 8.7 integer `madd`/`msub` (all in `src/backend/arm64.cpp`). New `tests/programs/native_pow2div.c` (negative dividends, INT_MIN/LLONG_MIN, unsigned, narrow types, `x = x / 2`, `s + a*b`, `c - a*b`) matches clang under all 3 presets. **Front-end bug found on the way:** Sema built an array initializer's element type as `TypeSpec{base, false, -1, ptrDepth}`, dropping `intBits`/`isUnsigned`, so every scalar array initializer was converted to 32-bit `int` (`long long a[] = {5000000000LL}` held 705032704; `unsigned char a[] = {255}` held -1). The interpreter and native code agreed with each other, so only the clang comparison showed it. Fixed in `src/sema/sema.cpp`; `tests/programs/array_init_widths.c` fails on the old compiler and passes on the new one. Suite 1135 / 0 (native = `--run` on 133 programs; unit 289; oracle 128 / 0); fuzz 200 seeds (91119–91318) → 186 programs, 0 mismatched. **Mutation checks:** dropping the signed-division bias is caught by `native_pow2div`; fusing a product that has two reads is caught by `sample_matrix_2d` and `sample_student_records`; computing `%` into its destination before reading the dividend is **not** caught, because a `%` result is always a fresh, short-lived temporary that doesn't spill, so today's IR never aliases them (the code handles the case anyway). **Static counts**, 83 programs with `.expected`, optimized preset (counted differently from the 18 Nov row, so compare within this row only): instructions 19,925 → 16,254 (−18.4%), `mov`/`fmov` 8,936 → 5,316 (−40.5%), `sdiv`/`udiv` 20 → 12, stack `ldr`/`str` 2,005 → 2,005 (forwarding removes register copies, not memory traffic). **Benchmarks** A/B against the Phase 8 compiler, interleaved, median of 9, optimized preset, same output, repeated twice: collatz_1m 487 → 303 ms (1.61×), nbody_float 49.8 → 25.5 (1.95×), matmul_160 14.7 → 11.0 (1.31–1.36×), fib_rec_30 10.4 → 8.7 (1.15–1.25×), sieve_5m 107 → 103 (1.02–1.05×, about noise). **Why nbody moved most:** a microbenchmark of dependent chains on this M1 Pro gave `add` 0.33 ns (1 cycle), `mov` 0.26 ns, `fmov` 0.64 ns (2 cycles, not eliminated), `fadd` 0.95 ns (3 cycles). So every `fmov` in a float dependency chain cost two-thirds of an `fadd`, and nbody went from 27 static `fmov`s to 6. The plan's earlier note that "moves are eliminated at rename" was true only for integers. |
| 2026-11-19 | Phase 9 (integration: 9.1, 9.2) | **9.1** registry: `engine.native` (stage 7), plus stage 8 with `codegen.arm64` and `regalloc.linear-scan`. No allocator choice: there is one allocator. **9.2, compiler:** `--emit-arm64` has `// line N` markers (static count unchanged at 16,254, so no code changed). `--trace-json` carries `arm64`. `--trace-native` adds `engines.native`, built from the trace's own optimized IR and run on the replayed stdin under a 10 s `RLIMIT_CPU`. `--bench-engines` adds `nativeMs` (timed inside the executable, through `MINIC_RT_TIMING`) and `nativeBuildMs`. A `double` main's value in the trace now prints as `--run` prints it. **9.2, app:** an Assembly tab whose line links highlight the editor line; native in Compare ("All 5 agree" on gcd) and in Benchmark (µs below 0.1 ms); a stage-8 chip; `build-app.sh` builds and bundles `libminicrt.a`. All checked by hand in the running app. **The production-compiler card** said the project had no native code generator and compared IR quads with clang's instructions, so on gcd it reported "comparable" (14 quads against clang -O2's 16 instructions). It now counts ARM64 instructions by one rule for both: program code only, without `_minic_entry`. gcd: 54 against clang -O0 31 and -O2 16. Starter program: 29 against 37 and 2. The clang count no longer counts its indented `;` comment lines (gcd -O0: 33 → 31). **Found while integrating:** IRGen's zero-fill stores made one native store per array element, so matmul_160 was 768,214 lines of assembly and took 15.2 s to assemble, past the app's 10 s Run limit. Stores of zero into a just-allocated array are now skipped, because new arena memory is zero and never reused: 211 lines, 0.11 s. `tests/programs/native_zero_init.c` matches clang. Mutants: not ending the run at other quads is caught under every preset; treating -0.0 as zero is caught under the optimized preset, and survives `--no-opt`, where -0.0 is a temporary and never a constant store. **Also found:** `--trace-json` can carry bytes that aren't valid UTF-8 (`c_gaps_closed.c`; the Phase 8 compiler too). The app decodes leniently; Python's strict decoder doesn't. The AST and SSA views centre their text. Neither is fixed. New `scripts/native_trace_check.py` and its `run_all` section: 84 programs, 0 problems (130 across all test folders by hand). Suite 1146 / 0 (native = `--run` on 134 programs; unit 289; oracle 129 / 0); fuzz 200 seeds (91919–92118) → 183 programs, 0 mismatched. README and `docs/supported-c-subset.md` no longer say there is no native code. **9.3** waits for a push; CI's cmake build of `minicrt` and `unit_tests` has never run. |
| 2026-11-26 | Explorer preset | A preset beside Correctness/Balanced/Classic/Optimized that gives every stage the textbook alternatives, one registry flag each (`--list-techniques`); 43 of 43 choices built. **Lexers:** flex, Thompson NFA → subset → Hopcroft (193 states), direct DFA by followpos (204, minimizing to the same 193), all from one 87-rule list. **Parsers:** LALR(1) and canonical LR(1) from Bison's own grammar (334 and 1,606 states, as Bison has); LR(0), SLR(1) and LL(1) refuse with 264, 2 and 10 conflicts. **Recovery:** phrase-level (one-token repairs, yacc's 3-token rule) and 9 error productions; `syn02` 3 errors → 1, `syn04` 4 → 1. **IR views:** triples, indirect triples, DAG. **Data-flow:** worklist, RPO and bit-vector solvers; Cooper–Harvey–Kennedy dominators. **Engines:** a stack VM. **Back end:** naive, Dragon-book descriptors, maximal munch and DP tiling; no/local/usage/graph-colouring allocation. **Stage 4** has no menu; `--dump-scopes` and Views → Scopes show the symbol table's scopes. Every option is checked against the default by `scripts/explorer_check.py` (output, tree or assembly identical), and each check was run against a deliberately broken version of the code to show it can fail. Suite **1,222 / 0** (unit 303; oracle 130 / 0); fuzz 200 seeds (92519–92718, now with 4 Explorer configurations) → 185 programs, 0 mismatched. **Found on the way:** DP tiling is optimal only within a tree: on `a*8 + (b<<2) + c*a` its tiles save an instruction, but one more value lives at once, so a callee-saved register is saved and restored and DP ends 1 instruction behind munch (selection before allocation can't see register pressure). `registry.json` went stale once (a flip without regenerating); `run_all` caught it. Everything is uncommitted, by request. Details: `2026-11-26_STATUS.md`, `2026-11-26_EXPLORER_PROGRESS.md`. |
| 2026-12-08 | Phase A (stabilisation, master roadmap 7 Dec) | **10.2 native memory release**, on by default (`--no-native-release` for A/B): a whole-program escape analysis (`releasingFunctions` in `src/backend/arm64.cpp`) picks functions that leave nothing they allocate reachable; they save `minic_top` on entry and restore it at return. Runtime: exported `minic_top`, lazy trimming of the allocation map, zeroing of reused slots, test-only `MINIC_RT_ARENA_SLOTS` cap. 14 programs in `tests/native_memory/` (a new run_all section) under a 1M-slot cap; 7 of 7 rule mutations caught. Peak memory 557.7 MB → 38.5 MB on 100,000 calls with `int buf[1000]`; the benchmarks emit byte-identical ARM64 either way. **CMake was broken:** 8 sources missing from `minic` and `unit_tests` (link errors); fixed, `ctest` 4/4. **Non-UTF-8 output** (noted under Phase 9, unfixed until now): JSON strings write malformed bytes as `�`, with a unit test. **App:** the clang comparison detects a missing toolchain (`xcode-select -p` plus the directory) instead of blaming the program; 7 XCTest contract tests (`Cppify/Tests`). Suite 1,264 / 0. Not pushed; 9.3 CI still waits. |
