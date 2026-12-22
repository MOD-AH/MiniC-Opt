import Foundation

/// Drives the bundled `minic-trace` binary and, for the comparison step,
/// the system clang. Everything runs out-of-process: a compiler crash or a
/// runaway interpreted program cannot take the UI down with it.
@MainActor
final class CompilerService {

    /// How long the user's program may run before it is stopped. The toolbar
    /// countdown reads this same constant, so the timer and the kill agree.
    nonisolated static let runTimeLimit: TimeInterval = 10

    enum ServiceError: LocalizedError {
        case compilerMissing
        case timedOut
        case cancelled
        case badOutput(String)
        case doesNotCompile(String)

        var errorDescription: String? {
            switch self {
            case .compilerMissing:
                return "The bundled minic-trace binary could not be found."
            case .timedOut:
                return "The program ran longer than \(Int(CompilerService.runTimeLimit)) seconds and was stopped. "
                     + "Usually a loop that never ends -- often one waiting for input the Input box does not contain "
                     + "(scanf and getchar return EOF forever once the input runs out)."
            case .cancelled:
                return "Stopped."
            case .badOutput(let detail):
                return "The compiler produced output the app could not read: \(detail)"
            case .doesNotCompile(let diagnostic):
                return "The program does not compile, so there is nothing to compare: \(diagnostic)"
            }
        }
    }

    /// Located in the app bundle first; falls back to the development build
    /// path so the app is runnable straight from `swift run`.
    private var compilerURL: URL? {
        if let bundled = Bundle.module.url(forResource: "minic-trace", withExtension: nil) {
            return bundled
        }
        let dev = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent()   // Services
            .deletingLastPathComponent()   // Cppify
            .deletingLastPathComponent()   // Sources
            .deletingLastPathComponent()   // Cppify (package root)
            .appendingPathComponent("MiniCCore/build/minic-trace")
        return FileManager.default.isExecutableFile(atPath: dev.path) ? dev : nil
    }

    /// The runtime native executables link with (roadmap 9.2). build-app.sh
    /// stages it next to minic-trace, and MiniCCore/build has both for
    /// `swift run`. Passed as MINIC_RT so the compiler never has to guess.
    private var runtimeLibraryURL: URL? {
        guard let lib = compilerURL?.deletingLastPathComponent().appendingPathComponent("libminicrt.a"),
              FileManager.default.fileExists(atPath: lib.path) else { return nil }
        return lib
    }

    // MARK: - Compiling

    /// Writes `source` to a scratch file and runs the full trace over it with
    /// the given pipeline (roadmap 5.1). The temp files are removed even when
    /// the run throws.
    func compile(source: String, stdin: String, pipeline: PipelineSettings, optimize: Bool) async throws -> CompileResult {
        guard let compiler = compilerURL else { throw ServiceError.compilerMissing }
        let scratch = FileManager.default.temporaryDirectory.appendingPathComponent("cppify-\(UUID().uuidString).c")
        let config = scratch.deletingPathExtension().appendingPathExtension("json")
        try source.write(to: scratch, atomically: true, encoding: .utf8)
        defer {
            try? FileManager.default.removeItem(at: scratch)
            try? FileManager.default.removeItem(at: config)
        }
        // --trace-native: the native executable runs too, for Views -> Compare.
        var args = ["--trace-json", "--trace-native"] + frontEndArgs(pipeline)
        args += try pipelineArgs(pipeline, optimize: optimize, config: config)
        args.append(scratch.path)

        let out = try await run(compiler, args: args, timeout: Self.runTimeLimit, stdin: stdin)
        guard let data = out.stdout.data(using: .utf8), !data.isEmpty else {
            // An invalid --config is reported on stderr with exit status 3.
            throw ServiceError.badOutput(out.stderr.isEmpty ? "empty response" : out.stderr.trimmed)
        }
        do {
            return try JSONDecoder().decode(CompileResult.self, from: data)
        } catch {
            throw ServiceError.badOutput(String(describing: error))
        }
    }

