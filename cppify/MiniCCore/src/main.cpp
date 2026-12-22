// MiniC-Opt — driver
//
// The full pipeline is implemented: lexer, parser, semantic analysis, TAC
// generation, reference interpreter, CFG and data-flow engine, the nine
// optimization passes P1-P9 behind a fixed-point pass manager, and the
// slot-addressed pseudo-assembly backend. Each stage has a corresponding
// --dump-*/--check/--run flag below; see usage() for the full list.
#include "lexer.h"
#include "lexing.h"
#include "bison_frontend.h"
#include "parser.h"
#include "ast_printer.h"
#include "sema.h"
#include "irgen.h"
#include "interp.h"
#include "cfg.h"
#include "dataflow_analyses.h"
#include "opt_passes.h"
#include "ir_utils.h"
#include "backend.h"
#include "arm64.h"
#include "ir_views.h"
#include "table_parsers.h"
#include "table_lexer.h"
#include "trace_json.h"
#include "pipeline.h"
#include "exec_trace.h"
#include "ast_interp.h"
#include "vm.h"
#include "stack_vm.h"
#include "ssa.h"
#include "ssa/ssa_util.h"
#include <algorithm>
#include "verify.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <unordered_map>
#include <map>
#include <set>
#include <stdexcept>
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace minic;

// --lexer=re2c|handwritten (roadmap 4.1); the same for every mode. The re2c
// lexer is the default because it passed the roadmap 4.3 test: identical
// tokens and diagnostics on every test file and on 10,000 fuzzed inputs
// (scripts/lexfuzz.py), and faster (docs/front-ends.md).
static LexerKind g_lexer = LexerKind::RE2C;
// --parser= (roadmap 4.2; Explorer). The hand-written parser stays the
// default: Bison builds the identical AST, but its error recovery reports
// different follow-on diagnostics in some syntax-error tests, and it parses
// about 4x slower (docs/front-ends.md). Values: handwritten, bison, and the
// table-driven ll1, lr0, slr, lalr, clr. Every value is a registry flag, so
// the registry is the list of what exists.
static std::string g_parser = "handwritten";
// --recovery= (Explorer). Empty: the parser's own (panic mode for the
// hand-written parser, the grammar's error rules for Bison). phrase and
// productions are the hand-written parser's; first applies to every parser.
// A strategy for a parser that is not chosen is ignored, as the app says.
static std::string g_recovery;
// --ir-view= (Explorer): how --dump-ir and the trace print the IR.
static std::string g_irView = "quads";
// --isel= and --regalloc= (Explorer) for the native back end.
static Arm64Options g_arm64;
// --trace-native (roadmap 9.2): --trace-json also builds and runs the native
// executable, for the app's Compare view.
static bool g_traceNative = false;

// The last table-driven parse (--parser=ll1|lr0|slr|lalr|clr), for the trace.
static ParserReport g_parserReport;
static bool tableParser() {
    return g_parser == "ll1" || g_parser == "lr0" || g_parser == "slr" || g_parser == "lalr" || g_parser == "clr";
}

// Parses with whichever parser was chosen; diagnostics go to `errors`.
static std::unique_ptr<Program> parseTokens(std::vector<Token> toks, const std::string& path,
                                            std::vector<Diagnostic>& errors) {
    std::unique_ptr<Program> prog;
    if (g_parser == "bison") {
        BisonFrontEnd p(std::move(toks), path);
        prog = p.parseProgram();
        errors = p.errors();
    } else if (tableParser()) {
        TableFrontEnd p(g_parser, std::move(toks), path);
        prog = p.parseProgram();
        errors = p.errors();
        g_parserReport = p.report();
    } else {
        Recovery rec = g_recovery == "phrase" ? Recovery::PHRASE
                     : g_recovery == "productions" ? Recovery::PRODUCTIONS : Recovery::PANIC;
        Parser p(std::move(toks), path, rec);
        prog = p.parseProgram();
        errors = p.errors();
    }
    // --recovery=first: only the first syntax error counts.
    if (g_recovery == "first" && errors.size() > 1) errors.resize(1);
    return prog;
}

// Applies one Explorer choice flag (already checked against the registry).
static void applyChoice(const std::string& a) {
    std::string v = a.substr(a.find('=') + 1);
    if (a.rfind("--lexer=", 0) == 0) g_lexer = lexerKindOf(v);
    else if (a.rfind("--parser=", 0) == 0) g_parser = v;
    else if (a.rfind("--recovery=", 0) == 0) g_recovery = v;
    else if (a.rfind("--ir-view=", 0) == 0) g_irView = v;
    else if (a.rfind("--dataflow=", 0) == 0) setDataflowSolver(v);
    else if (a.rfind("--dominators=", 0) == 0) setDominatorMethod(v);
    else if (a.rfind("--isel=", 0) == 0) g_arm64.isel = v;
    else if (a.rfind("--regalloc=", 0) == 0) g_arm64.regalloc = v;
}

// The trace's record of every Explorer choice in force.
static void writeChoices(std::ostream& os) {
    os << "\"choices\":{\"lexer\":\"" << lexerName(g_lexer) << "\",\"parser\":\"" << g_parser
       << "\",\"recovery\":\"" << (g_recovery.empty() ? "default" : g_recovery) << "\",\"irView\":\"" << g_irView
       << "\",\"dataflow\":\"" << dataflowSolverName() << "\",\"dominators\":\"" << dominatorMethodName()
       << "\",\"isel\":\"" << g_arm64.isel << "\",\"regalloc\":\"" << g_arm64.regalloc << "\"}";
}

static void usage() {
    std::cout <<
"MiniC-Opt — an optimizing compiler for a subset of C\n"
"\n"
"usage: minic [options] <file.c>\n"
"\n"
"  --dump-tokens     print the token stream                   [Review 1  DONE]\n"
"  --dump-ast        print the abstract syntax tree           [Review 2  DONE]\n"
"  --dump-scopes     print the symbol table's scopes and what each declared (Explorer stage 4)\n"
"  --check           run semantic analysis, report diagnostics[Review 2  DONE]\n"
"  --dump-ir         print unoptimized three-address code     [Review 2  DONE]\n"
"  --run             lex+parse+check+generate IR, then interpret it,\n"
"                    printing main()'s return value (matches tests/programs/*.expected)\n"
"                                                                [Review 2  DONE]\n"
"  --run-ast         run the typed AST directly with the reference interpreter\n"
"  --dry-run         run like --run-ast, printing one JSON event per line (Dry Run)\n"
"  --dry-run-limit=N stop a Dry Run after N events (default 20000)\n"
"  --dry-run-session=S  tag a Dry Run's run_start event with S\n"
"                    (no IR, no optimizer); output in --run's format\n"
"  --run-vm          like --run, on the register bytecode VM (takes --opt=/--preset=)\n"
"  --run-stackvm     like --run, on the stack bytecode VM\n"
"  --compile         compile and optimize, print only the instruction count\n"
"  --dump-cfg        emit the control-flow graph as Graphviz  [Review 2  DONE]\n"
"  --dump-dataflow=<reach|avail|live>\n"
"                    print per-block IN/OUT sets for one data-flow\n"
"                    analysis, spot-check / viva tool             [Review 2  DONE]\n"
"  --opt=<list>      enable named optimization passes: fold,constprop,copyprop,\n"
"                    cse,dce,unreachable,strength,licm,peephole\n"
"                    (may be combined with --dump-ir/--run/--dump-cfg/--metrics)\n"
"                                                                [Review 2  DONE]\n"
"  --no-opt          run the optimizer with every pass disabled (baseline);\n"
"                    combined with --dump-ir/--run/--dump-cfg the same way\n"
"                    --opt= is                                  [Review 2  DONE]\n"
"  --metrics         print the per-pass before/after static instruction\n"
"                    report plus the dynamic instruction count, run with\n"
"                    and without optimization (defaults to every pass\n"
"                    enabled unless combined with --opt=/--no-opt)\n"
"                                                                [Review 3  DONE]\n"
"  --preset=<name>   optimization pipeline: correctness (none), balanced (~-O1),\n"
"                    classic (P1-P9 to a fixed point), optimized (~-O2: SSA\n"
"                    passes sccp,gvn,licm-ssa,ssa-dce, then P1-P9 minus P7)\n"
"  --config=<file>   pipeline from a JSON file: {\"preset\": \"...\"} or\n"
"                    {\"groups\": [{\"passes\": [...], \"repeat\": \"fixpoint\"|n}]}\n"
"  --print-pipeline  print the effective pass order and exit\n"
"  --verify-each     run the IR verifier before the first pass and after\n"
"                    every pass (also: MINIC_VERIFY=1 in the environment)\n"
"  --list-techniques print the technique registry as JSON\n"
"  --lexer=<which>   re2c (default; generated DFA, roadmap 4.1) or handwritten\n"
"  --parser=<which>  handwritten (default) or bison (IELR(1), roadmap 4.2)\n"
"  --emit-asm        print slot-addressed pseudo-assembly (linearisation +\n"
"                    stack slots) for the optimized IR — NOT covered by the\n"
"                    differential-execution gate; see docs/test_plan.md\n"
"                                                                [Review 3  DONE]\n"
"  --emit-arm64      print native AArch64 assembly (Apple arm64)   [roadmap 6]\n"
"  --build-native=OUT  assemble and link it with build/libminicrt.a into OUT\n"
"  --run-native      build to a temporary executable and run it; prints what\n"
"                    --run prints (MINIC_RT overrides the runtime library path)\n"
"  --native-checks   with --run-native/--emit-arm64: check every array index, as --run does (roadmap 10.1)\n"
"  --no-native-release  with --run-native/--emit-arm64: never give a call's arena memory back at return (roadmap 10.2; for A/B checks)\n"
"  --trace-native    with --trace-json: also build and run the native executable\n"
"  --version         print version information\n"
"  --help            print this message\n";
}

