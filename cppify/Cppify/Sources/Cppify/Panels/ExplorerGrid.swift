import SwiftUI

/// The Explorer preset (26 Nov): one choice for every compiler stage, listed
/// from the compiler's technique registry, so the app never hard-codes what
/// exists. A planned technique shows but cannot be chosen. Every available
/// one must give the same program result as the default; the compiler's
/// scripts/explorer_check.py tests that, option by option.
struct ExplorerGrid: View {
    @Bindable var model: AppModel

    private typealias Row = (stage: Int, title: String, kind: String, key: WritableKeyPath<PipelineSettings, String>)

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 8) {
                Text("EXPLORER").font(.system(size: 10, weight: .semibold)).tracking(0.8).foregroundStyle(Palette.textDim)
                Picker("Preset", selection: Binding(get: { model.pipeline.preset },
                                                    set: { model.pipeline.apply(preset: $0) })) {
                    ForEach(PipelineSettings.presets, id: \.self) { Text($0.capitalized).tag($0) }
                    Text("Explorer").tag("explorer")
                }
                .frame(width: 190)
                Spacer()
                Text("\(availableCount) of \(choiceCount) choices built")
                    .font(.system(size: 10)).foregroundStyle(Palette.textDim)
            }
            .font(.system(size: 11))
            Text("Choose how each stage works. Every choice must give the program the same result; greyed ones are planned.")
                .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)

            AdaptiveScroll {
                VStack(alignment: .leading, spacing: 7) {
                    let rows = PipelineSettings.explorerRows
                    ForEach(0..<6, id: \.self) { i in choiceRow(rows[i]) }
                    optimizerRow
                    ForEach(6..<rows.count, id: \.self) { i in choiceRow(rows[i]) }
                    ForEach(warnings, id: \.self) { w in
                        Label(w, systemImage: "exclamationmark.triangle.fill")
                            .font(.system(size: 10)).foregroundStyle(Palette.changeAmber)
                    }
                }
                .padding(.vertical, 2)
            }
        }
        .padding(10)
        .opaqueSurface(Palette.editorBackground)
    }

    private var choices: [Technique] { model.techniques.filter { $0.choiceValue != nil } }
    private var choiceCount: Int { choices.count }
    private var availableCount: Int { choices.filter(\.available).count }

    private func options(_ kind: String) -> [Technique] { choices.filter { $0.kind == kind } }

    private func choiceRow(_ r: Row) -> some View {
        let opts = options(r.kind)
        let current = model.pipeline[keyPath: r.key]
        let chosen = opts.first { $0.choiceValue == current }
        let label = chosen?.name ?? (r.kind == "recovery" && current.isEmpty ? "The parser's own" : current)
        return HStack(alignment: .firstTextBaseline, spacing: 10) {
            Text("\(r.stage)").font(.system(size: 9, weight: .bold)).foregroundStyle(Palette.textDim).frame(width: 12)
            Text(r.title).font(.system(size: 11, weight: .semibold)).foregroundStyle(Palette.textPrimary)
                .frame(width: 128, alignment: .leading)
            Menu {
                if r.kind == "recovery" {
                    Button("The parser's own") { model.pipeline[keyPath: r.key] = "" }
                }
                ForEach(opts) { t in
                    Button(t.available ? t.name : "\(t.name)  (planned)") {
                        model.pipeline[keyPath: r.key] = t.choiceValue ?? ""
                    }
                    .disabled(!t.available)
                }
            } label: {
                Text(label).font(.system(size: 11, weight: .medium))
            }
            .menuStyle(.borderlessButton)
            .fixedSize()
            .glassControl(tint: Palette.type, cornerRadius: 6, interactive: false)
            Text(chosen?.description ?? (r.kind == "recovery" ? "Panic mode for the hand-written parser, the grammar's error rules for Bison." : ""))
                .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                .lineLimit(2)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    private var optimizerRow: some View {
        HStack(alignment: .firstTextBaseline, spacing: 10) {
            Text("6").font(.system(size: 9, weight: .bold)).foregroundStyle(Palette.textDim).frame(width: 12)
            Text("Optimizer").font(.system(size: 11, weight: .semibold)).foregroundStyle(Palette.textPrimary)
                .frame(width: 128, alignment: .leading)
            Menu {
                ForEach(PipelineSettings.presets, id: \.self) { p in
                    Button(p.capitalized) { model.pipeline.apply(explorerOptimizer: p) }
                }
            } label: {
                Text(model.pipeline.explorerOptimizer.capitalized).font(.system(size: 11, weight: .medium))
            }
            .menuStyle(.borderlessButton)
            .fixedSize()
            .glassControl(tint: Palette.type, cornerRadius: 6, interactive: false)
            Text("Which passes run: none, about -O1, the classic P1–P9, or SSA passes then P1–P9.")
                .font(.system(size: 10)).foregroundStyle(Palette.textSecondary)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    /// A chosen technique that needs another stage's choice, said before Run
    /// (e.g. Bison's error rules need the Bison parser).
    private var warnings: [String] {
        var out: [String] = []
        let byID = Dictionary(model.techniques.map { ($0.id, $0) }, uniquingKeysWith: { a, _ in a })
        for r in PipelineSettings.explorerRows {
            let current = model.pipeline[keyPath: r.key]
            guard let chosen = options(r.kind).first(where: { $0.choiceValue == current }) else { continue }
            for req in chosen.requires {
                guard let need = byID[req], let value = need.choiceValue,
                      let row = PipelineSettings.explorerRows.first(where: { $0.kind == need.kind }) else { continue }
                if model.pipeline[keyPath: row.key] != value {
                    out.append("\(chosen.name) needs \(need.name) as the \(row.title.lowercased()); until then it is ignored.")
                }
            }
            // A choice that makes another stage's choice moot (the Dragon
            // generator manages its own registers) says so.
            for c in chosen.conflictsWith {
                guard let other = byID[c], let value = other.choiceValue,
                      let row = PipelineSettings.explorerRows.first(where: { $0.kind == other.kind }),
                      model.pipeline[keyPath: row.key] == value else { continue }
                out.append("\(chosen.name) does not use the \(row.title.lowercased()) choice, so \(other.name) is ignored.")
            }
        }
        return out
    }
}
