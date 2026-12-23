import SwiftUI

@main
struct CppifyApp: App {
    @State private var model = AppModel()
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var appDelegate

    init() {
        SnapshotRenderer.runIfRequested()   // exits when asked to; otherwise does nothing
    }

    var body: some Scene {
        WindowGroup("Cppify — MiniC Optimizing Compiler") {
            MainWindow(model: model)
                .frame(minWidth: 1100, minHeight: 700)
                .preferredColorScheme(.dark)
        }
        .windowStyle(.hiddenTitleBar)
        .commands {
            CommandGroup(replacing: .newItem) {
                Button("New") { model.newDocument() }.keyboardShortcut("n")
                Button("Open…") { model.openDocument() }.keyboardShortcut("o")
                Menu("Open Recent") {
                    ForEach(model.recentFiles, id: \.self) { url in
                        Button(url.lastPathComponent) { model.open(url) }
                    }
                    Divider()
                    Button("Clear Menu") { model.recentFiles = [] }.disabled(model.recentFiles.isEmpty)
                }
                Button("Save") { model.saveDocument() }.keyboardShortcut("s")
            }
            TextEditingCommands()   // Edit → Find…, Find and Replace…, Find Next (roadmap 12.1)
            CommandMenu("Samples") {
                ForEach(model.samples) { sample in
                    Button(sample.name) { model.load(sample) }
                }
            }
            CommandMenu("Build") {
                Button("Run") { Task { await model.compileAndRun() } }
                    .keyboardShortcut("r")
                    .disabled(model.state == .compiling)
                Button("Stop") { model.stop() }
                    .keyboardShortcut(".")
                    .disabled(model.state != .compiling)
                Divider()
                Button("Record Dry Run") { Task { await model.recordDryRun() } }
                    .keyboardShortcut("r", modifiers: [.command, .shift])
                    .disabled(model.dryRunPhase == .recording)
                Button("Step Forward") { model.stepDryRun(forward: true) }
                    .keyboardShortcut("]")
                    .disabled(model.dryRun == nil)
                Button("Step Back") { model.stepDryRun(forward: false) }
                    .keyboardShortcut("[")
                    .disabled(model.dryRun == nil)
                Button(model.dryRunPlaying ? "Pause" : "Play") {
                    model.dryRunPlaying ? model.pauseDryRun() : model.playDryRun()
                }
                    .keyboardShortcut("p", modifiers: [.command, .shift])
                    .disabled(model.dryRun == nil)
            }
        }
    }
}

/// Asks before quitting with unsaved edits (roadmap 12.1).
final class AppDelegate: NSObject, NSApplicationDelegate {
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        MainActor.assumeIsolated { AppModel.current?.confirmDiscard() ?? true } ? .terminateNow : .terminateCancel
    }
}

@Observable
@MainActor
final class AppModel {
    /// The one model, for the app delegate's quit check.
    static weak var current: AppModel?

    var source: String = AppModel.starterProgram
    /// The text as last opened, saved or loaded: edits since then would be lost
    /// by New, Open, a sample or Quit, so those ask first (roadmap 12.1).
    var savedSource: String = AppModel.starterProgram
    var isDirty: Bool { source != savedSource }
    /// Supplied to the program's stdin, one value per line, for read_int().
    var programInput: String = ""
    var documentURL: URL?
    var state: CompilerState = .idle

    var result: CompileResult?
    var clang: ClangComparison?
    var clangUnavailable: String?        // set when the toolchain itself is missing (Phase A step 9)
    var serviceError: String?

    // Timing of the latest Run, shown by the toolbar timer. Measured, never
    // estimated: each is a wall-clock interval around the real process.
    var runStartedAt: Date?
    var compileSeconds: Double?          // MiniC: compile + optimize + both interpreted runs
    var compareSeconds: Double?          // clang -O0/-O2 and the native run
    var comparing = false
    var timedOut = false