static int dumpTokens(const std::string& path) {
    std::ifstream in(path);
    if (!in) { std::cerr << "minic: cannot open '" << path << "'\n"; return 2; }
    std::stringstream ss; ss << in.rdbuf();

    LexResult lex = lexSource(g_lexer, ss.str(), path);
    std::vector<Token>& toks = lex.tokens;

    std::cout << "\n"
              << std::setw(4)  << "#"
              << std::setw(6)  << "LINE"
              << std::setw(5)  << "COL"
              << "   " << std::left << std::setw(16) << "TOKEN TYPE"
              << "LEXEME" << std::right << "\n";

    int n = 0;
    for (const Token& t : toks) {
        std::cout << std::setw(4)  << ++n
                  << std::setw(6)  << t.line
                  << std::setw(5)  << t.col
                  << "   " << std::left << std::setw(16) << tokName(t.type)
                  << t.lexeme << std::right << "\n";
    }

    for (const Diagnostic& d : lex.errors)
        std::cerr << path << ":" << d.line << ":" << d.col
                  << ": error: " << d.message << "\n";

    std::cout << "\n" << toks.size() << " tokens, "
              << lex.errors.size() << " lexical error"
              << (lex.errors.size() == 1 ? "" : "s") << ".\n";

    return lex.errors.empty() ? 0 : 1;
}

static int dumpAst(const std::string& path) {
    std::ifstream in(path);
    if (!in) { std::cerr << "minic: cannot open '" << path << "'\n"; return 2; }
    std::stringstream ss; ss << in.rdbuf();

    LexResult lex = lexSource(g_lexer, ss.str(), path);
    std::vector<Token>& toks = lex.tokens;

    std::vector<Diagnostic> parseErrors;
    std::unique_ptr<Program> prog = parseTokens(toks, path, parseErrors);

    AstPrinter printer(std::cout);
    printer.print(*prog);

    for (const Diagnostic& d : lex.errors)
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";
    for (const Diagnostic& d : parseErrors)
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";

    size_t total = lex.errors.size() + parseErrors.size();
    std::cerr << total << " error" << (total == 1 ? "" : "s") << ".\n";
    return total == 0 ? 0 : 1;
}

// --dump-scopes (Explorer stage 4's view): the symbol table's scopes, nested
// as Sema entered them, each with what it declared. The trace carries the
// same lines for the app's Scopes tab.
static std::string symbolLine(const Symbol& s, bool local) {
    std::string t = AstPrinter::typeSpecStr(s.type);
    switch (s.kind) {
        case SymbolKind::FUNCTION: {
            std::string ps;
            for (size_t i = 0; i < s.paramTypes.size(); ++i)
                ps += (i ? ", " : "") + AstPrinter::typeSpecStr(s.paramTypes[i]);
            return "function " + t + " " + s.name + "(" + ps + ")";
        }
        case SymbolKind::PARAMETER: return "parameter " + t + " " + s.name + "   slot " + std::to_string(s.offset);
        default: return "variable " + t + " " + s.name + (local ? "   slot " + std::to_string(s.offset) : "");
    }
}

static void printScopes(std::ostream& os, const std::vector<ScopeRecord>& r) {
    std::vector<std::vector<int>> kids(r.size());
    for (size_t i = 0; i < r.size(); ++i)
        if (r[i].parent >= 0) kids[static_cast<size_t>(r[i].parent)].push_back(static_cast<int>(i));
    std::vector<std::pair<int, int>> todo;   // (scope, depth), depth-first in entry order
    for (size_t i = r.size(); i-- > 0;)
        if (r[i].parent < 0) todo.push_back({static_cast<int>(i), 0});
    while (!todo.empty()) {
        auto [i, depth] = todo.back();
        todo.pop_back();
        const ScopeRecord& sc = r[static_cast<size_t>(i)];
        std::string pad(static_cast<size_t>(2 * depth), ' ');
        os << pad << sc.what;
        if (sc.line > 0) os << "   line " << sc.line;
        os << "\n";
        for (const Symbol& sym : sc.symbols) os << pad << "  " << symbolLine(sym, sc.parent >= 0) << "\n";
        const auto& k = kids[static_cast<size_t>(i)];
        for (auto it = k.rbegin(); it != k.rend(); ++it) todo.push_back({*it, depth + 1});
    }
}

static int dumpScopes(const std::string& path) {
    std::ifstream in(path);
    if (!in) { std::cerr << "minic: cannot open '" << path << "'\n"; return 2; }
    std::stringstream ss; ss << in.rdbuf();
    LexResult lex = lexSource(g_lexer, ss.str(), path);
    std::vector<Diagnostic> parseErrors;
    std::unique_ptr<Program> prog = parseTokens(lex.tokens, path, parseErrors);
    auto print = [&](const std::vector<Diagnostic>& ds) {
        for (const Diagnostic& d : ds) std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";
    };
    print(lex.errors);
    print(parseErrors);
    if (!lex.errors.empty() || !parseErrors.empty()) return 1;   // the scopes are Sema's, and Sema needs a clean parse
    Sema sema;
    bool ok = sema.analyze(*prog);
    printScopes(std::cout, sema.scopes());
    print(sema.errors());
    return ok ? 0 : 1;
}

// Shared by --dump-ir and --run: lexes, parses, and semantically checks
// `path`, printing any diagnostics exactly as --check does. Returns nullptr
// on any error at any of the three stages — IR generation assumes a clean,
// fully-annotated tree (every Expr::resolvedType set, every implicit
// conversion already spliced in by Sema) and is not meant to run on a
// program that didn't get there.
static std::unique_ptr<Program> checkedParse(const std::string& path, bool& ok) {
    ok = false;
    std::ifstream in(path);
    if (!in) { std::cerr << "minic: cannot open '" << path << "'\n"; return nullptr; }
    std::stringstream ss; ss << in.rdbuf();

    LexResult lex = lexSource(g_lexer, ss.str(), path);
    std::vector<Token>& toks = lex.tokens;

    std::vector<Diagnostic> parseErrors;
    std::unique_ptr<Program> prog = parseTokens(toks, path, parseErrors);

    // After a syntax error the AST is only what recovery salvaged; whatever
    // Sema would infer from it ("missing return", "undeclared x") is an echo
    // of that error, not a new one. So semantic analysis runs only on a clean
    // parse, as --trace-json (and so the app) already did.
    Sema sema;
    bool clean = lex.errors.empty() && parseErrors.empty() && sema.analyze(*prog);

    for (const Diagnostic& d : lex.errors)
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";
    for (const Diagnostic& d : parseErrors)
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";
    for (const Diagnostic& d : sema.errors())
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";

    size_t total = lex.errors.size() + parseErrors.size() + sema.errors().size();
    if (total != 0 || !clean) {
        std::cerr << total << " error" << (total == 1 ? "" : "s") << "; not generating IR.\n";
        return prog;
    }
    ok = true;
    return prog;
}

struct OptConfig {
    bool requested = false;      // true iff --opt=, --no-opt, --preset= or --config= was given
    bool noOpt = false;          // --no-opt: run the pipeline with zero passes enabled
    std::vector<std::string> only;   // --opt=name,name,...  (empty + requested-without-noOpt = all passes)
    Pipeline pipeline;           // what actually runs; resolved in main()
    bool verify = false;         // --verify-each / MINIC_VERIFY=1
};

