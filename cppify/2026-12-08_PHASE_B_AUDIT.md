# Phase B — audit (read-only), 8 Dec 2026

Plan: `CPPIFY_UPDATED_MASTER_ROADMAP_2026-12-07.md` §14 Phase B. Its four deliverables are below.
No compiler source was changed for this phase. The only new code is a scratch harness, kept outside the repo.
Line numbers are for the tree as of 8 Dec. Design sections are **proposals**, not decisions.

---

## 1. Architecture audit: where execution state lives

There are two interpreters a "Dry Run" view could observe. The VMs (`src/vm/vm.cpp`, `stack_vm.cpp`) mirror the quad interpreter opcode for opcode, so they add nothing new here.

### AST interpreter: `src/astinterp/ast_interp.cpp`

| Concern | Where | Notes |
|---|---|---|
| Entry | `AstInterp::run` :69 | |
| Statement dispatch | `AstInterp::exec(Stmt&)` :531 | Returns a `Flow` enum (normal / break / continue / return / goto). |
| Calls | `callFunction` :130 | Swaps the whole `scopes_` vector per call. A call stack is therefore implicit: it lives in C++ recursion and is not a data structure. |
| Locals | `scopes_`: a vector of name→Binding maps | Statics are kept separately in `statics_`. |
| goto | `seeking_` mode (:483–532) | Re-enters blocks and *skips* statements until the label is found. Statements visited while seeking were **not executed**. |
| Source positions | `Node` has `line`/`col` | Every statement and expression has a location, so no coverage gap exists here. |

### Quad interpreter: `src/interp/interp.cpp`

| Concern | Where | Notes |
|---|---|---|
| Entry | `Interp::run` :782 | Runs `globalInit` first (:792). |
| Main loop | `execCode` :596 | Counts `instructionsExecuted`. Rebuilds `labelMap` on **every call**, which is a cost per function call. It is not hit per instruction. |
| Frame | `unordered_map<string, Value>`, one per call | Temporaries and source variables share this map. Source names are the `baseName` with the `#n` suffix removed. |
| Calls / returns | `CALL` :730, `RET` :761 | Arguments are staged in `pendingParams_`. |
| Values | `Value` (`include/interp.h:29`) | INT / FLOAT / STRING / ARRAY. An ARRAY is a `shared_ptr<vector<Value>>` plus an element offset, so a pointer is an (array, offset) pair. |
| Output | `callBuiltin` writes straight to `std::cout` | printf :378, putchar :411, … |
| Errors | `RuntimeError`, `ProgramExit` exceptions | |

### Shared I/O plumbing: `src/main.cpp`

- `captureRun` redirects the `rdbuf` of `cout` and `cin`. It does **not** capture stderr.
- `--metrics` (`printMetrics` :826) and `--trace-json` read *all* of stdin first, then replay it to each run.
  - **Consequence found today:** run from a terminal, either one blocks until Ctrl-D.
  - `scripts/run_all.sh` calls `--metrics` without `< /dev/null` at lines 377, 386 and 442.
  - So a run_all started in an interactive terminal stops at "SSA passes do what their classic counterparts cannot" and waits forever.
  - Confirmed on the user's run (pid 59759): `sample` shows it in `printMetrics → __read_nocancel` with stdin on `/dev/ttys001`, using 0% CPU.
  - A non-interactive run never hits this, because stdin gets EOF there. That is why my background run passed (1,264 / 0).

---

## 2. Execution event contract (proposal)

One JSON object per event. Every event has `seq`, a strictly increasing integer starting at 0. A consumer can therefore detect gaps and order events without timestamps.

