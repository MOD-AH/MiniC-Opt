import SwiftUI

/// Roadmap 5.2: what each compiler stage produced for this program.
struct ViewsPanel: View {
    @Bindable var model: AppModel

    var body: some View {
        VStack(spacing: 0) {
            Picker("", selection: $model.viewTab) {
                ForEach(ViewTab.allCases) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented)
            .labelsHidden()
            .padding(8)

            Group {
                switch model.viewTab {
                case .tokens:    TokensView(model: model)
                case .ast:       TextView(text: model.result?.ast,
                                          empty: "The AST appears once the program parses.")
                case .scopes:    ScopesView(model: model)
                case .cfg:       CFGView(model: model)
                case .ssa:       SSAView(model: model)
                case .ir:        IRView(model: model)
                case .parser:    ParserView(model: model)
                case .assembly:  AssemblyView(model: model)
                case .registers: RegistersView(model: model)
                case .compare:   CompareView(model: model)
                case .benchmark: BenchmarkView(model: model)
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
        .background(Palette.consoleBackground)
    }
}

/// Shared empty state.
private func placeholder(_ text: String) -> some View {
    Text(text).font(.system(size: 11)).foregroundStyle(Palette.textDim)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
}

// MARK: - Preset comparison (roadmap 11.3)

/// What each preset buys on this program: IR instructions after its passes,
/// and instructions the interpreter executed, against no optimization.
private struct PresetComparison: View {
    @Bindable var model: AppModel

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 10) {
                Button {
                    Task { await model.comparePresets() }
                } label: {
                    Label(model.presetMetricsRunning ? "Comparing…" : "Compare presets", systemImage: "chart.bar.xaxis")
                }
                .disabled(model.presetMetricsRunning)
                Text("Each preset on this program: instructions in the IR, and instructions the interpreter executed.")
                    .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                Spacer()
            }
            .font(.system(size: 11))
            if let err = model.presetMetricsError {
                Text(err).font(.system(size: 11)).foregroundStyle(Palette.errorRed)
            }
            if let rows = model.presetMetrics, let base = rows.first {
                let maxDyn = max(rows.compactMap(\.dynamicAfter).max() ?? 1, 1)
                Grid(alignment: .leading, horizontalSpacing: 14, verticalSpacing: 4) {
                    GridRow {
                        Text("Preset"); Text("IR instructions"); Text("Executed"); Text("")
                    }
                    .font(.system(size: 10, weight: .semibold)).foregroundStyle(Palette.textDim)
                    ForEach(rows) { r in
                        GridRow {
                            Text(r.preset.capitalized).font(.system(size: 11, weight: .medium))
                            Text("\(r.staticAfter)  \(change(r.staticAfter, base.staticBefore))")
                                .font(.system(size: 11, design: .monospaced))
                            Text(r.dynamicAfter.map { "\($0)  \(change($0, base.dynamicBefore ?? $0))" }
                                 ?? r.runtimeError.map { "stopped: \($0)" } ?? "did not finish")
                                .font(.system(size: 11, design: .monospaced))
                            if let d = r.dynamicAfter {
                                RoundedRectangle(cornerRadius: 3).fill(Palette.type)
                                    .frame(width: max(3, 220 * CGFloat(d) / CGFloat(maxDyn)), height: 10)
                            } else {
                                Text("")
                            }
                        }
                    }
                }
            }
        }
    }

    /// "−18.2%" against no optimization, or "" when equal.
    private func change(_ v: Int, _ base: Int) -> String {
        guard base > 0, v != base else { return "" }
        return String(format: "%+.1f%%", 100 * Double(v - base) / Double(base)).replacingOccurrences(of: "-", with: "−")
    }
}

// MARK: - Registers

/// Roadmap 11.4: what register allocation decided. Each name's live interval
/// is a bar over the function's quads, labelled with its register; a name
/// left in memory is grey. A value live across a call may only take a
/// callee-saved register (x19-x27, d8-d15), which is why those cluster on
/// the bars marked "across a call".
private struct RegistersView: View {
    @Bindable var model: AppModel
    @State private var functionName = ""

    private static let methods = ["linear": "linear scan", "graph": "graph colouring", "usage": "usage counts",
                                  "local": "local, per block", "none": "no allocation",
                                  "dragon": "Dragon book descriptors"]

    var body: some View {
        if let fns = model.result?.regalloc?.filter({ $0.quads > 0 }), !fns.isEmpty {
            let fn = fns.first { $0.function == functionName } ?? fns.first { $0.function == "main" } ?? fns[0]
            let inRegs = fn.intervals.filter { !$0.reg.isEmpty }.count
            VStack(alignment: .leading, spacing: 6) {
                HStack(spacing: 10) {
                    Picker("Function", selection: Binding(get: { fn.function }, set: { functionName = $0 })) {
                        ForEach(fns) { Text($0.function).tag($0.function) }
                    }
                    .frame(width: 220)
                    Text(RegistersView.methods[fn.method] ?? fn.method).font(.system(size: 11, weight: .semibold))
                    Text(fn.method == "dragon"
                         ? "Every name lives in memory; the Dragon book generator caches values in registers one basic block at a time."
                         : "\(fn.intervals.count) names: \(inRegs) in registers, \(fn.intervals.count - inRegs) in memory")
                        .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                    Spacer()
                }
                .font(.system(size: 11))
                .padding(.horizontal, 10)
                AdaptiveScroll {
                    LazyVStack(alignment: .leading, spacing: 3) {
                        ForEach(Array(fn.intervals.enumerated()), id: \.offset) { _, iv in
                            row(iv, quads: max(fn.quads, 1))
                        }
                    }
                    .padding(12)
                }
            }
        } else {
            placeholder("Register allocation appears once the program compiles to native code (Views → Assembly).")
        }
    }