// Wall-clock milliseconds per front-end and back-end stage, for --trace-json.
struct StageTimes {
    std::vector<std::pair<std::string, double>> ms;
    std::chrono::steady_clock::time_point t = std::chrono::steady_clock::now();
    void lap(const char* stage) {
        auto now = std::chrono::steady_clock::now();
        ms.emplace_back(stage, std::chrono::duration<double, std::milli>(now - t).count());
        t = now;
    }
};

// Runs the Step 6 pipeline over every function's CFG and flattens each
// back to a linear IRFunction — see ir_utils.h's flatten() for why that
// round trip is lossless for P1-P3. globalInit is carried through
// unchanged: it has no control flow for a CFG-based pass to act on.
//
// The names written by globalInit are exactly the program's globals (every
// global is initialized there, explicitly or to zero), and they are handed
// to the pass manager because P5 cannot otherwise tell a global apart from
// a dead local — see makeDeadCodeEliminationPass in opt_passes.h.
static IRProgram applyOptimization(const IRProgram& ir, const OptConfig& opt,
                                    std::vector<PassManager::PassReport>* reportOut,
                                    TraceRecorder* recorder = nullptr,
                                    std::map<std::string, AnalysisManager::Counts>* analysesOut = nullptr) {
    IRProgram out;
    out.globalInit = ir.globalInit;
    out.floatGlobals = ir.floatGlobals;
    out.ptrGlobals = ir.ptrGlobals;

    std::set<std::string> globals;
    for (const Quad& q : ir.globalInit)
        if (q.result.kind == OperandKind::VARIABLE) globals.insert(q.result.name);

    for (const IRFunction& fn : ir.functions) {
        CFG cfg(fn);
        PipelineRun run;
        runPipeline(cfg, opt.pipeline, globals, fn.name, opt.verify, recorder, run);
        if (reportOut) reportOut->insert(reportOut->end(), run.report.begin(), run.report.end());
        if (analysesOut)
            for (const auto& kv : run.analyses) {
                (*analysesOut)[kv.first].computed += kv.second.computed;
                (*analysesOut)[kv.first].reused += kv.second.reused;
            }
        IRFunction outFn;
        outFn.name = fn.name;
        outFn.params = fn.params;
        outFn.tempCounter = fn.tempCounter;
        outFn.labelCounter = fn.labelCounter;
        outFn.floatNames = fn.floatNames;
        outFn.ptrNames = fn.ptrNames;
        outFn.returnsFloat = fn.returnsFloat;
        outFn.code = flatten(cfg);
        out.functions.push_back(std::move(outFn));
    }
    return out;
}

static void printIr(const IRProgram& ir, std::ostream& os) {
    if (!ir.globalInit.empty()) {
        os << "; -- global init --\n";
        for (const Quad& q : ir.globalInit) os << "    " << q.toString() << "\n";
    }
    for (const IRFunction& fn : ir.functions) {
        os << "\n" << fn.name << "(";
        for (size_t i = 0; i < fn.params.size(); ++i) {
            if (i) os << ", ";
            os << fn.params[i];
        }
        os << "):\n";
        for (const Quad& q : fn.code) {
            if (q.op == Op::LABEL) os << "  " << q.toString() << "\n";
            else                   os << "    " << q.toString() << "\n";
        }
    }
}

// One function's lines in the --ir-view= form (quads and SSA as the other
// views print them; triples, indirect triples and DAGs from ir_views.cpp).
static std::vector<std::string> irViewText(const IRFunction& fn) {
    std::vector<std::string> lines;
    if (g_irView == "triples" || g_irView == "indirect" || g_irView == "dag") return irViewLines(fn, g_irView);
    if (g_irView == "ssa") {
        CFG cfg(fn);
        makeSSAConstructPass()->run(cfg);
        for (const auto& b : cfg.blocks()) {
            size_t start = bodyStart(b);
            for (size_t i = 0; i < start; ++i) lines.push_back(b.code[i].toString());
            for (const Phi& phi : b.phis) lines.push_back("    " + phiText(phi));
            for (size_t i = start; i < b.code.size(); ++i) lines.push_back("    " + b.code[i].toString());
        }
        return lines;
    }
    for (const Quad& q : fn.code) lines.push_back((q.op == Op::LABEL ? "" : "    ") + q.toString());
    return lines;
}

static int dumpIr(const std::string& path, const OptConfig& opt) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) {
        std::vector<PassManager::PassReport> report;
        ir = applyOptimization(ir, opt, &report);
        for (const auto& r : report)
            std::cerr << "[opt] " << r.pass << ": " << r.transforms << " transform"
                       << (r.transforms == 1 ? "" : "s") << "  (instrs " << r.instrBefore
                       << " -> " << r.instrAfter << ")\n";
    }
    if (g_irView == "quads") { printIr(ir, std::cout); return 0; }
    for (const IRFunction& fn : ir.functions) {
        std::cout << fn.name << ":\n";
        for (const auto& l : irViewText(fn)) std::cout << "  " << l << "\n";
    }
    return 0;
}

static int runProgram(const std::string& path, const OptConfig& opt) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) ir = applyOptimization(ir, opt, nullptr);
    Interp interp;
    try {
        Value result = interp.run(ir, "main");
        if (result.kind == Value::Kind::FLOAT) std::cout << result.fval << "\n";
        else                                    std::cout << result.ival << "\n";
    } catch (const Interp::RuntimeError& e) {
        std::cerr << "minic: runtime error: " << e.message << "\n";
        return 1;
    }
    return 0;
}

// Roadmap 3.1: runs the typed AST directly, with no IR at all, and prints
// exactly what --run prints. Comparing the two catches an IRGen bug, which
// unoptimized-vs-optimized never can (both start from the same IR).
// Dry Run (roadmap Phase C): what --run-ast does, reported as it happens.
// stdout carries the events; the program's own output becomes `output`
// events. A runtime error or the limit ends the run with an `end` event, and
// the exit code is 0 either way: the recording is the result.
static long long g_dryRunLimit = 20000;
static std::string g_dryRunSession = "cli";

static int dryRun(const std::string& path) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    std::ostream events(std::cout.rdbuf());
    DryRunRecorder rec(events, g_dryRunLimit);
    OutputTap tap(rec);
    std::streambuf* realOut = std::cout.rdbuf(&tap);
    AstInterp interp;
    interp.observer = &rec;
    rec.runStart("ast", g_dryRunSession, "main");
    try {
        Value v = interp.run(*prog);
        rec.finish("finished", &v);
    } catch (const Interp::RuntimeError& e) {
        rec.error(e.message);
        rec.finish("error", nullptr);
    } catch (const DryRunRecorder::LimitReached&) {
        rec.finish("truncated", nullptr);
    }
    std::cout.rdbuf(realOut);
    return 0;
}

static int runAst(const std::string& path) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    AstInterp interp;
    try {
        Value result = interp.run(*prog);
        if (result.kind == Value::Kind::FLOAT) std::cout << result.fval << "\n";
        else                                    std::cout << result.ival << "\n";
    } catch (const Interp::RuntimeError& e) {
        std::cerr << "minic: runtime error: " << e.message << "\n";
        return 1;
    }
    return 0;
}

// Front end, IRGen and the optimizer, printing only the size of the result:
// what scripts/bench.py times as "compile" (--dump-ir would time printing).
static int compileOnly(const std::string& path, const OptConfig& opt) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) ir = applyOptimization(ir, opt, nullptr);
    size_t n = ir.globalInit.size();
    for (const auto& f : ir.functions) n += f.code.size();
    std::cout << n << " instructions\n";
    return 0;
}

// Roadmap 3.2: the same as --run, on the register bytecode VM.
static int runVm(const std::string& path, const OptConfig& opt) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) ir = applyOptimization(ir, opt, nullptr);
    VM vm;
    try {
        Value result = vm.run(ir);
        if (result.kind == Value::Kind::FLOAT) std::cout << result.fval << "\n";
        else                                    std::cout << result.ival << "\n";
    } catch (const Interp::RuntimeError& e) {
        std::cerr << "minic: runtime error: " << e.message << "\n";
        return 1;
    }
    return 0;
}

// --run-stackvm: like --run-vm, on the stack bytecode VM (Explorer, stage 7).
static int runStackVm(const std::string& path, const OptConfig& opt) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) ir = applyOptimization(ir, opt, nullptr);
    StackVM vm;
    try {
        Value result = vm.run(ir);
        if (result.kind == Value::Kind::FLOAT) std::cout << result.fval << "\n";
        else                                    std::cout << result.ival << "\n";
    } catch (const Interp::RuntimeError& e) {
        std::cerr << "minic: runtime error: " << e.message << "\n";
        return 1;
    }
    return 0;
}

