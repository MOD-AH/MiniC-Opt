// Phase A step 7: contract tests between the app and the compiler it bundles.
//
// Each test runs the real minic-trace through CompilerService, exactly as the
// app does, and checks that its JSON still decodes into the app's types and
// says what the panels assume. They catch the two sides drifting apart: a field
// renamed in main.cpp, output that is not valid JSON (non-UTF-8 bytes, 8 Dec),
// or a native engine that disagrees with the interpreter.
//
// Run with `swift test` after build-app.sh has staged the current compiler.
import XCTest
@testable import Cppify

@MainActor
final class ContractTests: XCTestCase {
    let service = CompilerService()
    let settings = PipelineSettings()

    /// The samples the app ships: every one must decode and compile.
    func testEveryBundledSampleDecodesAndCompiles() async throws {
        let dir = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()   // package root
            .appendingPathComponent("Resources/samples")
        let files = try FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil)
            .filter { $0.pathExtension == "c" }
        XCTAssertGreaterThan(files.count, 0, "no samples found at \(dir.path)")
        for f in files {
            let source = try String(contentsOf: f, encoding: .utf8)
            let r = try await service.compile(source: source, stdin: "", pipeline: settings, optimize: true)
            XCTAssertTrue(r.ok, "\(f.lastPathComponent): \(r.diagnostics.map(\.message))")
            XCTAssertNotNil(r.run, "\(f.lastPathComponent): no run report")
            XCTAssertNotNil(r.engines, "\(f.lastPathComponent): no engine report")
        }
    }

    /// A program may print any byte; the trace must still be JSON (UTF-8).
    func testNonUTF8OutputDecodesAsReplacementCharacter() async throws {
        let source = "int main() {\n  putchar(72); putchar(255); putchar(105); putchar(10);\n  return 0;\n}\n"
        let r = try await service.compile(source: source, stdin: "", pipeline: settings, optimize: true)
        let out = try XCTUnwrap(r.run?.optimized.output)
        XCTAssertTrue(out.hasPrefix("H\u{FFFD}i\n"), "got \(out.debugDescription)")
    }

    /// Roadmap 10.2: memory that escapes a call survives a releasing call made
    /// afterwards, so the native engine agrees with the reference interpreter.
    func testNativeEngineAgreesWhenMemoryEscapes() async throws {
        let source = """
        int clobber() { int junk[16]; int i; for (i = 0; i < 16; i++) junk[i] = 7; return junk[3]; }
        int *make(int base) { int a[4]; int i; for (i = 0; i < 4; i++) a[i] = base + i; return a; }
        int main() { int *p = make(10); clobber(); printf("%d %d %d %d\\n", p[0], p[1], p[2], p[3]); return 0; }
        """
        let r = try await service.compile(source: source, stdin: "", pipeline: settings, optimize: true)
        let engines = try XCTUnwrap(r.engines)
        XCTAssertNil(engines.nativeError)
        let native = try XCTUnwrap(engines.native)
        XCTAssertEqual(native.output, engines.reference.output)
        XCTAssertTrue(native.output.hasPrefix("10 11 12 13\n"), "got \(native.output.debugDescription)")
        XCTAssertTrue(engines.allAgree)
    }

    /// A program that does not compile still yields a decodable report.
    func testCompileErrorIsReportedNotThrown() async throws {
        let r = try await service.compile(source: "int main() { return x; }\n", stdin: "", pipeline: settings, optimize: true)
        XCTAssertFalse(r.ok)
        XCTAssertFalse(r.diagnostics.isEmpty)
    }

    /// The Benchmark view's JSON, including the native engine's timing.
    func testBenchmarkDecodes() async throws {
        let b = try await service.benchmark(source: "int main() { int s = 0; int i; for (i = 0; i < 100; i++) s += i; return s % 7; }\n",
                                            stdin: "", pipeline: settings, runs: 1)
        XCTAssertEqual(b.runs, 1)
        XCTAssertNil(b.nativeError)
        XCTAssertNotNil(b.nativeMs)
    }

    /// Phase A step 9: this machine has the tools, so no problem is reported.
    /// (The missing case cannot be produced here without uninstalling them.)
    func testToolchainIsDetectedOnThisMachine() async {
        let why = await service.toolchainProblem()
        XCTAssertNil(why)
    }

    /// One counting rule for clang's listing and ours.
    func testInstructionCountSkipsDirectivesLabelsAndComments() {
        let text = "_main:\n  .p2align 2\n  mov x0, #1\n\tadd x0, x0, x0\n  ; -- End function\n  // line 3\nLbb:\n  ret\n"
        XCTAssertEqual(CompilerService.instructionCount(text), 3)
    }
}