    var optimizationOn = true { didSet { UserDefaults.standard.set(optimizationOn, forKey: "optimizationOn") } }
    /// Files opened or saved, newest first (File → Open Recent, roadmap 12.2).
    var recentFiles: [URL] = (UserDefaults.standard.stringArray(forKey: "recentFiles") ?? []).map { URL(fileURLWithPath: $0) } {
        didSet { UserDefaults.standard.set(recentFiles.map(\.path), forKey: "recentFiles") }
    }
    /// What the Pipeline tab chose (roadmap 5.1).
    var pipeline = PipelineSettings.safeDefaults {
        didSet {
            // Remembered across launches (roadmap 12.2).
            if let data = try? JSONEncoder().encode(pipeline) { UserDefaults.standard.set(data, forKey: "pipeline") }
        }
    }
    /// The compiler's technique registry, read once at launch.
    var techniques: [Technique] = []
    var viewTab: ViewTab = .tokens
    var bench: BenchResult?
    var benchRunning = false
    var benchError: String?
    var benchRuns = 9

    var selectedTab: DockTab = .processing
    /// Which (sweep, pass) the Processing panel is showing.
    var selection: PassSelection?
    /// Line the editor should scroll to and mark, set by clicking an edit.
    var highlightedLine: Int?
    /// Line holding the editor's cursor; Views → Assembly marks its code (11.5).
    var cursorLine: Int?

    private let service = CompilerService()

    init() {
        AppModel.current = self
        // Settings saved by an earlier launch. Unreadable ones (an older
        // format) fall back to the defaults rather than failing the launch.
        if let data = UserDefaults.standard.data(forKey: "pipeline"),
           let saved = try? JSONDecoder().decode(PipelineSettings.self, from: data) {
            pipeline = saved
        }
        if UserDefaults.standard.object(forKey: "optimizationOn") != nil {
            optimizationOn = UserDefaults.standard.bool(forKey: "optimizationOn")
        }
        Task {
            self.techniques = await service.techniques()
            self.dropUnknownChoices()
        }
    }

    /// A remembered Explorer choice this compiler no longer offers goes back
    /// to its default, so an upgrade cannot leave a flag every compile rejects.
    private func dropUnknownChoices() {
        guard !techniques.isEmpty else { return }
        for row in PipelineSettings.explorerRows {
            let value = pipeline[keyPath: row.key]
            if value.isEmpty { continue }   // recovery "": the parser's own
            let known = techniques.contains { $0.kind == row.kind && $0.choiceValue == value && $0.available }
            if !known { pipeline[keyPath: row.key] = PipelineSettings.safeDefaults[keyPath: row.key] }
        }
    }

    private func noteRecent(_ url: URL) {
        recentFiles = [url] + recentFiles.filter { $0 != url }.prefix(9)
    }

    /// File → Open Recent.
    func open(_ url: URL) {
        guard confirmDiscard() else { return }
        let text: String
        do {
            text = try String(contentsOf: url, encoding: .utf8)
        } catch {
            recentFiles.removeAll { $0 == url }
            showError("Couldn't open \(url.lastPathComponent)", error)
            return
        }
        source = text
        savedSource = text
        documentURL = url
        noteRecent(url)
        result = nil; clang = nil; clangUnavailable = nil; state = .idle
    }

    /// Ends the running compile and program (and the clang comparison).
    func stop() { service.cancelRuns() }

    // MARK: Dry Run (roadmap Phase D)

    enum DryRunPhase: Equatable {
        case empty, recording, ready, failed(String)
    }
    var dryRunPhase: DryRunPhase = .empty
    var dryRun: DryRunTrace?
    /// The event the Dry Run tab shows: its row is selected, its step's line
    /// is marked in the editor, its variables and output are the ones shown.
    var dryRunPosition = 0 {
        didSet { if let t = dryRun, let line = t.step(at: dryRunPosition)?.line { highlightedLine = line } }
    }
    var dryRunPlaying = false
    /// Events recorded before the compiler stops a run that has not finished.
    static let dryRunLimit = 20_000
    private var dryRunSession: String?
    private var player: Task<Void, Never>?

