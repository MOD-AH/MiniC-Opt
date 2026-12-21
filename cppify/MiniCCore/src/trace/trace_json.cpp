// MiniC-Opt (Cppify fork) — serialises a TraceRecorder to JSON.
//
// Hand-written rather than pulling in a JSON library, for the same reason
// the lexer is hand-written: this fork inherits the original's zero-
// dependency rule, and the document shape here is small and fully known.
#include "trace_json.h"
#include "diag_codes.h"

#include <sstream>

namespace minic {
namespace {

// Length of the well-formed UTF-8 sequence starting at s[i], or 0 if there is
// none (RFC 3629: no overlong forms, no surrogates, nothing above U+10FFFF).
size_t utf8Length(const std::string& s, size_t i) {
    auto b = [&](size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
    auto cont = [&](size_t k, unsigned lo = 0x80, unsigned hi = 0xBF) { return b(k) >= lo && b(k) <= hi; };
    unsigned c = b(i);
    if (c >= 0xC2 && c <= 0xDF) return cont(i + 1) ? 2 : 0;
    if (c == 0xE0) return cont(i + 1, 0xA0) && cont(i + 2) ? 3 : 0;
    if (c == 0xED) return cont(i + 1, 0x80, 0x9F) && cont(i + 2) ? 3 : 0;
    if (c >= 0xE1 && c <= 0xEF) return cont(i + 1) && cont(i + 2) ? 3 : 0;
    if (c == 0xF0) return cont(i + 1, 0x90) && cont(i + 2) && cont(i + 3) ? 4 : 0;
    if (c >= 0xF1 && c <= 0xF3) return cont(i + 1) && cont(i + 2) && cont(i + 3) ? 4 : 0;
    if (c == 0xF4) return cont(i + 1, 0x80, 0x8F) && cont(i + 2) && cont(i + 3) ? 4 : 0;
    return 0;
}

// JSON text must be UTF-8, but a program may print any byte (putchar(255)).
// A byte that does not start a well-formed sequence is written as U+FFFD,
// once per byte, so the document always parses (Phase A, 8 Dec 2026).
void escape(std::ostream& os, const std::string& s) {
    os << '"';
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (static_cast<unsigned char>(c) >= 0x80) {
            size_t n = utf8Length(s, i);
            if (n == 0) { os << "\\ufffd"; continue; }
            os.write(s.data() + i, static_cast<std::streamsize>(n));
            i += n - 1;
            continue;
        }
        switch (c) {
            case '"':  os << "\\\""; break;
            case '\\': os << "\\\\"; break;
            case '\n': os << "\\n";  break;
            case '\r': os << "\\r";  break;
            case '\t': os << "\\t";  break;
            default:
                // Control characters must be escaped to stay valid JSON.
                if (static_cast<unsigned char>(c) < 0x20) {
                    static const char* hex = "0123456789abcdef";
                    os << "\\u00" << hex[(c >> 4) & 0xF] << hex[c & 0xF];
                } else {
                    os << c;
                }
        }
    }
    os << '"';
}

void writeStringArray(std::ostream& os, const std::vector<std::string>& v) {
    os << '[';
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) os << ',';
        escape(os, v[i]);
    }
    os << ']';
}

void writeEdit(std::ostream& os, const TraceEdit& e) {
    os << '{';
    os << "\"function\":";   escape(os, e.function);
    os << ",\"quadIndex\":"  << e.quadIndex;
    os << ",\"before\":";    escape(os, e.before);
    os << ",\"after\":";     escape(os, e.after);
    os << ",\"kind\":";      escape(os, e.kind);
    os << ",\"reason\":";    escape(os, e.reason);
    os << ",\"sourceLine\":" << e.sourceLine;
    os << '}';
}

