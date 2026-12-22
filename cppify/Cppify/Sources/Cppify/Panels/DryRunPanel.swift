import SwiftUI

/// Dry Run (roadmap Phase D): step through one recorded run of the program.
/// Record runs `minic-trace --dry-run` once; every control after that moves
/// through the recording, so stepping back is as cheap as stepping forward
/// and nothing the program does (reading input, printing) happens twice.
struct DryRunPanel: View {
    @Bindable var model: AppModel

    var body: some View {
        VStack(spacing: 0) {
            DryRunControls(model: model)
            Divider().overlay(Palette.panelBorder)
            content
                .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
        .background(Palette.consoleBackground)
    }

    @ViewBuilder
    private var content: some View {
        switch model.dryRunPhase {
        case .empty:
            message(icon: "figure.walk", tint: Palette.textDim, title: "No recording yet",
                    detail: "Record (⇧⌘R) runs the program once on the AST interpreter, with the Input box as its input, "
                        + "and keeps every statement it executes. Then step through it with ⌘] and ⌘[, or Play.")
        case .recording:
            VStack(spacing: 10) {
                ProgressView().controlSize(.small)
                Text("Recording…").font(.system(size: 12)).foregroundStyle(Palette.textSecondary)
            }
        case .failed(let why):
            message(icon: "exclamationmark.triangle.fill", tint: Palette.errorRed,
                    title: "Could not record a Dry Run", detail: why)
        case .ready:
            if let t = model.dryRun {
                VStack(spacing: 0) {
                    DryRunBanners(model: model, trace: t)
                    HStack(alignment: .top, spacing: 0) {
                        TraceList(model: model, trace: t)
                            .frame(minWidth: 280, idealWidth: 380, maxHeight: .infinity, alignment: .top)
                        Divider().overlay(Palette.panelBorder)
                        VariablesTable(trace: t, position: model.dryRunPosition)
                            .frame(minWidth: 220, idealWidth: 300, maxHeight: .infinity, alignment: .top)
                        Divider().overlay(Palette.panelBorder)
                        OutputSoFar(trace: t, position: model.dryRunPosition)
                            .frame(minWidth: 180, idealWidth: 260, maxHeight: .infinity, alignment: .top)
                    }
                    // minHeight 0: a column may be shorter than its rows (they
                    // scroll), so a long trace never pushes the controls away.
                    .frame(minHeight: 0, maxHeight: .infinity, alignment: .top)
                    .clipped()
                }
            }
        }
    }

    private func message(icon: String, tint: Color, title: String, detail: String) -> some View {
        VStack(spacing: 8) {
            Image(systemName: icon).font(.system(size: 22)).foregroundStyle(tint)
            Text(title).font(.system(size: 13, weight: .semibold)).foregroundStyle(Palette.textPrimary)
            Text(detail).font(.system(size: 11)).foregroundStyle(Palette.textSecondary)
                .multilineTextAlignment(.center).frame(maxWidth: 460)
                .textSelection(.enabled)
        }
        .padding(20)
    }
}

// MARK: - Controls

private struct DryRunControls: View {
    @Bindable var model: AppModel

    var body: some View {
        let t = model.dryRun
        let ready = t != nil && model.dryRunPhase == .ready
        HStack(spacing: 6) {
            if model.dryRunPhase == .recording {
                control("Stop", "stop.fill", tint: Palette.errorRed) { model.stopDryRun() }
                    .help("Stop recording (the last recording, if any, stays)")
            } else {
                control("Record", "record.circle", tint: Palette.insertGreen) {
                    Task { await model.recordDryRun() }
                }
                .help("Run the program once on the AST interpreter and record it (⇧⌘R)")
            }
            Divider().frame(height: 18)
            control("Restart", "backward.end.fill") { model.restartDryRun() }
                .disabled(!ready).help("Back to the first statement")
            control("Step Back", "backward.frame.fill") { model.stepDryRun(forward: false) }
                .disabled(!ready).help("The statement before (⌘[)")
            if model.dryRunPlaying {
                control("Pause", "pause.fill") { model.pauseDryRun() }.help("Pause (⇧⌘P)")
            } else {
                control("Play", "play.fill") { model.playDryRun() }
                    .disabled(!ready).help("Step forward on its own (⇧⌘P)")
            }
            control("Step Forward", "forward.frame.fill") { model.stepDryRun(forward: true) }
                .disabled(!ready).help("The next statement (⌘])")

            if let t, ready {
                Text(position(in: t))
                    .font(.system(size: 11, design: .monospaced))
                    .foregroundStyle(Palette.textSecondary)
                    .padding(.leading, 6)
                    .accessibilityLabel(position(in: t))
            }
            Spacer()
            Text("engine: AST interpreter")
                .font(.system(size: 10, design: .monospaced))
                .foregroundStyle(Palette.textDim)
                .help("The only engine that records so far. Its output matches every other engine on the test programs.")
            stateLabel
        }
        .padding(.horizontal, 10).padding(.vertical, 7)
    }