    /// Records the program in the editor, with the Input box as stdin.
    func recordDryRun() async {
        pauseDryRun()
        let session = UUID().uuidString
        dryRunSession = session
        dryRunPhase = .recording
        selectedTab = .dryRun
        do {
            let t = try await service.dryRun(source: source, stdin: programInput,
                                             session: session, limit: Self.dryRunLimit)
            guard dryRunSession == session else { return }   // a newer recording started
            dryRun = t
            dryRunPhase = .ready
            dryRunPosition = t.steps.first ?? 0
        } catch CompilerService.ServiceError.cancelled {
            guard dryRunSession == session else { return }
            dryRunPhase = dryRun == nil ? .empty : .ready      // Stop keeps the last recording
        } catch {
            guard dryRunSession == session else { return }
            dryRunPhase = .failed(error.localizedDescription)
        }
    }

    func stopDryRun() {
        pauseDryRun()
        service.cancelDryRun()
    }

    func stepDryRun(forward: Bool) {
        guard let t = dryRun else { return }
        pauseDryRun()
        dryRunPosition = forward ? t.nextStop(after: dryRunPosition) : t.previousStop(before: dryRunPosition)
    }

    func restartDryRun() {
        pauseDryRun()
        dryRunPosition = dryRun?.steps.first ?? 0
    }

    /// Steps forward on its own, a few statements a second, to the end.
    func playDryRun() {
        guard let t = dryRun, !dryRunPlaying else { return }
        if dryRunPosition == t.events.count - 1 { dryRunPosition = t.steps.first ?? 0 }
        dryRunPlaying = true
        player = Task { [weak self] in
            while !Task.isCancelled {
                try? await Task.sleep(for: .milliseconds(350))
                guard let self, !Task.isCancelled, let t = self.dryRun else { return }
                let next = t.nextStop(after: self.dryRunPosition)
                self.dryRunPosition = next
                if next == t.events.count - 1 { self.dryRunPlaying = false; return }
            }
        }
    }

    func pauseDryRun() {
        player?.cancel()
        player = nil
        dryRunPlaying = false
    }

    /// Times the three engines on the current program (Benchmark view).
    /// Roadmap 11.3: every preset's instruction counts on this program.
    var presetMetrics: [CompilerService.PresetMetrics]?
    var presetMetricsRunning = false
    var presetMetricsError: String?

    func comparePresets() async {
        presetMetricsRunning = true
        presetMetricsError = nil
        defer { presetMetricsRunning = false }
        do {
            presetMetrics = try await service.comparePresets(source: source, stdin: programInput)
        } catch {
            presetMetrics = nil
            presetMetricsError = error.localizedDescription
        }
    }

    func runBenchmark() async {
        benchRunning = true
        benchError = nil
        defer { benchRunning = false }
        do {
            bench = try await service.benchmark(source: source, stdin: programInput, pipeline: pipeline, runs: benchRuns)
        } catch {
            bench = nil
            benchError = error.localizedDescription
        }
    }

    /// Roadmap 5.3: what happened, in one of five states.
    static func outcome(of r: CompileResult, subsetIssues: Bool) -> CompilerState {
        if !r.ok {
            let unsupported = subsetIssues || r.diagnostics.contains { $0.unsupported == true }
            return unsupported ? .unsupported : .failed
        }
        if let run = r.run {
            if run.unoptimized.exitCode != 0 || run.optimized.exitCode != 0 { return .executionFailed }
            if !run.outputsMatch || r.engines?.allAgree == false { return .mismatch }
        }
        return .succeeded
    }

    var diagnostics: [Diagnostic] { result?.diagnostics ?? [] }

    /// Constructs in the current source that MiniC does not have. Computed
    /// from the text, so it is available before a compile and explains the
    /// cryptic lexer errors after one.
    var subsetIssues: [SubsetIssue] { SubsetAdvisor.analyse(source) }
    var needsInput: Bool { SubsetAdvisor.usesInput(source) }
    var errorLines: Set<Int> { Set(diagnostics.map(\.line)) }

