# Cppify: analysis of the proposed product roadmap

19 Nov 2026. This checks the proposed roadmap ("Complete compiler + powerful educational IDE · Product · Balanced") against the code and tests as they are today. Items are referred to by the roadmap's own numbers (Phase 0, 8–14). For current state, see `2026-11-19_STATUS.md`; for how to work, see `2026-11-19_WORKFLOW_AND_PLAN.md`.

The tables below are as of 19 Nov and are not kept up to date. Work done since (10.1, 12.1–12.3, 12.5, 11.x on 26 Nov; Phase 13 arguments in registers on 3 Dec) is recorded in `2026-11-26_STATUS.md`.

---

## 1. The short answer

| Question | Answer |
|---|---|
| **What is it based on?** | An **older copy** of the status file, from before Phase 8 was built. It says "Phase 8: not started, Phase 9: not started" and quotes 1,105 tests. Since then Phase 8, follow-ups 8.5–8.7 and most of Phase 9 have been built. Today's suite: **1,146 passed, 0 failed**. |
| **How much of it is already done?** | Of its 44 work items: **20 done (45%)**, **15 partly done (34%)**, **9 not started (20%)**. Three of the nine "not started" are just commit, push and check CI. |
| **Can it be implemented?** | **Yes.** Nothing in it needs a rewrite or breaks the architecture. Seven points should be changed first (section 3); most of them because they describe work that is already built, or a component that doesn't exist. |
| **How many days?** | About **34–54 focused working days** for everything still open, roughly **7–11 weeks** at 5 days a week. The most valuable slice, "release what's already built" as v1.1, is **8–10.5 days**. Assumptions are in section 5. |

---

## 2. Every work item, and its state today

✅ done · 🟡 partly done · ⬜ not started. Evidence is a file, a test or a measurement, not a document.

### Phase 0: stabilize and publish

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 0.1 | Inspect `git status` | ✅ | 26 modified and 20 untracked files, all under `cppify/` |
| 0.2 | Review the whole diff | 🟡 | Reviewed as written; **your** review before committing is still owed |
| 0.3 | Root compiler untouched | ✅ | `git diff` of root `src/ include/ tests/ scripts/ docs/` is empty |
| 0.4 | Build MiniCCore and the runtime | ✅ | Clean under `-Wall -Wextra -Wpedantic` |
| 0.5 | Full test suite | ✅ | 1146 / 0. Native = `--run` on 134 programs; clang oracle 129 / 0; unit 289; fuzz 183 programs, 0 mismatched |
| 0.6 | Commit in logical groups | ⬜ | The groups are listed in workflow §2.4 |
| 0.7 | Push a branch, open a PR | ⬜ | Needs 0.6 |
| 0.8 | Check macOS CI | ⬜ | Needs 0.7. **The cmake build has never run anywhere** (no cmake on this Mac) |

### Phase 8: register allocation

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 8.1 | Live intervals | ✅ | `liveIntervals()` in `arm64.h`; `tests/unit/test_regalloc.cpp`, 4 hand-worked tests |
| 8.2 | Linear scan | ✅ | The same register pools the roadmap lists |
| 8.3 | Spilling | ✅ | Whole-interval spills into the existing stack slots; spill counts per function in `--emit-arm64` |
| 8.4 | Calls and ABI | ✅ **built differently** | No caller-saved registers are saved around calls: a value live across a call only gets a callee-saved register. Mutation-tested: allowing caller-saved registers breaks `native_regpressure.c` |
| 8.5 | Tests | ✅ | `native_regpressure.c` (spills, 40-deep recursion), `native_abi_mix.c`, the full suite |
| 8.6 | Benchmarks | 🟡 | Same-session A/B: P7 → P8 gave 1.10–1.74×; P8 → 8.5–8.7 gave 1.02–1.95×. **clang has not been re-measured in the same session** |

### Phase 9: native back end in the app

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 9.1 | Registry | ✅ | `engine.native`, `codegen.arm64`, `regalloc.linear-scan`; checked by `run_all.sh` |
| 9.2 | Assembly view | 🟡 | Done: the listing, colouring, links from `line N` to the source line, register comments per function. **Missing:** selecting and copying text, saving the `.s`, jumping to a function, line numbers in the listing |
| 9.3 | Native in Compare | ✅ | Output, exit status, runtime errors, time, agreement ("All 5 agree" on gcd, checked in the app) |
| 9.4 | Native in Benchmark | 🟡 | Done: medians, number of runs, build time shown separately. **Missing:** min and max, clang timings |
| 9.5 | Bundle the runtime, check the toolchain | 🟡 | `libminicrt.a` is bundled; there's an `xcode-select` check. **The path without the command-line tools is untested** |