static int dumpCfg(const std::string& path, const OptConfig& opt) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) ir = applyOptimization(ir, opt, nullptr);
    for (const IRFunction& fn : ir.functions) {
        CFG cfg(fn);
        std::cout << cfg.toDot();
    }
    return 0;
}

static int dumpDataflow(const std::string& path, const std::string& kind) {
    if (kind != "reach" && kind != "avail" && kind != "live") {
        std::cerr << "minic: --dump-dataflow expects reach, avail, or live (got '" << kind << "')\n";
        return 2;
    }
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    for (const IRFunction& fn : ir.functions) {
        CFG cfg(fn);
        DataFlowResult r = (kind == "reach") ? computeReachingDefs(cfg, fn)
                          : (kind == "avail") ? computeAvailableExpressions(cfg, fn)
                          :                     computeLiveVariables(cfg, fn);
        std::cout << "\n" << fn.name << ":\n";
        for (size_t bi = 0; bi < cfg.blocks().size(); ++bi) {
            std::cout << "  B" << bi << ":\n    IN:  {";
            bool first = true;
            for (const auto& s : r.in[bi])  { if (!first) std::cout << ", "; std::cout << s; first = false; }
            std::cout << "}\n    OUT: {";
            first = true;
            for (const auto& s : r.out[bi]) { if (!first) std::cout << ", "; std::cout << s; first = false; }
            std::cout << "}\n";
        }
    }
    return 0;
}

static int dumpAsm(const std::string& path, const OptConfig& opt) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) ir = applyOptimization(ir, opt, nullptr);
    std::cout << emitProgram(ir);
    return 0;
}

// ---- native back end (roadmap Phase 6) ------------------------------------

static std::string g_argv0;

// build/libminicrt.a sits next to the minic binary; MINIC_RT overrides it.
static std::string runtimeLibrary() {
    if (const char* e = std::getenv("MINIC_RT")) return e;
    std::string dir = g_argv0.find('/') == std::string::npos ? "." : g_argv0.substr(0, g_argv0.rfind('/'));
    return dir + "/libminicrt.a";
}

static std::string shellQuote(const std::string& s) {
    std::string r = "'";
    for (char c : s) r += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return r + "'";
}

static bool lowerToArm64(const std::string& path, const OptConfig& opt, std::string& asmText) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return false;
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    if (opt.requested) ir = applyOptimization(ir, opt, nullptr);
    try {
        asmText = emitArm64(ir, g_arm64);
    } catch (const std::runtime_error& e) {
        std::cerr << "minic: native back end: " << e.what() << "\n";
        return false;
    }
    return true;
}

static int emitArm64Mode(const std::string& path, const OptConfig& opt) {
    std::string text;
    if (!lowerToArm64(path, opt, text)) return 1;
    std::cout << text;
    return 0;
}

// Assembles and links with the system toolchain (`c++`, since the runtime is
// C++). Returns "" on success, else what went wrong. `quiet` sends the
// toolchain's own messages to /dev/null (the app reads only stdout JSON).
static std::string linkArm64(const std::string& text, const std::string& outPath, bool quiet) {
    char sfile[] = "/tmp/minic-XXXXXX.s";
    int fd = mkstemps(sfile, 2);
    if (fd < 0) return "cannot create a temporary file";
    if (write(fd, text.data(), text.size()) != static_cast<ssize_t>(text.size())) {
        close(fd); unlink(sfile);
        return "cannot write the assembly file";
    }
    close(fd);
    std::string cmd = "c++ " + shellQuote(sfile) + " " + shellQuote(runtimeLibrary()) + " -o " + shellQuote(outPath);
    int rc = std::system((quiet ? cmd + " > /dev/null 2>&1" : cmd).c_str());
    unlink(sfile);
    return rc == 0 ? "" : "assembling/linking failed: " + cmd;
}

static int buildNative(const std::string& path, const OptConfig& opt, const std::string& outPath) {
    std::string text;
    if (!lowerToArm64(path, opt, text)) return 1;
    std::string err = linkArm64(text, outPath, false);
    if (!err.empty()) { std::cerr << "minic: " << err << "\n"; return 2; }
    return 0;
}

// Builds into a temporary executable and runs it, so its stdout, stderr and
// exit status are exactly the program's (compare with --run).
static int runNative(const std::string& path, const OptConfig& opt) {
    char exe[] = "/tmp/minic-native-XXXXXX";
    int fd = mkstemp(exe);
    if (fd < 0) { std::cerr << "minic: cannot create a temporary file\n"; return 2; }
    close(fd);
    int rc = buildNative(path, opt, exe);
    if (rc != 0) { unlink(exe); return rc; }
    std::cout.flush();
    int status = std::system(shellQuote(exe).c_str());
    unlink(exe);
    if (status == -1) return 2;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

// ---- the native executable as one more engine (roadmap 9.2) ---------------
//
// For --trace-json --trace-native (the app's Compare view) and
// --bench-engines. The result is rendered the way captureRun renders the
// interpreters' runs, so the outputs compare byte for byte.

struct NativeRun {
    std::string error;    // non-empty: no result, and why
    std::string output;
    int rc = 0;
    double ms = 0;        // the program's own run, timed inside the executable
};

// "" if this machine can build native code, else why not.
static std::string nativeUnavailable() {
#if defined(__APPLE__) && defined(__aarch64__)
    // Without the Xcode command-line tools /usr/bin/c++ is a stub that opens
    // an install dialog, so ask xcode-select first; it never prompts.
    if (std::system("/usr/bin/xcode-select -p > /dev/null 2>&1") != 0)
        return "no C toolchain: install the Xcode command-line tools (xcode-select --install)";
    if (access(runtimeLibrary().c_str(), R_OK) != 0)
        return "the native runtime library is missing: " + runtimeLibrary();
    return "";
#else
    return "native code targets Apple arm64, and this compiler was built for another machine";
#endif
}

// Emits and links ir into a temporary executable; the caller unlinks `exe`.
static std::string buildNativeExe(const IRProgram& ir, std::string& exe, double& buildMs) {
    std::string why = nativeUnavailable();
    if (!why.empty()) return why;
    auto t0 = std::chrono::steady_clock::now();
    std::string text;
    try {
        text = emitArm64(ir, g_arm64);
    } catch (const std::runtime_error& e) {
        return std::string("the native back end cannot lower this program: ") + e.what();
    }
    char path[] = "/tmp/minic-native-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return "cannot create a temporary file";
    close(fd);
    exe = path;
    std::string err = linkArm64(text, exe, true);
    if (!err.empty()) { unlink(path); exe.clear(); return err; }
    buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return "";
}

static std::string slurpFd(int fd) {
    std::string s;
    char buf[65536];
    lseek(fd, 0, SEEK_SET);
    for (ssize_t n; (n = read(fd, buf, sizeof buf)) > 0;) s.append(buf, static_cast<size_t>(n));
    return s;
}

// Runs exe once with `input` on stdin. stdout and stderr go to temporary
// files rather than pipes, so a chatty program cannot fill a pipe and stall.
// RLIMIT_CPU is set in the child, so the kernel stops a runaway program
// even if this process is killed first (the app kills minic-trace after its
// own time limit, and an orphaned native child would otherwise spin forever).
static void runNativeOnce(const std::string& exe, const std::string& input, NativeRun& r) {
    char in[] = "/tmp/minic-in-XXXXXX", out[] = "/tmp/minic-out-XXXXXX",
         err[] = "/tmp/minic-err-XXXXXX", tim[] = "/tmp/minic-time-XXXXXX";
    int fi = mkstemp(in), fo = mkstemp(out), fe = mkstemp(err), ft = mkstemp(tim);
    auto cleanup = [&] {
        for (int fd : {fi, fo, fe, ft}) if (fd >= 0) close(fd);
        for (const char* p : {in, out, err, tim}) unlink(p);
    };
    if (fi < 0 || fo < 0 || fe < 0 || ft < 0 ||
        write(fi, input.data(), input.size()) != static_cast<ssize_t>(input.size())) {
        cleanup();
        r.error = "cannot create temporary files for the native run";
        return;
    }
    lseek(fi, 0, SEEK_SET);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fi, 0); dup2(fo, 1); dup2(fe, 2);
        struct rlimit cpu = {10, 11};   // seconds; matches the app's 10 s run limit
        setrlimit(RLIMIT_CPU, &cpu);
        setenv("MINIC_RT_TIMING", tim, 1);
        execl(exe.c_str(), exe.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) < 0) {
        cleanup();
        r.error = "cannot start the native executable";
        return;
    }
    r.output = slurpFd(fo);
    std::string errText = slurpFd(fe), timing = slurpFd(ft);
    r.ms = timing.empty() ? 0 : std::atof(timing.c_str());
    cleanup();

    const std::string tag = "minic: runtime error: ";
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) { r.rc = 0; return; }
    if (!r.output.empty() && r.output.back() != '\n') r.output += "\n";
    r.rc = 1;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 1 && errText.rfind(tag, 0) == 0) {
        std::string msg = errText.substr(tag.size());
        while (!msg.empty() && msg.back() == '\n') msg.pop_back();
        r.output += "runtime error: " + msg;   // exactly what captureRun writes
    } else if (WIFSIGNALED(status) && WTERMSIG(status) == SIGXCPU) {
        r.output += "native executable stopped: it used its 10 s of CPU time";
    } else if (WIFSIGNALED(status)) {
        r.output += "native executable killed by signal " + std::to_string(WTERMSIG(status));
    } else {
        r.output += "native executable exited with status " + std::to_string(WEXITSTATUS(status));
    }
}