    /// The function the Processing panel shows. MiniC programs in this
    /// project are small, so the first function with any optimization
    /// activity is the useful default rather than making the user pick.
    var focusedFunction: FunctionTrace? {
        guard let trace = result?.trace else { return nil }
        return trace.first { $0.sweeps.contains { $0.changedAnything } } ?? trace.first
    }

    func compileAndRun() async {
        state = .compiling
        serviceError = nil
        clang = nil; clangUnavailable = nil
        selection = nil
        highlightedLine = nil
        compileSeconds = nil
        compareSeconds = nil
        timedOut = false
        let started = Date()
        runStartedAt = started

        // The clang comparison does not depend on MiniC's result, so it starts
        // now and overlaps the compile instead of waiting behind it.
        let snapshot = source
        comparing = true
        let comparison = Task { () -> (ClangComparison?, String?, Double) in
            let t0 = Date()
            let c = await service.compareWithClang(source: snapshot)
            let why = c == nil ? await service.toolchainProblem() : nil
            return (c, why, Date().timeIntervalSince(t0))
        }

        do {
            let r = try await service.compile(source: source,
                                              stdin: programInput,
                                              pipeline: pipeline,
                                              optimize: optimizationOn)
            compileSeconds = Date().timeIntervalSince(started)
            result = r
            bench = nil
            presetMetrics = nil
            presetMetricsError = nil
            state = AppModel.outcome(of: r, subsetIssues: !subsetIssues.isEmpty)
            if !r.ok { selectedTab = .problems }
            if state == .executionFailed || state == .mismatch { selectedTab = .output }
            if r.ok {
                // Pre-select the first pass that actually did something, so
                // the panel opens on content rather than an empty state.
                if let fn = focusedFunction {
                    outer: for sweep in fn.sweeps {
                        for pass in sweep.passes where pass.changed {
                            selection = PassSelection(sweep: sweep.sweep, passID: pass.id)
                            break outer
                        }
                    }
                }
                let (c, why, secs) = await comparison.value
                // Only keep it if no newer Run has started meanwhile.
                if runStartedAt == started { clang = c; clangUnavailable = why; compareSeconds = secs }
            } else {
                comparison.cancel()
            }
        } catch CompilerService.ServiceError.cancelled {
            // Stop (roadmap 12.5): back to where Run started; the previous
            // result, if any, stays on screen.
            compileSeconds = nil
            state = result.map { AppModel.outcome(of: $0, subsetIssues: !subsetIssues.isEmpty) } ?? .idle
            comparison.cancel()
        } catch {
            compileSeconds = Date().timeIntervalSince(started)
            if case CompilerService.ServiceError.timedOut = error { timedOut = true }
            serviceError = error.localizedDescription
            state = .failed
            selectedTab = .problems
            comparison.cancel()
        }
        if runStartedAt == started { comparing = false }
    }

    /// The project's own benchmark programs, bundled so there is always a
    /// working MiniC program to hand. Hand-translating C from the internet is
    /// the slow path; this is the fast one.
    struct Sample: Identifiable, Hashable {
        var id: String { name }
        let name: String
        let url: URL
    }

    var samples: [Sample] {
        guard let dir = Bundle.module.url(forResource: "samples", withExtension: nil),
              let files = try? FileManager.default.contentsOfDirectory(at: dir,
                                                                       includingPropertiesForKeys: nil)
        else { return [] }
        return files.filter { $0.pathExtension == "c" }
            .map { Sample(name: $0.deletingPathExtension().lastPathComponent, url: $0) }
            .sorted { $0.name < $1.name }
    }

    /// True when the editor's text may be replaced: nothing unsaved, or the
    /// user saved it or chose to discard it.
    func confirmDiscard() -> Bool {
        guard isDirty else { return true }
        let alert = NSAlert()
        alert.messageText = "Save changes to \(documentURL?.lastPathComponent ?? "untitled.c")?"
        alert.informativeText = "Your edits will be lost if you don't save them."
        alert.addButton(withTitle: "Save")
        alert.addButton(withTitle: "Don't Save")
        alert.addButton(withTitle: "Cancel")
        switch alert.runModal() {
        case .alertFirstButtonReturn: return saveDocument()
        case .alertSecondButtonReturn: return true
        default: return false
        }
    }

