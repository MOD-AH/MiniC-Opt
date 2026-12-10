# Phase A (stabilisation) — log, 8 Dec 2026

Plan: `CPPIFY_UPDATED_MASTER_ROADMAP_2026-12-07.md` §14 Phase A. Nothing committed or pushed.

| Step | Result |
|---|---|
| 1. Git status, root untouched | Done. `git diff HEAD` on root `src/ include/ tests/ scripts/ docs/` is empty; all work is under `cppify/`. |
| 2. run_all, fix placeholder | Done. `MiniCCore/scripts/run_all.sh`: **1,249 passed, 0 failed, exit 0** (no cmake on this machine, so its direct-compile path; no `timeout` either, so checks ran untimed). `2026-11-26_STATUS.md` line 78 placeholder replaced. |
| 3. build-app.sh, verify app | Done (Cppify was not running). App rebuilt 8 Dec 00:21. The bundled `minic-trace`/`libminicrt.a` are not byte-identical to `MiniCCore/build/` (SwiftPM rewrites resources on copy; cause not pinned down), so behaviour was checked instead: for all 87 `tests/programs/*.c`, `--emit-arm64` from the bundled binary is byte-identical to the fresh build, and every `--run-native` through the bundle matches `.expected`. The app UI itself was not launched. |
| 4. Finish 10.2 | Not started; design questions being resolved first (grill-me). |
| 5. CMake build of minicrt/unit_tests | Blocked: cmake is not installed. Needs approval to `brew install cmake`. |
| 6. Push + CI | Not done: needs explicit approval. |
| 7. XCTest contract tests | Not started. |
| 8. Non-UTF-8 output | **Finding.** Test: `putchar(72); putchar(255); putchar(105);`. `--run` and `--run-native` both print bytes `48 ff 69` (agree). `--trace-json` copies the raw `0xff` into JSON strings, so the trace file is **not valid UTF-8** (JSON requires UTF-8). The app survives only because `OutputBox` (`CompilerService.swift:346`) decodes with `String(decoding:as: UTF8.self)`, which turns the byte into U+FFFD before `JSONDecoder` sees it — from reading the code, not from running the app. Net effect: the user sees `H�i`; the actual byte is lost. Fix needs a decision (escape in the compiler, and how to show raw bytes). |
| 9. Missing-toolchain message | **Finding.** Compiler side checks `xcode-select -p` before native builds (`src/main.cpp:721`). App side `compareWithClang` only checks `/usr/bin/clang` exists (`CompilerService.swift:197`), which is always true (it is a stub), so with no toolchain the panel would blame the program ("could not compile this program as standalone C"). Simulating with `DEVELOPER_DIR=/nonexistent` makes `xcode-select -p` exit 0 while `c++` fails, but that is not the same as the tools being absent (where `xcode-select -p` fails); the real case is untested. |

## Overnight update (8 Dec, while the user slept)

| Step | Result |
|---|---|
| 4. 10.2 | **Implemented**, on by default, `--no-native-release` to turn off. 14 programs in `MiniCCore/tests/native_memory/` pass natively under a 1M-slot cap (52+ flag combinations checked by hand); the capped loop fails without release. 7 of 7 mutations caught (one needed a new test, `escape_callee_persists.c`). Peak memory 557.7 MB → 38.5 MB on the 100k-call program. Benchmarks emit byte-identical ARM64 with and without release. New run_all section added. Details: `MiniCCore/docs/native_memory.md`. |
| 5. CMake | `brew install cmake` (approved). Build was **broken**: 8 sources missing from both `minic` and `unit_tests` in `MiniCCore/CMakeLists.txt` (link errors). Added; all 4 targets build with no warnings, `ctest` 4/4. |
| 7. XCTest | `Cppify/Tests/CppifyTests/ContractTests.swift` + test target in `Package.swift`: 7 tests, all pass against the newly staged compiler (`swift test`). |
| 8. Non-UTF-8 | **Fixed** in `src/trace/trace_json.cpp`: malformed bytes become `�`, so the trace is always valid JSON. Unit test `trace_json_strings_are_always_valid_utf8` added. |
| 9. Toolchain | **Fixed** in the app: `toolchainProblem()` (xcode-select -p + directory exists) and a "NO TOOLCHAIN" message on the Compare card. Missing case still untested on a real machine without the tools. |
| App | Rebuilt with `build-app.sh` after these changes (Cppify was not running). |
| Final run_all | **1,264 passed, 0 failed, exit 0** (CMake build path; 15 new checks: 14 native_memory programs + the capped no-release check). |
| 6. Push/CI | Not done: needs explicit approval; nothing committed. |