// Runs the same program once unoptimized and once through whatever
// optimization config the command line asked for (defaulting to every
// pass enabled if --metrics was given with neither --opt= nor --no-opt),
// and reports both the static instruction counts (per pass, and overall)
// and the dynamic instruction counts the reference interpreter actually
// executes for each — the same two numbers docs/worked_example.md hand-
// computes for its own worked case (15 -> 10 static, 125 -> 84 dynamic).
static int printMetrics(const std::string& path, const OptConfig& optIn) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    IRGen gen;
    IRProgram baseline = gen.generate(*prog);

    OptConfig opt = optIn;
    if (!opt.requested) opt.requested = true;   // --metrics alone means "show me the optimizer's effect"

    std::vector<PassManager::PassReport> report;
    std::map<std::string, AnalysisManager::Counts> analyses;
    IRProgram optimized = opt.noOpt ? baseline : applyOptimization(baseline, opt, &report, nullptr, &analyses);

    auto staticCount = [](const IRProgram& p) {
        long long n = static_cast<long long>(p.globalInit.size());
        for (const auto& fn : p.functions) n += static_cast<long long>(fn.code.size());
        return n;
    };
    long long beforeStatic = staticCount(baseline);
    long long afterStatic  = staticCount(optimized);

    std::unordered_map<std::string, int> totalsByPass;
    std::vector<std::string> passOrder;
    for (const auto& r : report) {
        if (totalsByPass.find(r.pass) == totalsByPass.end()) passOrder.push_back(r.pass);
        totalsByPass[r.pass] += r.transforms;
    }

    std::cout << "per-pass transform counts (summed over every fixed-point sweep):\n";
    if (passOrder.empty()) {
        std::cout << "  (no optimization ran)\n";
    } else {
        for (const auto& name : passOrder)
            std::cout << "  " << name << ": " << totalsByPass[name] << "\n";
    }

    if (!analyses.empty()) {
        std::cout << "\nanalyses (computed / served from cache):\n";
        for (const auto& kv : analyses)
            std::cout << "  " << kv.first << ": " << kv.second.computed << " / " << kv.second.reused << "\n";
    }

    std::cout << "\nstatic instructions:  " << beforeStatic << " -> " << afterStatic;
    if (beforeStatic > 0)
        std::cout << "  (" << (100.0 * static_cast<double>(beforeStatic - afterStatic) / static_cast<double>(beforeStatic)) << "% fewer)";
    std::cout << "\n";

    // Both runs must see the same input. Reading std::cin directly, the
    // optimized run found it already consumed by the first and took the
    // end-of-input path, so a program using scanf reported a large, false
    // reduction (stdin_scanf_fgets.c: 223 -> 42 instead of 223 -> 214).
    // Same remedy as --trace-json: read stdin once, replay it to each run.
    std::string input;
    {
        std::ostringstream all;
        all << std::cin.rdbuf();
        input = all.str();
    }
    auto countRun = [&input](const IRProgram& p) {
        std::istringstream feed(input);
        std::streambuf* old = std::cin.rdbuf(feed.rdbuf());
        std::cin.clear();
        Interp interp;
        try {
            interp.run(p, "main");
        } catch (...) {
            std::cin.rdbuf(old);
            throw;
        }
        std::cin.rdbuf(old);
        return interp.instructionsExecuted;
    };
    long long beforeDynamic = -1, afterDynamic = -1;
    try {
        beforeDynamic = countRun(baseline);
        afterDynamic = countRun(optimized);
    } catch (const Interp::RuntimeError& e) {
        std::cerr << "minic: runtime error while measuring dynamic instructions: " << e.message << "\n";
        return 1;
    }
    std::cout << "dynamic instructions: " << beforeDynamic << " -> " << afterDynamic;
    if (beforeDynamic > 0)
        std::cout << "  (" << (100.0 * static_cast<double>(beforeDynamic - afterDynamic) / static_cast<double>(beforeDynamic)) << "% fewer)";
    std::cout << "\n";
    return 0;
}

// Runs one engine with stdin replayed from `input` and stdout captured, and
// renders the result as --run would: the program's output, then main's value.
// A runtime error is an outcome to report (exit code 1), not a failure.
template <class Body>
static int captureRun(const std::string& input, Body body, std::string& out, double& ms) {
    std::ostringstream captured;
    std::istringstream feed(input);
    std::streambuf* oldOut = std::cout.rdbuf(captured.rdbuf());
    std::streambuf* oldIn = std::cin.rdbuf(feed.rdbuf());
    std::cin.clear();
    auto t0 = std::chrono::steady_clock::now();
    int rc = 0;
    try {
        Value v = body();
        out = captured.str();
        if (!out.empty() && out.back() != '\n') out += "\n";
        // `<<`, not std::to_string: --run and the native runtime print a
        // double main's value that way ("2.5", not "2.500000").
        std::ostringstream value;
        if (v.kind == Value::Kind::FLOAT) value << v.fval; else value << v.ival;
        out += value.str() + "\n";
    } catch (const Interp::RuntimeError& e) {
        // What the program printed before it stopped is often the best clue.
        out = captured.str();
        if (!out.empty() && out.back() != '\n') out += "\n";
        out += "runtime error: " + e.message;
        rc = 1;
    }
    ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::cout.rdbuf(oldOut);
    std::cin.rdbuf(oldIn);
    return rc;
}

static std::string slurpStdin() {
    std::ostringstream all;
    all << std::cin.rdbuf();
    return all.str();
}

// The CFG of every function, for the app's graph view: blocks with their
// code and successor edges.
static void writeCfgs(std::ostream& os, const IRProgram& ir) {
    os << '[';
    for (size_t fi = 0; fi < ir.functions.size(); ++fi) {
        if (fi) os << ',';
        CFG cfg(ir.functions[fi]);
        os << "{\"name\":"; writeJsonString(os, ir.functions[fi].name);
        os << ",\"blocks\":[";
        for (size_t bi = 0; bi < cfg.blocks().size(); ++bi) {
            const BasicBlock& b = cfg.blocks()[bi];
            if (bi) os << ',';
            os << "{\"id\":" << b.id << ",\"lines\":[";
            for (size_t qi = 0; qi < b.code.size(); ++qi) {
                if (qi) os << ',';
                writeJsonString(os, b.code[qi].toString());
            }
            os << "],\"succs\":[";
            for (size_t si = 0; si < b.succs.size(); ++si) os << (si ? "," : "") << b.succs[si];
            os << "]}";
        }
        os << "]}";
    }
    os << ']';
}

// Each function of `ir` in SSA form (phis included), whatever the pipeline,
// for the app's SSA view.
// The report of a table-driven parser, as JSON (the trace, --parser-report).
static void writeParserReport(std::ostream& os, const ParserReport& r) {
    auto list = [&](const std::vector<std::string>& v) {
        os << '[';
        for (size_t i = 0; i < v.size(); ++i) { if (i) os << ','; writeJsonString(os, v[i]); }
        os << ']';
    };
    os << "{\"method\":\"" << r.method << "\",\"states\":" << r.states << ",\"rules\":" << r.rules
       << ",\"terminals\":" << r.terminals << ",\"nonterminals\":" << r.nonterminals
       << ",\"conflictCount\":" << r.conflictCount << ",\"conflicts\":";
    list(r.conflicts);
    os << ",\"resolved\":"; list(r.resolved);
    os << ",\"notes\":"; list(r.notes);
    os << ",\"steps\":"; list(r.steps);
    os << ",\"parsed\":" << (r.parsed ? "true" : "false") << ",\"accepted\":" << (r.accepted ? "true" : "false") << '}';
}