### Phase 10: runtime hardening

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 10.1 | Bounds checks (`--native-checks`) | ⬜ | Native code checks only for NULL |
| 10.2 | Free memory (arena lifetime) | ⬜ | The arena only grows |
| 10.3 | Native `strlen`, `memcpy`, `printf %d` | ⬜ | Every library call goes through the interpreter and copies whole arrays |
| 10.4 | Same runtime errors as the interpreter | ✅ | Division and modulo by zero, bad shifts, NULL, `exit(n)`: same message and exit code, in the suite |

### Phase 11: interactive visualizations

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 11.1 | CFG viewer | 🟡 | Exists: blocks, true/false edges in colour, back edges, the entry block. **Missing:** selecting a block, its predecessors and successors, marking exit blocks |
| 11.2 | IR / SSA viewer | 🟡 | Exists: the SSA listing with phis highlighted. **Missing:** highlighting and jumping between definitions and uses |
| 11.3 | Optimization comparison | 🟡 | Exists (Processing panel): each pass's before/after IR, every edit with the reason the pass recorded, instruction counts. **Missing:** comparing one preset with another |
| 11.4 | Register-allocation view | ⬜ | The data exists in C++ (intervals, assignments, spills) but isn't exported to the trace |
| 11.5 | Assembly ↔ source | ✅ one way | Assembly → source works. Source → assembly is missing |

### Phase 12: IDE workflow

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 12.1 | Editor | 🟡 | Exists: syntax highlighting, line-number gutter, error markers, jump from a diagnostic to its line, undo, open and save. **Missing:** find and replace, bracket matching, an unsaved-changes indicator |
| 12.2 | Project handling | 🟡 | Exists: open a file, the Samples menu. **Missing:** open a folder, recent files, remembered settings |
| 12.3 | Pipeline dashboard | 🟡 | Exists: 8 stage chips, 1 Lexer to 8 Native code. **Missing:** a status per stage, clicking a stage to open its output |
| 12.4 | Run configuration | 🟡 | Exists: engine, preset, optimization on/off, a program-input box. **Missing:** native checks (needs 10.1) |
| 12.5 | Product quality | 🟡 | Exists: ⌘R ⌘N ⌘O ⌘S, "Compiling…" and "Measuring…" states, compiles off the main thread. **Missing:** a cancel button |

### Phase 13: performance

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 1 | `madd`/`msub` | ✅ | 8.7 (integers only; a float `fmadd` would round differently) |
| 2 | Fewer loads and stores | ✅ | Phase 8: stack `ldr`/`str` −53%. 8.5: moves −40%. Arguments still pass through stack slots |
| 3 | Peephole | ✅ | 7.3 in the back end, P9 in the IR |
| 4 | Strength reduction | ✅ | P7 in the IR; 8.6 (`x / 2^k` as shifts: collatz 1.61×) |
| 5 | Dead-store elimination | 🟡 | Dead computations are removed (P5 DCE, SSA DCE); stores to memory that is never read are not |
| 6 | Copy propagation | ✅ | P3, GVN; 8.5 in the back end |
| 7 | Constant folding | ✅ | P1, SCCP |
| 8 | CSE | ✅ | P4, GVN |

### Phase 14: release and documentation

| # | Work | State | Evidence or what's missing |
|---|---|---|---|
| 14.1 | Release checklist | ⬜ | Most of its rows are already true; the CI row isn't |
| 14.2 | Documentation | 🟡 | Exist: README, ROADMAP, the status and workflow files, `MiniCCore/docs/` (benchmarks, diagnostics, front ends, supported subset, test plan). **Missing:** architecture, pipeline, native back end, register allocation, app guide |
| 14.3 | Versioned releases | ⬜ | Only v1.0 is released |

---

## 3. Can it be implemented? Yes, with seven changes

Everything left fits the existing design: C++ computes, the trace JSON carries it, SwiftUI shows it. Change these before using the roadmap or its prompts.

