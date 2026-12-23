// Roadmap Phase D: the Dry Run tab's model, and its contract with the
// compiler's --dry-run events (MiniCCore/include/exec_trace.h).
import XCTest
@testable import Cppify

@MainActor
final class DryRunTests: XCTestCase {

    // A hand-written recording: no compiler needed.
    static let recording = """
    {"seq":0,"kind":"run_start","engine":"ast","session":"s1","entry":"main","limit":100}
    {"seq":1,"kind":"call","func":"main","depth":1,"args":[]}
    {"seq":2,"kind":"step","line":2,"col":5,"func":"main","depth":1,"vars":[{"name":"x","value":0}]}
    {"seq":3,"kind":"output","text":"hi\\n"}
    {"seq":4,"kind":"step","line":3,"col":5,"func":"main","depth":1,"vars":[{"name":"x","value":7},{"name":"p","value":{"ptr":1,"off":2}}]}
    {"seq":5,"kind":"return","func":"main","depth":1,"value":7}
    {"seq":6,"kind":"end","status":"finished","value":7,"steps":2}
    """

    func testParsesAndNavigatesByStatement() throws {
        let t = try DryRunTrace.parse(Self.recording, session: "s1", source: "")
        XCTAssertEqual(t.steps, [2, 4])
        XCTAssertEqual(t.output, "hi\n")
        XCTAssertEqual(t.output(at: 2), "")
        XCTAssertEqual(t.output(at: 4), "hi\n")
        XCTAssertEqual(t.end?.value, .int(7))
        XCTAssertFalse(t.truncated)
        XCTAssertEqual(t.events[2].summary, "line 2:5")
        // Forward visits each statement, then the end; back retraces it.
        XCTAssertEqual(t.nextStop(after: 0), 2)
        XCTAssertEqual(t.nextStop(after: 2), 4)
        XCTAssertEqual(t.nextStop(after: 4), 6)
        XCTAssertEqual(t.nextStop(after: 6), 6)
        XCTAssertEqual(t.previousStop(before: 6), 4)
        XCTAssertEqual(t.previousStop(before: 4), 2)
        XCTAssertEqual(t.previousStop(before: 3), 2)   // the output between: back to its statement
        XCTAssertEqual(t.previousStop(before: 2), 0)
        // What the second statement's state shows as changed.
        XCTAssertEqual(t.changedNames(at: 4), ["x", "p"])
        XCTAssertEqual(t.step(at: 4)?.vars?.last?.display, "→ #1 + 2")
    }

    func testRejectsAnotherSessionsRecording() {
        XCTAssertThrowsError(try DryRunTrace.parse(Self.recording, session: "s2", source: ""))
        XCTAssertThrowsError(try DryRunTrace.parse("", session: "s1", source: ""))
        XCTAssertThrowsError(try DryRunTrace.parse("{not json", session: "s1", source: ""))
    }

    // MARK: Against the bundled compiler (run build-app.sh first)

    let service = CompilerService()

    func testRecordsWhatTheProgramDoes() async throws {
        let src = """
        int sq(int x) { return x * x; }
        int main() {
            int t = 0;
            int a[3];
            for (int i = 0; i < 3; i++) { a[i] = sq(i); t = t + a[i]; }
            printf("%d\\n", t);
            return t;
        }
        """
        let t = try await service.dryRun(source: src, stdin: "", session: "contract", limit: 1000)
        XCTAssertEqual(t.end?.status, "finished")
        XCTAssertEqual(t.end?.value, .int(5))
        XCTAssertEqual(t.output, "5\n")
        XCTAssertEqual(t.events.filter { $0.kind == "call" && $0.func == "sq" }.count, 3)
        XCTAssertEqual(t.events.last?.steps, t.steps.count)
        // The array as the last statement sees it.
        let last = try XCTUnwrap(t.step(at: t.events.count - 1)?.vars)
        XCTAssertEqual(last.first { $0.name == "a" }?.display, "[0, 1, 4]")
        // Stepping forward from the first statement reaches the end in one
        // stop per statement, and stepping back returns to the start.
        var p = try XCTUnwrap(t.steps.first), stops = 0
        while p != t.events.count - 1 { p = t.nextStop(after: p); stops += 1 }
        XCTAssertEqual(stops, t.steps.count)
        while p != t.steps.first! { p = t.previousStop(before: p) }
    }

    /// Stop ends a recording that would otherwise run to the time limit.
    func testStopEndsARecording() async throws {
        let forever = "int main() { int x = 0; while (1) { x = x + 1; } return x; }"
        let started = Date()
        let recording = Task {
            try await service.dryRun(source: forever, stdin: "", session: "stop", limit: 1_000_000_000)
        }
        try await Task.sleep(for: .milliseconds(500))
        service.cancelDryRun()
        do {
            _ = try await recording.value
            XCTFail("a stopped recording must not return a trace")
        } catch CompilerService.ServiceError.cancelled {}
        XCTAssertLessThan(Date().timeIntervalSince(started), 5)
    }

    func testRuntimeErrorAndLimit() async throws {
        let crash = "int main() { int z = 0; printf(\"a\\n\"); return 1 / z; }"
        let e = try await service.dryRun(source: crash, stdin: "", session: "e", limit: 1000)
        XCTAssertEqual(e.end?.status, "error")
        XCTAssertEqual(e.output, "a\n")
        XCTAssertEqual(e.events.dropLast().last?.message, "division by zero")

        let forever = "int main() { int x = 0; while (1) { x = x + 1; } return x; }"
        let f = try await service.dryRun(source: forever, stdin: "", session: "f", limit: 300)
        XCTAssertTrue(f.truncated)
        XCTAssertEqual(f.events.count, 301)

        do {
            _ = try await service.dryRun(source: "int main() { return x; }", stdin: "", session: "c", limit: 10)
            XCTFail("an undeclared variable must not record")
        } catch CompilerService.ServiceError.doesNotCompile(let why) {
            XCTAssertTrue(why.hasPrefix("line "), why)
        }
    }
}