| `kind` | Extra fields | Emitted when |
|---|---|---|
| `run_start` | `engine` ("ast" or "quad"), `entry` | Before global initialisation |
| `step` | `line`, `col` (AST only), `func`, `depth` | A statement starts **executing**. No event is emitted while seeking. |
| `branch` | `line`, `taken` (bool) | An if / loop / switch condition is decided |
| `call` | `func`, `args` (values), `depth` | After the arguments are bound |
| `return` | `func`, `value` or null, `depth` | Before the frame is popped |
| `assign` | `name`, `value`, `line` | Source-named variables only. Temporaries are hidden. |
| `output` | `bytes` (escaped like the trace JSON, i.e. valid UTF-8) | Each write to stdout |
| `error` | `message`, `line` | A `RuntimeError` is thrown |
| `end` | `exit_code`, `instructions` | A normal finish or `ProgramExit` |

Value encoding:

- Reuse `Value`: an int or float becomes a JSON number, a string becomes a JSON string.
- An array or pointer becomes `{"array": <id>, "off": n}`. The `id` is stable for the life of the run, assigned the first time that `shared_ptr` is seen. Two pointers into one array therefore show the same id.

Invariants a test can check:

- `call`/`return` events nest properly.
- `depth` matches the nesting.
- The concatenated `output` bytes equal what `--run` prints.
- The last event is `end` or `error`.

---

## 3. Source-location coverage report (measured)

**Harness:** `/private/tmp/claude-501/s/681519241833/scratchpad/phaseB/srcline_coverage.cpp`.

- It does `#define main minic_real_main` and then `#include "main.cpp"`, so it reuses the real `checkedParse`, `applyOptimization` and `presetPipeline`.
- It ran over 214 programs (`tests/programs`, `tests/ssa` and the other test directories).
- For each program and pipeline, it counted the quads with `srcLine <= 0`.

| Pipeline | Quads | Without a line | Share |
|---|---:|---:|---:|
| IRGen only | 7,818 | 0 | 0% |
| Classic preset | 6,602 | 50 (ADD 25, COPY 24, MUL 1) | 0.76% |
| Optimized preset | 6,183 | 315 (all COPY) | 5.09% |

Sources:

- **`src/opt/strength_reduction.cpp:186,190`:** the preheader `init` (MUL) and the `bump` (ADD) are built without copying `srcLine` from the update quad. These are the 25 ADDs and 1 MUL in the classic preset.
  - Fix (proposal): give both the `srcLine` of `updateIdx`.
- **`src/ssa/ssa.cpp` ~:223–233 (out-of-SSA):** the per-predecessor phi `COPY`s and the header `COPY` have no `srcLine`. That accounts for all 315 in the optimized preset.
  - Fix (proposal): for predecessor copies, use the line of the predecessor's terminator; for the header copy, use the line of the block's first real quad.
- **The 24 COPYs in the classic preset:** their creator is **not yet pinned down**. Settling it needs a run of the harness with the pass that introduced each quad recorded.

Why it matters: a stepping view maps each quad to a line. An unlabelled quad either makes the highlighted line jump or forces "no line" frames. The AST interpreter has no such gap.

---

## 4. Instrumentation design (proposal)

1. **Observer interface:** a nullable `ExecObserver*` on each interpreter, with one virtual method per event kind.
   - With no observer, the cost is one null check per statement or quad.
   - That cost must be **measured in Phase C** with the existing benchmarks before this is accepted. It is not measured yet.
2. **The AST interpreter first** for the Dry Run MVP:
   - it has exact line and column for everything;
   - its variables already carry source names;
   - goto is the only special case: suppress `step` while `seeking_`.
3. **Output:** a tee `streambuf` installed over `cout`, which forwards bytes and emits `output` events. This keeps `callBuiltin` unchanged and catches every printing builtin at once.
4. **Quad interpreter second**, once the two srcLine gaps above are fixed.
   - Hide temporaries (any name without a source `baseName`).
   - Build `labelMap` once per function rather than once per call, if Phase C shows it matters.
5. **Cap:** a maximum event count, after which `end` is emitted with `truncated: true`. This stops infinite loops from producing unbounded traces.

## Open items

- Who creates the 24 unlabelled COPYs in the classic preset.
- The observer's overhead (Phase C).
- The stdin bug in run_all.sh (§1). Fix: add `< /dev/null` at lines 377, 386 and 442. This is a three-character change per line, **not applied**, because the user's run was still using the file.