1. **Don't redo Phase 8.** It's built and tested. Its 8.4 asks to save caller-saved registers around calls. The built design avoids that entirely, which is simpler and has been mutation-tested. The only Phase 8 work left is one same-session benchmark against clang.
2. **There is no `DiagnosticParser`.** The app receives diagnostics as JSON and decodes them with `Codable`, in `TraceModel.swift`. Replace "XCTest for DiagnosticParser" with **contract tests**: decode real `--trace-json` output with the Swift model. That catches the C++ and Swift sides drifting apart, which is the real risk.
3. **Phase 13's list is mostly built** (7 of 8 items). Replace it with the backend items that are really left:
   - call arguments in registers instead of stack slots;
   - immediate shift counts;
   - *(optional)* live-range splitting;
   - *(optional)* graph colouring, as a comparison with linear scan.

   The list reads like a generic compiler-course list rather than one drawn from this code base.
4. **The new documents can't go in the root `docs/`.** That folder belongs to the graded compiler (it holds `test_plan.md`, `worked_example.md` and `grammar.ebnf`). Put them in `cppify/docs/` or `cppify/MiniCCore/docs/`.
5. **Version plan:** "v1.2 register allocation" and "v1.3 native integration" are both already built. Release them together as **v1.1** once CI is green.
6. **Phase 11 should extend the views that exist** (CFG, SSA, Processing) rather than build new ones.
7. **Missing from the roadmap, and urgent:** `New`, `Open` and every entry in the **Samples** menu replace the editor text with no warning. There's no unsaved-changes tracking anywhere in the app (`AppModel.load`, `newDocument` and `openDocument` assign `source` directly). Fix this before any other editor work, because it loses user code.

---

## 4. The challenges

### By phase

**Phase 0: publishing**
- `src/main.cpp` and `src/backend/arm64.cpp` contain changes from Phases 6 through 9. Splitting them into the planned commits needs `git add -p`, hunk by hunk.
- **CI is the unknown.** The cmake path (`minicrt` target, `unit_tests`) has never run, because there's no cmake here.
- The Ubuntu job compiles code it has never seen (`<sys/resource.h>`, `mkstemps`, `fork`). It's all POSIX, so it should build, but that is unverified.
- Expect one or two fix-and-push rounds of about 15 minutes each.

**Phase 9: what's left**
- **Clang timings in Benchmark** hit a measurement problem. The interpreters and native code are timed in-process. A clang binary can only be timed as a whole process, and starting a process (about 1–2 ms) swamps small programs. The two must sit in separate, labelled tables, or the comparison is misleading.
- **Testing the missing-toolchain path** needs a way to make `xcode-select` "fail" on a Mac that has the tools, such as a test-only environment variable.
- **An XCTest target** means adding a test target to `Package.swift`. The package uses Swift 6 strict concurrency, so expect some test code that needs `@MainActor` annotations.

**Phase 10: runtime** (the hardest phase)
- **Bounds checks.** A pointer is a slot index into one arena, so a check needs to know which allocation an index belongs to. Cheapest design: a shadow array holding an allocation id per slot, and checking `shadow[base + i] == shadow[base]` on each access, only under `--native-checks`.
  - C allows a pointer one past the end of an array, so that must be legal.
  - Copy blocks and library calls need checks too.
  - The messages must match the interpreter's exactly, or the native = `--run` gate fails.
- **Freeing memory.** The interpreter keeps every array alive, and the native code mirrors that. Freeing a local array on return is safe only if no pointer to it escapes. That needs an escape analysis, or a conservative rule (free only arrays never passed to a call, stored or returned).
  - Hoisting string literals to globals changes the IR for every engine. The golden IR files would change and must be reviewed, not just regenerated.
  - This is the riskiest item in the roadmap, and the first to cut if time is short.
- **Native library functions.** They must match the interpreter's builtins byte for byte. Only `strlen` and `memcpy` are simple. `printf` should take the fast path only for formats it fully handles, and fall back to the interpreter otherwise. Measure first: the gain is unknown.

