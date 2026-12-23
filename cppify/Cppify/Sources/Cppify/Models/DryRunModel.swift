import Foundation

/// Dry Run (roadmap Phase D): a recording of one run, made by
/// `minic-trace --dry-run`, that the user moves through. Nothing re-executes
/// when they step: every position shows what the compiler recorded there.
///
/// The events are documented in MiniCCore/include/exec_trace.h.

/// A runtime value as the recorder writes it: a number, a string, a pointer
/// (`{"ptr": object, "off": slot}`), or null.
enum DryValue: Decodable, Hashable, Sendable {
    case int(Int64)
    case double(Double)
    case text(String)
    case pointer(object: Int, offset: Int)
    case none

    init(from decoder: Decoder) throws {
        let c = try decoder.singleValueContainer()
        if c.decodeNil() { self = .none; return }
        if let i = try? c.decode(Int64.self) { self = .int(i); return }
        if let d = try? c.decode(Double.self) { self = .double(d); return }
        if let s = try? c.decode(String.self) { self = .text(s); return }
        struct Ptr: Decodable { let ptr: Int; let off: Int }
        let p = try c.decode(Ptr.self)
        self = .pointer(object: p.ptr, offset: p.off)
    }

    var display: String {
        switch self {
        case .int(let i): return String(i)
        case .double(let d): return String(format: "%g", d)
        case .text(let s): return "\"\(s)\""
        case .pointer(let o, let off): return off == 0 ? "→ #\(o)" : "→ #\(o) + \(off)"
        case .none: return "—"
        }
    }
}

struct DryVar: Decodable, Hashable, Sendable {
    let name: String
    let global: Bool?
    let value: DryValue?
    /// An array or struct: its slot count, and the first slots (at most 64).
    let len: Int?
    let items: [DryValue]?

    var display: String {
        guard let items, let len else { return value?.display ?? "—" }
        let shown = items.map(\.display).joined(separator: ", ")
        return "[" + shown + (len > items.count ? ", … \(len - items.count) more" : "") + "]"
    }
}

struct DryEvent: Decodable, Identifiable, Sendable {
    let seq: Int
    let kind: String
    var id: Int { seq }
    // run_start
    let engine: String?, session: String?, limit: Int?
    // step, branch, error
    let line: Int?, col: Int?
    // step, call, return
    let `func`: String?, depth: Int?
    let vars: [DryVar]?
    // branch
    let taken: Bool?
    // call / return / end
    let args: [DryValue]?
    let value: DryValue?
    // output, error, end
    let text: String?, message: String?, status: String?, steps: Int?

    /// One line for the trace table.
    var summary: String {
        switch kind {
        case "run_start": return "run starts (\(engine ?? "?") engine)"
        // With the column: `int i, n, s;` is three steps on one line.
        case "step": return "line \(line ?? 0)" + (col.map { ":\($0)" } ?? "")
        case "branch": return "condition on line \(line ?? 0) is \(taken == true ? "true" : "false")"
        case "call": return "call \(self.func ?? "?")(\((args ?? []).map(\.display).joined(separator: ", ")))"
        case "return": return "\(self.func ?? "?") returns \(value?.display ?? "nothing")"
        case "output": return "prints \(String(reflecting: text ?? ""))"
        case "error": return "runtime error: \(message ?? "")"
        case "end":
            switch status {
            case "finished": return "run ends: main returned \(value?.display ?? "?")"
            case "error": return "run ends with the error above"
            default: return "recording stops: event limit reached"
            }
        default: return kind
        }
    }
}

/// One finished recording, with everything a position needs precomputed so
/// that moving through 20,000 events does no work proportional to the trace.
struct DryRunTrace: Sendable {
    let events: [DryEvent]
    /// Indices of the step events: the positions Step Forward and Back visit.
    let steps: [Int]
    /// For each event, which step (an index into `steps`) holds the state it
    /// shows: the latest step at or before it, nil before the first.
    let stepOrdinal: [Int?]
    /// All the program printed, and for each event how much of it existed then.
    let output: String
    let outputLength: [Int]
    let source: String

    var end: DryEvent? { events.last?.kind == "end" ? events.last : nil }
    var truncated: Bool { end?.status == "truncated" }
    var limit: Int? { events.first?.limit }

    enum ParseError: LocalizedError {
        case noEvents, notTheRequestedRun, unreadable(String)
        var errorDescription: String? {
            switch self {
            case .noEvents: return "The compiler produced no Dry Run events."
            case .notTheRequestedRun: return "The recording belongs to an earlier run."
            case .unreadable(let why): return "The Dry Run recording could not be read: \(why)"
            }
        }
    }

    /// Parses `minic-trace --dry-run` output: one JSON object per line. The
    /// session must be the one this run asked for, so a slow earlier run can
    /// never fill the panel after a newer one started.
    static func parse(_ ndjson: String, session: String, source: String) throws -> DryRunTrace {
        let lines = ndjson.split(separator: "\n", omittingEmptySubsequences: true)
        guard !lines.isEmpty else { throw ParseError.noEvents }
        let joined = "[" + lines.joined(separator: ",") + "]"
        let events: [DryEvent]
        do {
            events = try JSONDecoder().decode([DryEvent].self, from: Data(joined.utf8))
        } catch {
            throw ParseError.unreadable(String(describing: error))
        }
        guard events.first?.kind == "run_start", events.first?.session == session else {
            throw ParseError.notTheRequestedRun
        }
        // One pass, nothing per event that grows with the trace: String.count
        // walks the whole string, so the length is kept as a running total.
        var steps: [Int] = [], ordinal: [Int?] = [], lengths: [Int] = []
        var output = "", printed = 0
        for (i, e) in events.enumerated() {
            if e.kind == "step" { steps.append(i) }
            if e.kind == "output", let t = e.text { output += t; printed += t.count }
            ordinal.append(steps.isEmpty ? nil : steps.count - 1)
            lengths.append(printed)
        }
        return DryRunTrace(events: events, steps: steps, stepOrdinal: ordinal,
                           output: output, outputLength: lengths, source: source)
    }

    /// What had been printed when event `i` happened.
    func output(at i: Int) -> String { String(output.prefix(outputLength[i])) }

    /// The step whose state event `i` shows.
    func step(at i: Int) -> DryEvent? { stepOrdinal[i].map { events[steps[$0]] } }

    /// The next step after event `i`, or the last event when none is left.
    func nextStop(after i: Int) -> Int {
        let k = stepOrdinal[i].map { $0 + 1 } ?? 0
        if k < steps.count, steps[k] > i { return steps[k] }
        if let later = steps.first(where: { $0 > i }) { return later }   // only before the first step
        return events.count - 1
    }

    /// The step before the one event `i` shows, or the first event.
    func previousStop(before i: Int) -> Int {
        guard let k = stepOrdinal[i] else { return 0 }
        if steps[k] < i { return steps[k] }      // between steps: back to the one in force
        return k > 0 ? steps[k - 1] : 0
    }

    /// Names whose value differs from the step before `i`'s step, in the same
    /// function: what that statement changed.
    func changedNames(at i: Int) -> Set<String> {
        guard let k = stepOrdinal[i], k > 0 else { return [] }
        let now = events[steps[k]], before = events[steps[k - 1]]
        guard now.func == before.func, now.depth == before.depth else { return [] }
        let old = Dictionary((before.vars ?? []).map { ($0.name, $0) }, uniquingKeysWith: { a, _ in a })
        return Set((now.vars ?? []).filter { old[$0.name] != $0 }.map(\.name))
    }
}