    func load(_ sample: Sample) {
        guard confirmDiscard() else { return }
        guard let text = try? String(contentsOf: sample.url, encoding: .utf8) else { return }
        source = text
        savedSource = text
        documentURL = nil
        result = nil; clang = nil; clangUnavailable = nil; state = .idle
        // Interactive samples need input; seed something sensible so Run works
        // immediately rather than failing on end-of-input.
        programInput = SubsetAdvisor.usesInput(text) ? "7\n1\n3\n5\n7\n9\n11\n13\n11\n" : ""
    }

    func newDocument() {
        guard confirmDiscard() else { return }
        source = AppModel.starterProgram
        savedSource = source
        documentURL = nil
        result = nil; clang = nil; clangUnavailable = nil; state = .idle
    }

    func openDocument() {
        guard confirmDiscard() else { return }
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.cSource]
        panel.allowsMultipleSelection = false
        guard panel.runModal() == .OK, let url = panel.url else { return }
        let text: String
        do {
            text = try String(contentsOf: url, encoding: .utf8)
        } catch {
            showError("Couldn't open \(url.lastPathComponent)", error)
            return
        }
        source = text
        savedSource = text
        documentURL = url
        noteRecent(url)
        result = nil; clang = nil; clangUnavailable = nil; state = .idle
    }

    /// Saves the editor's text; false if the user cancelled or the write failed
    /// (which is reported, never swallowed).
    @discardableResult
    func saveDocument() -> Bool {
        var url = documentURL
        if url == nil {
            let panel = NSSavePanel()
            panel.allowedContentTypes = [.cSource]
            panel.nameFieldStringValue = "program.c"
            guard panel.runModal() == .OK else { return false }
            url = panel.url
        }
        guard let target = url else { return false }
        do {
            try source.write(to: target, atomically: true, encoding: .utf8)
        } catch {
            showError("Couldn't save \(target.lastPathComponent)", error)
            return false
        }
        documentURL = target
        savedSource = source
        noteRecent(target)
        return true
    }

    private func showError(_ title: String, _ error: Error) {
        let alert = NSAlert()
        alert.messageText = title
        alert.informativeText = error.localizedDescription
        alert.alertStyle = .warning
        alert.runModal()
    }

    static let starterProgram = """
    /* The report's worked optimization example.
       Every pass has something to do here: constants to propagate and fold,
       a loop-invariant multiply, a redundant repeat of it, and dead stores
       left behind once the constants are resolved. Press Run. */
    int main() {
        int i, n, s, t, a, b;
        a = 4;  b = 5;  n = 100;  s = 0;
        i = 0;
        while (i < n) {
            t = a * b;
            s = s + t;
            s = s + a * b;
            i = i + 1 * 8;
        }
        return s;
    }
    """
}

struct PassSelection: Equatable, Hashable {
    let sweep: Int
    let passID: String
}

/// The views of roadmap 5.2, inside the Views tab.
enum ViewTab: String, CaseIterable, Identifiable {
    case tokens = "Tokens", ast = "AST", scopes = "Scopes", cfg = "CFG", ssa = "SSA IR", ir = "IR", parser = "Parser", assembly = "Assembly", registers = "Registers", compare = "Compare",
         benchmark = "Benchmark"
    var id: String { rawValue }
}

enum DockTab: String, CaseIterable, Identifiable {
    case output = "Output"
    case problems = "Problems"
    case processing = "Processing"
    case pipeline = "Pipeline"
    case views = "Views"
    case dryRun = "Dry Run"
    case language = "Language"
    var id: String { rawValue }

    var symbol: String {
        switch self {
        case .output:     return "terminal"
        case .problems:   return "exclamationmark.triangle"
        case .processing: return "wand.and.rays"
        case .pipeline:   return "slider.horizontal.3"
        case .views:      return "square.stack.3d.up"
        case .dryRun:     return "figure.walk"
        case .language:   return "character.book.closed"
        }
    }
}

import AppKit