**Phase 11: visualizations**
- **The trace grows.** It's already about 50 KB for small programs, and capped at 20,000 lines of assembly. Exporting intervals and register assignments per instruction could make it much larger. Load those only when their tab is opened, through a separate compiler call.
- **Comparing presets** means compiling twice. The two IRs use different temporary names, so a line-by-line diff is meaningless. Compare counts and functions instead.
- **Every new field must be added in both C++ and Swift.** Contract tests (from section 3) are the guard.

**Phase 12: IDE**
- The editor is a custom `NSTextView` with a hand-built gutter; an `NSRulerView` was tried and broke glyph drawing. Changes there can cause typing lag or visual bugs.
- Find and replace is cheap (`usesFindBar`). Bracket matching has to fit into the existing highlighting pass without slowing typing.
- The unsaved-changes work touches every way text can be replaced: New, Open, Samples, and any future recent-files list.

**Phase 13: performance**
- Measurements drift from day to day: clang -O0 on matmul measured 12 ms one day and 23.7 ms another, with nothing changed. Only same-session A/B comparisons count.
- The M1 core is out of order, so instruction scheduling isn't worth doing.
- Passing arguments in registers changes how every call is emitted. The test programs and fuzzing already exercise calls heavily, which helps.

**Phase 14: release**
- The app is only ad-hoc signed, so first launch needs right-click → Open. Notarization needs a paid Apple Developer membership, which is outside the code.
- Native features need the Xcode command-line tools on the user's Mac, and the app needs macOS 26 or later. Both limit who can use it, and both must be stated in the README.
- Real screenshots are needed: the snapshot renderer can't draw AppKit controls, which come out as yellow placeholders.

### Across the whole project

1. **The C++/Swift boundary.** Every feature crosses it, and nothing tests it today.
2. **UI checks are slow.** A SwiftUI change can only be fully verified in the running app. Snapshots miss layout bugs: the Assembly view's centring bug showed up only in the real app. UI days therefore include hand-testing.
3. **The test baseline is the project's strength.** It has 1,146 checks, fuzzing, a clang oracle and mutation tests. Every phase must keep it at 0 failures; that's slower than skipping it, and it's why things work.

---

## 5. How many days

**Assumptions.** A *focused working day* is about 6 hours of implementation plus verification, with a coding assistant writing the code and you reviewing and committing.

**The pace these numbers are based on**, from the progress log in `ROADMAP.md` §5:
- Phases 6 and 7 together: 5 Nov.
- Phase 8: 18 Nov.
- 8.5–8.7, the Sema fix, and 9.1–9.2: 19 Nov.

Each took about one long session, including full verification. The remaining work is more UI-heavy and riskier, so the estimates are less optimistic than that pace.

