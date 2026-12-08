# Explorer preset: progress log (started 26 Nov 2026)

What the user asked for, and decided on 26 Nov:
- A new preset, **Explorer**, next to Correctness / Balanced / Classic / Optimized / Custom.
- With it, a dropdown for every compiler stage, offering about five ways to do that stage.
- Build **all** of it. Implement everything fully; no scaffolds left for the user.
- **No commits, no pushes**: everything stays local. Snapshot backups go in `5-backups-and-tools/`.
- LR(0) and SLR: they parse when their tables have no conflicts, and show the conflicts when they do.
- Stage 4 (semantic analysis): no symbol-table dropdown. Optionally a scope view at the end.

## Rules every option follows

- **The registry is the single list of options.** Each choice has a `flag` field; until an option passes its check it is `Planned`, and the compiler refuses a Planned flag with exit code 3.
- **An option changes how a stage works, never what the program means.** `scripts/explorer_check.py` checks every option against the default on every test program, plus each option's own unit tests.

## Status

| Stage | Option | State | Check |
|---|---|---|---|
| Data-flow | round-robin (default), worklist, reverse postorder, bit vectors | ✅ | optimized IR and native assembly byte-identical on 129 programs × 3 outputs; a mutant worklist is caught (240 of 387 differ) |
| Dominators | iterative (default), Cooper–Harvey–Kennedy | ✅ | IR byte-identical, 258 checks |
| Recovery | stop at first error | ✅ | exactly the default's first diagnostic, under both parsers |
| Code generation | naive (Phase 6 style) | ✅ | native = `--run` on 129 programs |
| Register allocation | none | ✅ | native = `--run` on 129 programs |
| IR view | triples, indirect triples, DAG per block (quads and SSA already existed) | ✅ | `test_ir_views.cpp` (4 tests, the Dragon book's a = b * -c + b * -c); every view renders for all 129 programs |
| App | the Explorer preset and per-stage dropdowns, plus IR, Parser and Scopes tabs in Views, and the lexer's automaton sizes in Tokens | ✅ built; checked by offscreen render (the open copy was left alone) | `swift build` clean; `Cppify --render-snapshots … --explorer` |
| Parser | LALR(1), canonical LR(1) parse; LR(0), SLR(1), LL(1) refuse with their conflicts | ✅ | state counts equal Bison's: LALR 334, CLR 1,606 (LALR is built from those 1,606, merged by core). LR(0) has 264 conflicts; SLR(1) has 2, both on ':' (label against `?:`); LL(1) has 10, the genuine reasons C needs 2-token lookahead (labels, casts, trailing commas, declarators). LALR and CLR give the same AST as Bison on 129 programs, and the same first-error position on 16 negative tests. `test_table_parsers.cpp`: 5 tests |
| Lexer | flex, Thompson NFA + subset construction + Hopcroft, direct method (followpos) | ✅ | the same 87 rules, generated from one list (`scripts/gen_lexers.py`), with the same actions (`TableLexer`). Tokens and diagnostics identical to the hand-written lexer on every test file and on 1,000 fuzzed inputs (`lexfuzz.py` now compares all 5 lexers). Hopcroft's minimal DFA is 193 states; the direct method builds 204, which also minimize to 193, so the two constructions agree. `test_table_lexer.cpp`: 3 tests |
| Register allocation | local per block, usage counts (Dragon book), Chaitin–Briggs graph colouring | ✅ | native = `--run` on 129 programs each; a mutant colouring that ignores neighbours fails 60 of 60 |
| Code generation | Dragon-book simple generator, maximal munch, dynamic programming | ✅ | native = `--run`: munch and DP 130 programs each, Dragon 390 (three presets); every generator × allocator on 44 programs |
| Execution | stack VM | ✅ | output = `--run` under three presets, 390 checks |
| Recovery | phrase-level, error productions | ✅ | never fire on valid programs; first error where panic mode's is; 18 pinned repairs equal the hand-corrected programs' trees (171 + 175 checks) |
| Scopes (stage 4, no menu) | `--dump-scopes`, Views → Scopes | ✅ | 2 unit tests |

## Where things are

- **Registry:** `MiniCCore/src/opt/pipeline.cpp`. The flags table is at the end of `techniqueRegistry()`; `techniqueForFlag()` looks a flag up.
- **Command-line choices:** `MiniCCore/src/main.cpp` (`applyChoice`, `writeChoices`, `irViewText`). The trace JSON carries `choices`, `irView` and `solverStats`.
- **Solvers:** `src/cfg/dataflow.cpp`. **Dominator methods:** `src/cfg/cfg.cpp`.
- **IR views:** `include/ir_views.h`, `src/ir/ir_views.cpp`.
- **Back-end options:** `Arm64Options` in `include/arm64.h`.
- **Checks:** `MiniCCore/scripts/explorer_check.py <minic> [section...]`.
- **Backup** before this work: `5-backups-and-tools/explorer-start-2026-11-26/`.

## Later on 26 Nov: the last three Planned entries built

**Dragon-book simple code generator (`--isel=dragon`).** Names live in memory and are cached in callee-saved registers one basic block at a time, using register/address descriptors and getReg. Dirty names are stored at a block end only when their live interval reaches it, and the pool is sized to the most names any one block touches.
- Checks: 390 (130 programs × `--no-opt`/classic/optimized), native output = `--run`. Its assembly is byte-identical under all 5 `--regalloc` values (it ignores them).
- New test: `tests/programs/native_dragon.c`.
- Mutants caught: no block-end stores (77/130 differ, 49 hang), never store (78/130), evict without store, and no load for a destination the same quad also reads.
- Static measurements (84 programs, optimized):

  | | instructions | frame loads | frame stores |
  |---|---|---|---|
  | none | 17,458 | 2,489 | 2,988 |
  | dragon | 16,674 | 1,432 | 2,259 |
  | linear | 14,266 | 557 | 1,600 |

**Phrase-level recovery (`--recovery=phrase`).** One-token repairs (delete, insert a closer, replace) plus a placeholder operand. After a repair, diagnostics are suppressed for 3 tokens (yacc's rule). `syn02` goes from 3 errors to 1.

**Error productions (`--recovery=productions`).** Nine rules for anticipated mistakes:
- a condition without parentheses;
- an untyped parameter;
- implicit `int`;
- `;` missing before `}` or at the end of a line;
- `;` missing after a struct;
- `for (a, b, c)`;
- Pascal `:=`;
- a missing or trailing `,` between arguments.

`syn04` goes from 4 errors to 1.

**Recovery tests.** `tests/recovery/` holds 18 faulty programs. Each has pinned diagnostics (`.phrase`/`.productions`) and a hand-corrected `.fixed.c`, whose tree the repair must equal.
- `explorer_check recovery`: phrase 171 checks and productions 175, all OK. Neither strategy fires on any valid program, and the first error always stands where panic mode's does.
- Mutants caught: insertion off (4 files differ); a production that fires on every condition (74 differ). An earlier mutant was equivalent and is not counted.

**`run_all.sh`.**
- New "Recovery strategies" section, which fails if the suite is empty.
- Staleness check for `gen_lexers.py` and the flex output.
- `tests/recovery` is treated as syntax-error files in the Bison agreement loop.

**App.** `SnapshotRenderer --explorer` renders the panels with a trace's choices; the grid shows the Dragon and productions choices. Cppify.app itself was **not** rebuilt, because the user's copy was running.

**What the first full run found.** 1,221 passed and 1 failed. The failure: `registry.json` was stale, because I flipped phrase and productions to Available without regenerating it. It's regenerated now. The "41 of 43 choices built" seen in the app came from the same stale copy, and the grid now says 43 of 43. The only planned entries left are the optimizer passes `inline`, `loop-unroll` and `vectorize`, which are not Explorer choices.

## Evening, 26 Nov: finishing

- **Grid warning fixed.** `engine.native` and every `regalloc.*` entry required `codegen.arm64`, the standard selector specifically. So choosing naive, munch or dp produced a false "…needs AArch64 instruction selection; until then it is ignored". Now:
  - `engine.native` requires `ir.tac`;
  - the allocators require `analysis.liveness`, which they all use;
  - `codegen.dragon` lists the five allocators in `conflictsWith`.

  The grid now warns about conflicts too, so Dragon says "…does not use the register allocation choice, so Linear-scan register allocation is ignored" (true), and munch with graph colouring shows no warning. Both checked by offscreen render.
- **Stage-8 chip.** It used to be hard-coded to "ARM64 · linear scan". Under Explorer it now names the chosen generator and allocator, for example "ARM64 · Dragon book" or "ARM64 · maximal munch · graph colouring".
- **Scope view (stage 4's replacement for a menu).** The symbol table keeps a record of every scope: what it was for, its line, its parent, and what it declared. Lookups never read the record, so analysis is unchanged.
  - `minic --dump-scopes` prints the tree, and `--trace-json` carries `scopes`.
  - The app has a Views → Scopes tab.
  - Shadowing shows directly: in the sample, the outer `x` is slot 0 and the inner `x` slot 2, and a `for` counter sits in its own block.
  - Two new unit tests: records outlive their scopes, and nesting and shadowing are as entered. Unit total 303.
- **Fuzzer** (`scripts/fuzz.py`) now also checks four Explorer configurations against clang:
  - NFA lexer with the LALR parser;
  - the stack VM;
  - native code with Dragon;
  - native code with DP tiling and graph colouring.
- **README** has an Explorer section with every flag, checked against the registry.
- **Cppify.app** was rebuilt with `build-app.sh` (you ran it from `MiniCCore/`, where it doesn't exist; it lives in `cppify/`). It will be rebuilt once more after the final run, for the scope view and the chip. Your open copy keeps its old registry until it is relaunched.
- **Nothing is committed or pushed.** The root compiler is untouched.