    /// `--bench-engines=N`: each engine run `runs` times in-process, medians.
    func benchmark(source: String, stdin: String, pipeline: PipelineSettings, runs: Int) async throws -> BenchResult {
        guard let compiler = compilerURL else { throw ServiceError.compilerMissing }
        let scratch = FileManager.default.temporaryDirectory.appendingPathComponent("cppify-\(UUID().uuidString).c")
        let config = scratch.deletingPathExtension().appendingPathExtension("json")
        try source.write(to: scratch, atomically: true, encoding: .utf8)
        defer {
            try? FileManager.default.removeItem(at: scratch)
            try? FileManager.default.removeItem(at: config)
        }
        var args = ["--bench-engines=\(runs)"] + frontEndArgs(pipeline)
        args += try pipelineArgs(pipeline, optimize: true, config: config)
        args.append(scratch.path)
        // Four engines, `runs` times each, plus building the native one.
        let out = try await run(compiler, args: args, timeout: Self.runTimeLimit * Double(4 * runs + 2), stdin: stdin)
        guard let data = out.stdout.data(using: .utf8), !data.isEmpty else {
            throw ServiceError.badOutput(out.stderr.isEmpty ? "empty response" : out.stderr.trimmed)
        }
        return try JSONDecoder().decode(BenchResult.self, from: data)
    }

    /// Roadmap 11.3: what each preset buys on one program, from `--metrics`:
    /// IR instructions before and after its passes, and instructions the
    /// interpreter executed (nil when the program did not run to the end).
    struct PresetMetrics: Identifiable, Hashable {
        var id: String { preset }
        let preset: String
        let staticBefore: Int, staticAfter: Int
        let dynamicBefore: Int?, dynamicAfter: Int?
        /// Why there are no dynamic counts, e.g. "division by zero".
        let runtimeError: String?
    }

    func comparePresets(source: String, stdin: String) async throws -> [PresetMetrics] {
        guard let compiler = compilerURL else { throw ServiceError.compilerMissing }
        let scratch = FileManager.default.temporaryDirectory.appendingPathComponent("cppify-\(UUID().uuidString).c")
        try source.write(to: scratch, atomically: true, encoding: .utf8)
        defer { try? FileManager.default.removeItem(at: scratch) }
        // The default front end: the counts depend only on the optimizer.
        var rows: [PresetMetrics] = []
        for preset in ["correctness", "balanced", "classic", "optimized"] {
            let out = try await run(compiler, args: ["--metrics", "--preset=\(preset)", scratch.path],
                                    timeout: Self.runTimeLimit, stdin: stdin)
            guard let st = Self.counts(in: out.stdout, label: "static instructions:") else {
                // No static count means the front end stopped. Its first error
                // (a warning may come before it) names the scratch file, which
                // means nothing to the user: show the line and column only.
                let lines = out.stderr.split(separator: "\n")
                guard let first = lines.first(where: { $0.contains("error") }) ?? lines.first else {
                    throw ServiceError.badOutput("no metrics for \(preset)")
                }
                throw ServiceError.doesNotCompile(first.replacingOccurrences(of: scratch.path + ":", with: "line "))
            }
            let dy = Self.counts(in: out.stdout, label: "dynamic instructions:")
            let marker = "runtime error while measuring dynamic instructions: "
            let reason = out.stderr.components(separatedBy: "\n").first { $0.contains(marker) }?
                .components(separatedBy: marker).last
            rows.append(PresetMetrics(preset: preset, staticBefore: st.0, staticAfter: st.1,
                                      dynamicBefore: dy?.0, dynamicAfter: dy?.1, runtimeError: reason))
        }
        return rows
    }

    /// "label  23 -> 18  (...)" as (23, 18).
    nonisolated static func counts(in text: String, label: String) -> (Int, Int)? {
        guard let line = text.split(separator: "\n").first(where: { $0.hasPrefix(label) }) else { return nil }
        let nums = line.dropFirst(label.count).split(whereSeparator: { !$0.isNumber }).compactMap { Int($0) }
        return nums.count >= 2 ? (nums[0], nums[1]) : nil
    }

    /// The compiler's technique registry (`--list-techniques`, roadmap 1.3).
    func techniques() async -> [Technique] {
        guard let compiler = compilerURL,
              let out = try? await run(compiler, args: ["--list-techniques"], timeout: 10),
              let data = out.stdout.data(using: .utf8) else { return [] }
        return (try? JSONDecoder().decode([Technique].self, from: data)) ?? []
    }