// --parser-report: the chosen table method's facts, and its parse of the file.
static int parserReport(const std::string& path) {
    if (!tableParser()) { std::cerr << "minic: --parser-report needs --parser=ll1, lr0, slr, lalr or clr\n"; return 3; }
    std::ifstream in(path);
    if (!in) { std::cerr << "minic: cannot open " << path << "\n"; return 2; }
    std::stringstream ss; ss << in.rdbuf();
    LexResult lex = lexSource(g_lexer, ss.str(), path);
    std::vector<Diagnostic> errors;
    parseTokens(lex.tokens, path, errors);
    writeParserReport(std::cout, g_parserReport);
    std::cout << "\n";
    return errors.empty() ? 0 : 1;
}

static void writeSsa(std::ostream& os, const IRProgram& ir) {
    os << '[';
    for (size_t fi = 0; fi < ir.functions.size(); ++fi) {
        if (fi) os << ',';
        CFG cfg(ir.functions[fi]);
        makeSSAConstructPass()->run(cfg);
        os << "{\"name\":"; writeJsonString(os, ir.functions[fi].name);
        os << ",\"lines\":[";
        bool first = true;
        auto line = [&](const std::string& t) { if (!first) os << ','; first = false; writeJsonString(os, t); };
        for (const auto& b : cfg.blocks()) {
            size_t start = bodyStart(b);
            for (size_t i = 0; i < start; ++i) line(b.code[i].toString());
            for (const Phi& phi : b.phis) line("    " + phiText(phi));
            for (size_t i = start; i < b.code.size(); ++i) line("    " + b.code[i].toString());
        }
        os << "]}";
    }
    os << ']';
}

// --bench-engines=N: compile once, then run each engine N times in-process
// (stdin replayed each time) and report median milliseconds. For the app's
// Benchmark view; scripts/bench.py measures whole processes instead.
static int benchEngines(const std::string& path, const OptConfig& opt, int runs) {
    bool ok = false;
    auto prog = checkedParse(path, ok);
    if (!ok) return 1;
    auto t0 = std::chrono::steady_clock::now();
    IRGen gen;
    IRProgram ir = gen.generate(*prog);
    IRProgram optimized = applyOptimization(ir, opt, nullptr);
    double compileMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::string input = slurpStdin();
    auto median = [&](auto body, std::string& out) {
        std::vector<double> t;
        for (int i = 0; i < runs; ++i) { double ms = 0; captureRun(input, body, out, ms); t.push_back(ms); }
        std::sort(t.begin(), t.end());
        return t[t.size() / 2];
    };
    std::string q, v, a;
    double quadMs = median([&] { Interp in; return in.run(optimized); }, q);
    double vmMs   = median([&] { VM vm; return vm.run(optimized); }, v);
    double astMs  = median([&] { AstInterp ai; return ai.run(*prog); }, a);
    std::string sv;
    double stackMs = median([&] { StackVM s; return s.run(optimized); }, sv);

    // Native: built once, then run `runs` times. Its time is what the
    // executable measures for itself (MINIC_RT_TIMING), so starting the
    // process is not counted, as nothing is for the in-process engines.
    std::string exe, nativeErr;
    double buildMs = 0, nativeMs = 0;
    NativeRun nr;
    nativeErr = buildNativeExe(optimized, exe, buildMs);
    if (nativeErr.empty()) {
        std::vector<double> t;
        for (int i = 0; i < runs && nr.error.empty(); ++i) {
            nr = NativeRun();
            runNativeOnce(exe, input, nr);
            t.push_back(nr.ms);
        }
        unlink(exe.c_str());
        if (!nr.error.empty()) nativeErr = nr.error;
        else if (nr.rc != 0) nativeErr = "the program did not finish normally, so there is no time to report";
        else { std::sort(t.begin(), t.end()); nativeMs = t[t.size() / 2]; }
    }
    bool agree = q == v && q == a && q == sv && (!nativeErr.empty() || nr.output == q);
    std::cout << "{\"runs\":" << runs << ",\"compileMs\":" << compileMs << ",\"quadMs\":" << quadMs
              << ",\"vmMs\":" << vmMs << ",\"astMs\":" << astMs << ",\"stackMs\":" << stackMs;
    if (nativeErr.empty()) std::cout << ",\"nativeMs\":" << nativeMs << ",\"nativeBuildMs\":" << buildMs;
    else { std::cout << ",\"nativeError\":"; writeJsonString(std::cout, nativeErr); }
    std::cout << ",\"agree\":" << (agree ? "true" : "false") << "}\n";
    return 0;
}