    private func row(_ iv: AllocatedInterval, quads: Int) -> some View {
        let color: Color = iv.reg.isEmpty ? Palette.textDim : iv.reg.hasPrefix("d") ? Palette.changeAmber : Palette.type
        let lo = CGFloat(max(iv.start, 0)) / CGFloat(quads), hi = CGFloat(min(iv.end + 1, quads)) / CGFloat(quads)
        return HStack(spacing: 8) {
            Text(iv.name).font(.system(size: 11, design: .monospaced)).frame(width: 110, alignment: .leading)
                .lineLimit(1)
            GeometryReader { geo in
                RoundedRectangle(cornerRadius: 3)
                    .fill(color.opacity(iv.reg.isEmpty ? 0.35 : 0.8))
                    .frame(width: max(3, geo.size.width * (hi - lo)), height: 12)
                    .offset(x: geo.size.width * lo, y: 2)
            }
            .frame(height: 16)
            Text(iv.reg.isEmpty ? "memory" : iv.reg)
                .font(.system(size: 11, design: .monospaced))
                .foregroundStyle(iv.reg.isEmpty ? Palette.textDim : Palette.textPrimary)
                .frame(width: 60, alignment: .leading)
            Text(iv.crossesCall ? "across a call" : "")
                .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                .frame(width: 80, alignment: .leading)
        }
        .help("\(iv.name): live from quad \(iv.start) to \(iv.end)\(iv.crossesCall ? ", across a call" : "")")
    }
}

// MARK: - Scopes

/// Explorer stage 4's view: the symbol table's scopes, nested as semantic
/// analysis entered them, each with what it declared. A name declared in an
/// inner scope shadows the same name further out; slots are frame positions.
private struct ScopesView: View {
    @Bindable var model: AppModel

    private struct Row: Identifiable {
        let id: Int
        let depth: Int
        let text: String
        let header: Bool
        let kind: String
    }

    private var rows: [Row] {
        guard let scopes = model.result?.scopes, !scopes.isEmpty else { return [] }
        var kids = Array(repeating: [Int](), count: scopes.count)
        for (i, s) in scopes.enumerated() where s.parent >= 0 && s.parent < scopes.count { kids[s.parent].append(i) }
        var out: [Row] = []
        var todo: [(Int, Int)] = scopes.indices.filter { scopes[$0].parent < 0 }.reversed().map { ($0, 0) }
        while let (i, depth) = todo.popLast() {
            let s = scopes[i]
            out.append(Row(id: out.count, depth: depth, text: s.what + (s.line > 0 ? "   line \(s.line)" : ""),
                           header: true, kind: ""))
            for sym in s.symbols {
                out.append(Row(id: out.count, depth: depth + 1, text: sym.text, header: false, kind: sym.kind))
            }
            for k in kids[i].reversed() { todo.append((k, depth + 1)) }
        }
        return out
    }