    private func frontEndArgs(_ p: PipelineSettings) -> [String] {
        ["--lexer=\(p.lexer)", "--parser=\(p.parser)"] + (p.isExplorer ? p.explorerArgs : [])
            + (p.nativeChecks ? ["--native-checks"] : [])
    }

    /// A preset by name; anything else as a --config file written to `config`.
    private func pipelineArgs(_ p: PipelineSettings, optimize: Bool, config: URL) throws -> [String] {
        if p.isExplorer {
            if !optimize || p.explorerOptimizer == "correctness" { return ["--no-opt"] }
            return ["--preset=\(p.explorerOptimizer)"]
        }
        if !optimize || p.preset == "correctness" { return ["--no-opt"] }
        if PipelineSettings.presets.contains(p.preset) { return ["--preset=\(p.preset)"] }
        try p.configJSON().write(to: config, atomically: true, encoding: .utf8)
        return ["--config=\(config.path)"]
    }

    // MARK: - Dry Run (roadmap Phase D)

    /// Records one run of the AST interpreter with `--dry-run` and returns the
    /// recording; nothing runs again while the user moves through it. The
    /// recording is parsed off the main thread: at the default limit it can be
    /// 12 MB of JSON. `session` tags the run, so a recording that arrives after
    /// a newer one started is recognised and dropped.
    func dryRun(source: String, stdin: String, session: String, limit: Int) async throws -> DryRunTrace {
        guard let compiler = compilerURL else { throw ServiceError.compilerMissing }
        let scratch = FileManager.default.temporaryDirectory.appendingPathComponent("cppify-\(UUID().uuidString).c")
        try source.write(to: scratch, atomically: true, encoding: .utf8)
        defer { try? FileManager.default.removeItem(at: scratch) }
        let out = try await run(compiler, args: ["--dry-run", "--dry-run-limit=\(limit)",
                                                 "--dry-run-session=\(session)", scratch.path],
                                timeout: Self.runTimeLimit, stdin: stdin, registry: dryRuns)
        guard !out.stdout.isEmpty else {
            // The front end stopped: its first error, with the scratch file's
            // name (meaningless to the user) replaced by "line".
            let lines = out.stderr.split(separator: "\n")
            let first = lines.first(where: { $0.contains("error") }) ?? lines.first ?? "no output"
            throw ServiceError.doesNotCompile(first.replacingOccurrences(of: scratch.path + ":", with: "line "))
        }
        let text = out.stdout
        return try await Task.detached(priority: .userInitiated) {
            try DryRunTrace.parse(text, session: session, source: source)
        }.value
    }

    /// Stop for a Dry Run only: a compile running beside it carries on.
    func cancelDryRun() { dryRuns.cancelAll() }

    // MARK: - The production-compiler comparison

