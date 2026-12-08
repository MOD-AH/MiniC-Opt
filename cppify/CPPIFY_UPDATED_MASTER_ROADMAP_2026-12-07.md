# Cppify / MiniC-Opt — Updated Master Status, Product Plan and Development Roadmap

**Document date:** 7 December 2026  
**Project:** MiniC-Opt / Cppify  
**Application platform:** macOS, SwiftUI  
**Compiler implementation:** MiniCCore (C/C++ compiler project and native ARM64 backend)  
**Planning direction:** Preserve the existing compiler architecture and completed work; prioritise stability, execution observability, visual learning and product usability.

> **Status and evidence note**  
> The current implementation facts in this document are taken from the supplied `2026-12-07_EVERYTHING_SO_FAR.md` status document. The original project status says the latest real-tree test run was **1,249 passed, 0 failed**. This roadmap does not claim that any proposed feature below has already been implemented. All new architecture, UI and roadmap items are recommendations until they are implemented and verified in the repository.

---

# Contents

1. [Executive direction](#1-executive-direction)
2. [Project principles and protected boundaries](#2-project-principles-and-protected-boundaries)
3. [Verified project baseline](#3-verified-project-baseline)
4. [Completed compiler and application work](#4-completed-compiler-and-application-work)
5. [Current gaps and unfinished work](#5-current-gaps-and-unfinished-work)
6. [Product direction and application organisation](#6-product-direction-and-application-organisation)
7. [New major module: Dry Run](#7-new-major-module-dry-run)
8. [Dry Run technical architecture](#8-dry-run-technical-architecture)
9. [Compiler visualisation improvements](#9-compiler-visualisation-improvements)
10. [Memory inspection and runtime visibility](#10-memory-inspection-and-runtime-visibility)
11. [Debugging and execution controls](#11-debugging-and-execution-controls)
12. [Performance and optimisation insights](#12-performance-and-optimisation-insights)
13. [What to keep, simplify, defer or remove from the immediate plan](#13-what-to-keep-simplify-defer-or-remove-from-the-immediate-plan)
14. [Updated implementation roadmap](#14-updated-implementation-roadmap)
15. [Dependencies and sequencing](#15-dependencies-and-sequencing)
16. [Testing and acceptance strategy](#16-testing-and-acceptance-strategy)
17. [Risks and safeguards](#17-risks-and-safeguards)
18. [Suggested application navigation and user workflows](#18-suggested-application-navigation-and-user-workflows)
19. [Suggested data contracts](#19-suggested-data-contracts)
20. [Coding-assistant implementation prompts](#20-coding-assistant-implementation-prompts)
21. [Immediate next-session checklist](#21-immediate-next-session-checklist)
22. [Definition of done for the next major release](#22-definition-of-done-for-the-next-major-release)
23. [Source basis and assumptions](#23-source-basis-and-assumptions)

---

# 1. Executive direction

## 1.1 The recommended next direction

Cppify already contains a substantial compiler pipeline, several front-end alternatives, several execution engines, optimisation passes, a native ARM64 backend, register allocation, test infrastructure, and a SwiftUI application that exposes a number of compiler stages.

The next major step should **not** be to keep adding compiler algorithms simply to increase the number of available techniques. The stronger direction is to make the work already completed easier to inspect, understand, debug, compare and demonstrate.

The recommended next release should be built around three product pillars:

1. **Understand compilation** — inspect the stages from source code through tokens, syntax, semantic analysis, IR, optimisations and native assembly.
2. **Understand execution** — run a program step by step, inspect the state of variables and memory, follow control flow, and examine function calls through a new Dry Run workspace.
3. **Understand performance** — compare engines and presets using measured compilation time, execution time, generated instruction counts and memory information where available.

The most important new feature is the **Dry Run workspace**. It should be a dedicated top-level area rather than another small panel inside the existing Pipeline view.

## 1.2 Product positioning

Cppify should remain a compiler development and learning environment, not become a collection of unrelated utilities. Its differentiator should be that users can move from a C source program to its compiler representation, see transformations, execute it interactively, inspect runtime state, and understand the generated native code in one coherent application.

The recommended product experience is:

```text
Write C code
    ↓
Compile and inspect stages
    ↓
Understand the IR and optimisations
    ↓
Dry Run the program
    ↓
Inspect variables, memory, calls and control flow
    ↓
Compare execution engines and generated code
    ↓
Review measured performance
```

## 1.3 What must not happen

- Do not replace the existing compiler architecture with a new architecture solely to support the new interface.
- Do not rewrite working compiler stages when a small instrumentation interface can expose the required information.
- Do not remove the Explorer alternatives because they are advanced; organise them separately from the normal workflow.
- Do not expose every compiler option in the default user interface.
- Do not build native instruction-level debugging as the first Dry Run milestone.
- Do not claim that a table is showing live runtime state when it is actually reconstructing information from printed compiler output or static analysis.
- Do not trade compiler correctness or test reliability for visual features.

---

# 2. Project principles and protected boundaries

These principles should guide every implementation task.

## 2.1 Preserve the root compiler

The source status document identifies two separate areas:

- The repository-root compiler (`src/`, `include/`, `tests/`, `scripts/`, `docs/`) is the graded course compiler and was untouched after 30 October 2026.
- Newer work is located under `cppify/MiniCCore` and `cppify/Cppify`.

**Rule:** keep the root compiler protected. New product work should be performed under the Cppify/MiniCCore area unless a specific, justified shared change is required and explicitly reviewed.

## 2.2 Preserve completed behaviour

Before changing a compiler stage:

1. Identify the existing implementation and all callers.
2. Identify the tests that cover it.
3. Record current output and behaviour.
4. Add or update tests before refactoring.
5. Keep old and new paths comparable until the replacement is proven.
6. Avoid unrelated refactoring in the same change.

## 2.3 Preserve deterministic compiler semantics

A visual feature must observe execution; it must not alter program meaning. Instrumented execution and normal execution should produce the same observable program output, exit status and relevant runtime behaviour.

## 2.4 Separate compiler responsibilities from UI responsibilities

- MiniCCore should produce compiler and execution information.
- The trace layer should store and interpret execution events.
- SwiftUI should present that information and manage user interaction.

The SwiftUI layer should not parse terminal output to infer variables, branches or memory changes.

## 2.5 Avoid unnecessary animation and UI instability

The status document records a SwiftUI/AppKit crash associated with a perpetual background animation that repeatedly requested frames while a menu was open. That issue was fixed by making the background move only when compiler state changed and making menu glass non-interactive.

**Rule:** do not introduce perpetual decorative animations. Use short, state-driven transitions only when they improve comprehension. Menus and popovers must remain responsive under compiler load.

## 2.6 Keep advanced features discoverable but optional

Normal workflows should remain approachable. Advanced algorithms, alternative parser configurations, VM internals and detailed optimisation choices should remain available in an Advanced or Explorer area rather than crowding the default interface.

---

# 3. Verified project baseline

This section records the status in the supplied 7 December 2026 document. It is a snapshot, not a claim that the repository has been rechecked after that document was written.

## 3.1 Current status snapshot

| Area | Status in the supplied document | Notes |
|---|---|---|
| GitHub repository `MOD-AH/MiniC-Opt` | Last pushed 30 October 2026 | v1.0 was published; changes from 5 November onward are local and uncommitted by request. |
| Repository-root compiler | Protected / untouched after 30 October | Contains the graded course compiler. |
| `cppify/MiniCCore` | Active newer compiler fork | New compiler/backend work is kept here. |
| `cppify/Cppify` | Active macOS SwiftUI application | App UI and compiler integration live here. |
| Latest full real-tree test run | **1,249 passed, 0 failed** | Run completed after 3 December work; log timestamp in source document was 4 December 2026 at 02:37. |
| Existing app bundle | Contains the 26 November compiler | Does not yet contain the 3 December backend work according to the source document. |
| Native memory reclamation (10.2) | Design note and first failing test only | Not implemented. |
| Native string/library functions (10.3) | Not started | Measure call cost first. |
| CI check (9.3) | Waiting for a push | The relevant changes have not yet been pushed. |

## 3.2 Important immediate build discrepancy

The status file says that the Cppify.app bundle was rebuilt on 26 November at 21:28 and therefore does not include the 3 December backend changes.

To refresh the application according to the recorded workflow:

```bash
# Quit Cppify first.
cd cppify
bash build-app.sh
```

After rebuilding, launch the new app and verify the build is using the expected MiniCCore changes. Do not assume that a successful compiler test run automatically updates an already-built application bundle.

## 3.3 Test baseline

The latest recorded real-tree test result is:

```text
1,249 passed
0 failed
exit code 0
```

The recorded Clang oracle result is:

```text
132 match
0 mismatch
1 excluded (argument evaluation order test)
```

The fuzz run recorded in the document is:

```text
187 generated programs
0 mismatched
seed: 93119
```

Keep these values as the baseline snapshot until the tests are rerun. When a new run produces a different count, update the status record with the command, date, result and log path rather than silently changing the old result.

## 3.4 Existing local change state

The source document reports:

- 51 modified files under `cppify/`.
- 58 new entries under `cppify/`.
- Changes after 30 October are not pushed.
- Commit group suggestions are listed in Section 3.5.

Before making new changes, capture the actual current Git state. Do not assume the counts remain unchanged.

Suggested commit grouping from the status document:

1. Phases 6–9.
2. Semantic-analysis array-initialiser fix.
3. Explorer preset.
4. 26 November evening application and compiler items.

The 3 December ARM64 backend change is in a file described as new since the last commit and should be grouped carefully with the backend work or split only if that can be done safely.

---

# 4. Completed compiler and application work

This section preserves the important completed work from the source status file so the new roadmap does not accidentally duplicate it.

## 4.1 Roadmap Phases 0–5 — completed and pushed by 30 October

### Phase 0 — Correctness floor

Recorded completed work:

- C integer widths: `char` 8-bit, `short` 16-bit, `int` 32-bit and `long` 64-bit, with wrapping intended to match Clang.
- Clang oracle compares positive test-program output and exit code with Clang.
- Parse faults report one primary error.
- CI was added.
- `docs/supported-c-subset.md` documents the supported C subset.

### Phase 1 — Pipeline infrastructure

Recorded completed work:

- IR verifier.
- Cached `AnalysisManager`.
- Technique registry in `registry.json`.
- `minic --list-techniques`.
- Presets and `--config`.
- Per-stage timing in the compiler trace.

### Phase 2 — Optimising back half

Recorded completed work:

- SSA construction using the Cytron method and out-of-SSA.
- SCCP.
- GVN.
- SSA dead-code elimination.
- Basic alias analysis.
- LICM and strength reduction on SSA.
- Benchmark protocol.

### Phase 3 — Independent execution engines

Recorded completed work:

- AST reference interpreter.
- Register bytecode VM.

These independent engines help prevent a shared IR-generation/interpreter defect from making two implementations agree incorrectly.

### Phase 4 — Front-end alternatives

Recorded completed work:

- re2c DFA lexer.
- Bison LALR(1) parser.
- Alternative front ends produce the same AST and are checked token by token and tree by tree.

### Phase 5 — Application

Recorded completed work:

- Pipeline tab.
- Tokens, AST, CFG, SSA, Compare and Benchmark views.
- Build states.
- Stable error codes and click-to-jump.
- `sizeof` and `char` fixes.

## 4.2 Phases 6–9 — ARM64 backend and integration

### Phase 6 — Correct native code

The status document records:

- `--emit-arm64`, `--build-native=OUT` and `--run-native`.
- ARM64 implementation in `src/backend/arm64.cpp`, `include/arm64.h` and `runtime/minic_rt.cpp` within the relevant compiler tree.
- Initial value placement in fixed frame offsets.
- Pointers represented as slot indices into a memory-mapped arena, with its base held in `x28`, to align native pointer behaviour with interpreter behaviour.
- Library calls bridged through `_minic_rt_call` to interpreter built-ins.
- Integer widths, control flow, calls, Apple variadic argument rules, arrays, globals and floating-point values covered.
- Native output compared with `--run` over 125 programs and four presets.
- Fuzzer gained native configurations.
- A golden assembly test catches output regressions.

### Phase 7 — Instruction selection

Recorded completed work:

- Immediate operands.
- Compare fused with branch.
- Peephole optimisation for a store followed by reload of the same slot.
- Constant divisor and shift-count trap handling.
- Native benchmark script and benchmark programs.

The source document reports `collatz` improving from 854 ms to 449 ms in the recorded comparison. Other listed programs were memory-bound and unchanged in that measurement.

### Phase 8 — Register allocation

Recorded completed work:

- `liveIntervals()` uses existing liveness analysis.
- Linear scan, one allocator per register class.
- Values live across calls use callee-saved registers.
- Unit and native register-pressure tests.

The status document reports same-session speedups versus Phase 7 for selected benchmarks: fib 1.74×, sieve and matmul approximately 1.28×, and nbody 1.10×.

### Phases 8.5–8.7

Recorded completed work:

- Forward operands rather than copying them.
- Power-of-two constant division and modulo transformations.
- Integer `madd`/`msub` generation.

The status document reports instruction count reduced by 18.4% and moves reduced by 40.5% in the recorded static comparison. These are historical measurements, not guaranteed current performance claims.

### Phase 9 — Integration

Recorded completed work:

- Registry entries for the native engine and ARM64 code-generation/register-allocation stages.
- Assembly line markers.
- Assembly included in trace JSON.
- `--trace-native`.
- `nativeMs` in `--bench-engines`.
- App Assembly tab, native Compare column, native Benchmark row and stage-8 chip.
- `build-app.sh` bundles `libminicrt.a`.

The source document reports a 1,146-pass, 0-failure test run at the time of Phase 9 completion and 183 fuzz programs with no mismatch. These are historical milestones superseded by the later 1,249-pass run.

## 4.3 Explorer preset — 26 November

The Explorer preset exposes textbook alternatives for compiler stages. Its design rule is that a choice changes how a stage works, not what the program means.

| Stage | Recorded alternatives |
|---|---|
| Lexer | re2c, hand-written, flex, Thompson NFA → subset construction → Hopcroft, direct DFA (followpos) |
| Parser | hand-written, Bison, LALR(1), canonical LR(1), LR(0), SLR(1), LL(1) |
| Error recovery | panic mode, phrase-level, error productions, Bison error rules, first error only |
| IR view | quadruples, triples, indirect triples, DAG per block, SSA |
| Scopes | `--dump-scopes` and Views → Scopes |
| Data-flow solver | round-robin, worklist, reverse postorder, bit vectors |
| Dominators | iterative, Cooper–Harvey–Kennedy |
| Execution | quad interpreter, register VM, AST interpreter, stack VM, native |
| Code generation | standard, naive, Dragon book, maximal munch, DP tiling |
| Register allocation | linear scan, none, local, usage counts, graph colouring |

The status document states that some parser alternatives reject the MiniC grammar and display their conflicts rather than silently accepting it. It also records equivalence checks across options and deliberate mutation tests that demonstrate the checks can detect broken implementations.

**Recommendation:** retain Explorer. It is a strong educational and experimental feature. Present it as an advanced workspace so the default workflow is not overwhelmed by dozens of alternatives.

## 4.4 Other recorded application and compiler additions

The source document records these items as completed by 26 November:

- Save prompts with Save / Don't Save / Cancel.
- Failed-save alerts.
- Find and replace.
- Open Recent, up to 10 files.
- Preset and Explorer choices remembered across launches.
- Pipeline-stage status dots and access to stage output.
- Stop command for compilation and program execution.
- CFG predecessor/successor highlighting.
- IR def-use navigation.
- Compare presets using IR size and executed instructions.
- Registers tab showing live intervals and allocation.
- Source-to-assembly cursor mapping.
- Native array bounds checks behind `--native-checks`.
- DSE implementation not included in a default preset.
- Architecture and app-guide documentation.

## 4.5 3 December backend work

Recorded work includes:

- Fuzz rerun: 187 generated programs, zero mismatches.
- Direct call arguments in argument registers where safe.
- Queuing arguments in frame slots where nested calls or mutations require it.
- Tests for computed/nested arguments, many mixed parameters, branches in arguments, struct copies, recursion and register pressure.
- Mutation checks that caught deliberate defects.
- Constant immediate shift counts emitted as ARM64 immediate shifts for the standard and Dragon selectors.
- Native benchmarks measured in the same session; most listed benchmark results were unchanged within approximately ±2%, while a 50-million-call microbenchmark improved by 11%.
- Native memory reclamation design note and first failing test for item 10.2.

The 10.2 design uses whole-program escape analysis with function properties such as `returnsNew`, `storesArgs` and `persists`, and proposes arena-top save/restore for functions that do not let new allocations escape.

**Important:** the memory-reclamation implementation is not complete in the recorded status. The capped native-arena run remains an acceptance condition.

---

# 5. Current gaps and unfinished work

The following are explicitly recorded as unfinished or outstanding in the source status.

## 5.1 Compiler/runtime items

| Item | Recorded state | Next action |
|---|---|---|
| 10.2 native memory reclamation | Design note and first failing test | Implement escape analysis and arena save/restore; pass capped run. |
| 10.3 native `strlen` / `memcpy` / `printf %d` | Not started | Measure library-call cost first; implement only with measured justification. |
| Trace JSON non-UTF-8 handling | Known gap | Preserve arbitrary output bytes safely and define display/export encoding behaviour. |
| 9.3 CI | Waiting for a push | Push the intended changes and verify CI. |
| CMake build for `minicrt` and `unit_tests` | Not run anywhere according to the source document | Add a reliable build/test path and validate it on the intended environment. |
| x86-64 backend, 9.4 | Optional and not started | Defer. |
| `inline`, `loop-unroll`, `vectorize` | Not built | Defer until there is a measured need and sufficient correctness/performance test coverage. |

## 5.2 Application items

| Item | Recorded state | Recommended priority |
|---|---|---|
| Assembly copy/save/jump-to/line numbers | Missing pieces | Medium |
| Benchmark min/max and Clang table | Missing | Medium |
| Open Folder | Missing | Medium |
| Bracket matching | Missing | Medium |
| XCTest contract tests | Missing | High |
| Missing toolchain detection | Untested path | High |
| Interactive execution trace | Not documented as a complete feature | Highest new product priority |
| Variable-state history | Not documented as a complete feature | Highest new product priority |
| Memory inspector | Not documented as a complete feature | High after Dry Run foundation |
| Breakpoints and reverse stepping | Not documented as a complete feature | High after trace foundation |

---

# 6. Product direction and application organisation

## 6.1 Recommended top-level workspaces

Keep the main navigation focused on a small number of workflows:

1. **Editor** — source editing, files, diagnostics and compilation actions.
2. **Pipeline** — compiler stages and their outputs.
3. **Dry Run** — interactive execution and runtime inspection.
4. **Performance** — benchmark results and compiler comparisons.
5. **Explorer** — advanced compiler alternatives and educational experiments.

This is a proposed information architecture. It should be mapped onto the current SwiftUI navigation structure instead of replacing the whole app shell unnecessarily.

## 6.2 Keep the existing specialised views

The existing Tokens, AST, CFG, SSA, Assembly, Registers, Compare, Benchmark and Scopes views should not be discarded. Some can remain pipeline-stage destinations, while others can be accessible from a unified inspector or workspace navigation.

The key change is organisation:

- Normal users should see the main compiler journey and execution workflow.
- Advanced users should be able to open detailed compiler techniques and configuration.
- Dry Run should have its own layout and execution controls.

## 6.3 Suggested default and advanced settings

| Normal workflow | Advanced / Explorer workflow |
|---|---|
| Correctness, Balanced, Classic and Optimized presets | Individual lexer/parser alternatives |
| Source-level Dry Run | Quad-level and VM-level stepping |
| Common diagnostics | Detailed semantic and IR diagnostics |
| Standard assembly display | Instruction selector and register allocator alternatives |
| Summary benchmark | Per-engine, per-preset and detailed timing analysis |

Do not remove the advanced configurations from the compiler simply because they are not visible by default.

---

# 7. New major module: Dry Run

## 7.1 Purpose

Dry Run should let a user observe how a compiled program executes instead of seeing only its final output. It should show the current source position, execution operation, variable values, memory changes, function calls, control-flow decisions and program output.

It must be a separate workspace and must not merely duplicate the Assembly tab or Pipeline output.

## 7.2 Initial supported execution modes

Provide two clearly labelled initial modes:

### Source-level mode

- Use the AST interpreter as the initial source-oriented execution engine.
- Advance by source statement or a well-defined source execution unit.
- Highlight the relevant source location.
- Show variables and scope changes.
- Show function entry and return.

### IR-level mode

- Use the quad interpreter as the initial compiler-oriented execution engine.
- Advance by one IR instruction.
- Show the current basic block and instruction.
- Show operands and results.
- Show control-flow changes.

Do not call both modes simply "Step" without a visible mode indicator. A single source statement can correspond to multiple IR instructions; this distinction must be clear.

## 7.3 Initial user experience

A recommended Dry Run screen:

```text
┌─────────────────────────────────────────────────────────────────────────┐
│ Dry Run     Engine: AST Interpreter       Mode: Source-level   Paused   │
├─────────────────────────────────────────────────────────────────────────┤
│ Reset   Previous   Play/Pause   Step Back   Step Forward   Step Into    │
│ Step Over   Step Out   Speed   Breakpoints   Execution options          │
├───────────────────────────────┬─────────────────────────────────────────┤
│ SOURCE EDITOR                 │ EXECUTION TRACE                         │
│                               │ Step | Line | Operation | Inputs | Result│
│ int a = 10;                   │   1  |  2   | Assign    | 10     | 10   │
│ int b = 20;                   │   2  |  3   | Assign    | 20     | 20   │
│ int c = a + b;  ← current     │   3  |  4   | Add       | 10,20  | 30   │
│ c = c * 2;                    │                                         │
│ return c;                     │                                         │
├───────────────────────────────┴─────────────────────────────────────────┤
│ INSPECTOR: Variables | Memory | Call Stack | Control Flow | Output      │
│ Variable | Type | Scope | Previous Value | Current Value | Changed At   │
└─────────────────────────────────────────────────────────────────────────┘
```

This is a layout proposal, not an existing screenshot or a commitment to exact pixel dimensions.

## 7.4 Main interface regions

### A. Header and execution identity

Display:

- Workspace title: Dry Run.
- Selected execution engine.
- Execution granularity: Source-level or IR-level.
- Program state: Ready, Running, Paused, Completed, Failed or Stopped.
- Current step and total recorded steps, when known.
- Trace-limit indicator if the trace is truncated.

### B. Execution toolbar

Controls:

| Control | Meaning | Required behaviour |
|---|---|---|
| Run | Start or resume | Execute until completion, pause, breakpoint or configured limit. |
| Pause | Suspend playback | Stop advancing after the current safe execution boundary. |
| Step Forward | Advance one unit | Advance one source unit in source mode or one IR instruction in IR mode. |
| Step Backward | Inspect previous state | Move to the prior recorded state without re-executing user code. |
| Step Into | Enter a function | Enter the called function when the current operation invokes one. |
| Step Over | Avoid entering a function | Complete the current source statement/call boundary and stop at the next relevant source unit. |
| Step Out | Leave current function | Continue until the current function returns. |
| Restart | Reinitialise execution | Clear the old trace/state and restart from the initial program state. |
| Speed | Playback speed | Change automatic playback delay only; it must not change execution semantics. |
| Breakpoint | Pause at a location | Stop before or at the configured source location according to a documented rule. |

Controls must be disabled or adapted when an action is not meaningful. For example, Step Out is unavailable when no user function frame is active.

### C. Source editor

Requirements:

- Highlight the active source line.
- Distinguish the current execution line from breakpoint lines and diagnostic lines.
- Preserve the user's normal editor behaviour where possible.
- Allow a user to set and remove breakpoints from the gutter.
- If one source line maps to several IR instructions, show the current instruction separately from the source-line highlight.
- If no source location is available, show that explicitly rather than highlighting an unrelated line.

### D. Execution trace table

This is the central Dry Run table and should be the default selected table.

Required columns:

| Column | Description |
|---|---|
| Step | Monotonic event sequence number. |
| Source line | Source line and optionally column. |
| Function | Function active when the event occurred. |
| Instruction / operation | Assignment, arithmetic operation, branch, call, return, load, store and other supported operations. |
| Inputs / operands | Values consumed by the operation. |
| Result | Value produced, if any. |
| State change | Concise summary of variable or memory changes. |
| Control-flow result | Branch target, function transition or next block when relevant. |

Recommended behaviour:

- Selecting a row selects that execution state.
- The source editor highlights the associated location.
- The Variables and Memory inspectors show the state after the selected event.
- The row should distinguish current, previous and future events when browsing history.
- Users should be able to filter by function, source line and event category.
- Large traces should be virtualised or paginated; do not render thousands of complex rows at once.

### E. Inspector tabs

The inspector should use separate tabs or a compact segmented navigation. Do not place all large tables on screen simultaneously.

Initial tabs:

1. Variables
2. Memory
3. Call Stack
4. Control Flow
5. Output
6. Registers / VM (only when relevant to the selected engine)

Detailed table schemas are specified in Section 7.5.

## 7.5 Required Dry Run table views

### Table 1 — Execution Trace

| Field | Purpose |
|---|---|
| Step ID | Unique event sequence. |
| Source location | File, line and column where known. |
| Function | Active function. |
| Execution engine | AST, quad interpreter, register VM, stack VM or native mode as supported. |
| Instruction ID | Stable identity for the executing instruction where available. |
| Operation | Human-readable operation category. |
| Operands | Values read by the operation. |
| Result | Value produced by the operation. |
| State delta | Variables or memory locations changed. |
| Branch / transition | Branch decision, call, return or next basic block. |
| Duration | Optional measured event duration; omit if not reliably measured. |

### Table 2 — Variables

Recommended columns:

| Column | Description |
|---|---|
| Variable | Identifier or debugger display name. |
| Type | C type as represented by semantic analysis/runtime. |
| Scope | Local, parameter, global or other supported scope. |
| Function / frame | Owning function activation. |
| Previous value | Value before the selected event, if known. |
| Current value | Value after the selected event. |
| Storage | Stack slot, global location, arena slot or other known storage category. |
| Changed at | Latest event that changed the value. |
| Availability | Available, out of scope, uninitialised, optimised out or unavailable where applicable. |

Requirements:

- Distinguish variables with the same name in different scopes.
- Distinguish a variable's declared type from its runtime storage representation.
- Do not fabricate a value for a variable that is out of scope or no longer represented.
- Uninitialised and unavailable values must have explicit states rather than being displayed as zero.
- Global and local variables must be distinguishable.

### Table 3 — Memory

Recommended columns:

| Column | Description |
|---|---|
| Object / location | Array, scalar storage, allocation or logical address. |
| Logical address / offset | Compiler/runtime logical location where exposed. |
| Native address | Show only when a real native address is available and safe to expose. |
| Type | Element or object type where known. |
| Size | Number of bytes or slots, with units. |
| Value | Current value or summary. |
| Allocation kind | Stack, global, arena or other supported category. |
| Allocation event | Event that created the object, where known. |
| Lifetime / status | Active, released, out of scope or unknown. |
| Referenced by | Pointer/reference relationships where they can be established. |

Important representation rule:

The documented native implementation uses pointer slot indices into a memory-mapped arena. The UI must not label a logical slot index as a real machine pointer. Logical offsets and native addresses must be distinct fields and labels.

### Table 4 — Registers / VM

This tab is engine-specific.

For a virtual-register or register-machine view, recommended columns:

| Column | Description |
|---|---|
| Register | Virtual or physical register name. |
| Current value | Value at selected execution state, if runtime information exists. |
| Defined by | Instruction or operation that produced the value. |
| Live range | Static allocation range, if showing allocation information. |
| Register class | Integer, floating point or other supported class. |
| Status | Active, unused, spilled, unavailable or not applicable. |

Do not mix static register-allocation information with live native CPU register values. Label them separately. A static Registers view can reuse existing allocator output; a live VM-register view requires runtime instrumentation.

### Table 5 — Call Stack

Recommended columns:

| Column | Description |
|---|---|
| Depth | Stack depth, with a clear top-of-stack convention. |
| Function | Active function name. |
| Arguments | Argument names and values where available. |
| Frame identity | Unique activation/frame ID. |
| Current source line | Current source position in the frame. |
| Return location | Source/IR location to resume after return, where available. |
| Local variables | Count or link to variables belonging to the frame. |

Selecting a frame should scope the Variables tab to that frame while still allowing users to switch back to globals or another frame.

### Table 6 — Control Flow

Recommended columns:

| Column | Description |
|---|---|
| Basic block | Current or visited CFG block. |
| Instruction | Current instruction within the block. |
| Predecessor | Previous block, where applicable. |
| Condition | Branch condition, if any. |
| Evaluated value | Actual runtime condition result. |
| Taken edge | Chosen successor block. |
| Next block | Next block to execute. |

The current block should be highlighted in the existing CFG visualisation when a valid block mapping exists.

### Table 7 — Output

Recommended columns:

| Column | Description |
|---|---|
| Step | Event sequence. |
| Stream | Standard output, standard error or other supported stream. |
| Output bytes/text | Correctly decoded content or an explicit byte representation. |
| Source location | Location that generated the output, where available. |
| Timestamp / elapsed time | Optional; only if measured reliably. |

The source status identifies a trace JSON issue involving bytes that are not valid UTF-8, such as a program printing character value 200. The output model must preserve raw bytes or otherwise represent them without corrupting them. Text decoding policy should be explicit. An escaped or hexadecimal representation may be offered for invalid sequences.

### Optional Table 8 — Events / Diagnostics

A later enhancement can show traps, bounds-check failures, division faults, runtime warnings and execution termination events. It should not duplicate the compiler diagnostics panel.

## 7.6 Table interaction requirements

All tables should support a consistent interaction model:

- Select a row to inspect that event/state.
- Sort by relevant columns where sorting is meaningful.
- Filter by name, function, event kind or source location.
- Copy selected rows or selected values.
- Use monospaced formatting for code, addresses, register names and numeric representations where appropriate.
- Preserve selection when switching inspector tabs if the selected execution event remains valid.
- Show empty states with a useful explanation.
- Distinguish current data from historical data.
- Provide a clear indication when data is unavailable for the selected engine.

Avoid adding sorting or filtering where it would create misleading ordering. For example, the Execution Trace's default order must remain chronological.

## 7.7 Recommended Dry Run MVP scope

The first usable release should include only:

- AST interpreter source-level mode.
- Quad interpreter IR-level mode, if its execution interface can support clean instrumentation without a destabilising redesign.
- Run, Pause, Step Forward and Restart.
- Current source-line highlight.
- Execution Trace table.
- Variables table.
- Output table/panel.
- Clear program state and errors.

Do not block the MVP on:

- Native instruction-level stepping.
- Live physical CPU register inspection.
- Full native memory debugging.
- Conditional breakpoints.
- Advanced expression watches.
- Every VM mode.

## 7.8 Later Dry Run enhancements

After the MVP is stable:

- Step Backward and history navigation.
- Step Into, Step Over and Step Out.
- Breakpoints.
- Memory inspector.
- Call Stack.
- Control Flow synchronisation.
- Register VM and stack VM inspection.
- Trace export/import.
- Trace limits and filtering.
- Optional execution-speed playback.

---

# 8. Dry Run technical architecture

## 8.1 Architectural principle

The execution engine should emit structured events. A trace recorder should store events and state deltas. SwiftUI should render the resulting state.

```text
                    MiniCCore
                        │
          ┌─────────────┼──────────────┐
          │             │              │
     AST interpreter  Quad interpreter  Other engines later
          │             │              │
          └─────────────┼──────────────┘
                        │
                Execution event sink
                        │
                Trace recorder/store
                        │
          ┌─────────────┴──────────────┐
          │                            │
    Event history                 State snapshots
          │                            │
          └─────────────┬──────────────┘
                        │
                SwiftUI view model
                        │
      ┌─────────────────┼──────────────────┐
      │                 │                  │
 Execution Trace   Variables/Memory   Call Stack/CFG/Output
```

This is a proposed architecture boundary. The implementation should reuse existing compiler APIs and project conventions where possible.

## 8.2 Execution event model

Introduce an execution event abstraction at the runtime/interpreter boundary. The exact type name and file location should follow the existing repository naming conventions after code inspection.

An event should carry, where applicable:

- Monotonic event sequence number.
- Engine identifier.
- Execution granularity.
- Event category.
- Source file, line and column.
- Function identity/name.
- Call-frame identity.
- Basic-block identity.
- Instruction identity.
- Operation kind.
- Operand values.
- Result value.
- Variable changes.
- Memory changes.
- Control-flow transition.
- Output bytes.
- Trap/error information.

Do not require every field for every event. Use explicit optionality and typed event categories rather than filling irrelevant fields with made-up values.

## 8.3 Event categories

The initial event categories should cover:

- Statement or instruction start.
- Assignment.
- Arithmetic/logical operation.
- Load.
- Store.
- Branch decision.
- Basic-block transition.
- Function call.
- Function entry.
- Function return.
- Allocation.
- Deallocation or arena restoration, once implemented.
- Output write.
- Runtime trap/error.
- Program completion.

The event model should allow future event types without requiring every consumer to understand every event immediately.

## 8.4 Event values and C type representation

Runtime values should not be represented only as display strings. Keep a typed value representation sufficient to display the value correctly and support formatting.

The representation should account for the supported C subset, including:

- Signed and unsigned integer widths.
- Floating-point values.
- Character values and arbitrary output bytes.
- Pointers/logical arena references.
- Arrays and aggregate/object references where supported.
- Uninitialised, unavailable and optimised-out states.

The formatter should be separate from the underlying value model. A value should retain enough type and bit-width information to avoid incorrectly formatting a `char`, `long`, signed integer or floating-point value.

## 8.5 State history and reverse stepping

Do not implement reverse stepping by rerunning the whole program from the beginning on every click.

Recommended design:

1. Record each event and the state delta it causes.
2. Keep periodic state snapshots.
3. When the user selects a previous event, locate the nearest snapshot at or before that event.
4. Reconstruct the state by applying deltas until the selected event.
5. Cache recent reconstructed states when beneficial.
6. Enforce a configurable trace/history memory limit.

For the MVP, forward-only stepping is sufficient. The event/delta format should nevertheless avoid making future history support impossible.

## 8.6 Snapshot contents

A snapshot may contain:

- Current instruction/AST execution position.
- Active call frames.
- Current variable values and scope identities.
- Relevant memory state or a memory snapshot reference.
- Current basic block.
- Output stream offsets.
- Runtime state and termination status.

Do not naively duplicate the entire memory arena for every event. Use persistent structures, deltas, copy-on-write techniques or another strategy appropriate to the current runtime design. The first implementation should measure memory overhead before selecting a more complex representation.

## 8.7 Source mapping requirements

Dry Run and cross-stage visualisation depend on reliable source provenance.

Audit the current implementation to determine which AST nodes, IR instructions and assembly instructions already carry source positions. The source status confirms assembly line markers and source-to-assembly cursor mapping, but it does not establish that all IR and runtime operations have complete source spans.

Recommended source-location representation:

- File identity/path or source document identity.
- Start line and column.
- End line and column where available.
- Optional macro/expansion or generated-source provenance if the supported language later requires it.

Preserve source locations during:

- AST-to-IR lowering.
- IR transformations.
- SSA construction and destruction.
- Instruction selection.
- Assembly generation.

Optimisation may combine or eliminate operations. In that case, maintain provenance as one-to-many, many-to-one or unavailable as appropriate. Never invent a precise source mapping for a generated instruction that cannot be accurately attributed.

## 8.8 Instrumentation must not alter semantics

The event sink must be observational. It must not:

- Reorder expression evaluation.
- Change integer width or signedness.
- Change floating-point behaviour.
- Change memory layout.
- Alter pointer semantics.
- Change call ordering.
- Change branch decisions.
- Swallow runtime errors.

Provide a disabled/no-op instrumentation path for normal execution. Measure tracing overhead separately from uninstrumented execution.

## 8.9 Cancellation and concurrency

Use a controlled execution lifecycle:

- Run work must be cancellable.
- Pause must stop at a safe execution boundary.
- Stop must not leave a partially mutated execution state that can accidentally resume as valid.
- Restart must create a new execution session.
- Events from a previous session must not appear in the current session.
- UI updates should be delivered on the appropriate SwiftUI/main actor boundary.
- The compiler/runtime must not mutate SwiftUI-owned state directly.

## 8.10 Trace storage limits

Large or infinite loops can generate enormous event streams. Implement:

- Maximum event count or memory budget.
- Clear trace-limit messaging.
- Optional sampling or event filtering only when clearly labelled.
- A way to stop execution.
- No silent loss of events that makes a table appear complete when it is truncated.

The default should prioritise correctness and explicit truncation over silently hiding events.

---

# 9. Compiler visualisation improvements

## 9.1 Connect the existing compiler stages

The app already has views for Tokens, AST, CFG, SSA, Assembly and other stages. Improve the links between them rather than creating duplicate views.

Recommended navigation relationships:

| Selected item | Linked destination |
|---|---|
| Token | AST node(s) derived from token, where mapping exists |
| AST node | Related IR instruction(s) |
| IR instruction | CFG block and SSA value relationships |
| IR instruction | Generated assembly instruction(s), where mapping exists |
| Assembly instruction | Original source location, where mapping exists |
| CFG block | Execution state currently in that block during IR Dry Run |
| Variable | Definitions and uses in the existing def-use view |

Each link should be grounded in compiler metadata, not text matching alone.

## 9.2 Optimisation before/after view

For each optimisation pass, provide:

- Pass name.
- Short explanation.
- IR before the pass.
- IR after the pass.
- Added, removed or changed instructions.
- Relevant CFG/SSA changes where available.
- Timing, only if measured.
- Correctness status from the relevant test/verification path.

Example: constant folding.

Source:

```c
int x = 10 * 5;
```

Before:

```text
t1 = 10 * 5
x = t1
```

After:

```text
x = 50
```

Explanation: both operands are compile-time constants, so the compiler can calculate the multiplication during compilation.

The UI should not suggest that every pass improves runtime performance. Some passes simplify code, some enable later passes, and some may increase code size under particular cost models.

## 9.3 Instruction provenance

Where one IR instruction maps to multiple assembly instructions, show all related instructions. Where multiple source/IR operations combine into one assembly instruction, show the combined provenance.

Support:

- One-to-one mappings.
- One-to-many mappings.
- Many-to-one mappings.
- No direct mapping.

## 9.4 AST and CFG interaction

AST Explorer improvements:

- Expand/collapse nodes.
- Show node kind and type information where available.
- Highlight corresponding source range.
- Navigate to generated IR.

CFG improvements:

- Highlight current block during IR execution.
- Highlight predecessor and successor edges.
- Display actual branch decision during Dry Run.
- Provide block identity and relevant instructions.

The source document already records CFG predecessor/successor interaction; the new work should integrate execution state with that existing functionality.

## 9.5 Do not duplicate existing views

The new visualisation layer should reuse current Tokens, AST, CFG, SSA, Assembly, Registers, Compare and Benchmark views. Only create a new view when the user needs a genuinely different task or interaction, such as runtime execution history.

---

# 10. Memory inspection and runtime visibility

## 10.1 Purpose

The Memory Inspector should make the compiler/runtime's memory behaviour understandable. It should be added after the core event model and Variables table are stable.

## 10.2 Proposed memory categories

- Local variables and stack frames.
- Function parameters.
- Global variables.
- Arrays and array elements.
- Pointer/reference relationships.
- Native arena allocations.
- Dynamic allocations supported by the runtime.

## 10.3 Visual representations

Use several complementary views rather than one overwhelming memory table:

1. **Allocation list** — objects and their allocation status.
2. **Object inspector** — selected array/object contents.
3. **Pointer inspector** — pointer value, logical target and target object.
4. **Frame view** — local storage associated with a selected call frame.
5. **Allocation timeline** — allocation and release/arena restoration events.

## 10.4 Logical versus native addresses

The documented native design uses slot-index pointers into an mmap'd arena. Therefore:

- Label logical slot indexes as logical offsets/slots.
- Show actual native addresses only when they are genuinely available and safe to expose.
- Do not render a slot index as `0x...` and imply it is a CPU virtual address.
- Explain which address domain is selected.

## 10.5 Memory reclamation dependency

The existing 10.2 escape-analysis and arena-top restoration work is a runtime correctness and resource-management task. Complete and test it independently before building a UI that claims memory is reclaimed.

The Memory Inspector may initially show allocations and current arena usage without claiming that all object lifetimes are known. Label unknown lifetimes accurately.

## 10.6 Memory correctness scenarios

Test at least:

- Local scalar variables.
- Local arrays.
- Global arrays.
- Nested function calls.
- Recursive calls.
- Pointer to local object, within supported lifetime rules.
- Array indexing and bounds checks.
- Allocations that escape a function.
- Allocations that do not escape a function.
- Memory reuse after arena restoration.
- Out-of-memory behaviour under an arena cap.

---

# 11. Debugging and execution controls

## 11.1 Recommended order

Implement controls in this order:

1. Run.
2. Pause.
3. Step Forward.
4. Restart.
5. Breakpoints.
6. Step Into.
7. Step Over.
8. Step Out.
9. Step Backward.
10. Conditional breakpoints and watch expressions.

The state/history model should be designed before Step Backward is implemented.

## 11.2 Breakpoints

Initial breakpoint requirements:

- Set/remove breakpoint on a source line.
- Display breakpoint state in the editor gutter.
- Pause at a documented boundary associated with that line.
- Show the reason for pausing.
- Allow continue or step.
- Ignore or clearly report breakpoints on lines with no executable source mapping.

Conditional breakpoints are later work. Do not implement arbitrary expression evaluation in the UI until a safe, well-defined expression evaluator exists.

## 11.3 Watch expressions

A watch expression is a later enhancement. It should use a controlled expression-evaluation facility and should not execute arbitrary side effects. For an initial version, variable watches should be limited to variables already present in the current execution state.

## 11.4 Call-stack navigation

Selecting a frame should:

- Change the selected frame context.
- Show parameters and local variables for that frame.
- Display the frame's source location.
- Preserve the currently selected event.
- Clearly distinguish active frames from returned/deactivated frames in historical states.

---

# 12. Performance and optimisation insights

## 12.1 Performance workspace

Create a dedicated Performance workspace or improve the existing Benchmark view. Reuse the established benchmark scripts and existing Compare/Benchmark functionality.

Recommended metrics:

- Compilation time by stage.
- Total compilation time.
- IR instruction count before and after optimisation.
- Generated assembly instruction count.
- Register moves and spills where available.
- Execution time by engine.
- Execution time by preset.
- Memory consumption where measured reliably.
- Native arena high-water mark when available.

## 12.2 Benchmark comparison table

Recommended columns:

| Column | Description |
|---|---|
| Program | Benchmark/program name. |
| Engine | AST, quad, VM or native engine. |
| Preset | Correctness, Balanced, Classic, Optimized or Explorer configuration. |
| Run count | Number of measured repetitions. |
| Minimum | Fastest recorded run. |
| Median | Recommended central statistic. |
| Maximum | Slowest recorded run. |
| Mean / deviation | Optional supporting statistics. |
| Compiler time | Compilation duration, separately measured. |
| Output validation | Whether output/result matched the correctness oracle. |

Do not compare results from unrelated sessions as though they were controlled A/B measurements. The existing working rule says benchmark comparisons should be same-session because machine and environment conditions can vary.

## 12.3 Optimisation report

A report may show:

- Before/after instruction counts.
- Percentage change.
- Passes executed.
- Pass timings.
- Changes to CFG/SSA where available.
- Assembly changes.
- Benchmark impact.

Always separate static metrics from measured runtime performance. Fewer instructions do not guarantee faster execution.

## 12.4 Clang comparison

Add a Clang table only when both toolchains are available and the comparison is valid. Show compiler flags, target, architecture, runtime conditions and run protocol. If those are not comparable, label the results as indicative rather than directly equivalent.

---

# 13. What to keep, simplify, defer or remove from the immediate plan

## 13.1 Keep

| Existing feature | Decision | Reason |
|---|---|---|
| Multiple lexer/parser alternatives | Keep | Core educational and experimental capability. |
| Explorer preset | Keep | Shows how algorithm choices affect compiler stages. |
| Rejected grammar alternatives with conflicts | Keep | Demonstrates the limits of parser classes. |
| Multiple IR representations | Keep | Valuable for compiler education and inspection. |
| Multiple execution engines | Keep | Enables independent comparison and future Dry Run modes. |
| Code-generation alternatives | Keep | Useful for experimentation. |
| Register-allocation alternatives | Keep | Important compiler topic. |
| Mutation tests | Keep | Demonstrate that tests can catch injected defects. |
| Clang oracle and fuzzing | Keep | Important correctness safeguards. |
| Existing specialised UI views | Keep | Reuse and connect rather than duplicate. |

## 13.2 Simplify the user experience

| Area | Simplification |
|---|---|
| Main workspace | Show common workflows first. |
| Explorer choices | Group in an Advanced Explorer workspace. |
| Compiler options | Use presets for typical use; expose individual choices in advanced controls. |
| Dry Run tables | Use a primary trace table and switchable inspector tabs. |
| Performance | Show useful summary first; detailed metrics on demand. |
| Animation | Prefer state-driven, purposeful transitions; no perpetual animation. |

## 13.3 Defer

| Item | Decision | Reason |
|---|---|---|
| x86-64 backend (9.4) | Defer | Optional expansion; current ARM64 backend and product work deserve priority. |
| Vectorisation | Defer | Significant implementation scope; needs measured use case and correctness/performance tests. |
| Loop unrolling | Defer | Add after existing pipeline and measurement infrastructure are stable. |
| Inlining | Defer | Significant semantic, call and code-size implications. |
| Native CPU register debugging | Defer | Different complexity from the existing static register allocator view. |
| Native instruction-by-instruction debugger | Defer | Do not block a useful interpreter-based Dry Run MVP. |
| Arbitrary expression watch evaluator | Defer | Requires a well-defined side-effect-free evaluation model. |
| Conditional breakpoints | Defer | Implement after basic breakpoints and execution state are reliable. |
| Native library function optimisation | Measure first | Source status explicitly recommends measuring call cost before work. |

## 13.4 Remove from the immediate development sequence

These are not recommendations to delete code. They are recommendations to remove low-priority work from the next milestone sequence:

- More parser algorithms solely to increase the option count.
- A new backend before the current backend and app integration are fully stabilised.
- Complex animation work that does not help users understand the compiler.
- Duplicate execution visualisers that do not share a common event/state architecture.
- UI features that infer runtime state from formatted text output.
- Performance claims based only on static instruction count.

## 13.5 Keep experimental features out of default presets

DSE is recorded as implemented but not included in a preset. Preserve that deliberate status unless its correctness and value are independently validated and a reason to include it in a preset is established.

---

# 14. Updated implementation roadmap

The roadmap below is ordered by dependencies and risk. It is a proposed plan, not a record of completed work.

## Phase A — Stabilisation and baseline verification

**Goal:** establish a clean, reproducible starting point before adding the Dry Run system.

Tasks:

1. Inspect current `git status`, branch and recent history.
2. Confirm root compiler remains untouched.
3. Record the current test suite result and log path.
4. Replace the stale `RUNALL_REAL_RESULT` placeholder in the relevant status file with the actual verified value, currently recorded as 1,249 passed, 0 failed, if the value is still current after rerunning tests.
5. Rebuild the app using `bash build-app.sh` from `cppify/` after quitting the old app.
6. Verify the rebuilt app includes the expected 3 December backend work.
7. Complete the native memory-reclamation work item 10.2, including the capped-arena acceptance test.
8. Validate `minicrt` and `unit_tests` build paths with CMake or the intended supported build workflow.
9. Push the intended repository changes when approved and verify CI (9.3).
10. Add XCTest contract coverage for compiler/app integration.
11. Define and test trace/output encoding behaviour for bytes that are not valid UTF-8.
12. Verify missing Xcode command-line tool detection and error messages.

Deliverables:

- Reproducible baseline.
- Updated status documentation.
- Current app bundle.
- Verified CI/build path.
- Clear list of remaining compiler/runtime failures, if any.

Exit criteria:

- Full test suite passes.
- Clang oracle and fuzz tests have recorded results.
- No accidental changes in the protected root compiler.
- App can be built and launched from the documented workflow.
- 10.2 capped-arena test passes before 10.2 is marked done.

## Phase B — Execution model and source-location audit

**Goal:** discover the smallest safe instrumentation boundary in the current interpreters.

Tasks:

1. Inspect AST interpreter execution entry points.
2. Inspect quad interpreter execution loop.
3. Identify variable environments, scopes and frame representations.
4. Identify memory representations for arrays, pointers, globals and arena slots.
5. Identify existing source-location metadata on AST nodes and IR instructions.
6. Identify how branches, function calls, returns, traps and output are handled.
7. Document gaps in source-location propagation.
8. Define a typed runtime value representation or reuse an existing suitable representation.
9. Define event categories and event sequence rules.
10. Design an observer/no-op sink so normal execution does not pay unnecessary tracing costs.

Deliverables:

- Short architecture audit document.
- Execution event contract.
- Source-location coverage report.
- Instrumentation design for AST and quad interpreters.

Exit criteria:

- No implementation begins until the actual interpreter state model is understood.
- Event data can be produced without parsing printed terminal output.
- Instrumentation boundaries and semantic invariants are documented.

## Phase C — Dry Run infrastructure MVP

**Goal:** create execution events and a usable forward execution trace.

Tasks:

1. Add an event sink/observer interface.
2. Instrument the AST interpreter at defined source execution boundaries.
3. Instrument the quad interpreter at instruction boundaries if safe and feasible.
4. Emit program start, operation, branch, call/return, output, error and completion events as appropriate.
5. Include source location and engine/mode metadata where available.
6. Add a trace recorder/store.
7. Add event sequence and session identity.
8. Add explicit trace limits and truncation state.
9. Ensure Stop/cancellation works.
10. Add tests proving instrumented and uninstrumented execution agree.

Deliverables:

- Structured trace from a simple program.
- Structured trace from arithmetic, branching and function calls.
- Test coverage for event ordering and data validity.

Exit criteria:

- Trace events correspond to real execution.
- Output and exit behaviour match the uninstrumented engine.
- Tracing can be disabled.
- Trace limit is explicit and does not silently imply completeness.

## Phase D — Dry Run SwiftUI MVP

**Goal:** turn the trace into a usable separate workspace.

Tasks:

1. Add the Dry Run navigation destination using existing app navigation conventions.
2. Add execution-engine and granularity selectors for supported modes.
3. Add Run, Pause, Step Forward and Restart controls.
4. Add program-state indicator.
5. Add source editor/current-line highlighting.
6. Add Execution Trace table.
7. Add Variables table for current event state.
8. Add Output view.
9. Add clear empty, loading, failed and completed states.
10. Add trace selection that synchronises source and inspector views.
11. Add cancellation/session protection so stale events cannot update a new run.
12. Add accessibility labels and keyboard shortcuts where consistent with existing app conventions.

Deliverables:

- Working Dry Run workspace.
- AST source-level Dry Run for supported programs.
- Quad IR-level Dry Run if Phase C proves the event integration safe.

Exit criteria:

- A user can run, pause, step forward, inspect variables and restart.
- Selecting a trace row updates the source position and variable state.
- No compiler/runtime execution is performed on the SwiftUI main thread.
- Large traces do not freeze the interface.

## Phase E — Execution history and debugger controls

**Goal:** add safe navigation through execution and basic debugging.

Tasks:

1. Record state deltas.
2. Add periodic state snapshots.
3. Implement state reconstruction for a selected trace event.
4. Add Step Backward.
5. Add source breakpoints.
6. Define behaviour for breakpoints on lines without executable mappings.
7. Add Step Into, Step Over and Step Out.
8. Add call-frame selection.
9. Add variable watches for existing runtime values.
10. Add trace filters and event categories.

Deliverables:

- Navigable execution history.
- Basic debugger controls.
- Call stack and frame-aware variables.

Exit criteria:

- Backward and forward navigation restore the same state for the same event.
- Breakpoints pause at a documented execution boundary.
- Step Into/Over/Out behave correctly for nested and recursive calls.
- History storage respects configured memory limits.

## Phase F — Memory and control-flow inspection

**Goal:** expose memory state and connect execution to existing CFG views.

Tasks:

1. Audit and expose runtime memory object metadata.
2. Build allocation list and object inspector.
3. Add array element inspection.
4. Add pointer/reference inspection.
5. Distinguish logical arena offsets from native addresses.
6. Add memory-change events.
7. Add lifetime/status information only where it is known.
8. Add call-stack view if not completed in Phase E.
9. Synchronise current basic block with CFG view.
10. Show branch condition and selected successor.
11. Add tests for arrays, pointers, globals and allocations.

Deliverables:

- Memory inspector.
- CFG execution synchronisation.
- Runtime allocation view.

Exit criteria:

- Memory values correspond to runtime state.
- Pointer relationships are correctly represented for supported cases.
- Unknown lifetime/address data is clearly labelled.
- The CFG highlights the real executed block/edge when mapping exists.

## Phase G — VM execution visibility

**Goal:** extend Dry Run to additional non-native execution engines.

Tasks:

1. Audit register VM execution state.
2. Add register-VM event instrumentation.
3. Add virtual register/state table.
4. Audit stack VM execution state.
5. Add operand-stack inspection where applicable.
6. Reuse the existing trace viewer and inspector infrastructure.
7. Clearly label runtime virtual values versus static register-allocation results.

Deliverables:

- Register VM Dry Run.
- Stack VM Dry Run where the implementation exposes reliable state.

Exit criteria:

- Engine-specific tables show actual engine state.
- Shared trace UX works without falsely presenting one engine's state as another's.

## Phase H — Compiler-stage provenance and optimisation insights

**Goal:** connect compile-time transformations to source and generated code.

Tasks:

1. Audit source spans across AST, IR, SSA and assembly.
2. Preserve provenance through transformations.
3. Add one-to-many and many-to-one mapping support where required.
4. Add selected AST-to-IR navigation.
5. Add IR-to-assembly navigation.
6. Add pass before/after comparison.
7. Add transformation explanations.
8. Add measured per-pass timing where currently available.
9. Clearly label instructions with no direct source mapping.

Deliverables:

- Connected compiler-stage navigation.
- Optimisation before/after view.
- Source provenance in relevant outputs.

Exit criteria:

- Links are based on explicit mapping metadata.
- Optimised-away and generated instructions are represented honestly.
- Existing compiler golden tests remain valid or are intentionally updated with explanation.

## Phase I — Performance and product polish

**Goal:** make Cppify's existing compiler capabilities easier to evaluate and use.

Tasks:

1. Improve benchmark summary with minimum, median and maximum values.
2. Add Clang comparison when a valid local toolchain is available.
3. Show run count and configuration metadata.
4. Separate compilation and execution timing.
5. Add exportable benchmark report.
6. Add Assembly copy/save/navigation gaps.
7. Add Open Folder.
8. Add bracket matching.
9. Improve missing-toolchain messages.
10. Add trace export/import with versioned format if needed.
11. Review advanced settings organisation.
12. Review performance and memory overhead of Dry Run on large programs.

Deliverables:

- More useful Performance workspace.
- Improved daily application usability.
- Exportable trace/report workflows.

Exit criteria:

- Benchmark comparisons are reproducible and properly labelled.
- Exported files contain enough metadata to interpret results.
- UI remains responsive for normal project sizes.

---

# 15. Dependencies and sequencing

## 15.1 Dependency graph

```text
Stabilise build, tests and runtime
              │
              ▼
Audit interpreter state + source locations
              │
              ▼
Define event model and observer interface
              │
              ▼
Instrument AST / quad interpreters
              │
              ▼
Trace recorder + variables snapshot
              │
              ▼
Dry Run UI: trace + variables + output
              │
       ┌──────┴─────────┐
       ▼                ▼
State history       Memory metadata
       │                │
       ▼                ▼
Reverse stepping    Memory inspector
Breakpoints             │
Step Into/Over/Out      ▼
       │              CFG synchronisation
       └──────┬─────────┘
              ▼
VM instrumentation
              │
              ▼
Compiler provenance and optimisation explanation
              │
              ▼
Performance and product polish
```

## 15.2 Critical dependencies

| Feature | Must exist first |
|---|---|
| Execution Trace | Structured runtime events |
| Variables table | Typed runtime values and scope/frame identity |
| Source highlighting | Reliable source location on execution events |
| Reverse stepping | Event deltas and state snapshots |
| Breakpoints | Source mapping and pause/resume lifecycle |
| Step Into/Over/Out | Reliable call-frame events and execution control |
| Memory inspector | Runtime memory object/slot metadata |
| CFG synchronisation | IR instruction-to-basic-block mapping |
| VM register view | Runtime-visible VM register state |
| Optimisation explanation | Pass metadata and before/after IR capture |
| IR-to-assembly navigation | Instruction provenance mapping |
| Performance dashboard | Reliable timing and benchmark metadata |

## 15.3 Parallel work that is safe

Some work can proceed in parallel after interfaces are agreed:

- SwiftUI table prototypes can be developed against mock trace data after the event contract is stable.
- XCTest integration can be developed alongside the trace-store implementation.
- Memory-reclamation tests can proceed independently of the UI.
- Source-location auditing can proceed while the UI layout is prototyped.

Do not parallelise multiple implementations of the event contract or allow the UI and compiler teams to invent incompatible data models.

---

# 16. Testing and acceptance strategy

## 16.1 Preserve all existing compiler checks

The existing `MiniCCore/scripts/run_all.sh` suite and other established scripts should continue to run. Do not replace or weaken:

- Positive and negative program tests.
- Unit tests.
- Golden IR tests.
- Golden assembly tests.
- Timing budgets.
- Differential checks across unoptimised, fully optimised and individual-pass execution.
- Clang oracle.
- Random-program fuzzing.
- Lexer fuzzing.
- Native engine comparisons.
- Native-check tests.
- Explorer equivalence tests.
- Mutation tests.

## 16.2 Dry Run functional test matrix

| Program category | Example behaviour | What must be verified |
|---|---|---|
| Assignment | `int a = 10;` | Variable appears with correct type and value. |
| Arithmetic | `c = a + b;` | Operands and result match execution. |
| If/else | `if (x > 0)` | Correct branch condition and selected edge. |
| For loop | Repeated increment | Each iteration has correct state and order. |
| While loop | Condition re-evaluation | Correct entry, repeated condition and exit. |
| Nested calls | `f(g(x))` | Correct call events and frame order. |
| Recursion | Recursive factorial/fib | Unique frame identity and correct return order. |
| Array | Array assignment/indexing | Element values and bounds behaviour. |
| Pointer | `*ptr = value` | Correct pointer target and memory mutation. |
| Global variable | Global read/write | Global scope is distinct from local scope. |
| Shadowing | Same name in nested scopes | Correct variable identity and scope. |
| Early return | Return within branch | Function ends at correct point. |
| Runtime trap | Invalid operation/bounds | Error event and termination state are correct. |
| Output | Character and string output | Bytes are preserved; invalid UTF-8 is not corrupted. |
| Large loop | Large event count | UI stays responsive and trace limit is explicit. |

## 16.3 Dry Run correctness tests

Required invariants:

1. Instrumented execution produces the same program output as uninstrumented execution.
2. Instrumented execution produces the same exit status or runtime failure.
3. Event order matches the actual engine execution order.
4. Event values preserve C type width and signedness.
5. Variables at an event match the runtime state after the event under the documented event convention.
6. A selected trace event maps to the correct source position when source metadata exists.
7. A call event and return event preserve frame identity and nesting.
8. A branch event records the actual evaluated branch outcome.
9. Restart clears or replaces the old session safely.
10. Stop/cancellation does not leave a session incorrectly marked as completed.
11. Trace truncation is visible and does not claim that unseen events never occurred.
12. Reverse navigation reconstructs the same state as forward execution when implemented.

## 16.4 Differential execution tests

For supported programs, compare:

- Normal AST interpreter versus instrumented AST interpreter.
- Normal quad interpreter versus instrumented quad interpreter.
- Dry Run final output versus standard engine output.
- Dry Run exit status versus standard engine exit status.
- Where supported, corresponding execution results across engines.

Do not require the exact same event sequence across different engines. Their execution granularities and instruction representations differ. Compare program semantics and each engine's internally consistent trace.

## 16.5 UI tests

Use XCTest contract/UI tests for:

- Starting a run.
- Pausing and resuming.
- Stepping.
- Restarting.
- Selecting trace rows.
- Synchronising source highlight and Variables view.
- Switching inspector tabs.
- Showing errors and completion.
- Handling empty traces.
- Handling truncated traces.
- Handling a new run while a previous session has pending events.
- Large trace responsiveness.
- Breakpoint interaction once implemented.

Use a separate test app bundle identifier for UI testing, consistent with the existing working rule in the source status. Never run destructive UI tests against the user's normal open Cppify app.

## 16.6 Mutation testing

Continue the project's deliberate-bug approach. Dry Run tests should be shown to fail when representative event instrumentation defects are introduced, including:

- Dropping a variable update event.
- Reporting the previous value as the new value.
- Reversing branch outcome.
- Omitting a function-return event.
- Reusing a frame identity for recursive calls.
- Recording an incorrect source line.
- Corrupting a non-UTF-8 output byte.
- Applying a memory delta to the wrong address/slot.
- Failing to clear a previous run's trace on restart.

Mutation tests should be targeted and deterministic; avoid creating a large, slow mutation suite without clear value.

## 16.7 Performance tests

Measure separately:

- Uninstrumented execution.
- Instrumented execution with event recording.
- Instrumented execution with UI detached.
- UI presentation of a fixed trace.
- Snapshot reconstruction cost.
- Memory used by a representative trace.

Use same-session A/B comparisons. Report test machine, architecture, run count and program. Do not compare separate-day measurements as though they were controlled.

---

# 17. Risks and safeguards

| Risk | Why it matters | Safeguard |
|---|---|---|
| Instrumentation changes program behaviour | Invalidates Dry Run results | Differential tests against uninstrumented execution. |
| Incomplete source mapping | Incorrect editor highlighting | Audit metadata and represent unknown mappings explicitly. |
| Trace memory growth | Large loops can exhaust memory | Trace budgets, snapshots, cancellation and explicit truncation. |
| UI freezes | Large event updates can overwhelm SwiftUI | Background execution, batched updates, table virtualisation and bounded UI refresh. |
| Reverse-step inconsistencies | Users see false variable states | Event deltas, periodic snapshots and invariant tests. |
| Logical/native address confusion | Misleading memory display | Separate address domains and precise labels. |
| Static/live register confusion | Misleading register table | Separate allocator view from runtime VM state. |
| Stale events after restart | Wrong program state displayed | Session IDs and cancellation checks. |
| Existing features regress | Large existing compiler surface | Keep full test suite and focused golden tests. |
| Scope expansion | Delays first useful release | Deliver the Dry Run MVP before advanced native debugging. |
| UI visual complexity | Main workflow becomes overwhelming | Separate workspaces, inspector tabs and Advanced Explorer. |
| Animation-related instability | Previously encountered AppKit issue | No perpetual animations; test menus under load. |
| Performance claims mislead | Static metrics are not runtime speed | Separate instruction counts from measured execution time. |

---

# 18. Suggested application navigation and user workflows

## 18.1 Suggested navigation

```text
Cppify
├── Editor
│   ├── Source files
│   ├── Diagnostics
│   └── Build / Run
├── Pipeline
│   ├── Tokens
│   ├── AST
│   ├── Semantic Analysis / Scopes
│   ├── IR / SSA
│   ├── CFG
│   ├── Optimisation
│   └── Assembly
├── Dry Run
│   ├── Execution Trace
│   ├── Variables
│   ├── Memory
│   ├── Call Stack
│   ├── Control Flow
│   ├── Output
│   └── Registers / VM (engine-dependent)
├── Performance
│   ├── Benchmarks
│   ├── Engine Comparison
│   └── Optimisation Report
└── Explorer
    ├── Lexer alternatives
    ├── Parser alternatives
    ├── IR representations
    ├── Data-flow / Dominators
    ├── Execution engines
    ├── Code generation
    └── Register allocation
```

This is a proposed navigation map. Reuse existing destinations and avoid creating duplicate views if the current app already has equivalent functionality.

## 18.2 Workflow A — Learn how code executes

1. Open a C file.
2. Select Dry Run.
3. Choose AST Interpreter and Source-level mode.
4. Press Run or Step Forward.
5. Inspect the highlighted source line.
6. Select an Execution Trace row.
7. Inspect Variables and Output.
8. Continue or restart.

## 18.3 Workflow B — Understand compiler instructions

1. Open a C file.
2. Compile using a selected preset.
3. Open Pipeline and inspect IR/SSA.
4. Select an IR instruction.
5. Navigate to its CFG block and assembly mapping where available.
6. Open Dry Run in IR-level mode.
7. Step through quad instructions.
8. Inspect operands, results and branch transitions.

## 18.4 Workflow C — Understand memory

1. Run a program with arrays and pointers.
2. Open Dry Run.
3. Select an execution event after allocation or assignment.
4. Open Memory.
5. Select an array/object.
6. Inspect elements and pointer relationships.
7. Step to a later event and compare changed values.

## 18.5 Workflow D — Compare engines

1. Select a program covered by the relevant engine tests.
2. Run under the AST interpreter.
3. Record output and execution result.
4. Run under the quad interpreter or another supported engine.
5. Compare program result and engine-specific trace.
6. Do not assume that instruction/event counts should be identical between engines.

## 18.6 Workflow E — Understand optimisation

1. Compile with an unoptimised or baseline configuration.
2. Capture IR.
3. Compile with an optimised preset.
4. View before/after IR and pass explanations.
5. Inspect assembly changes.
6. Run benchmarks using a same-session protocol.
7. Distinguish static instruction reduction from measured speedup.

---

# 19. Suggested data contracts

The following are conceptual contracts to guide implementation. They are not claims about existing class names or current source files. Inspect the repository and adapt naming/style to its established conventions before coding.

## 19.1 Execution session

Conceptual fields:

```text
ExecutionSession
- sessionID
- engineID
- granularity
- program/source identity
- configuration/preset identity
- status
- start metadata
- trace limit
- truncation state
```

Possible statuses:

```text
ready
running
paused
completed
failed
stopped
truncated
```

`truncated` may be a trace condition as well as a session condition; choose one consistent model and document it.

## 19.2 Execution event

Conceptual shape:

```text
ExecutionEvent
- sequenceNumber
- sessionID
- engineID
- eventKind
- sourceLocation?
- functionID?
- frameID?
- basicBlockID?
- instructionID?
- operation?
- operands[]
- result?
- variableChanges[]
- memoryChanges[]
- controlFlowChange?
- outputBytes?
- runtimeDiagnostic?
```

Every optional field should be genuinely optional. An event should not contain dummy values just to satisfy a table column.

## 19.3 Runtime value

Conceptual shape:

```text
RuntimeValue
- typeIdentity
- bitWidth / representation metadata
- signedness where relevant
- value payload
- availability state
- display metadata
```

Possible availability states:

```text
available
uninitialised
outOfScope
optimisedOut
unavailable
invalid
```

Do not collapse these states into `0`, an empty string or `nil` without a visible explanation.

## 19.4 Variable identity

A variable display name is not a unique identity. Use a stable identity containing enough context, such as:

- Symbol identity where available.
- Scope identity.
- Frame/activation identity for local variables and parameters.
- Global identity for globals.

This is required to support recursion and shadowed variables correctly.

## 19.5 Memory location

Conceptual fields:

```text
MemoryLocation
- addressDomain: logicalSlot | nativeAddress | stackOffset | globalLocation | unknown
- locationValue
- objectIdentity?
- size?
- type?
```

Do not put a logical arena slot into a native-address field.

## 19.6 Trace state and delta

Conceptual fields:

```text
StateDelta
- eventSequence
- variableChanges[]
- memoryChanges[]
- callStackChange?
- controlFlowChange?
- outputOffsetChange?
- executionPositionChange?
```

```text
StateSnapshot
- eventSequence
- executionPosition
- activeFrames
- variableStateReference
- memoryStateReference
- controlFlowState
- outputOffsets
- runtimeStatus
```

The actual memory representation should be chosen after measuring the current interpreter's data structures and expected trace sizes.

## 19.7 Versioning and exports

When trace export is implemented, include:

- Schema version.
- Cppify/MiniCCore build identity where available.
- Program/source identity or a safe source snapshot policy.
- Engine and granularity.
- Compiler preset/configuration.
- Event sequence and trace completeness.
- Output bytes in a lossless representation.

Do not assume traces from different compiler versions are interchangeable. Validate schema version when importing.

---

# 20. Coding-assistant implementation prompts

Use these prompts one at a time. Do not ask a coding assistant to implement every phase in one enormous change. Each prompt requires it to inspect the current repository before modifying files.

## Prompt 1 — Repository and architecture audit

```text
You are working on the existing MiniC-Opt / Cppify repository.

First inspect the repository and report the current architecture. Do not modify files yet.

Protected boundary:
- The repository-root compiler is the graded course compiler and must remain untouched.
- New product/compiler work belongs under cppify/MiniCCore and cppify/Cppify unless existing architecture proves otherwise.

Tasks:
1. Inspect git status, recent history, current build scripts and test commands.
2. Identify the AST interpreter and quad interpreter execution loops.
3. Identify how variables, scopes, stack frames, arrays, pointers, globals and memory are represented.
4. Identify existing source-location metadata from AST through IR and assembly.
5. Identify branch, call, return, output, trap and cancellation paths.
6. Identify existing SwiftUI navigation and view-model conventions.
7. Report reusable code before proposing new abstractions.
8. Identify risks and missing information.

Output:
- Architecture map.
- Relevant files and responsibilities.
- Existing APIs that can be reused.
- Gaps for Dry Run.
- Recommended smallest implementation boundary.

Do not invent file names or class names. Do not modify the root compiler. Do not implement anything in this task.
```

## Prompt 2 — Define the execution event contract

```text
Based on the repository audit, design a typed execution event model for Cppify Dry Run.

Requirements:
- Support AST source-level and quad IR-level execution first.
- Events must originate from actual interpreter execution, not parsed console output.
- Support source positions, function/frame identity, instruction/basic-block identity where available, operations, operands, results, variable changes, memory changes, branch decisions, calls, returns, output bytes and runtime errors.
- Preserve C type width and signedness.
- Represent uninitialised, out-of-scope, optimised-out and unavailable values distinctly.
- Distinguish logical arena slots from native addresses.
- Use explicit optional fields for information unavailable to a particular engine.
- Provide a no-op/disabled observer path for normal execution.

First present the proposed API and explain how it fits the current architecture. Do not implement until the design is consistent with existing types and conventions. Then implement only the agreed contract and unit tests.

Do not alter program semantics or refactor unrelated compiler code.
```

## Prompt 3 — Instrument the AST interpreter

```text
Implement Dry Run event instrumentation for the existing AST interpreter only.

Before editing:
- Re-read the current interpreter implementation.
- Identify exact statement/expression boundaries and runtime state ownership.
- Confirm how source locations, scopes, function frames, output and errors are represented.

Requirements:
- Emit deterministic events at documented execution boundaries.
- Preserve expression evaluation order and all existing semantics.
- Emit function entry/call/return, branch decisions, variable changes and output events where supported.
- Give recursive function activations distinct frame identities.
- Preserve raw output bytes.
- Keep tracing disabled/no-op by default.

Tests:
- Assignment, arithmetic, if/else, loops, nested calls, recursion, arrays, pointers, globals, shadowed variables, early return, runtime errors and output bytes.
- Compare instrumented and uninstrumented output and exit status.

Do not implement the SwiftUI interface in this task.
```

## Prompt 4 — Instrument the quad interpreter

```text
Add IR-level Dry Run instrumentation to the existing quad interpreter, using the approved execution event contract.

Requirements:
- Emit one event per documented quad execution boundary.
- Include instruction identity and basic-block identity when available.
- Record operands, results, branch outcomes, calls, returns, loads/stores and output events.
- Preserve actual execution order.
- Preserve program semantics and output.
- Keep source mapping optional and honest; do not guess source locations.

Tests:
- Compare normal and instrumented quad interpreter results.
- Verify trace order on arithmetic, branches, loops and function calls.
- Verify variable/frame state and branch outcomes.

Do not change the AST interpreter or UI except where a shared contract requires a minimal compatibility change.
```

## Prompt 5 — Trace recorder and state model

```text
Implement the Dry Run trace recorder using the approved event model.

Requirements:
- Maintain monotonic event sequence and session identity.
- Store trace events and state deltas.
- Define explicit trace count/memory limits.
- Expose current event, total retained events and truncation state.
- Support selecting a prior event in the data model, even if reverse stepping UI is not yet implemented.
- Design periodic snapshots so reverse stepping can be implemented without replaying the program from the beginning on every navigation action.
- Avoid copying the entire memory arena after every event.

Tests:
- Event order.
- Session isolation.
- Trace truncation.
- State reconstruction for a fixed set of events.
- Restart and cancellation behaviour.

Do not build SwiftUI views in this task.
```

## Prompt 6 — Build the SwiftUI Dry Run MVP

```text
Implement the first Dry Run workspace in the existing Cppify SwiftUI application.

First inspect and follow the existing app navigation, theming, view-model, concurrency and testing conventions. Do not replace the app shell.

MVP requirements:
- Separate Dry Run destination.
- Engine and granularity labels/selectors for supported engines.
- Run, Pause, Step Forward and Restart.
- Program execution status.
- Source editor/current-line highlight when source mapping exists.
- Execution Trace table.
- Variables table.
- Output view.
- Selecting a trace row updates the selected execution state, source highlight and inspectors.
- Clear empty/loading/completed/failed/truncated states.
- Run compiler execution away from the SwiftUI main thread.
- Prevent events from an old session updating a new session.
- Use bounded/batched UI updates for large traces.

Use actual event data. Do not parse formatted terminal output or create fake live values.

Add suitable XCTest contract/UI tests. Use a separate test bundle identifier for UI testing.
```

## Prompt 7 — Reverse execution and debugger controls

```text
Extend Dry Run with execution history and debugger controls.

Implement in this order:
1. State deltas and periodic snapshots if not already present.
2. Step Backward.
3. Source breakpoints.
4. Step Into.
5. Step Over.
6. Step Out.
7. Call Stack navigation.

Requirements:
- Define exact stopping boundaries for source-level and IR-level stepping.
- Use frame identities for recursion.
- Do not rerun user code on each reverse-step action.
- Do not permit arbitrary side effects through watch expressions.
- Report unmapped/non-executable breakpoint lines clearly.
- Preserve session isolation and trace limits.

Add tests for nested and recursive calls, loops, return paths, breakpoints and history reconstruction.
```

## Prompt 8 — Memory Inspector

```text
Implement the Dry Run Memory Inspector using actual runtime memory metadata.

Requirements:
- Show allocations/objects, arrays and elements, pointer relationships and relevant storage categories.
- Distinguish stack, global and arena storage where supported.
- Distinguish logical arena slot/offset from native memory address.
- Never fabricate an address, size, lifetime or pointer target.
- Show unknown/unavailable metadata explicitly.
- Synchronise the selected memory state with the selected execution event.

Test arrays, pointers, globals, nested calls, escaping allocations and arena restoration where supported.

Do not claim reclamation is complete unless the runtime implementation and capped-arena tests prove it.
```

## Prompt 9 — Compiler provenance and optimisation comparison

```text
Improve provenance and navigation across existing compiler views.

Audit source mapping first. Then add only mappings that can be supported by real compiler metadata.

Requirements:
- Connect source/token/AST/IR/SSA/CFG/assembly items where explicit mapping exists.
- Support one-to-many and many-to-one relationships.
- Preserve or merge provenance through transformations where appropriate.
- Represent generated or unmapped instructions honestly.
- Add before/after IR for selected optimisation passes.
- Explain the transformation in plain technical language.
- Separate static instruction metrics from measured runtime speed.

Keep existing compiler output stable unless a deliberate, tested change is required.
```

## Prompt 10 — Final regression and release audit

```text
Perform a regression and release-readiness audit for the updated Cppify/MiniCCore work.

Requirements:
- Confirm the protected root compiler has not changed unexpectedly.
- Run the full compiler test suite.
- Run the Clang oracle and fuzz checks using documented commands.
- Run Explorer equivalence checks.
- Run Dry Run semantic-equivalence and trace tests.
- Run relevant XCTest/UI contract tests using the separate test app bundle.
- Rebuild the application through the documented build script.
- Verify the app uses the intended compiler build.
- Check trace memory limits, cancellation and large-program UI responsiveness.
- Report exact commands, dates, outcomes and log paths.
- List known limitations honestly.

Do not mark a roadmap item complete based only on compilation success. Require its acceptance tests to pass.
```

---

# 21. Immediate next-session checklist

Perform these steps before starting new Dry Run implementation:

- [ ] Inspect current Git status and confirm the current working branch.
- [ ] Confirm the root compiler remains unchanged.
- [ ] Re-run `MiniCCore/scripts/run_all.sh` and record the exact result.
- [ ] Check whether the recorded 1,249-pass result is still current.
- [ ] Update the stale `RUNALL_REAL_RESULT` placeholder only after verifying the current result.
- [ ] Quit Cppify and run `bash build-app.sh` from `cppify/`.
- [ ] Launch the rebuilt app and verify the expected backend is present.
- [ ] Inspect and complete 10.2 memory reclamation; do not mark complete until the capped run passes.
- [ ] Check the `minicrt` and `unit_tests` CMake/build workflow.
- [ ] Push the intended changes when ready and verify CI.
- [ ] Add or plan XCTest contract tests.
- [ ] Audit AST interpreter and quad interpreter state models.
- [ ] Audit source mapping from AST to IR and assembly.
- [ ] Agree on the execution event contract before building the full Dry Run UI.

---

# 22. Definition of done for the next major release

The next major release should not be considered complete simply because the new Dry Run screen exists. It should satisfy the following release criteria.

## 22.1 Compiler and runtime stability

- Existing tests pass.
- Clang oracle and fuzz results are recorded.
- Explorer equivalence checks pass.
- Native backend tests pass.
- Native memory-reclamation item 10.2 is either completed with its acceptance test or explicitly listed as unresolved; it is not silently presented as finished.
- CI and supported build paths are verified.

## 22.2 Dry Run functionality

- User can run a supported C program in the AST interpreter source-level mode.
- User can inspect chronological execution events.
- User can view variable values, types and scopes.
- User can inspect program output.
- User can step forward and restart.
- Current source location is highlighted when available.
- Instrumented and uninstrumented execution are semantically equivalent.
- Errors and trace truncation are clearly displayed.
- UI remains responsive on representative larger traces.

## 22.3 Advanced execution inspection

Before these are advertised as release features, verify:

- Reverse stepping reconstructs correct state.
- Breakpoints stop at the documented boundary.
- Step Into/Over/Out work for nested and recursive functions.
- Memory views are based on real runtime metadata.
- CFG synchronisation highlights actual executed blocks/edges.
- VM tables display actual runtime VM state rather than static guesses.

## 22.4 Product quality

- Dry Run is a separate, discoverable workspace.
- Existing Pipeline and Explorer workflows remain intact.
- Advanced controls do not overwhelm the default user experience.
- The application has no perpetual decorative animation.
- Keyboard, selection, empty-state and cancellation behaviour are consistent.
- Exported traces/reports, if included, are versioned and interpretable.

---

# 23. Source basis and assumptions

## 23.1 Primary source

This updated master document is based on the uploaded file:

`2026-12-07_EVERYTHING_SO_FAR.md`

That source records the project state as of 7 December 2026 and references supporting status/workflow files and the original `ROADMAP.md`:

- `2026-11-19_STATUS.md`
- `2026-11-19_WORKFLOW_AND_PLAN.md`
- `2026-11-19_ROADMAP_ANALYSIS.md`
- `2026-11-26_EXPLORER_PROGRESS.md`
- `2026-11-26_STATUS.md`
- `ROADMAP.md`

Those additional files were not independently re-analysed as part of preparing this updated document. Where a detail is not established by the supplied master status file, it is framed as an audit task or recommendation rather than an existing fact.

## 23.2 Verified facts versus proposed work

- Sections 3 and 4 summarise the status and completed work recorded in the supplied file.
- Section 5 records gaps explicitly listed in that file and separates recommended priorities.
- Sections 6–22 contain proposed product design, architecture, implementation sequencing, testing and coding prompts.
- Proposed class/type names and conceptual data contracts are illustrative. They must be adapted after inspecting the actual source tree.
- No proposed feature should be marked complete until implemented, tested and recorded in the project status files.

## 23.3 Final direction

Preserve the compiler that has already been built. Stabilise the runtime and build pipeline. Introduce a structured execution event layer. Use it to create the Dry Run workspace with execution trace, variables and output first. Extend that foundation to memory, control flow, call-stack navigation, reverse stepping and VM inspection. Then connect compilation provenance and optimisation explanations to the existing Pipeline views.

**The central engineering decision is to build one reliable execution-observation system and use it to power multiple visual tables, rather than building separate visual features that each attempt to infer program state independently.**