    var body: some View {
        let r = rows
        if r.isEmpty {
            placeholder("Scopes appear once the program parses: they are what semantic analysis declared, scope by scope.")
        } else {
            AdaptiveScroll {
                LazyVStack(alignment: .leading, spacing: 1) {
                    ForEach(r) { row in
                        Text(row.text)
                            .font(.system(size: 11, weight: row.header ? .semibold : .regular, design: .monospaced))
                            .foregroundStyle(row.header ? Palette.type
                                             : row.kind == "function" ? Palette.changeAmber : Palette.textPrimary)
                            .padding(.leading, CGFloat(row.depth) * 16)
                    }
                }
                .textSelection(.enabled)
                .padding(12)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
    }
}

// MARK: - Tokens

private struct TokensView: View {
    @Bindable var model: AppModel

    var body: some View {
        if let toks = model.result?.tokens, !toks.isEmpty {
            if let l = model.result?.lexerReport {
                Text("\(l.rules) token rules, \(l.byteClasses) byte classes · Thompson NFA \(l.nfaStates) states → subset DFA \(l.subsetStates) → Hopcroft \(l.minimizedStates) · direct method \(l.directStates) states (\(l.directMinimizedStates) minimized)")
                    .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                    .padding(.horizontal, 12).padding(.top, 4)
            }
            AdaptiveScroll {
                LazyVStack(alignment: .leading, spacing: 0) {
                    ForEach(Array(toks.enumerated()), id: \.offset) { i, t in
                        Button { model.highlightedLine = t.line } label: {
                            HStack(spacing: 10) {
                                Text("\(i + 1)").frame(width: 44, alignment: .trailing).foregroundStyle(Palette.textDim)
                                Text("\(t.line):\(t.col)").frame(width: 64, alignment: .leading).foregroundStyle(Palette.textDim)
                                Text(t.type).frame(width: 150, alignment: .leading)
                                    .foregroundStyle(t.type == "ERROR" ? Palette.errorRed
                                                     : t.type.hasPrefix("KW_") ? Palette.keyword
                                                     : t.type.hasPrefix("OP_") ? Palette.op : Palette.type)
                                Text(t.lexeme).foregroundStyle(Palette.textPrimary).lineLimit(1)
                                Spacer(minLength: 0)
                            }
                            .font(.system(size: 11, design: .monospaced))
                            .padding(.horizontal, 12).padding(.vertical, 2)
                            .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                    }
                }
                .padding(.vertical, 6)
            }
        } else {
            placeholder("Press Run: the token stream appears here, even when the build fails.")
        }
    }
}

private struct TextView: View {
    let text: String?
    let empty: String

    var body: some View {
        if let text, !text.isEmpty {
            AdaptiveScroll(axes: [.vertical, .horizontal]) {
                Text(text)
                    .font(.system(size: 11, design: .monospaced))
                    .foregroundStyle(Palette.textPrimary)
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(12)
            }
        } else {
            placeholder(empty)
        }
    }
}

// MARK: - CFG

private struct CFGView: View {
    @Bindable var model: AppModel
    @State private var functionName = ""
    @State private var optimized = true
    @State private var selected: Int?

    var body: some View {
        if let set = model.result?.cfg {
            let fns = optimized ? set.optimized : set.unoptimized
            let fn = fns.first { $0.name == functionName } ?? fns.first { $0.name == "main" } ?? fns.first
            VStack(spacing: 0) {
                HStack {
                    Picker("Function", selection: Binding(get: { fn?.name ?? "" }, set: { functionName = $0 })) {
                        ForEach(fns) { Text($0.name).tag($0.name) }
                    }
                    .frame(width: 220)
                    Picker("", selection: $optimized) {
                        Text("Unoptimized").tag(false)
                        Text("Optimized").tag(true)
                    }
                    .pickerStyle(.segmented)
                    .labelsHidden()
                    .frame(width: 220)
                    Spacer()
                    legend
                }
                .font(.system(size: 11))
                .padding(.horizontal, 10)
                if let fn {
                    // A selection from another function or IR version is ignored, not kept.
                    let sel = fn.blocks.contains { $0.id == selected } ? selected : nil
                    Text(sel.map { CFGGraph.describe($0, in: fn) }
                         ?? "Click a block to mark its predecessors (dashed) and successors (solid).")
                        .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(.horizontal, 10).padding(.top, 4)
                    AdaptiveScroll(axes: [.horizontal, .vertical]) {
                        CFGGraph(function: fn, selected: Binding(get: { sel }, set: { selected = $0 })).padding(16)
                    }
                }
            }
        } else {
            placeholder("The control-flow graph appears once the program compiles.")
        }
    }

    private var legend: some View {
        HStack(spacing: 10) {
            swatch(Palette.insertGreen, "condition true")
            swatch(Palette.deleteRed, "condition false")
            swatch(Palette.textDim, "jump / fall through")
            swatch(Palette.changeAmber, "back edge (loop)")
        }
        .font(.system(size: 10))
        .foregroundStyle(Palette.textSecondary)
    }

    private func swatch(_ c: Color, _ t: String) -> some View {
        HStack(spacing: 4) { RoundedRectangle(cornerRadius: 1).fill(c).frame(width: 12, height: 3); Text(t) }
    }
}

/// A layered drawing: a block's row is its breadth-first distance from the
/// entry, so every forward edge points down and only a loop's back edge
/// points up (drawn round the right-hand side).
private struct CFGGraph: View {
    let function: FunctionCFG
    /// Roadmap 11.1: the block the user clicked; nil for none.
    @Binding var selected: Int?

    static func preds(of id: Int, in fn: FunctionCFG) -> [Int] {
        fn.blocks.filter { $0.succs.contains(id) }.map(\.id)
    }

    static func describe(_ id: Int, in fn: FunctionCFG) -> String {
        let p = preds(of: id, in: fn), s = fn.blocks.first { $0.id == id }?.succs ?? []
        func list(_ xs: [Int]) -> String { xs.isEmpty ? "none" : xs.map { "B\($0)" }.joined(separator: ", ") }
        return "B\(id): predecessors \(list(p)) · successors \(list(s))"
            + (s.isEmpty ? " · an exit block (returns, or falls off the end)" : "")
    }

    private static let width: CGFloat = 250
    private static let lineHeight: CGFloat = 15
    private static let hGap: CGFloat = 40, vGap: CGFloat = 46

    private struct Layout {
        var frames: [Int: CGRect] = [:]
        var rank: [Int: Int] = [:]
        var size: CGSize = .zero
    }

    private var layout: Layout {
        var l = Layout()
        let blocks = function.blocks
        let byID = Dictionary(blocks.map { ($0.id, $0) }, uniquingKeysWith: { a, _ in a })
        var queue = blocks.first.map { [$0.id] } ?? []
        if let f = queue.first { l.rank[f] = 0 }
        while !queue.isEmpty {
            let b = queue.removeFirst()
            for s in byID[b]?.succs ?? [] where l.rank[s] == nil {
                l.rank[s] = l.rank[b]! + 1
                queue.append(s)
            }
        }
        let maxRank = l.rank.values.max() ?? 0
        for b in blocks where l.rank[b.id] == nil { l.rank[b.id] = maxRank + 1 }   // unreachable: last row
        let rows = Dictionary(grouping: blocks, by: { l.rank[$0.id]! }).sorted { $0.key < $1.key }
        var y: CGFloat = 0
        var widest: CGFloat = 0
        for (_, row) in rows {
            let h = row.map { height($0) }.max() ?? 30
            for (i, b) in row.sorted(by: { $0.id < $1.id }).enumerated() {
                l.frames[b.id] = CGRect(x: CGFloat(i) * (Self.width + Self.hGap), y: y, width: Self.width, height: height(b))
            }
            widest = max(widest, CGFloat(row.count) * (Self.width + Self.hGap))
            y += h + Self.vGap
        }
        l.size = CGSize(width: widest + 80, height: y)
        return l
    }

    private func height(_ b: BlockInfo) -> CGFloat { 24 + CGFloat(max(1, b.lines.count)) * Self.lineHeight }

    var body: some View {
        let l = layout
        ZStack(alignment: .topLeading) {
            Canvas { ctx, _ in
                for b in function.blocks {
                    guard let from = l.frames[b.id] else { continue }
                    let lastLine = b.lines.last ?? ""
                    let isBranch = lastLine.hasPrefix("ifFalse")
                    for (k, s) in b.succs.enumerated() {
                        guard let to = l.frames[s] else { continue }
                        // succs of a branch: [target if false, fall-through if true]
                        let base: Color = isBranch ? (k == 0 ? Palette.deleteRed : Palette.insertGreen) : Palette.textDim
                        // With a block selected, edges that don't touch it fade.
                        let touches = selected == nil || selected == b.id || selected == s
                        let color = touches ? base : base.opacity(0.25)
                        var path = Path()
                        let back = (l.rank[s] ?? 0) <= (l.rank[b.id] ?? 0)
                        let end: CGPoint
                        if back {
                            let start = CGPoint(x: from.maxX, y: from.midY)
                            end = CGPoint(x: to.maxX, y: to.minY + 12)
                            path.move(to: start)
                            path.addCurve(to: end, control1: CGPoint(x: start.x + 70, y: start.y),
                                          control2: CGPoint(x: end.x + 70, y: end.y))
                            let loop = touches ? Palette.changeAmber : Palette.changeAmber.opacity(0.25)
                            ctx.stroke(path, with: .color(loop), style: StrokeStyle(lineWidth: 1.5, dash: [5, 3]))
                            arrow(ctx, at: end, pointing: CGVector(dx: -1, dy: 0), color: loop)
                        } else {
                            let start = CGPoint(x: from.midX + (isBranch ? (k == 0 ? 30 : -30) : 0), y: from.maxY)
                            end = CGPoint(x: to.midX, y: to.minY)
                            path.move(to: start)
                            path.addCurve(to: end, control1: CGPoint(x: start.x, y: start.y + 26),
                                          control2: CGPoint(x: end.x, y: end.y - 26))
                            ctx.stroke(path, with: .color(color), lineWidth: 1.5)
                            arrow(ctx, at: end, pointing: CGVector(dx: 0, dy: 1), color: color)
                        }
                    }
                }
            }
            .frame(width: l.size.width, height: l.size.height)

            ForEach(function.blocks) { b in
                if let f = l.frames[b.id] {
                    let isSel = selected == b.id
                    let isPred = selected.map { CFGGraph.preds(of: $0, in: function).contains(b.id) } ?? false
                    let isSucc = selected.flatMap { s in function.blocks.first { $0.id == s }?.succs.contains(b.id) } ?? false
                    VStack(alignment: .leading, spacing: 0) {
                        Text("B\(b.id)\(b.id == 0 ? "  entry" : "")\(b.succs.isEmpty ? "  exit" : "")")
                            .font(.system(size: 9, weight: .bold))
                            .foregroundStyle(Palette.textDim)
                            .padding(.bottom, 3)
                        ForEach(Array(b.lines.enumerated()), id: \.offset) { _, line in
                            Text(line).font(.system(size: 10, design: .monospaced))
                                .foregroundStyle(line.hasSuffix(":") ? Palette.type : Palette.textPrimary)
                                .lineLimit(1)
                                .frame(height: Self.lineHeight, alignment: .leading)
                        }
                    }
                    .padding(6)
                    .frame(width: f.width, height: f.height, alignment: .topLeading)
                    .background(Palette.editorBackground, in: RoundedRectangle(cornerRadius: 6))
                    .overlay(RoundedRectangle(cornerRadius: 6).strokeBorder(Palette.panelBorder))
                    .overlay(RoundedRectangle(cornerRadius: 6).strokeBorder(
                        isSel ? Palette.changeAmber : Palette.type,
                        style: StrokeStyle(lineWidth: isSel ? 2.5 : 2, dash: isPred && !isSucc ? [5, 3] : []))
                        .opacity(isSel || isPred || isSucc ? 1 : 0))
                    .contentShape(Rectangle())
                    .onTapGesture { selected = isSel ? nil : b.id }
                    .offset(x: f.minX, y: f.minY)
                }
            }
        }
        .frame(width: l.size.width, height: l.size.height, alignment: .topLeading)
    }

    private func arrow(_ ctx: GraphicsContext, at p: CGPoint, pointing d: CGVector, color: Color) {
        var tri = Path()
        let n = CGVector(dx: -d.dy, dy: d.dx)
        tri.move(to: p)
        tri.addLine(to: CGPoint(x: p.x - d.dx * 7 + n.dx * 4, y: p.y - d.dy * 7 + n.dy * 4))
        tri.addLine(to: CGPoint(x: p.x - d.dx * 7 - n.dx * 4, y: p.y - d.dy * 7 - n.dy * 4))
        tri.closeSubpath()
        ctx.fill(tri, with: .color(color))
    }
}

// MARK: - SSA

private struct SSAView: View {
    @Bindable var model: AppModel
    @State private var functionName = ""
    @State private var picked: String?

    var body: some View {
        if let fns = model.result?.ssa, !fns.isEmpty {
            let fn = fns.first { $0.name == functionName } ?? fns.first { $0.name == "main" } ?? fns[0]
            VStack(alignment: .leading, spacing: 6) {
                HStack {
                    Picker("Function", selection: Binding(get: { fn.name }, set: { functionName = $0 })) {
                        ForEach(fns) { Text($0.name).tag($0.name) }
                    }
                    .frame(width: 220)
                    Text("Each value has one definition; a phi picks the definition that matches the edge taken. Click a line to see its value's uses.")
                        .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                    Spacer()
                    DefUseLegend(picked: $picked, lines: fn.lines)
                    CopyButton(lines: fn.lines)
                }
                .font(.system(size: 11))
                .padding(.horizontal, 10)
                AdaptiveScroll(axes: [.vertical, .horizontal]) {
                    VStack(alignment: .leading, spacing: 1) {
                        ForEach(Array(fn.lines.enumerated()), id: \.offset) { _, line in
                            Text(line)
                                .font(.system(size: 11, design: .monospaced))
                                .foregroundStyle(line.contains("= phi(") ? Palette.changeAmber
                                                 : line.hasSuffix(":") ? Palette.type : Palette.textPrimary)
                                .defUseMark(line, picked: $picked)
                        }
                    }
                    .padding(12)
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
        } else {
            placeholder("The SSA form appears once the program compiles.")
        }
    }
}

// MARK: - IR (Explorer's IR view)

/// The optimized IR in the form chosen in Explorer (quadruples, triples,
/// indirect triples, a DAG per block, or SSA), with what the data-flow solver
/// and the dominator computation cost under the chosen methods.
private struct IRView: View {
    @Bindable var model: AppModel
    @State private var functionName = ""
    @State private var picked: String?

    private static let titles = ["quads": "Quadruples", "triples": "Triples", "indirect": "Indirect triples",
                                 "dag": "DAG per basic block", "ssa": "Static single assignment"]

    var body: some View {
        if let view = model.result?.irView, !view.functions.isEmpty {
            let fn = view.functions.first { $0.name == functionName } ?? view.functions.first { $0.name == "main" } ?? view.functions[0]
            VStack(alignment: .leading, spacing: 6) {
                HStack(spacing: 10) {
                    Picker("Function", selection: Binding(get: { fn.name }, set: { functionName = $0 })) {
                        ForEach(view.functions) { Text($0.name).tag($0.name) }
                    }
                    .frame(width: 220)
                    Text(IRView.titles[view.kind] ?? view.kind).font(.system(size: 11, weight: .semibold))
                    if let s = model.result?.solverStats {
                        Text("Data-flow: \(s.solves) problems, \(s.visits) block visits, \(s.sweeps) sweeps · dominators: \(s.domRounds) rounds"
                             + "  (\(model.result?.choices?["dataflow"] ?? "roundrobin"), \(model.result?.choices?["dominators"] ?? "iterative"))")
                            .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                    }
                    Spacer()
                }
                .font(.system(size: 11))
                .padding(.horizontal, 10)
                AdaptiveScroll {
                    // Def-use marking needs named values: quadruples and SSA (triples name by number).
                    let named = view.kind == "quads" || view.kind == "ssa"
                    VStack(alignment: .leading, spacing: 1) {
                        if named { DefUseLegend(picked: $picked, lines: fn.lines).padding(.bottom, 4) }
                        ForEach(Array(fn.lines.enumerated()), id: \.offset) { _, line in
                            Text(line)
                                .font(.system(size: 11, design: .monospaced))
                                .foregroundStyle(line.contains("shared") || line.contains("= phi(") ? Palette.changeAmber
                                                 : line.hasSuffix(":") ? Palette.type : Palette.textPrimary)
                                .defUseMark(line, picked: named ? $picked : .constant(nil))
                        }
                    }
                    .padding(12)
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
        } else {
            placeholder("The IR appears once the program compiles. Choose its form in Pipeline → Explorer → IR view.")
        }
    }
}

// MARK: - Def-use highlighting (roadmap 11.2)

/// Which IR lines define and read a value. A line `x = …` defines x (a store
/// `a[i] = v` defines nothing: it writes memory); a line reads a name when it
/// appears as a whole token anywhere but that left-hand side.
enum DefUse {
    static func defined(_ line: String) -> String? {
        let t = line.trimmingCharacters(in: .whitespaces)
        guard let r = t.range(of: " = ") else { return nil }
        let lhs = t[..<r.lowerBound]
        return lhs.isEmpty || lhs.contains("[") || lhs.contains(" ") ? nil : String(lhs)
    }

    static func reads(_ line: String, _ name: String) -> Bool {
        let t = line.trimmingCharacters(in: .whitespaces)
        guard let r = t.range(of: " = ") else { return hasToken(t[...], name) }
        let lhs = t[..<r.lowerBound], rhs = t[r.upperBound...]
        return hasToken(rhs, name) || (lhs.contains("[") && hasToken(lhs, name))
    }

    private static func hasToken(_ s: Substring, _ name: String) -> Bool {
        var from = s.startIndex
        while let r = s.range(of: name, range: from..<s.endIndex) {
            let before: Character? = r.lowerBound == s.startIndex ? nil : s[s.index(before: r.lowerBound)]
            let after: Character? = r.upperBound == s.endIndex ? nil : s[r.upperBound]
            if !isNameChar(before) && !isNameChar(after) { return true }
            from = r.upperBound
        }
        return false
    }

    // Names look like x#3, x#3.2, t12: '#' and '.' belong to them.
    private static func isNameChar(_ c: Character?) -> Bool {
        guard let c else { return false }
        return c.isLetter || c.isNumber || c == "_" || c == "#" || c == "."
    }
}

private extension View {
    /// Clicking the line picks the value it defines (again: clears); the
    /// picked value's definition is tinted amber and every read of it blue.
    func defUseMark(_ line: String, picked: Binding<String?>) -> some View {
        let def = DefUse.defined(line)
        let tint: Color = {
            guard let name = picked.wrappedValue else { return .clear }
            if def == name { return Palette.changeAmber.opacity(0.22) }
            return DefUse.reads(line, name) ? Palette.type.opacity(0.18) : .clear
        }()
        return self
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(tint)
            .contentShape(Rectangle())
            .onTapGesture {
                guard let def else { return }
                picked.wrappedValue = picked.wrappedValue == def ? nil : def
            }
    }
}

/// Clicking an IR line picks a value, so the listing isn't selectable text;
/// this copies the whole function's listing instead.
private struct CopyButton: View {
    let lines: [String]
    var body: some View {
        Button("Copy") {
            NSPasteboard.general.clearContents()
            NSPasteboard.general.setString(lines.joined(separator: "\n") + "\n", forType: .string)
        }
        .font(.system(size: 10))
        .help("Copy this function's listing")
    }
}

/// "x#3.2: defined on 1 line, read on 4", and a way to clear it.
private struct DefUseLegend: View {
    @Binding var picked: String?
    let lines: [String]

    var body: some View {
        if let name = picked {
            let defs = lines.filter { DefUse.defined($0) == name }.count
            let uses = lines.filter { DefUse.reads($0, name) }.count
            HStack(spacing: 6) {
                Text(name).font(.system(size: 11, weight: .semibold, design: .monospaced))
                Text("defined on \(defs) line\(defs == 1 ? "" : "s") (amber), read on \(uses) (blue)")
                    .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                Button("Clear") { picked = nil }.buttonStyle(.link).font(.system(size: 10))
            }
        }
    }
}

// MARK: - Parser (Explorer's table-driven parsers)

/// A textbook parser's tables over the real grammar: how big, what conflicts
/// it has (and so whether it can parse MiniC at all), what precedence
/// settled, and the parse itself, move by move.
private struct ParserView: View {
    @Bindable var model: AppModel

    private static let titles = ["ll1": "LL(1)", "lr0": "LR(0)", "slr": "SLR(1)", "lalr": "LALR(1)", "clr": "Canonical LR(1)"]

    var body: some View {
        if let r = model.result?.parserReport {
            AdaptiveScroll {
                VStack(alignment: .leading, spacing: 10) {
                    HStack(spacing: 8) {
                        Image(systemName: r.conflictCount == 0 ? (r.accepted ? "checkmark.seal.fill" : "xmark.octagon.fill") : "exclamationmark.triangle.fill")
                            .foregroundStyle(r.conflictCount == 0 && r.accepted ? Palette.insertGreen : Palette.errorRed)
                        Text(verdict(r)).font(.system(size: 12, weight: .semibold))
                    }
                    Text("\(r.method == "ll1" ? "\(r.states) table cells" : "\(r.states) states") · \(r.rules) rules · \(r.terminals) terminals · \(r.nonterminals) nonterminals")
                        .font(.system(size: 11, design: .monospaced)).foregroundStyle(Palette.textSecondary)
                    section("CONFLICTS (\(r.conflictCount))", r.conflicts, tint: Palette.errorRed)
                    section("SETTLED BY PRECEDENCE", r.resolved, tint: Palette.changeAmber)
                    section("WHAT WAS DONE TO THE GRAMMAR", r.notes, tint: Palette.type)
                    section("THE PARSE (first \(r.steps.count) moves)", r.steps, tint: Palette.insertGreen, mono: true)
                }
                .padding(12)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
        } else {
            placeholder("Choose a table-driven parser (LL(1), LR(0), SLR(1), LALR(1), canonical LR(1)) in Pipeline → Explorer to see its tables and its parse.")
        }
    }

    private func verdict(_ r: ParserReportInfo) -> String {
        let name = ParserView.titles[r.method] ?? r.method
        if r.conflictCount > 0 { return "\(name) cannot parse this grammar: \(r.conflictCount) conflict\(r.conflictCount == 1 ? "" : "s")" }
        return r.accepted ? "\(name) parsed the program" : "\(name) found a syntax error"
    }

    @ViewBuilder
    private func section(_ title: String, _ lines: [String], tint: Color, mono: Bool = false) -> some View {
        if !lines.isEmpty {
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.system(size: 9, weight: .semibold)).tracking(0.8).foregroundStyle(tint)
                ForEach(Array(lines.enumerated()), id: \.offset) { _, l in
                    Text(l).font(.system(size: mono ? 11 : 11, design: mono ? .monospaced : .default))
                        .foregroundStyle(Palette.textPrimary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            .textSelection(.enabled)
        }
    }
}

// MARK: - Compare

/// Every engine on the same program: the quad interpreter on unoptimized and
/// optimized IR, the bytecode VM on optimized IR, the AST interpreter on no IR
/// at all, and the native executable built from the optimized IR (roadmap
/// 9.2). They must print the same thing.
private struct CompareView: View {
    @Bindable var model: AppModel

    var body: some View {
        if let r = model.result, let run = r.run, let e = r.engines {
            let interpreters: [(String, String, Int, Double?)] = [
                ("Quad interpreter, unoptimized IR", run.unoptimized.output, run.unoptimized.exitCode, r.timingsMs?["runUnoptimized"]),
                ("Quad interpreter, optimized IR", run.optimized.output, run.optimized.exitCode, r.timingsMs?["runOptimized"]),
                ("Bytecode VM, optimized IR", e.vm.output, e.vm.exitCode, e.vm.ms),
                ("AST interpreter, no IR", e.reference.output, e.reference.exitCode, e.reference.ms),
            ] + (e.stackvm.map { [("Stack VM, optimized IR", $0.output, $0.exitCode, Optional($0.ms))] } ?? [])
            let native: [(String, String, Int, Double?)] =
                e.native.map { [("Native ARM64, optimized IR", $0.output, $0.exitCode, $0.ms)] } ?? []
            let rows = interpreters + native
            AdaptiveScroll {
                VStack(alignment: .leading, spacing: 10) {
                    HStack(spacing: 8) {
                        Image(systemName: e.allAgree ? "checkmark.seal.fill" : "exclamationmark.triangle.fill")
                            .foregroundStyle(e.allAgree ? Palette.insertGreen : Palette.errorRed)
                        Text(e.allAgree ? "All \(rows.count) agree." : "The engines disagree: one of them, or IRGen, has a bug.")
                            .font(.system(size: 12, weight: .semibold))
                            .foregroundStyle(e.allAgree ? Palette.insertGreen : Palette.errorRed)
                    }
                    Text("The AST interpreter never sees IR, so it is the check that an IRGen bug cannot pass by agreeing with itself.")
                        .font(.system(size: 11)).foregroundStyle(Palette.textSecondary)
                    if let n = e.native {
                        Text(String(format: "The native column's time is the program's own run, measured inside the executable; assembling and linking it took %.0f ms.", n.buildMs))
                            .font(.system(size: 11)).foregroundStyle(Palette.textSecondary)
                    } else if let why = e.nativeError {
                        Text("The native executable did not run: \(why)")
                            .font(.system(size: 11)).foregroundStyle(Palette.changeAmber)
                    }
                    HStack(alignment: .top, spacing: 10) {
                        ForEach(rows, id: \.0) { row in
                            VStack(alignment: .leading, spacing: 4) {
                                Text(row.0.uppercased()).font(.system(size: 9, weight: .semibold)).tracking(0.5)
                                    .foregroundStyle(row.1 == run.unoptimized.output ? Palette.textDim : Palette.errorRed)
                                Text("exit \(row.2)" + (row.3.map { String(format: "  ·  %.2f ms", $0) } ?? ""))
                                    .font(.system(size: 10, design: .monospaced)).foregroundStyle(Palette.textDim)
                                Text(row.1.isEmpty ? "(no output)" : row.1)
                                    .font(.system(size: 11, design: .monospaced))
                                    .foregroundStyle(Palette.textPrimary)
                                    .textSelection(.enabled)
                                    .frame(maxWidth: .infinity, alignment: .topLeading)
                            }
                            .padding(8)
                            .frame(maxWidth: .infinity, alignment: .topLeading)
                            .background(Palette.editorBackground, in: RoundedRectangle(cornerRadius: 6))
                        }
                    }
                }
                .padding(12)
            }
        } else {
            placeholder("Press Run: every engine runs the program and their outputs appear side by side.")
        }
    }
}

// MARK: - Benchmark

private struct BenchmarkView: View {
    @Bindable var model: AppModel

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            PresetComparison(model: model)
            Divider()
            HStack(spacing: 10) {
                Stepper("Runs per engine: \(model.benchRuns)", value: $model.benchRuns, in: 1...51, step: 2)
                    .frame(width: 210)
                Button {
                    Task { await model.runBenchmark() }
                } label: {
                    Label(model.benchRunning ? "Measuring…" : "Run benchmark", systemImage: "stopwatch")
                }
                .disabled(model.benchRunning)
                Text("Medians of in-process runs, with this pipeline. Small programs run in microseconds, so their times are mostly noise.")
                    .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                Spacer()
            }
            .font(.system(size: 11))
            if let err = model.benchError {
                Text(err).font(.system(size: 11)).foregroundStyle(Palette.errorRed)
            }
            if let b = model.bench {
                let rows = [("Quad interpreter", b.quadMs), ("Bytecode VM", b.vmMs), ("AST interpreter", b.astMs)]
                    + (b.stackMs.map { [("Stack VM", $0)] } ?? [])
                    + (b.nativeMs.map { [("Native ARM64", $0)] } ?? [])
                let maxMs = max(rows.map(\.1).max() ?? 1, 0.001)
                VStack(alignment: .leading, spacing: 8) {
                    Text(String(format: "Compile and optimize: %.2f ms", b.compileMs))
                        .font(.system(size: 11, design: .monospaced)).foregroundStyle(Palette.textSecondary)
                    ForEach(rows, id: \.0) { name, ms in
                        HStack(spacing: 8) {
                            Text(name).font(.system(size: 11)).frame(width: 130, alignment: .leading)
                            GeometryReader { geo in
                                RoundedRectangle(cornerRadius: 3)
                                    .fill(name == "Bytecode VM" ? Palette.insertGreen : Palette.type)
                                    .frame(width: max(2, geo.size.width * ms / maxMs))
                            }
                            .frame(height: 12)
                            Text(ms < 0.1 ? String(format: "%.2f µs", ms * 1000) : String(format: "%.3f ms", ms))
                                .font(.system(size: 11, design: .monospaced)).frame(width: 90, alignment: .trailing)
                            Text(relativeToVM(ms, b.vmMs))
                                .font(.system(size: 10)).foregroundStyle(Palette.textDim).frame(width: 130, alignment: .leading)
                        }
                    }
                    if b.nativeBuildMs != nil {
                        Text(String(format: "Native ARM64 is timed inside the executable, so starting the process is not counted (nothing is for the other engines either). Building it took %.0f ms, once.", b.nativeBuildMs ?? 0))
                            .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                            .fixedSize(horizontal: false, vertical: true)
                    } else if let why = b.nativeError {
                        Text("Native executable not timed: \(why)")
                            .font(.system(size: 10)).foregroundStyle(Palette.changeAmber)
                    }
                    Label(b.agree ? "All \(rows.count) engines printed the same output." : "The engines printed different output.",
                          systemImage: b.agree ? "checkmark.circle" : "xmark.octagon")
                        .font(.system(size: 11))
                        .foregroundStyle(b.agree ? Palette.insertGreen : Palette.errorRed)
                }
            } else if !model.benchRunning {
                placeholder("Times the quad interpreter, the bytecode VM, the AST interpreter and the native executable on the current program.")
            }
            Spacer(minLength: 0)
        }
        .padding(12)
    }

    /// "3.8× the VM" for a slower engine, "41× faster than the VM" for a faster one.
    private func relativeToVM(_ ms: Double, _ vmMs: Double) -> String {
        guard vmMs > 0, ms > 0 else { return "" }
        let r = ms / vmMs
        return r >= 1 ? String(format: "%.1f× the VM", r) : String(format: "%.1f× faster than the VM", 1 / r)
    }
}

// MARK: - Assembly

/// Roadmap 9.2: what the native back end made of the optimized IR. A
/// `// line N` marker starts the instructions for source line N; clicking it
/// marks that line in the editor, as clicking a token does.
private struct AssemblyView: View {
    @Bindable var model: AppModel

    var body: some View {
        if let text = model.result?.arm64 {
            let lines = text.split(separator: "\n", omittingEmptySubsequences: false).map(String.init)
            let owner = AssemblyView.sourceLines(lines)
            VStack(alignment: .leading, spacing: 6) {
                HStack(spacing: 10) {
                    Text("\(CompilerService.instructionCount(text)) ARM64 instructions")
                        .font(.system(size: 11, weight: .semibold)).foregroundStyle(Palette.textPrimary)
                    Text("From the optimized IR. Click a line marker to find its source line, or put the cursor on a source line to mark its instructions here.")
                        .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                    Spacer()
                    if let line = model.cursorLine, !owner.contains(line) {
                        Text("No instructions come from line \(line): the optimizer removed or merged its code, or it has none.")
                            .font(.system(size: 10)).foregroundStyle(Palette.changeAmber)
                    }
                }
                .padding(.horizontal, 10)
                // Vertical only: assembly lines are short, and a scroll view that
                // also scrolls sideways centres content narrower than itself.
                ScrollViewReader { proxy in
                    AdaptiveScroll {
                        LazyVStack(alignment: .leading, spacing: 0) {
                            ForEach(Array(lines.enumerated()), id: \.offset) { i, line in
                                AssemblyLine(line: line, model: model)
                                    .frame(maxWidth: .infinity, alignment: .leading)
                                    .background(owner[i] != 0 && owner[i] == model.cursorLine
                                                ? Palette.changeAmber.opacity(0.14) : Color.clear)
                                    .id(i)
                            }
                        }
                        .padding(12)
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                    .onChange(of: model.cursorLine) { _, line in
                        if let line, let first = owner.firstIndex(of: line) { proxy.scrollTo(first, anchor: .center) }
                    }
                }
            }
        } else if let why = model.result?.arm64Error {
            placeholder("The native back end could not lower this program: \(why)")
        } else {
            placeholder("The ARM64 assembly appears once the program compiles.")
        }
    }
}

extension AssemblyView {
    /// For each assembly line, the source line of the last `// line N` marker
    /// before it; 0 from the start of each function (its `// _mc_…` or
    /// `// _minic_…` comment) until its first marker.
    static func sourceLines(_ lines: [String]) -> [Int] {
        var owner = [Int](repeating: 0, count: lines.count)
        var current = 0
        for (i, l) in lines.enumerated() {
            if l.hasPrefix("// line "), let n = Int(l.dropFirst(8)) { current = n }
            else if l.hasPrefix("// _m") { current = 0 }
            owner[i] = current
        }
        return owner
    }
}

private struct AssemblyLine: View {
    let line: String
    @Bindable var model: AppModel

    var body: some View {
        if line.hasPrefix("// line "), let n = Int(line.dropFirst(8)) {
            Button { model.highlightedLine = n } label: {
                Text("line \(n)")
                    .font(.system(size: 10, weight: .semibold, design: .monospaced))
                    .foregroundStyle(Palette.changeAmber)
                    .underline()
            }
            .buttonStyle(.plain)
            .padding(.top, 5)
        } else {
            Text(line.isEmpty ? " " : line)
                .font(.system(size: 11, design: .monospaced))
                .foregroundStyle(color)
        }
    }

    private var color: Color {
        let t = line.trimmingCharacters(in: .whitespaces)
        if t.hasPrefix("//") || t.hasPrefix(".") { return Palette.textDim }
        if t.hasSuffix(":") { return Palette.type }
        return Palette.textPrimary
    }
}