    /// Compiles the same source with clang at -O0 and -O2 and counts emitted
    /// instructions. Returns nil when clang is unavailable or the program is
    /// not valid standalone C (for example it calls print_int, which is a
    /// MiniC builtin and not a declared C function) — the panel then shows
    /// the MiniC-Opt columns only and says why.
    func compareWithClang(source: String) async -> ClangComparison? {
        let clang = URL(fileURLWithPath: "/usr/bin/clang")
        guard await toolchainProblem() == nil else { return nil }

        let dir = FileManager.default.temporaryDirectory
            .appendingPathComponent("cppify-clang-\(UUID().uuidString)")
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: dir) }

        let src = dir.appendingPathComponent("prog.c")
        guard (try? source.write(to: src, atomically: true, encoding: .utf8)) != nil else { return nil }

        func instructionCount(level: String) async -> Int? {
            let asm = dir.appendingPathComponent("out\(level).s")
            guard let r = try? await run(clang,
                                         args: ["-std=c17", "-w", level, "-S", src.path, "-o", asm.path],
                                         timeout: 20),
                  r.exitCode == 0,
                  let text = try? String(contentsOf: asm, encoding: .utf8)
            else { return nil }
            return Self.instructionCount(text)
        }

        // Build and run the -O2 binary so the panel can show what a real
        // executable returns, including the mod-256 truncation.
        func nativeExitCode() async -> Int32 {
            let exe = dir.appendingPathComponent("prog")
            guard let b = try? await run(clang, args: ["-std=c17", "-w", "-O2", src.path, "-o", exe.path], timeout: 20),
                  b.exitCode == 0,
                  let r = try? await run(exe, args: [], timeout: Self.runTimeLimit)
            else { return -1 }
            return r.exitCode
        }

        // The three clang jobs are independent, so they run at once: the step
        // costs as long as the slowest of them, not the sum of all three.
        async let o0 = instructionCount(level: "-O0")
        async let o2 = instructionCount(level: "-O2")
        async let exitCode = nativeExitCode()
        guard let i0 = await o0, let i2 = await o2 else { _ = await exitCode; return nil }
        return ClangComparison(o0Instructions: i0, o2Instructions: i2, exitCode: await exitCode)
    }

    /// Why clang cannot run here, or nil if it can. /usr/bin/clang always
    /// exists: without the Xcode command-line tools it is a stub that opens an
    /// install dialog, so its presence proves nothing. `xcode-select -p` never
    /// prompts; it fails when no developer directory is set, and the directory
    /// it names must exist (a stale DEVELOPER_DIR passes the first check only).
    /// The compiler makes the same check before native builds (main.cpp).
    func toolchainProblem() async -> String? {
        let missing = "The Xcode command-line tools are not installed, so clang cannot run. "
            + "Install them with: xcode-select --install"
        guard let r = try? await run(URL(fileURLWithPath: "/usr/bin/xcode-select"), args: ["-p"], timeout: 5),
              r.exitCode == 0 else { return missing }
        let dir = r.stdout.trimmingCharacters(in: .whitespacesAndNewlines)
        var isDir: ObjCBool = false
        guard !dir.isEmpty, FileManager.default.fileExists(atPath: dir, isDirectory: &isDir), isDir.boolValue
        else { return missing }
        return nil
    }

    /// Instruction lines in an assembly listing: indented mnemonics, skipping
    /// directives ('.'), labels (':') and comment lines (clang's ';' and '#',
    /// our '//'). One rule for clang's output and for ours, so the counts
    /// compare. (clang's indented "; -- End function" used to be counted.)
    nonisolated static func instructionCount(_ text: String) -> Int {
        text.split(separator: "\n").filter { line in
            guard let first = line.first, first == " " || first == "\t" else { return false }
            let t = line.trimmingCharacters(in: .whitespaces)
            return !t.isEmpty && !t.hasPrefix(".") && !t.hasSuffix(":") && !t.hasPrefix("#")
                && !t.hasPrefix(";") && !t.hasPrefix("//")
        }.count
    }

    // MARK: - Process plumbing

    /// Every process this service started and that is still running, so Stop
    /// can end them (roadmap 12.5).
    private let running = ProcessRegistry()
    /// Dry Run recordings, kept apart so each Stop ends only its own work.
    private let dryRuns = ProcessRegistry()

    /// Ends every running compile, program and clang comparison: SIGTERM,
    /// then SIGKILL a second later for a loop that ignores it, as the
    /// timeout does. Each one's caller sees ServiceError.cancelled.
    func cancelRuns() { running.cancelAll() }

    private struct ProcessOutput { let stdout: String; let stderr: String; let exitCode: Int32 }

    /// Runs a process with a hard timeout. stdout and stderr are drained on
    /// background queues: a program that fills the pipe buffer while we wait
    /// on termination would otherwise deadlock.
    private func run(_ url: URL, args: [String], timeout: TimeInterval,
                     stdin: String = "", registry: ProcessRegistry? = nil) async throws -> ProcessOutput {
        let runtime = runtimeLibraryURL
        let registry = registry ?? running
        return try await withCheckedThrowingContinuation { continuation in
            let process = Process()
            process.executableURL = url
            process.arguments = args
            if let runtime {
                var env = ProcessInfo.processInfo.environment
                env["MINIC_RT"] = runtime.path
                process.environment = env
            }

            let outPipe = Pipe(), errPipe = Pipe(), inPipe = Pipe()
            process.standardOutput = outPipe
            process.standardError = errPipe
            // Without this the interpreted program sees no stdin at all and
            // every read_int() fails with "end of input". The pipe is always
            // attached and always closed, so a program that reads more than
            // was supplied gets a clean EOF rather than hanging forever.
            process.standardInput = inPipe

            let box = OutputBox()
            outPipe.fileHandleForReading.readabilityHandler = { box.appendOut($0.availableData) }
            errPipe.fileHandleForReading.readabilityHandler = { box.appendErr($0.availableData) }

            let resumed = ResumeGuard()
            process.terminationHandler = { proc in
                let wasCancelled = registry.remove(proc)
                outPipe.fileHandleForReading.readabilityHandler = nil
                errPipe.fileHandleForReading.readabilityHandler = nil
                box.appendOut(outPipe.fileHandleForReading.availableData)
                box.appendErr(errPipe.fileHandleForReading.availableData)
                guard resumed.claim() else { return }
                if wasCancelled {
                    continuation.resume(throwing: ServiceError.cancelled)
                    return
                }
                continuation.resume(returning: ProcessOutput(stdout: box.outString,
                                                             stderr: box.errString,
                                                             exitCode: proc.terminationStatus))
            }

            // Registered before it starts: a process that exits at once must
            // still find itself in the registry when its handler runs.
            registry.add(process)
            do {
                try process.run()
                let data = Data(stdin.utf8)
                if !data.isEmpty { inPipe.fileHandleForWriting.write(data) }
                try? inPipe.fileHandleForWriting.close()
            } catch {
                _ = registry.remove(process)
                guard resumed.claim() else { return }
                continuation.resume(throwing: error)
                return
            }

            DispatchQueue.global().asyncAfter(deadline: .now() + timeout) {
                guard process.isRunning else { return }
                process.terminate()
                // SIGTERM may be ignored by a tight interpreter loop.
                DispatchQueue.global().asyncAfter(deadline: .now() + 1) {
                    if process.isRunning { kill(process.processIdentifier, SIGKILL) }
                }
                guard resumed.claim() else { return }
                continuation.resume(throwing: ServiceError.timedOut)
            }
        }
    }
}