// Human-facing title for each pass id. The ids themselves are what --opt=
// accepts, so they stay terse; the panel wants something readable.
std::string titleFor(const std::string& pass) {
    if (pass == "fold")        return "Constant Folding";
    if (pass == "constprop")   return "Constant Propagation";
    if (pass == "copyprop")    return "Copy Propagation";
    if (pass == "cse")         return "Common Subexpression Elimination";
    if (pass == "dce")         return "Dead Code Elimination";
    if (pass == "unreachable") return "Unreachable Code Elimination";
    if (pass == "strength")    return "Strength Reduction";
    if (pass == "licm")        return "Loop-Invariant Code Motion";
    if (pass == "peephole")    return "Peephole Optimization";
    if (pass == "ssa")         return "SSA Construction";
    if (pass == "out-of-ssa")  return "SSA Destruction";
    if (pass == "sccp")        return "Sparse Conditional Constant Propagation";
    if (pass == "gvn")         return "Global Value Numbering";
    if (pass == "licm-ssa")    return "Loop-Invariant Code Motion (SSA)";
    if (pass == "ssa-dce")     return "Mark-Sweep Dead Code Elimination";
    return pass;
}

void writePass(std::ostream& os, const TracePass& p) {
    os << '{';
    os << "\"pass\":";          escape(os, p.pass);
    os << ",\"title\":";        escape(os, titleFor(p.pass));
    os << ",\"description\":";  escape(os, p.description);
    os << ",\"precondition\":"; escape(os, p.precondition);
    os << ",\"transforms\":"    << p.transforms;
    os << ",\"instrBefore\":"   << p.instrBefore;
    os << ",\"instrAfter\":"    << p.instrAfter;
    os << ",\"changed\":"       << (p.changed ? "true" : "false");
    os << ",\"irBefore\":";     writeStringArray(os, p.irBefore);
    os << ",\"irAfter\":";      writeStringArray(os, p.irAfter);
    os << ",\"edits\":[";
    for (size_t i = 0; i < p.edits.size(); ++i) {
        if (i) os << ',';
        writeEdit(os, p.edits[i]);
    }
    os << "]}";
}

void writeFunction(std::ostream& os, const FunctionTrace& f) {
    os << '{';
    os << "\"name\":";               escape(os, f.name);
    os << ",\"sweepCount\":"         << f.sweepCount;
    os << ",\"fixedPointReached\":"  << (f.fixedPointReached ? "true" : "false");
    os << ",\"irInitial\":";         writeStringArray(os, f.irInitial);
    os << ",\"irFinal\":";           writeStringArray(os, f.irFinal);
    os << ",\"sweeps\":[";
    for (size_t i = 0; i < f.sweeps.size(); ++i) {
        if (i) os << ',';
        os << "{\"sweep\":" << f.sweeps[i].sweep << ",\"passes\":[";
        for (size_t j = 0; j < f.sweeps[i].passes.size(); ++j) {
            if (j) os << ',';
            writePass(os, f.sweeps[i].passes[j]);
        }
        os << "]}";
    }
    os << "]}";
}

}  // namespace

void writeJsonString(std::ostream& os, const std::string& s) { escape(os, s); }

void writeDiagnostics(std::ostream& os, const std::vector<Diagnostic>& diags,
                      const std::string& stage, bool afterEarlierErrors) {
    for (size_t i = 0; i < diags.size(); ++i) {
        if (i) os << ',';
        DiagInfo info = classifyDiagnostic(stage, diags[i].message);
        bool primary = !afterEarlierErrors && (stage != "parser" || i == 0);
        os << "{\"stage\":"; escape(os, stage);
        os << ",\"line\":"   << diags[i].line;
        os << ",\"col\":"    << diags[i].col;
        os << ",\"severity\":\"error\",\"message\":";
        escape(os, diags[i].message);
        os << ",\"code\":"; escape(os, info.code);
        os << ",\"title\":"; escape(os, info.title);
        os << ",\"unsupported\":" << (info.unsupported ? "true" : "false");
        os << ",\"primary\":" << (primary ? "true" : "false");
        os << '}';
    }
}

void writeTrace(std::ostream& os, const TraceRecorder& rec) {
    os << '[';
    const std::vector<FunctionTrace>& fns = rec.functions();
    for (size_t i = 0; i < fns.size(); ++i) {
        if (i) os << ',';
        writeFunction(os, fns[i]);
    }
    os << ']';
}

}  // namespace minic
