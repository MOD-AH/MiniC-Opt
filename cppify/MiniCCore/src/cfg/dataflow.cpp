// MiniC-Opt — generic iterative worklist data-flow solver, plus its three
// instantiations (reaching definitions, available expressions, live
// variables). Dominators are deliberately NOT a fourth instantiation here
// — see the note in cfg.cpp.
// Owner: Member 3 (System Designer / Core Algorithms) / Step 5
//
// Read/write classification per opcode (isNameOperand, readsOf, writesOf,
// isBinaryExprOp, operandKey, opTag) lives in ir_utils.h — shared with the
// Step 6 optimization passes, which need the exact same "is this a use or
// a definition" answers to know what they're licensed to rewrite.
#include "cfg.h"
#include "dataflow_analyses.h"
#include "ir_utils.h"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <unordered_map>

namespace minic {

// ---- generic solver ---------------------------------------------------

namespace {
std::string g_solver = "roundrobin";
std::string g_domMethod = "iterative";

// Reverse postorder from the entry, then any block the entry cannot reach.
std::vector<int> reversePostorder(const CFG& cfg) {
    size_t n = cfg.blocks().size();
    std::vector<int> post;
    std::vector<bool> seen(n, false);
    std::vector<std::pair<int, size_t>> stack{{cfg.entry(), 0}};
    seen[static_cast<size_t>(cfg.entry())] = true;
    while (!stack.empty()) {
        auto& [v, next] = stack.back();
        const auto& succs = cfg.block(v).succs;
        if (next < succs.size()) {
            int s = succs[next++];
            if (!seen[static_cast<size_t>(s)]) { seen[static_cast<size_t>(s)] = true; stack.push_back({s, 0}); }
        } else {
            post.push_back(v);
            stack.pop_back();
        }
    }
    std::vector<int> rpo(post.rbegin(), post.rend());
    for (size_t i = 0; i < n; ++i) if (!seen[i]) rpo.push_back(static_cast<int>(i));
    return rpo;
}
}  // namespace

AnalysisStats& analysisStats();

// --dataflow=bitvector: the round-robin sweep over fixed-width bit vectors
// instead of std::set<int>. Same seeding and meet as solve(), so the same
// fixed point; only the representation differs.
static void solveBitVector(CFG& cfg, const DataFlowSpec& spec, int iterationCap) {
    size_t n = cfg.blocks().size();
    bool forward = spec.direction == Direction::FORWARD;
    bool unionMeet = spec.meet == Meet::UNION;
    int maxId = -1;
    auto scan = [&](const std::set<int>& s) { if (!s.empty()) maxId = std::max(maxId, *s.rbegin()); };
    scan(spec.boundary);
    scan(spec.universe);
    for (const auto& b : cfg.blocks()) { scan(b.gen); scan(b.kill); }
    size_t words = static_cast<size_t>(maxId + 64) / 64;
    using Bits = std::vector<uint64_t>;
    auto toBits = [&](const std::set<int>& s) {
        Bits v(words, 0);
        for (int x : s) v[static_cast<size_t>(x) / 64] |= 1ULL << (x % 64);
        return v;
    };
    auto toSet = [&](const Bits& v) {
        std::set<int> s;
        for (size_t w = 0; w < words; ++w)
            for (int k = 0; k < 64; ++k)
                if ((v[w] >> k) & 1ULL) s.insert(static_cast<int>(w * 64) + k);
        return s;
    };
    std::vector<Bits> in(n), out(n), gen(n), kill(n);
    Bits boundary = toBits(spec.boundary), universe = toBits(spec.universe), empty(words, 0);
    for (size_t i = 0; i < n; ++i) {
        const BasicBlock& b = cfg.block(static_cast<int>(i));
        gen[i] = toBits(b.gen);
        kill[i] = toBits(b.kill);
        bool isBoundary = forward ? (static_cast<int>(i) == cfg.entry()) : b.succs.empty();
        Bits seed = isBoundary ? boundary : (unionMeet ? empty : universe);
        if (forward) { in[i] = seed; out[i] = empty; } else { out[i] = seed; in[i] = empty; }
    }
    int iter = 0;
    bool changed = true;
    while (changed && iter < iterationCap) {
        changed = false;
        ++iter;
        ++analysisStats().sweeps;
        for (size_t i = 0; i < n; ++i) {
            ++analysisStats().visits;
            const BasicBlock& b = cfg.block(static_cast<int>(i));
            bool isBoundary = forward ? (static_cast<int>(i) == cfg.entry()) : b.succs.empty();
            const auto& nbrs = forward ? b.preds : b.succs;
            Bits& meetSide = forward ? in[i] : out[i];
            Bits& compSide = forward ? out[i] : in[i];
            if (!isBoundary && !nbrs.empty()) {
                Bits m = forward ? out[static_cast<size_t>(nbrs[0])] : in[static_cast<size_t>(nbrs[0])];
                for (size_t k = 1; k < nbrs.size(); ++k) {
                    const Bits& o = forward ? out[static_cast<size_t>(nbrs[k])] : in[static_cast<size_t>(nbrs[k])];
                    for (size_t w = 0; w < words; ++w) m[w] = unionMeet ? (m[w] | o[w]) : (m[w] & o[w]);
                }
                meetSide = std::move(m);
            }
            Bits res(words);
            for (size_t w = 0; w < words; ++w) res[w] = gen[i][w] | (meetSide[w] & ~kill[i][w]);
            if (res != compSide) { compSide = std::move(res); changed = true; }
        }
    }
    for (size_t i = 0; i < n; ++i) {
        BasicBlock& b = cfg.block(static_cast<int>(i));
        b.in = toSet(in[i]);
        b.out = toSet(out[i]);
    }
}

void setDataflowSolver(const std::string& name) { g_solver = name; }
void setDominatorMethod(const std::string& name) { g_domMethod = name; }
const char* dataflowSolverName() { return g_solver.c_str(); }
const char* dominatorMethodName() { return g_domMethod.c_str(); }
AnalysisStats& analysisStats() { static AnalysisStats s; return s; }

void solve(CFG& cfg, const DataFlowSpec& spec, int iterationCap) {
    size_t n = cfg.blocks().size();
    if (n == 0) return;
    ++analysisStats().solves;
    bool forward   = (spec.direction == Direction::FORWARD);
    bool unionMeet = (spec.meet == Meet::UNION);

    // Seed. The boundary block(s) get their fixed value on the "input"
    // side (IN for forward, OUT for backward); every block's *computed*
    // side starts at the meet's identity element — ∅ for union (the
    // conservative bottom, safe regardless of visiting order, growing
    // monotonically to the fixed point) or spec.universe for intersection
    // (see the note on DataFlowSpec::universe in cfg.h for why ∅ would be
    // wrong there).
    for (size_t i = 0; i < n; ++i) {
        BasicBlock& b = cfg.block(static_cast<int>(i));
        bool isBoundary = forward ? (static_cast<int>(i) == cfg.entry()) : b.succs.empty();
        if (forward) {
            b.in  = isBoundary ? spec.boundary : (unionMeet ? std::set<int>{} : spec.universe);
            b.out.clear();
        } else {
            b.out = isBoundary ? spec.boundary : (unionMeet ? std::set<int>{} : spec.universe);
            b.in.clear();
        }
    }

    auto meetInto = [&](std::set<int>& acc, const std::set<int>& incoming, bool first) {
        if (first) { acc = incoming; return; }
        std::set<int> tmp;
        if (unionMeet)
            std::set_union(acc.begin(), acc.end(), incoming.begin(), incoming.end(), std::inserter(tmp, tmp.begin()));
        else
            std::set_intersection(acc.begin(), acc.end(), incoming.begin(), incoming.end(), std::inserter(tmp, tmp.begin()));
        acc = std::move(tmp);
    };

    // One block's transfer function; true if its computed side changed.
    auto visit = [&](int id) {
        ++analysisStats().visits;
        BasicBlock& b = cfg.block(id);
        bool isBoundary = forward ? (id == cfg.entry()) : b.succs.empty();
        bool changed = false;
            if (forward) {
                if (!isBoundary && !b.preds.empty()) {
                    std::set<int> newIn;
                    bool first = true;
                    for (int p : b.preds) { meetInto(newIn, cfg.block(p).out, first); first = false; }
                    b.in = std::move(newIn);
                }
                std::set<int> diff, newOut;
                std::set_difference(b.in.begin(), b.in.end(), b.kill.begin(), b.kill.end(), std::inserter(diff, diff.begin()));
                std::set_union(b.gen.begin(), b.gen.end(), diff.begin(), diff.end(), std::inserter(newOut, newOut.begin()));
                if (newOut != b.out) { b.out = std::move(newOut); changed = true; }
            } else {
                if (!isBoundary && !b.succs.empty()) {
                    std::set<int> newOut;
                    bool first = true;
                    for (int s : b.succs) { meetInto(newOut, cfg.block(s).in, first); first = false; }
                    b.out = std::move(newOut);
                }
                std::set<int> diff, newIn;
                std::set_difference(b.out.begin(), b.out.end(), b.kill.begin(), b.kill.end(), std::inserter(diff, diff.begin()));
                std::set_union(b.gen.begin(), b.gen.end(), diff.begin(), diff.end(), std::inserter(newIn, newIn.begin()));
                if (newIn != b.in) { b.in = std::move(newIn); changed = true; }
            }
        return changed;
    };

    if (g_solver == "worklist") {
        // Every block once, in order; then only those whose inputs changed.
        std::vector<int> work;
        std::vector<bool> queued(n, true);
        for (size_t i = n; i-- > 0;) work.push_back(static_cast<int>(i));   // popped from the back: 0 first
        long long cap = static_cast<long long>(iterationCap) * static_cast<long long>(n);
        while (!work.empty() && cap-- > 0) {
            int id = work.back();
            work.pop_back();
            queued[static_cast<size_t>(id)] = false;
            if (!visit(id)) continue;
            const auto& next = forward ? cfg.block(id).succs : cfg.block(id).preds;
            for (int m : next)
                if (!queued[static_cast<size_t>(m)]) { queued[static_cast<size_t>(m)] = true; work.push_back(m); }
        }
        return;
    }
    if (g_solver == "bitvector") { solveBitVector(cfg, spec, iterationCap); return; }

    std::vector<int> order;
    if (g_solver == "rpo") {
        order = reversePostorder(cfg);                          // forward problems: reverse postorder
        if (!forward) std::reverse(order.begin(), order.end()); // backward: postorder
    } else {
        for (size_t i = 0; i < n; ++i) order.push_back(static_cast<int>(i));
    }
    int iter = 0;
    bool changed = true;
    while (changed && iter < iterationCap) {
        changed = false;
        ++iter;
        ++analysisStats().sweeps;
        for (int id : order) changed |= visit(id);
    }
}

// ---- reaching definitions (forward, union) -----------------------------

ReachingDefFacts computeReachingDefsRaw(CFG& cfg, bool entryDefinitions) {
    size_t n = cfg.blocks().size();
    ReachingDefFacts facts;
    facts.defIdOfQuad.resize(n);

    std::unordered_map<std::string, std::vector<int>> allDefsOfVar;
    for (size_t bi = 0; bi < n; ++bi) {
        const BasicBlock& b = cfg.block(static_cast<int>(bi));
        facts.defIdOfQuad[bi].assign(b.code.size(), -1);
        for (size_t qi = 0; qi < b.code.size(); ++qi) {
            Operand w;
            if (!writesOf(b.code[qi], w)) continue;
            int id = static_cast<int>(facts.defVar.size());
            facts.defVar.push_back(w.name);
            facts.defQuad.push_back(b.code[qi]);
            allDefsOfVar[w.name].push_back(id);
            facts.defIdOfQuad[bi][qi] = id;
        }
    }
    std::set<int> entryDefs;
    if (entryDefinitions) {
        std::set<std::string> locals;
        for (const auto& b : cfg.blocks())
            for (const Quad& q : b.code)
                for (const Operand& r : readsOf(q))
                    if (r.kind == OperandKind::VARIABLE && r.name.find('#') != std::string::npos) locals.insert(r.name);
        for (const auto& name : locals) {
            int id = static_cast<int>(facts.defVar.size());
            Quad entry;
            entry.op = Op::NOP;
            entry.result.kind = OperandKind::VARIABLE;
            entry.result.name = name;
            facts.defVar.push_back(name);
            facts.defQuad.push_back(entry);
            allDefsOfVar[name].push_back(id);
            entryDefs.insert(id);
        }
    }

    for (size_t bi = 0; bi < n; ++bi) {
        BasicBlock& b = cfg.block(static_cast<int>(bi));
        std::unordered_map<std::string, int> lastLocal;
        std::set<int> gen;
        for (size_t qi = 0; qi < b.code.size(); ++qi) {
            int id = facts.defIdOfQuad[bi][qi];
            if (id < 0) continue;
            const std::string& v = facts.defVar[static_cast<size_t>(id)];
            auto it = lastLocal.find(v);
            if (it != lastLocal.end()) gen.erase(it->second);   // this block's own earlier def of v is now stale
            lastLocal[v] = id;
            gen.insert(id);
        }
        std::set<int> kill;
        for (auto& kv : lastLocal)
            for (int otherId : allDefsOfVar[kv.first])
                if (otherId != kv.second) kill.insert(otherId);
        b.gen = std::move(gen);
        b.kill = std::move(kill);
    }

    DataFlowSpec spec;
    spec.direction = Direction::FORWARD;
    spec.meet = Meet::UNION;
    spec.boundary = entryDefs;   // only the entry values, if asked for, reach the function's entry
    solve(cfg, spec);

    facts.in.resize(n); facts.out.resize(n);
    for (size_t bi = 0; bi < n; ++bi) {
        const BasicBlock& b = cfg.block(static_cast<int>(bi));
        facts.in[bi] = b.in;
        facts.out[bi] = b.out;
    }
    return facts;
}

DataFlowResult computeReachingDefs(CFG& cfg, const IRFunction&) {
    ReachingDefFacts facts = computeReachingDefsRaw(cfg);
    DataFlowResult result;
    size_t n = facts.in.size();
    result.in.resize(n); result.out.resize(n);
    for (size_t bi = 0; bi < n; ++bi) {
        for (int id : facts.in[bi])
            result.in[bi].insert(facts.defVar[static_cast<size_t>(id)] + " := " + facts.defQuad[static_cast<size_t>(id)].toString());
        for (int id : facts.out[bi])
            result.out[bi].insert(facts.defVar[static_cast<size_t>(id)] + " := " + facts.defQuad[static_cast<size_t>(id)].toString());
    }
    return result;
}

// ---- available expressions (forward, intersection) ---------------------

DataFlowResult computeAvailableExpressions(CFG& cfg, const IRFunction&) {
    size_t n = cfg.blocks().size();

    std::unordered_map<std::string, int> exprIdOf;
    std::vector<std::string> exprDesc;
    std::unordered_map<std::string, std::vector<int>> exprsUsingVar;   // varName -> expr ids depending on it

    auto internExpr = [&](const Quad& q) -> int {
        std::string key = opTag(q.op) + ":" + operandKey(q.arg1) + "," + operandKey(q.arg2);
        auto it = exprIdOf.find(key);
        if (it != exprIdOf.end()) return it->second;
        int id = static_cast<int>(exprDesc.size());
        exprIdOf[key] = id;
        exprDesc.push_back(operandKey(q.arg1) + " " + opTag(q.op) + " " + operandKey(q.arg2));
        if (isNameOperand(q.arg1)) exprsUsingVar[q.arg1.name].push_back(id);
        if (isNameOperand(q.arg2)) exprsUsingVar[q.arg2.name].push_back(id);
        return id;
    };

    // Universe = every distinct qualifying expression anywhere in the
    // function (available expressions asks "has THIS expression already
    // been computed", so the universe must be built before gen/kill can be
    // computed for any single block).
    std::set<int> universe;
    for (size_t bi = 0; bi < n; ++bi)
        for (const Quad& q : cfg.block(static_cast<int>(bi)).code)
            if (isBinaryExprOp(q.op)) universe.insert(internExpr(q));

    for (size_t bi = 0; bi < n; ++bi) {
        BasicBlock& b = cfg.block(static_cast<int>(bi));
        std::set<int> avail;
        for (const Quad& q : b.code) {
            if (isBinaryExprOp(q.op)) avail.insert(internExpr(q));   // tentative gen
            Operand w;
            if (writesOf(q, w)) {
                auto it = exprsUsingVar.find(w.name);
                if (it != exprsUsingVar.end())
                    for (int eid : it->second) avail.erase(eid);   // kill, including a same-instruction self-reference
            }
        }
        std::set<int> killed;
        for (const Quad& q : b.code) {
            Operand w;
            if (!writesOf(q, w)) continue;
            auto it = exprsUsingVar.find(w.name);
            if (it == exprsUsingVar.end()) continue;
            for (int eid : it->second) if (!avail.count(eid)) killed.insert(eid);
        }
        b.gen = std::move(avail);
        b.kill = std::move(killed);
    }

    DataFlowSpec spec;
    spec.direction = Direction::FORWARD;
    spec.meet = Meet::INTERSECTION;
    spec.boundary = {};        // nothing has been computed yet at function entry
    spec.universe = universe;  // seeds every other block's initial OUT (see cfg.h)
    solve(cfg, spec);

    DataFlowResult result;
    result.in.resize(n); result.out.resize(n);
    for (size_t bi = 0; bi < n; ++bi) {
        const BasicBlock& b = cfg.block(static_cast<int>(bi));
        for (int id : b.in)  result.in[bi].insert(exprDesc[static_cast<size_t>(id)]);
        for (int id : b.out) result.out[bi].insert(exprDesc[static_cast<size_t>(id)]);
    }
    return result;
}

// ---- live variables (backward, union) -----------------------------------

DataFlowResult computeLiveVariables(CFG& cfg, const IRFunction&) {
    size_t n = cfg.blocks().size();

    std::unordered_map<std::string, int> idOfVar;
    std::vector<std::string> varName;
    auto internVar = [&](const std::string& name) -> int {
        auto it = idOfVar.find(name);
        if (it != idOfVar.end()) return it->second;
        int id = static_cast<int>(varName.size());
        idOfVar[name] = id;
        varName.push_back(name);
        return id;
    };

    for (size_t bi = 0; bi < n; ++bi) {
        BasicBlock& b = cfg.block(static_cast<int>(bi));
        std::set<int> used;
        std::set<std::string> definedSoFar;
        for (const Quad& q : b.code) {
            for (const Operand& r : readsOf(q))
                if (!definedSoFar.count(r.name)) used.insert(internVar(r.name));
            Operand w;
            if (writesOf(q, w)) definedSoFar.insert(w.name);
        }
        std::set<int> def;
        for (const std::string& v : definedSoFar) def.insert(internVar(v));
        b.gen = std::move(used);
        b.kill = std::move(def);
    }

    DataFlowSpec spec;
    spec.direction = Direction::BACKWARD;
    spec.meet = Meet::UNION;
    spec.boundary = {};   // nothing is live after any return
    solve(cfg, spec);

    DataFlowResult result;
    result.in.resize(n); result.out.resize(n);
    for (size_t bi = 0; bi < n; ++bi) {
        const BasicBlock& b = cfg.block(static_cast<int>(bi));
        for (int id : b.in)  result.in[bi].insert(varName[static_cast<size_t>(id)]);
        for (int id : b.out) result.out[bi].insert(varName[static_cast<size_t>(id)]);
    }
    return result;
}

} // namespace minic