// Cppify fork only. Emits one JSON document describing everything the app's
// Processing panel needs: diagnostics, the unoptimized IR, every sweep and
// pass with its individual edits, the metrics, and the result of running the
// program both ways. Diagnostics are reported as data rather than printed,
// so the app can place them in the editor gutter instead of parsing stderr.
static int traceJson(const std::string& path, const OptConfig& optIn) {
    std::ifstream in(path);
    if (!in) {
        std::cout << "{\"ok\":false,\"error\":\"cannot open file\"}\n";
        return 2;
    }
    std::stringstream ss; ss << in.rdbuf();
    const std::string source = ss.str();

    // Front end, collecting diagnostics instead of printing them.
    StageTimes times;
    LexResult lex = lexSource(g_lexer, source, path);
    std::vector<Token>& toks = lex.tokens;
    times.lap("lex");
    std::vector<Diagnostic> parseErrors;
    std::unique_ptr<Program> prog = parseTokens(toks, path, parseErrors);
    times.lap("parse");
    Sema sema;
    bool semaOk = lex.errors.empty() && parseErrors.empty() && prog && sema.analyze(*prog);
    times.lap("sema");

    std::ostringstream os;
    os << "{\"ok\":" << (semaOk ? "true" : "false");
    os << ",\"diagnostics\":[";
    bool wroteAny = false;
    if (!lex.errors.empty()) { writeDiagnostics(os, lex.errors, "lexer"); wroteAny = true; }
    if (!parseErrors.empty()) {
        if (wroteAny) os << ',';
        writeDiagnostics(os, parseErrors, "parser", !lex.errors.empty()); wroteAny = true;
    }
    if (parseErrors.empty() && !sema.errors().empty()) {
        if (wroteAny) os << ',';
        writeDiagnostics(os, sema.errors(), "sema");
    }
    os << ']';

    // For the Scopes view (Explorer stage 4): what Sema declared, scope by scope.
    if (lex.errors.empty() && parseErrors.empty() && prog) {
        const auto& r = sema.scopes();
        os << ",\"scopes\":[";
        for (size_t i = 0; i < r.size() && i < 5000; ++i) {
            if (i) os << ',';
            os << "{\"what\":"; writeJsonString(os, r[i].what);
            os << ",\"line\":" << r[i].line << ",\"parent\":" << r[i].parent << ",\"symbols\":[";
            for (size_t k = 0; k < r[i].symbols.size(); ++k) {
                const Symbol& sym = r[i].symbols[k];
                if (k) os << ',';
                os << "{\"kind\":\"" << (sym.kind == SymbolKind::FUNCTION ? "function"
                                         : sym.kind == SymbolKind::PARAMETER ? "parameter" : "variable") << "\"";
                os << ",\"name\":"; writeJsonString(os, sym.name);
                os << ",\"text\":"; writeJsonString(os, symbolLine(sym, r[i].parent >= 0));
                os << '}';
            }
            os << "]}";
        }
        os << ']';
    }

    // For the Tokens and AST views, whether or not the program compiles.
    os << ",\"tokens\":[";
    for (size_t i = 0; i < toks.size() && i < 20000; ++i) {
        if (i) os << ',';
        os << "{\"type\":"; writeJsonString(os, tokName(toks[i].type));
        os << ",\"lexeme\":"; writeJsonString(os, toks[i].lexeme);
        os << ",\"line\":" << toks[i].line << ",\"col\":" << toks[i].col << '}';
    }
    os << ']';
    if (prog && parseErrors.empty()) {
        std::ostringstream ast;
        AstPrinter printer(ast);
        printer.print(*prog);
        os << ",\"ast\":"; writeJsonString(os, ast.str());
    }
    os << ",\"frontEnd\":{\"lexer\":\"" << lexerName(g_lexer) << "\",\"parser\":\"" << g_parser << "\"},";
    writeChoices(os);
    // Written even when the program does not compile: a table method's
    // conflicts are the reason it cannot parse.
    if (tableParser()) { os << ",\"parserReport\":"; writeParserReport(os, g_parserReport); }
    if (g_lexer == LexerKind::NFA || g_lexer == LexerKind::DIRECT || g_lexer == LexerKind::FLEX) {
        LexerAutomatonInfo li = lexerAutomatonInfo();
        os << ",\"lexerReport\":{\"rules\":" << li.rules << ",\"byteClasses\":" << li.byteClasses
           << ",\"nfaStates\":" << li.nfaStates << ",\"subsetStates\":" << li.subsetStates
           << ",\"minimizedStates\":" << li.minimizedStates << ",\"directStates\":" << li.directStates
           << ",\"directMinimizedStates\":" << li.directMinimizedStates << ",\"positions\":" << li.positions << '}';
    }

    if (!semaOk) {
        os << '}';
        std::cout << os.str() << "\n";
        return 1;
    }

    IRGen gen;
    IRProgram unopt = gen.generate(*prog);

    times.lap("irgen");
    const OptConfig& opt = optIn;

    TraceRecorder recorder;
    std::vector<PassManager::PassReport> report;
    std::map<std::string, AnalysisManager::Counts> analyses;
    IRProgram optimized = applyOptimization(unopt, opt, &report, &recorder, &analyses);
    times.lap("optimize");

    // The program is executed several times (unoptimized and optimized on the
    // quad interpreter, then on the AST interpreter and the VM), and each run
    // may read stdin. stdin can only be consumed once, so it is slurped here
    // and replayed into each run -- otherwise the second run always hit
    // end-of-input and the differential check reported a spurious mismatch.
    std::string stdinData = slurpStdin();
    std::string unoptOut, optOut, astOut, vmOut;
    long long unoptDyn = 0, optDyn = 0;
    double ms = 0, astMs = 0, vmMs = 0;
    int unoptRc = captureRun(stdinData, [&] {
        Interp interp; Value v = interp.run(unopt); unoptDyn = interp.instructionsExecuted; return v; }, unoptOut, ms);
    times.lap("runUnoptimized");
    int optRc = captureRun(stdinData, [&] {
        Interp interp; Value v = interp.run(optimized); optDyn = interp.instructionsExecuted; return v; }, optOut, ms);
    times.lap("runOptimized");
    // The two independent engines (roadmap 3.1, 3.2), for the Compare view.
    int astRc = captureRun(stdinData, [&] { AstInterp a; return a.run(*prog); }, astOut, astMs);
    int vmRc = captureRun(stdinData, [&] { VM vm; return vm.run(optimized); }, vmOut, vmMs);
    std::string stackOut;
    double stackMs = 0;
    size_t stackCode = 0;
    int stackRc = captureRun(stdinData, [&] { StackVM s; Value v = s.run(optimized); stackCode = s.codeSize(); return v; },
                             stackOut, stackMs);
    times.lap("runEngines");

    auto staticCount = [](const IRProgram& p) {
        int n = 0;
        for (const IRFunction& f : p.functions) n += static_cast<int>(f.code.size());
        return n;
    };

    os << ",\"pipeline\":" << opt.pipeline.toJson();
    os << ",\"timingsMs\":{";
    for (size_t i = 0; i < times.ms.size(); ++i) {
        if (i) os << ',';
        writeJsonString(os, times.ms[i].first);
        os << ':' << times.ms[i].second;
    }
    os << "},\"analyses\":{";
    {
        bool first = true;
        for (const auto& kv : analyses) {
            if (!first) os << ',';
            first = false;
            writeJsonString(os, kv.first);
            os << ":{\"computed\":" << kv.second.computed << ",\"reused\":" << kv.second.reused << '}';
        }
    }
    os << '}';
    os << ",\"source\":";  writeJsonString(os, source);
    os << ",\"trace\":";   writeTrace(os, recorder);
    os << ",\"metrics\":{";
    os << "\"staticBefore\":"  << staticCount(unopt);
    os << ",\"staticAfter\":"  << staticCount(optimized);
    os << ",\"dynamicBefore\":" << unoptDyn;
    os << ",\"dynamicAfter\":"  << optDyn;
    os << ",\"perPass\":{";
    {
        std::vector<std::string> order;
        std::unordered_map<std::string,int> totals;
        for (const auto& r : report) {
            if (!totals.count(r.pass)) order.push_back(r.pass);
            totals[r.pass] += r.transforms;
        }
        for (size_t i = 0; i < order.size(); ++i) {
            if (i) os << ',';
            writeJsonString(os, order[i]);
            os << ':' << totals[order[i]];
        }
    }
    os << "}}";
    os << ",\"run\":{";
    os << "\"unoptimized\":{\"exitCode\":" << unoptRc << ",\"output\":";
    writeJsonString(os, unoptOut);
    os << "},\"optimized\":{\"exitCode\":" << optRc << ",\"output\":";
    writeJsonString(os, optOut);
    os << "},\"outputsMatch\":" << ((unoptOut == optOut && unoptRc == optRc) ? "true" : "false");
    os << '}';
    bool agree = astOut == unoptOut && astRc == unoptRc && vmOut == optOut && vmRc == optRc;
    os << ",\"engines\":{\"reference\":{\"exitCode\":" << astRc << ",\"output\":";
    writeJsonString(os, astOut);
    os << ",\"ms\":" << astMs << "},\"vm\":{\"exitCode\":" << vmRc << ",\"output\":";
    writeJsonString(os, vmOut);
    os << ",\"ms\":" << vmMs << '}';
    os << ",\"stackvm\":{\"exitCode\":" << stackRc << ",\"output\":";
    writeJsonString(os, stackOut);
    os << ",\"ms\":" << stackMs << ",\"codeSize\":" << stackCode << '}';
    agree = agree && stackOut == optOut && stackRc == optRc;
    // Roadmap 9.2: the native executable, built from the same optimized IR.
    // Opt-in, because linking costs about 0.1 s on every Run.
    if (g_traceNative) {
        std::string exe;
        double buildMs = 0;
        NativeRun nr;
        nr.error = buildNativeExe(optimized, exe, buildMs);
        if (nr.error.empty()) { runNativeOnce(exe, stdinData, nr); unlink(exe.c_str()); }
        if (nr.error.empty()) {
            agree = agree && nr.output == optOut && nr.rc == optRc;
            os << ",\"native\":{\"exitCode\":" << nr.rc << ",\"output\":";
            writeJsonString(os, nr.output);
            os << ",\"ms\":" << nr.ms << ",\"buildMs\":" << buildMs << '}';
        } else {
            os << ",\"nativeError\":";
            writeJsonString(os, nr.error);
        }
    }
    os << ",\"allAgree\":" << (agree && unoptOut == optOut && unoptRc == optRc ? "true" : "false") << '}';
    // The Assembly view: what the native back end makes of the optimized IR,
    // with `// line N` markers. Capped like the token list.
    try {
        std::vector<FunctionAllocation> alloc;
        std::string text = emitArm64(optimized, g_arm64, &alloc);
        // The Registers view (roadmap 11.4): each name's live interval and home.
        os << ",\"regalloc\":[";
        for (size_t fi = 0; fi < alloc.size(); ++fi) {
            const FunctionAllocation& fa = alloc[fi];
            if (fi) os << ',';
            os << "{\"function\":"; writeJsonString(os, fa.function);
            os << ",\"method\":"; writeJsonString(os, fa.method);
            os << ",\"quads\":" << fa.quads << ",\"intervals\":[";
            for (size_t i = 0; i < fa.intervals.size() && i < 2000; ++i) {
                const AllocatedInterval& iv = fa.intervals[i];
                if (i) os << ',';
                os << "{\"name\":"; writeJsonString(os, iv.name);
                os << ",\"start\":" << iv.start << ",\"end\":" << iv.end
                   << ",\"crossesCall\":" << (iv.crossesCall ? "true" : "false") << ",\"reg\":";
                writeJsonString(os, iv.reg);
                os << '}';
            }
            os << "]}";
        }
        os << ']';
        size_t cut = 0;
        for (int n = 0; cut != std::string::npos && n < 20000; ++n) cut = text.find('\n', cut + 1);
        if (cut != std::string::npos) text = text.substr(0, cut + 1) + "// ... cut at 20000 lines\n";
        os << ",\"arm64\":";
        writeJsonString(os, text);
    } catch (const std::runtime_error& e) {
        os << ",\"arm64Error\":";
        writeJsonString(os, e.what());
    }
    // Explorer: the optimized IR in the chosen view, and what the solvers did.
    os << ",\"irView\":{\"kind\":\"" << g_irView << "\",\"functions\":[";
    for (size_t fi = 0; fi < optimized.functions.size(); ++fi) {
        if (fi) os << ',';
        os << "{\"name\":"; writeJsonString(os, optimized.functions[fi].name);
        os << ",\"lines\":[";
        auto lines = irViewText(optimized.functions[fi]);
        for (size_t i = 0; i < lines.size() && i < 20000; ++i) { if (i) os << ','; writeJsonString(os, lines[i]); }
        os << "]}";
    }
    const AnalysisStats& st = analysisStats();
    os << "]},\"solverStats\":{\"solves\":" << st.solves << ",\"visits\":" << st.visits << ",\"sweeps\":"
       << st.sweeps << ",\"domRounds\":" << st.domRounds << '}';
    os << ",\"cfg\":{\"unoptimized\":";
    writeCfgs(os, unopt);
    os << ",\"optimized\":";
    writeCfgs(os, optimized);
    os << "},\"ssa\":";
    writeSsa(os, unopt);
    os << '}';

    std::cout << os.str() << "\n";
    return 0;
}