/// Collects pipe data from background queues under a lock.
private final class OutputBox: @unchecked Sendable {
    private let lock = NSLock()
    private var out = Data(), err = Data()
    func appendOut(_ d: Data) { guard !d.isEmpty else { return }; lock.lock(); out.append(d); lock.unlock() }
    func appendErr(_ d: Data) { guard !d.isEmpty else { return }; lock.lock(); err.append(d); lock.unlock() }
    var outString: String { lock.lock(); defer { lock.unlock() }; return String(decoding: out, as: UTF8.self) }
    var errString: String { lock.lock(); defer { lock.unlock() }; return String(decoding: err, as: UTF8.self) }
}

/// A continuation must be resumed exactly once. Both the termination handler
/// and the timeout can fire; whichever gets here first wins.
/// The running processes, and which of them Stop ended.
private final class ProcessRegistry: @unchecked Sendable {
    private let lock = NSLock()
    private var live: [ObjectIdentifier: Process] = [:]
    private var cancelled = Set<ObjectIdentifier>()

    func add(_ p: Process) { lock.lock(); live[ObjectIdentifier(p)] = p; lock.unlock() }

    /// Forgets a finished process; true if Stop ended it.
    func remove(_ p: Process) -> Bool {
        lock.lock(); defer { lock.unlock() }
        live[ObjectIdentifier(p)] = nil
        return cancelled.remove(ObjectIdentifier(p)) != nil
    }

    func cancelAll() {
        lock.lock()
        let victims = Array(live.values)
        for p in victims { cancelled.insert(ObjectIdentifier(p)) }
        lock.unlock()
        for p in victims where p.isRunning {
            p.terminate()
            let pid = p.processIdentifier
            DispatchQueue.global().asyncAfter(deadline: .now() + 1) {
                if p.isRunning { kill(pid, SIGKILL) }
            }
        }
    }
}

private final class ResumeGuard: @unchecked Sendable {
    private let lock = NSLock()
    private var done = false
    func claim() -> Bool {
        lock.lock(); defer { lock.unlock() }
        if done { return false }
        done = true
        return true
    }
}
