# Native memory: freeing the arena (roadmap 10.2) — design note

Status: **implemented 8 Dec 2026** (Phase A step 4), as designed below. Written 3 Dec,
before any code. On by default; `--no-native-release` turns it off for A/B checks.

What was built and measured:

- `releasingFunctions()` / `escapeScan()` in `src/backend/arm64.cpp`; the save/restore in
  `emitFunctionOnce` (a frame slot after the queued arguments, `// 10.2:` marks it in
  `--emit-arm64`); `minic_top`, lazy trimming, zeroing below the high-water mark and the
  test-only `MINIC_RT_ARENA_SLOTS` cap in `runtime/minic_rt.cpp`.
- Tests: `tests/native_memory/` (14 programs, each the reference output under `--run`),
  run natively by `run_all.sh` under a 1M-slot cap with `--no-opt`, `--preset=optimized`,
  `--native-checks` and `--isel=dragon`; `release_loop.c` must also exhaust the cap with
  `--no-native-release`.
- Mutation checks (each rule removed on a scratch copy, then the 14 programs run): dropping
  the store rule, the global rule, the `storesArgs` rule, the "new argument makes the
  result new" rule, the `returnsNew` rule, the "caller of a function that persists
  persists" rule, or the zeroing of reused memory is each caught. The caller rule was
  missed at first; `escape_callee_persists.c` was added for it.
- Peak memory, 100,000 calls of a function with `int buf[1000]` (`/usr/bin/time -l`, the
  largest process): 557.7 MB without release, 38.5 MB with it (most of that is likely
  `minic` itself), same output.
- Cost: 268 of 276 compilations (all `tests/programs`, `opt`, `boundary`, `ssa` and the 5
  benchmarks, `--no-opt` and `--preset=optimized`) emit byte-identical ARM64 with and
  without release, the benchmarks included, so they pay nothing. The other 8 are the 4
  programs that have a releasing function.
- Not done: `free()` still does nothing, so a long loop of `malloc` inside a function that
  keeps the blocks still grows the arena (by design: see Rejected alternatives).

## The problem

Native code keeps every value in one arena of 8-byte slots (`runtime/minic_rt.cpp`).
`alloc()` bumps `top` and never gives anything back. Every evaluation allocates afresh:

- a local array, each time its declaration runs (an array declared in a loop body
  allocates on every iteration);
- a string literal used as a value (`puts("hi")`, `char *s = "abc"`), each time it is
  evaluated (IRGen emits `ALLOC_ARRAY` plus one `STORE_INDEX` per character;
  only a printf-style format is a `STRING_CONST`);
- a struct passed or assigned by value (a copy: `ALLOC_ARRAY` + `COPY_BLOCK`);
- `malloc`, `calloc`, `realloc`, `strdup` (the runtime copies the interpreter's result
  into fresh arena storage); `free` does nothing.

So a function with `int buf[1000];` called 100,000 times touches 800 MB, and enough
calls end in `out of memory (native arena exhausted)` (2^30 slots). The interpreter
does not have this problem: its arrays are reference-counted (`shared_ptr`) and go away
when nothing points to them. That is also why its `free` can be a no-op.

## What must not change

The native engine must keep printing exactly what `--run` prints, for every program the
interpreter runs, including ones C calls undefined. The interpreter keeps an array alive
as long as anything points to it, so a function may return a local array or a string
literal it created, or store a pointer to one in a global, and the caller can still use
it. Freeing must never be visible: memory is reused only when nothing can reach it.

## Design: release at return, decided by a whole-program escape analysis

At entry, a function that qualifies saves the arena top in a frame slot. At its return
label (every `RET` and the fall-through end branch there) it writes the saved value back.
That frees, at once, everything allocated during the call, by it and by everything it
called, so it is safe only if none of it is reachable afterwards.

**The analysis.** It runs over the optimized IR of the whole program before code
generation. Within one function, a name is *new* if some definition of it comes from:

- `ALLOC_ARRAY`;
- a call to an allocating built-in (`malloc`, `calloc`, `realloc`, `strdup`);
- a call to a user function that may return new memory (`returnsNew`, below);
- any call that is passed a new value (the result may point into it: `strchr`,
  `strcpy`, `memcpy`, or a user function returning its parameter);