**If you implement parts yourself to learn them** (CLAUDE.md's learning mode), it will take longer. My guess is 2–3× for unfamiliar parts, but that isn't measured.

### By phase

| Phase | What's left | Days |
|---|---|---|
| **0** | Commit in groups (`git add -p`), push, PR, CI fixes | **1 – 2** |
| **8** | Nothing; the clang re-measure is counted in 13 | **0** |
| **9** (rest) | Copy, save, functions and line numbers in Assembly (0.5–1); Benchmark min/max and a separate clang table (1–1.5); test the missing-toolchain path (0.5); XCTest target with contract tests (1–1.5) | **3 – 4.5** |
| **10** | Bounds checks (3–5); freeing memory (4–7, the riskiest); native `strlen`/`memcpy`/`printf %d` after measuring (2–3). 10.4 is done | **9 – 15** |
| **11** | Interactive CFG (1.5–2.5); def-use in IR/SSA (1.5–2.5); preset comparison (2–3); register-allocation view (3–4); source → assembly (0.5–1) | **8.5 – 13** |
| **12** | Unsaved-changes protection (1, do early); find/replace and bracket matching (1–2); recent files and remembered settings (1); cancel button (0.5–1); clickable stages with status (1–2); UI audit and polish (1–2) | **5.5 – 9** |
| **13** | Arguments in registers (1.5–3); immediate shifts (0.5); same-session clang benchmark (0.25–0.5) | **2.5 – 4** |
| **14** | 5 missing docs plus README screenshots (3–4); release (1–2; notarization only if you have a developer account) | **4 – 6** |
| **Total** | | **≈ 34 – 54** |

### Release tiers

| Tier | Contents | Days | Running total |
|---|---|---|---|
| **v1.1: ship what's built** | Phase 0, the rest of 9, unsaved-changes protection, the native-backend and register-allocation docs, release | **8 – 10.5** | 8 – 10.5 |
| **v1.2: teaching depth** | Phase 11, the rest of Phase 12 | **13 – 21** | 21 – 31.5 |
| **v1.3: hardening and speed** | Phases 10 and 13 | **11.5 – 19** | 32.5 – 50.5 |
| **v2.0** | Remaining docs, final regression run, release | **2 – 3** | ≈ 34 – 54 |

**In calendar time:**
- at 5 days a week: about 7–11 weeks for everything, and about 2 weeks for v1.1;
- at 3 days a week, alongside coursework: about 11–18 weeks for everything, and about 3–4 weeks for v1.1.

**What would move these estimates:**
- **CI.** If the cmake build fails in a way that needs `CMakeLists.txt` work, add 1–2 days. Pushing once settles this.
- **Freeing memory (10.2)** could turn out to need a proper escape analysis: add 3–5 days. Its design note, written before any code, would settle it.
- **Cutting 10.2 and preset comparison (11.3)** saves 6–10 days with little loss for a teaching tool.

---

## 6. Recommended order

```
Phase 0  commit, push, CI green                          ← next
   │
   ├─ unsaved-changes protection (from Phase 12)         ← next, small, prevents data loss
   ▼
Phase 9 rest  →  release v1.1
   │
   ├────────────────────────┐
   ▼                        ▼
Phase 11 (teaching views)   Phase 10.1 bounds checks
   │                        │
   ▼                        ▼
Phase 12 (rest)             Phase 13 (args in registers)
   │                        │
   └──────────┬─────────────┘
              ▼
  Phase 10.2 / 10.3 (only if still wanted)
              ▼
  Phase 14: docs, v2.0
```

This order differs from the roadmap's in two places:
- **Unsaved-changes protection is pulled forward**, because it prevents data loss.
- **10.2, freeing memory, goes last**, because it's the riskiest item and the least visible to users.

---

## 7. The roadmap's coding-assistant prompts

| Prompt | Status | What to change |
|---|---|---|
| Common working rules (section 7) | **Use as is** | — |
| Phase 0 | **Use, with edits** | The audit and tests are done; start from "Review and commit in the groups of workflow §2.4". Say that `main.cpp` and `arm64.cpp` need `git add -p` |
| Phase 8 | **Obsolete** | Replace with "re-measure Phase 8 code against clang -O0/-O2 in one session" |
| Phase 9 | **Mostly obsolete** | Keep only: Assembly copy, save and navigation; Benchmark min/max and a separate clang table; the missing-toolchain test; contract tests. Delete `DiagnosticParser` |
| Phase 10 | **Use, with edits** | Remove 10.4 (done). Add: "messages must match the interpreter's byte for byte; `run_all.sh` compares them" |
| Phase 11 | **Use, with edits** | Say which views already exist (CFG, SSA, Processing) and that it must extend them. Register-allocation data should be loaded when its tab opens, not on every Run |
| Phase 12 | **Use, with edits** | Put the unsaved-changes protection first. Say that the editor is a custom `NSTextView` with its own gutter and must not get an `NSRulerView` |
| Phase 13 | **Replace** | The new list is in section 3, change 3 |
| Phase 14 | **Use, with edits** | Docs under `cppify/`, never the root `docs/` |

---

## 8. What was checked for this analysis

- `git log` and `git status`: none of Phases 6–9 is committed (the last commit, `a8aaeb4`, predates Phase 6), and all changes are under `cppify/`.
- The registry: 42 entries.
- `MiniCCore/src/cfg/dataflow.cpp` exists, as the roadmap says.
- The root `docs/` contains only the graded compiler's files.
- App sources:
  - `CodeEditor.swift`: highlighting, gutter, undo; no find bar, no bracket matching.
  - `CppifyApp.swift`: no unsaved-changes tracking, recent files or saved settings; the only cancellation is the internal clang task.
  - `ViewsPanel.swift`: the CFG blocks aren't clickable, and the Assembly text can't be selected.
  - `OutputPanel.swift` and `ProcessingPanel.swift`: they jump to source lines.
  - A search for `DiagnosticParser` found nothing.
- Results from 19 Nov: the suite at 1146 / 0, fuzz 183 / 0, and the app checked by hand on the gcd sample.