    /// "statement 12 of 340" while on a step; the event otherwise.
    private func position(in t: DryRunTrace) -> String {
        let p = model.dryRunPosition
        if let k = t.stepOrdinal[p], t.steps[k] == p { return "statement \(k + 1) of \(t.steps.count)" }
        return "event \(p) of \(t.events.count - 1)"
    }

    @ViewBuilder
    private var stateLabel: some View {
        let (text, tint): (String, Color) = {
            switch model.dryRunPhase {
            case .empty: return ("not recorded", Palette.textDim)
            case .recording: return ("recording", CompilerState.compiling.tint)
            case .failed: return ("failed", Palette.errorRed)
            case .ready:
                if model.dryRunPlaying { return ("playing", Palette.insertGreen) }
                guard let t = model.dryRun else { return ("", Palette.textDim) }
                if model.dryRunPosition == t.events.count - 1 {
                    switch t.end?.status {
                    case "finished": return ("finished", Palette.insertGreen)
                    case "error": return ("runtime error", Palette.errorRed)
                    default: return ("limit reached", Palette.changeAmber)
                    }
                }
                return ("paused", Palette.textSecondary)
            }
        }()
        Text(text)
            .font(.system(size: 11, weight: .medium))
            .foregroundStyle(tint)
            .padding(.horizontal, 9).padding(.vertical, 3)
            .background(tint.opacity(0.14), in: Capsule())
            .accessibilityLabel("Dry Run state: \(text)")
    }

    private func control(_ title: String, _ symbol: String, tint: Color? = nil,
                         action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.system(size: 11))
                .frame(width: 26, height: 20)
                .foregroundStyle(tint ?? Palette.textPrimary)
        }
        .buttonStyle(.plain)
        .glassControl(tint: tint, cornerRadius: 6)
        .accessibilityLabel(title)
    }
}

/// Things the user must know before trusting what the panel shows.
private struct DryRunBanners: View {
    @Bindable var model: AppModel
    let trace: DryRunTrace

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            if model.source != trace.source {
                banner("pencil.circle", "The code has changed since this recording: line marks may point at the wrong text. Record again to update it.")
            }
            if trace.truncated {
                banner("scissors", "Recording stopped after \(trace.limit ?? AppModel.dryRunLimit) events and the program had not finished. "
                       + "Usually a long loop, or one waiting for input the Input box does not contain.")
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(.horizontal, model.source != trace.source || trace.truncated ? 10 : 0)
        .padding(.vertical, model.source != trace.source || trace.truncated ? 6 : 0)
    }

    private func banner(_ icon: String, _ text: String) -> some View {
        HStack(alignment: .top, spacing: 6) {
            Image(systemName: icon).foregroundStyle(Palette.changeAmber)
            Text(text).foregroundStyle(Palette.changeAmber)
        }
        .font(.system(size: 11))
    }
}

// MARK: - Execution trace

private struct TraceList: View {
    @Bindable var model: AppModel
    let trace: DryRunTrace

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            header("EXECUTION TRACE", "\(trace.steps.count) statements, \(trace.events.count) events")
            ScrollViewReader { proxy in
                AdaptiveScroll {
                    // Lazy: a recording at the limit has 20,000 rows.
                    LazyVStack(alignment: .leading, spacing: 0) {
                        ForEach(trace.events) { e in
                            row(e).id(e.seq)
                        }
                    }
                }
                .onChange(of: model.dryRunPosition) { _, p in
                    proxy.scrollTo(p, anchor: .center)
                }
                .onAppear { proxy.scrollTo(model.dryRunPosition, anchor: .center) }
            }
        }
    }

    private func row(_ e: DryEvent) -> some View {
        let selected = e.seq == model.dryRunPosition
        let depth = max(0, (e.depth ?? trace.step(at: e.seq)?.depth ?? 1) - 1)
        return Button { model.pauseDryRun(); model.dryRunPosition = e.seq } label: {
            HStack(spacing: 6) {
                Text("\(e.seq)")
                    .foregroundStyle(Palette.textDim)
                    .frame(width: 44, alignment: .trailing)
                Image(systemName: icon(e.kind))
                    .foregroundStyle(tint(e))
                    .frame(width: 14)
                Text(e.summary)
                    .foregroundStyle(e.kind == "step" ? Palette.textPrimary : Palette.textSecondary)
                    .lineLimit(1)
                    .padding(.leading, CGFloat(min(depth, 8)) * 12)
                if e.kind == "step", let f = e.func {
                    Text(f).foregroundStyle(Palette.textDim)
                }
                Spacer(minLength: 0)
            }
            .font(.system(size: 11, design: .monospaced))
            .padding(.vertical, 2).padding(.trailing, 8)
            .background(selected ? Palette.type.opacity(0.22) : Color.clear)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Event \(e.seq): \(e.summary)")
        .accessibilityAddTraits(selected ? .isSelected : [])
    }

    private func icon(_ kind: String) -> String {
        switch kind {
        case "step": return "arrow.right"
        case "branch": return "arrow.triangle.branch"
        case "call": return "arrow.down.right"
        case "return": return "arrow.up.left"
        case "output": return "text.bubble"
        case "error": return "xmark.octagon.fill"
        case "end": return "flag.checkered"
        default: return "play.circle"
        }
    }

    private func tint(_ e: DryEvent) -> Color {
        switch e.kind {
        case "branch": return e.taken == true ? Palette.insertGreen : Palette.changeAmber
        case "call", "return": return Palette.type
        case "output": return Palette.op
        case "error": return Palette.errorRed
        case "end": return e.status == "finished" ? Palette.insertGreen
                         : e.status == "error" ? Palette.errorRed : Palette.changeAmber
        default: return Palette.textSecondary
        }
    }
}