- arithmetic or a copy of a new value (pointer arithmetic).

Values loaded from memory (`LOAD_INDEX`) are not new: a new pointer can only get into
memory through a store, and that store already disqualifies the function.

For each user function, iterated to a fixed point over the call graph (flags only go
from false to true, so recursion terminates):

| Flag | True when |
|---|---|
| `returnsNew(f)` | a `RET` returns a new value |
| `storesArgs(f)` | a value derived from a parameter is stored (`STORE_INDEX` value), assigned to a global, or passed to a callee with `storesArgs` |
| `persists(f)` | a new value is stored, assigned to a global, or passed to a callee with `storesArgs` (or to a built-in that keeps pointers); or `f` calls a function with `persists` |

A function **releases at return** when `!persists(f) && !returnsNew(f)`, it is not
`main` (the program ends there) or the global initializer, and it can allocate at all
(it has an `ALLOC_ARRAY`, calls an allocating built-in, or calls a function with
`returnsNew`). A function that releases leaves nothing behind, so callers need no
knowledge of it beyond its flags. A function that returns new memory (`label()` in
`native_abi_mix.c` returns string literals) does not release, and its caller frees that
memory when the caller returns, if the caller qualifies.

Everything the interpreter relies on still works, because each case disqualifies the
function: returning a local array (`returnsNew`); storing a pointer to one in a global
or in memory (`persists`); handing one to a function that keeps it (`storesArgs`).
The cost of being conservative is only memory that is not reclaimed.

**Generated code** (any isel; three instructions each way, no call):

```
entry:   adrp x16, _minic_top@PAGE ; ldr x9, [x16, _minic_top@PAGEOFF] ; str x9, [sp, #mark]
Lret:    ldr x9, [sp, #mark] ; adrp x16, _minic_top@PAGE ; str x9, [x16, _minic_top@PAGEOFF]
```

x0/d0 hold the return value at `Lret`, and only x9 and x16 are used, so they survive.

**Runtime changes** (`minic_rt.cpp`):

- `top` becomes an exported `long long minic_top`.
- `allocs` (start → length, used by `owner()` for library calls and `COPY_BLOCK`
  bounds) is trimmed lazily: every entry at or above `minic_top` is dead, because
  allocation is a bump. `alloc()` and `owner()` erase them first.
- **Reused memory must be zeroed.** The back end skips the zero-filling stores after an
  `ALLOC_ARRAY` because fresh mmap memory is zero (`fresh` in `emitFunctionOnce`). With
  reuse, `alloc()` keeps a high-water mark and zeroes whatever part of a new allocation
  lies below it.
- Under `--native-checks`, a new allocation rewrites the shadow entries of its own slots.
  Entries left from freed allocations above it are only reachable through a dangling
  pointer, which the analysis rules out.

## Tests and measurements to write with it

- A test-only cap on the arena, e.g. `MINIC_RT_ARENA_SLOTS` (a limit on `top`, not the
  reservation: the shadow table's offset of 2^30 slots is fixed in generated code).
  A program that calls a function with a 1,000-slot local array 100,000 times must then
  run under a cap of 1M slots, and must fail without release: a fast, deterministic test.
- Programs for every disqualifying case, each printing through the reference (all must
  equal `--run`): return a local array; return a string literal (`label()`); a
  pointer to a local stored in a global, and in a heap block; a linked list of
  `malloc`ed nodes kept in a global; `strdup` results kept in an array; a struct
  returned by value; recursion with local arrays; a releasing function called in a
  loop from another that releases.
- Mutation checks: drop each `persists` rule, the `storesArgs` rule, the "any new
  argument makes the result new" rule, and the zeroing of reused memory. Each must be
  caught.
- Peak memory before and after with `/usr/bin/time -l` on the loop above, and the
  benchmark suite A/B in one session (the entry/exit cost is six instructions).

## Rejected alternatives

- **Free list driven by `free()`.** Only `malloc`'s blocks are ever passed to `free`,
  which is not where the growth comes from (locals, literals and copies are), and
  native use-after-free would then differ from `--run`.
- **Hoisting string literals to static storage.** Correct C, but it changes the IR for
  every engine and the golden IR files, and does nothing for local arrays.
- **Reference counting in native code.** Costs on every pointer copy, and is what the
  interpreter already does; it would be a different back end.