static int dumpCheck(const std::string& path) {
    std::ifstream in(path);
    if (!in) { std::cerr << "minic: cannot open '" << path << "'\n"; return 2; }
    std::stringstream ss; ss << in.rdbuf();

    LexResult lex = lexSource(g_lexer, ss.str(), path);
    std::vector<Token>& toks = lex.tokens;

    std::vector<Diagnostic> parseErrors;
    std::unique_ptr<Program> prog = parseTokens(toks, path, parseErrors);

    // After a syntax error the AST is only what recovery salvaged; whatever
    // Sema would infer from it ("missing return", "undeclared x") is an echo
    // of that error, not a new one. So semantic analysis runs only on a clean
    // parse, as --trace-json (and so the app) already did.
    Sema sema;
    bool clean = lex.errors.empty() && parseErrors.empty() && sema.analyze(*prog);

    for (const Diagnostic& d : lex.errors)
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";
    for (const Diagnostic& d : parseErrors)
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";
    for (const Diagnostic& d : sema.errors())
        std::cerr << path << ":" << d.line << ":" << d.col << ": error: " << d.message << "\n";

    size_t total = lex.errors.size() + parseErrors.size() + sema.errors().size();
    std::cerr << total << " error" << (total == 1 ? "" : "s") << ".\n";
    return (total == 0 && clean) ? 0 : 1;
}

int main(int argc, char** argv) {
    g_argv0 = argv[0];
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) { usage(); return 1; }

    std::string mode, file, preset, configPath;
    bool optList = false;   // --opt= given, even empty (the app sends that for "no passes")
    OptConfig opt;
    const char* envVerify = std::getenv("MINIC_VERIFY");
    opt.verify = envVerify && std::string(envVerify) == "1";
    for (const std::string& a : args) {
        if (a == "--help")    { usage(); return 0; }
        // Version literal kept in step with project(... VERSION) in CMakeLists.txt.
        if (a == "--version") { std::cout << "MiniC-Opt 0.1.0 (full pipeline: lexer, parser, sema, IR, CFG, P1-P9, backend)\n"; return 0; }
        if (a == "--list-techniques") { std::cout << registryJson(); return 0; }
        if (a == "--no-opt")  { opt.requested = true; opt.noOpt = true; continue; }
        if (a == "--verify-each") { opt.verify = true; continue; }
        // Explorer choices: the registry says which exist and which are only planned.
        if (const Technique* t = techniqueForFlag(a)) {
            if (t->status != "Available") {
                std::cerr << "minic: " << a << " selects \"" << t->name << "\", which is planned, not implemented yet\n";
                return 3;
            }
            applyChoice(a);
            continue;
        }
        for (const char* p : {"--lexer=", "--parser=", "--recovery=", "--ir-view=", "--dataflow=", "--dominators=",
                              "--isel=", "--regalloc="})
            if (a.rfind(p, 0) == 0) { std::cerr << "minic: unknown choice " << a << " (minic --list-techniques lists them)\n"; return 3; }
        if (a == "--trace-native") { g_traceNative = true; continue; }
        if (a.rfind("--dry-run-limit=", 0) == 0) {
            g_dryRunLimit = std::atoll(a.c_str() + 16);
            if (g_dryRunLimit < 1) { std::cerr << "minic: --dry-run-limit needs a positive number\n"; return 3; }
            continue;
        }
        if (a.rfind("--dry-run-session=", 0) == 0) { g_dryRunSession = a.substr(18); continue; }
        if (a == "--native-checks") { g_arm64.checks = true; continue; }   // roadmap 10.1
        if (a == "--no-native-release") { g_arm64.release = false; continue; }   // roadmap 10.2
        if (a.rfind("--preset=", 0) == 0) { opt.requested = true; preset = a.substr(9); continue; }
        if (a.rfind("--config=", 0) == 0) { opt.requested = true; configPath = a.substr(9); continue; }
        if (a.rfind("--opt=", 0) == 0) {
            opt.requested = true;
            optList = true;
            std::string list = a.substr(6);
            std::string cur;
            for (char c : list) {
                if (c == ',') { if (!cur.empty()) opt.only.push_back(cur); cur.clear(); }
                else cur += c;
            }
            if (!cur.empty()) opt.only.push_back(cur);
            continue;
        }
        if (a.rfind("--", 0) == 0) mode = a; else file = a;
    }

    // Exactly one way of choosing the pipeline; with none, P1-P9 (what
    // --metrics and --trace-json have always shown).
    int sources = (opt.noOpt ? 1 : 0) + (optList ? 1 : 0) + (!preset.empty() ? 1 : 0) +
                  (!configPath.empty() ? 1 : 0);
    if (sources > 1) {
        std::cerr << "minic: choose one of --no-opt, --opt=, --preset= and --config=\n";
        return 3;
    }
    std::string err;
    bool ok = true;
    if (opt.noOpt || (optList && opt.only.empty())) ok = presetPipeline("correctness", opt.pipeline, err);
    else if (optList)              ok = pipelineFromPassList(opt.only, opt.pipeline, err);
    else if (!preset.empty())      ok = presetPipeline(preset, opt.pipeline, err);
    else if (!configPath.empty()) {
        std::ifstream cf(configPath);
        if (!cf) { std::cerr << "minic: cannot open config '" << configPath << "'\n"; return 2; }
        std::stringstream cs; cs << cf.rdbuf();
        ok = parsePipelineConfig(cs.str(), opt.pipeline, err);
    } else                         ok = presetPipeline("classic", opt.pipeline, err);
    if (!ok) { std::cerr << "minic: invalid pipeline: " << err << "\n"; return 3; }
    if (opt.noOpt) opt.pipeline.preset = "correctness";
    else if (optList) opt.pipeline.preset = opt.only.empty() ? "correctness" : "custom (--opt)";

    if (mode == "--print-pipeline") { std::cout << opt.pipeline.describe(); return 0; }
    if (file.empty()) { std::cerr << "minic: no input file\n"; return 1; }

    try {
        if (mode == "--dump-tokens" || mode.empty()) return dumpTokens(file);
        if (mode == "--dump-ast") return dumpAst(file);
        if (mode == "--dump-scopes") return dumpScopes(file);
        if (mode == "--check") return dumpCheck(file);
        if (mode == "--dump-ir") return dumpIr(file, opt);
        if (mode == "--run") return runProgram(file, opt);
        if (mode == "--run-ast") return runAst(file);
        if (mode == "--dry-run") return dryRun(file);
        if (mode == "--run-vm") return runVm(file, opt);
        if (mode == "--run-stackvm") return runStackVm(file, opt);
        if (mode == "--compile") return compileOnly(file, opt);
        if (mode.rfind("--bench-engines=", 0) == 0) {
            int n = std::atoi(mode.c_str() + 16);
            return benchEngines(file, opt, n < 1 ? 1 : (n > 101 ? 101 : n));
        }
        if (mode == "--dump-cfg") return dumpCfg(file, opt);
        if (mode.rfind("--dump-dataflow=", 0) == 0) return dumpDataflow(file, mode.substr(16));
        if (mode == "--emit-asm") return dumpAsm(file, opt);
        if (mode == "--emit-arm64") return emitArm64Mode(file, opt);
        if (mode == "--run-native") return runNative(file, opt);
        if (mode.rfind("--build-native=", 0) == 0) return buildNative(file, opt, mode.substr(15));
        if (mode == "--metrics") return printMetrics(file, opt);
        if (mode == "--trace-json") return traceJson(file, opt);
        if (mode == "--parser-report") return parserReport(file);
    } catch (const VerifyError& e) {
        std::cerr << "minic: " << e.message << "\n";
        return 4;
    }

    std::cerr << "minic: unknown option '" << mode << "'.\n"
              << "       Run --help to see the available options.\n";
    return 3;
}