// MARK: - Variables

private struct VariablesTable: View {
    let trace: DryRunTrace
    let position: Int

    var body: some View {
        let step = trace.step(at: position)
        let changed = trace.changedNames(at: position)
        VStack(alignment: .leading, spacing: 0) {
            header("VARIABLES", step.map { "before line \($0.line ?? 0) · \($0.func ?? "") · depth \($0.depth ?? 0)" } ?? "")
            if let vars = step?.vars, !vars.isEmpty {
                AdaptiveScroll {
                    Grid(alignment: .leading, horizontalSpacing: 12, verticalSpacing: 4) {
                        ForEach(vars, id: \.self) { v in
                            GridRow {
                                Text(v.name)
                                    .foregroundStyle(changed.contains(v.name) ? Palette.changeAmber : Palette.identifier)
                                    .fontWeight(changed.contains(v.name) ? .semibold : .regular)
                                Text(v.display)
                                    .foregroundStyle(changed.contains(v.name) ? Palette.changeAmber : Palette.number)
                                    .textSelection(.enabled)
                                Text(v.global == true ? "global" : "local")
                                    .foregroundStyle(Palette.textDim)
                            }
                            .accessibilityElement(children: .combine)
                            .accessibilityLabel("\(v.name), \(v.global == true ? "global" : "local"), "
                                                + "\(v.display)\(changed.contains(v.name) ? ", just changed" : "")")
                        }
                    }
                    .font(.system(size: 11, design: .monospaced))
                    .padding(10)
                }
            } else {
                Text(step == nil ? "Nothing has run yet." : "No variables in scope.")
                    .font(.system(size: 11)).foregroundStyle(Palette.textDim).padding(10)
            }
            Spacer(minLength: 0)
        }
    }
}

// MARK: - Output

private struct OutputSoFar: View {
    let trace: DryRunTrace
    let position: Int

    var body: some View {
        let text = trace.output(at: position)
        VStack(alignment: .leading, spacing: 0) {
            header("OUTPUT SO FAR", "\(text.count) of \(trace.output.count) characters")
            AdaptiveScroll {
                Text(text.isEmpty ? "(nothing printed yet)" : text)
                    .font(.system(size: 11, design: .monospaced))
                    .foregroundStyle(text.isEmpty ? Palette.textDim : Palette.textPrimary)
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(10)
            }
            if position == trace.events.count - 1, let end = trace.end {
                endSummary(end).padding(10)
            }
        }
    }

    @ViewBuilder
    private func endSummary(_ end: DryEvent) -> some View {
        switch end.status {
        case "finished":
            Label("main returned \(end.value?.display ?? "?")", systemImage: "checkmark.circle.fill")
                .foregroundStyle(Palette.insertGreen)
                .font(.system(size: 11, weight: .medium))
        case "error":
            let msg = trace.events.last(where: { $0.kind == "error" })?.message ?? "runtime error"
            Label("stopped: \(msg)", systemImage: "xmark.octagon.fill")
                .foregroundStyle(Palette.errorRed)
                .font(.system(size: 11, weight: .medium))
        default:
            Label("recording stopped at the event limit", systemImage: "scissors")
                .foregroundStyle(Palette.changeAmber)
                .font(.system(size: 11, weight: .medium))
        }
    }
}

private func header(_ title: String, _ detail: String) -> some View {
    HStack(spacing: 8) {
        Text(title).font(.system(size: 9, weight: .semibold)).tracking(0.7).foregroundStyle(Palette.textDim)
        Text(detail).font(.system(size: 10)).foregroundStyle(Palette.textSecondary).lineLimit(1)
        Spacer(minLength: 0)
    }
    .padding(.horizontal, 10).padding(.vertical, 6)
}
