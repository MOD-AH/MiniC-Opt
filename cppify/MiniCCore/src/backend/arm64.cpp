// Cppify — native AArch64 back end (see include/arm64.h for the model)
#include "arm64.h"
#include "cfg.h"
#include "dataflow_analyses.h"
#include "ir_utils.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace minic {
namespace {

using Kinds = std::unordered_map<std::string, ValKind>;

// Runtime trap codes; minic_rt_trap prints the interpreter's message for each.
enum Trap { TRAP_DIV = 1, TRAP_MOD = 2, TRAP_SHIFT = 3, TRAP_NULL = 4, TRAP_BOUNDS = 5 };

bool isLocalName(const Operand& o) {
    return o.kind == OperandKind::TEMPORARY ||
           (o.kind == OperandKind::VARIABLE && o.name.find('#') != std::string::npos);
}
bool isGlobalName(const Operand& o) {
    return o.kind == OperandKind::VARIABLE && o.name.find('#') == std::string::npos;
}
// SSA renames x#3 to x#3.2 and x#3.phi1; IRGen recorded the original name.
std::string baseName(const std::string& n) {
    size_t dot = n.find('.');
    return dot == std::string::npos ? n : n.substr(0, dot);
}

// The quads that write `result` as a value (STORE_INDEX and COPY_BLOCK read it).
bool definesResult(const Quad& q) {
    switch (q.op) {
        case Op::LABEL: case Op::GOTO: case Op::IF_FALSE: case Op::PARAM: case Op::RET:
        case Op::NOP: case Op::STORE_INDEX: case Op::COPY_BLOCK:
            return false;
        default:
            return !q.result.isNone();
    }
}

// ---- 10.2: release the arena at return ------------------------------------
//
// A function that leaves nothing it allocated reachable after it returns saves
// the arena top on entry and restores it at its return label, freeing at once
// what it and its callees allocated. Deciding which functions qualify is a
// whole-program escape analysis over the optimized IR (docs/native_memory.md).
// Within a function a name is "new" if it may point into memory allocated
// during the call, and "fromArg" if it may point into memory a parameter
// points into. Both are flow-insensitive (a name is new if any of its
// definitions is), which is conservative: the cost is memory not reclaimed.

struct EscapeFlags {
    bool returnsNew = false;   // a RET returns a new value
    bool storesArgs = false;   // a parameter-derived value is stored, put in a global, or handed to a callee that stores it
    bool persists = false;     // a new value is kept the same way, or a callee persists
    bool allocates = false;    // ALLOC_ARRAY, an allocating library call, or a callee that returns new memory
    bool operator==(const EscapeFlags& o) const {
        return returnsNew == o.returnsNew && storesArgs == o.storesArgs && persists == o.persists && allocates == o.allocates;
    }
};

// No library function keeps a pointer argument after it returns (each call
// works on interpreter copies of its arrays, runtime/minic_rt.cpp); these four
// return memory the call allocated. Any library call passed a new value may
// return a pointer into it (strchr, strcpy), so that result is new too.
bool allocatingBuiltin(const std::string& name) {
    return name == "malloc" || name == "calloc" || name == "realloc" || name == "strdup";
}

EscapeFlags escapeScan(const IRFunction& f, const std::unordered_map<std::string, EscapeFlags>& known) {
    EscapeFlags r;
    std::unordered_set<std::string> fresh, fromArg(f.params.begin(), f.params.end());
    auto isName = [](const Operand& o) { return o.kind == OperandKind::VARIABLE || o.kind == OperandKind::TEMPORARY; };
    auto in = [&](const std::unordered_set<std::string>& set, const Operand& o) { return isName(o) && set.count(o.name); };
    for (bool grew = true; grew;) {
        grew = false;
        // A value reaching a global is kept past the return, like a store.
        auto define = [&](const Operand& res, bool isNew, bool isArg) {
            if (!isName(res)) return;
            if (isGlobalName(res)) { r.persists |= isNew; r.storesArgs |= isArg; return; }
            if (isNew && fresh.insert(res.name).second) grew = true;
            if (isArg && fromArg.insert(res.name).second) grew = true;
        };
        std::vector<const Operand*> pending;   // PARAMs queued for the next CALL
        for (const Quad& q : f.code) {
            switch (q.op) {
                case Op::PARAM: pending.push_back(&q.arg1); break;
                case Op::CALL: {
                    size_t argc = static_cast<size_t>(std::max(0LL, q.arg2.ival));
                    size_t first = pending.size() >= argc ? pending.size() - argc : 0;
                    bool anyNew = false, anyArg = false;
                    for (size_t k = first; k < pending.size(); ++k) {
                        anyNew |= in(fresh, *pending[k]);
                        anyArg |= in(fromArg, *pending[k]);
                    }
                    pending.resize(first);
                    auto callee = known.find(q.arg1.name);
                    bool resNew = anyNew;
                    if (callee != known.end()) {   // a user function
                        const EscapeFlags& c = callee->second;
                        r.persists |= c.persists || (c.storesArgs && anyNew);
                        r.storesArgs |= c.storesArgs && anyArg;
                        r.allocates |= c.returnsNew;
                        resNew |= c.returnsNew;
                    } else if (allocatingBuiltin(q.arg1.name)) {
                        r.allocates = true;
                        resNew = true;
                    }
                    define(q.result, resNew, anyArg);
                    break;
                }
                case Op::ALLOC_ARRAY: r.allocates = true; define(q.result, true, false); break;
                case Op::STORE_INDEX:
                    r.persists |= in(fresh, q.arg2);
                    r.storesArgs |= in(fromArg, q.arg2);
                    break;
                case Op::RET: r.returnsNew |= in(fresh, q.arg1); break;
                // A loaded value is not new: a new pointer reaches memory only
                // through a store, and that store already sets persists.
                case Op::LOAD_INDEX: define(q.result, false, false); break;
                case Op::COPY_BLOCK: case Op::LABEL: case Op::GOTO: case Op::IF_FALSE: case Op::NOP: break;
                default:   // copies, arithmetic (pointer arithmetic), conversions
                    define(q.result, in(fresh, q.arg1) || in(fresh, q.arg2), in(fromArg, q.arg1) || in(fromArg, q.arg2));
            }
        }
    }
    return r;
}

// The user functions that release at return. Flags only go from false to
// true, so the fixed point over the call graph (recursion included) is reached.
std::unordered_set<std::string> releasingFunctions(const IRProgram& p) {
    std::unordered_map<std::string, EscapeFlags> flags;
    for (const auto& f : p.functions) flags[f.name];
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& f : p.functions) {
            EscapeFlags now = escapeScan(f, flags), &was = flags[f.name];
            now.returnsNew |= was.returnsNew; now.storesArgs |= was.storesArgs;
            now.persists |= was.persists; now.allocates |= was.allocates;
            if (!(now == was)) { was = now; changed = true; }
        }
    }
    std::unordered_set<std::string> out;
    for (const auto& f : p.functions) {
        const EscapeFlags& e = flags[f.name];
        if (f.name != "main" && e.allocates && !e.persists && !e.returnsNew) out.insert(f.name);
    }
    return out;
}

// ---- 13.2: arguments read at the call ---------------------------------------
//
// A PARAM normally queues its value in a frame slot, which its CALL loads
// into x0-x7 / d0-d7. The CALL can instead read the PARAM's operand itself
// when nothing between them can change that value: only plain computations
// and other PARAMs lie in between (no label or branch, so it is one straight
// line; no CALL, ALLOC_ARRAY or COPY_BLOCK, which branch to C code), and none
// of them assigns the operand. The register allocator then keeps the operand
// live until the CALL, so its register is not reused meanwhile (allocate).
// With nested calls, f(a, g(b)) queues `a` before g runs: that argument stays
// queued, and the ones after g are read directly.
struct DirectArgs {
    std::vector<int> callOf;                // per quad: the CALL reading this PARAM directly, or -1
    std::vector<std::vector<int>> params;   // per CALL: for each argument, its PARAM if read directly, else -1
};

DirectArgs directArgs(const std::vector<Quad>& code) {
    DirectArgs d;
    d.callOf.assign(code.size(), -1);
    d.params.resize(code.size());
    for (size_t j = 0; j < code.size(); ++j) {
        if (code[j].op != Op::CALL) continue;
        long long argc = code[j].arg2.ival;
        if (argc <= 0) continue;
        d.params[j].assign(static_cast<size_t>(argc), -1);
        long long next = argc;   // the argument the next PARAM back supplies, plus one
        for (size_t k = j; k-- > 0 && next > 0;) {
            Op op = code[k].op;
            if (op == Op::LABEL || op == Op::GOTO || op == Op::IF_FALSE || op == Op::RET ||
                op == Op::CALL || op == Op::ALLOC_ARRAY || op == Op::COPY_BLOCK) break;
            if (op != Op::PARAM) continue;
            --next;   // the last argc PARAMs since the last call are exactly this call's arguments
            const Operand& a = code[k].arg1;
            bool kept = true;
            if (a.kind == OperandKind::VARIABLE || a.kind == OperandKind::TEMPORARY)
                for (size_t m = k + 1; m < j && kept; ++m)
                    if (definesResult(code[m]) && code[m].result.name == a.name) kept = false;
            if (!kept) continue;
            d.callOf[k] = static_cast<int>(j);
            d.params[j][static_cast<size_t>(next)] = static_cast<int>(k);
        }
    }
    return d;
}

// ---- kind reconstruction ----------------------------------------------------
//
// IRGen recorded every name whose C type is double or a pointer. Names an
// optimization pass invented (CSE, strength reduction, SSA copies) were not
// recorded, so their kind is inferred from how they are defined, using the
// interpreter's own rule: arithmetic is float if either operand is float.
// The lattice only rises (INT -> PTR/FLOAT), so the iteration terminates.

struct KindEnv {
    Kinds globals;
    std::unordered_map<std::string, Kinds> locals;   // per function name
    std::unordered_map<std::string, const IRFunction*> fns;
};

ValKind join(ValKind a, ValKind b) {
    if (a == ValKind::FLOAT || b == ValKind::FLOAT) return ValKind::FLOAT;
    if (a == ValKind::STR || b == ValKind::STR) return ValKind::STR;
    if (a == ValKind::PTR || b == ValKind::PTR) return ValKind::PTR;
    return ValKind::INT;
}

class KindSolver {
public:
    explicit KindSolver(const IRProgram& p) : prog_(p) {
        for (const auto& f : p.functions) env_.fns[f.name] = &f;
        for (const auto& n : p.floatGlobals) env_.globals[n] = ValKind::FLOAT;
        for (const auto& n : p.ptrGlobals) env_.globals[n] = ValKind::PTR;
    }

    KindEnv solve() {
        bool changed = true;
        while (changed) {
            changed = false;
            changed |= sweep(prog_.globalInit, ginitKinds_, nullptr);
            for (const auto& f : prog_.functions) changed |= sweep(f.code, env_.locals[f.name], &f);
        }
        env_.locals[""] = ginitKinds_;
        return env_;
    }

private:
    const IRProgram& prog_;
    KindEnv env_;
    Kinds ginitKinds_;

    ValKind seed(const std::string& name, const IRFunction* fn) const {
        std::string b = baseName(name);
        if (fn) {
            if (fn->floatNames.count(b)) return ValKind::FLOAT;
            if (fn->ptrNames.count(b)) return ValKind::PTR;
        } else {   // globalInit temporaries were recorded at program level
            if (prog_.floatGlobals.count(b)) return ValKind::FLOAT;
            if (prog_.ptrGlobals.count(b)) return ValKind::PTR;
        }
        return ValKind::INT;
    }

    ValKind of(const Operand& o, const Kinds& local) const {
        switch (o.kind) {
            case OperandKind::FLOAT_CONST: return ValKind::FLOAT;
            case OperandKind::STRING_CONST: return ValKind::STR;
            case OperandKind::INT_CONST: return ValKind::INT;
            default: break;
        }
        const Kinds& m = isGlobalName(o) ? env_.globals : local;
        auto it = m.find(o.name);
        return it == m.end() ? ValKind::INT : it->second;
    }

    ValKind defKind(const Quad& q, const Kinds& local) const {
        ValKind a = of(q.arg1, local), b = of(q.arg2, local);
        switch (q.op) {
            case Op::COPY: case Op::NEG: return a;
            case Op::ADD: case Op::SUB:
                if (a == ValKind::FLOAT || b == ValKind::FLOAT) return ValKind::FLOAT;
                if (q.op == Op::SUB && a == ValKind::PTR && b == ValKind::PTR) return ValKind::INT;
                return (a == ValKind::PTR || b == ValKind::PTR) ? ValKind::PTR : ValKind::INT;
            case Op::MUL: case Op::DIV:
                return (a == ValKind::FLOAT || b == ValKind::FLOAT) ? ValKind::FLOAT : ValKind::INT;
            case Op::TO_FLOAT: return ValKind::FLOAT;
            case Op::ALLOC_ARRAY: return ValKind::PTR;
            case Op::CALL: {
                auto it = env_.fns.find(q.arg1.name);
                if (it != env_.fns.end() && it->second->returnsFloat) return ValKind::FLOAT;
                return ValKind::INT;
            }
            default: return ValKind::INT;   // comparisons, logic, bitwise, MOD, TO_INT, LOAD_INDEX
        }
    }

    bool sweep(const std::vector<Quad>& code, Kinds& local, const IRFunction* fn) {
        bool changed = false;
        auto raise = [&](const Operand& o, ValKind k) {
            Kinds& m = isGlobalName(o) ? env_.globals : local;
            auto it = m.find(o.name);
            ValKind cur = it == m.end() ? (isGlobalName(o) ? ValKind::INT : seed(o.name, fn)) : it->second;
            ValKind nk = join(cur, k);
            if (it == m.end() || nk != cur) { m[o.name] = nk; changed = true; }
        };
        if (fn)
            for (const auto& p : fn->params) { Operand o; o.kind = OperandKind::VARIABLE; o.name = p; raise(o, ValKind::INT); }
        for (const Quad& q : code) {
            if (!definesResult(q)) continue;
            if (q.result.kind != OperandKind::TEMPORARY && q.result.kind != OperandKind::VARIABLE) continue;
            raise(q.result, defKind(q, local));
        }
        return changed;
    }
};

// ---- assembly emission ------------------------------------------------------

std::string sanitize(const std::string& s) {
    std::string r;
    for (char c : s) r += (std::isalnum(static_cast<unsigned char>(c)) || c == '_') ? c : '_';
    return r;
}

std::string escapeAsciz(const std::string& s) {
    std::ostringstream o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o << '\\' << c;
        else if (c >= 32 && c < 127) o << c;
        else { char buf[8]; snprintf(buf, sizeof buf, "\\%03o", c); o << buf; }
    }
    return o.str();
}

// Per quad position: its basic block and how many loops contain it. The CFG's
// blocks tile the code in order after the empty synthetic entry, as in
// liveIntervals().
struct Shape {
    std::vector<int> block, depth;
};

Shape codeShape(const IRFunction& f) {
    CFG cfg(f);
    std::vector<int> depthOf(cfg.blocks().size(), 0);
    for (const auto& [tail, head] : cfg.findBackEdges())
        for (int b : cfg.naturalLoop(tail, head)) ++depthOf[static_cast<size_t>(b)];
    Shape s;
    for (const BasicBlock& b : cfg.blocks())
        for (size_t i = 0; i < b.code.size(); ++i) {
            s.block.push_back(b.id);
            s.depth.push_back(depthOf[static_cast<size_t>(b.id)]);
        }
    return s;
}

// Uses and definitions of each local name, a use inside k loops counting 10^k.
std::unordered_map<std::string, double> usageWeights(const IRFunction& f, const Shape& sh) {
    std::unordered_map<std::string, double> w;
    for (size_t i = 0; i < f.code.size() && i < sh.depth.size(); ++i) {
        double u = 1;
        for (int k = 0; k < std::min(sh.depth[i], 4); ++k) u *= 10;
        for (const Operand& r : readsOf(f.code[i])) if (isLocalName(r)) w[r.name] += u;
        Operand d;
        if (writesOf(f.code[i], d) && isLocalName(d)) w[d.name] += u;
    }
    return w;
}

class Emitter {
public:
    Emitter(const IRProgram& p, KindEnv env, const Arm64Options& o, std::vector<FunctionAllocation>* allocation)
        : prog_(p), env_(std::move(env)), naive_(o.isel == "naive"), tiling_(o.isel == "munch" || o.isel == "dp"),
          dp_(o.isel == "dp"), checks_(o.checks), dragon_(o.isel == "dragon"), regalloc_(o.regalloc),
          allocOut_(allocation) {
        if (o.release) releasing_ = releasingFunctions(p);
        int i = 0;
        for (const auto& kv : env_.globals) globalSym_[kv.first] = "_mcg_" + std::to_string(i++);
        for (const auto& q : prog_.globalInit)
            if (isGlobalName(q.result) && !globalSym_.count(q.result.name))
                globalSym_[q.result.name] = "_mcg_" + std::to_string(i++);
        for (const auto& f : prog_.functions) {
            userFns_[f.name] = &f;
            for (const auto& q : f.code)
                for (const Operand* o : {&q.arg1, &q.arg2, &q.result})
                    if (isGlobalName(*o) && !globalSym_.count(o->name))
                        globalSym_[o->name] = "_mcg_" + std::to_string(i++);
        }
    }

    std::string run() {
        out_ << "// Generated by Cppify (minic --emit-arm64). Target: arm64-apple-macos.\n";
        out_ << ".text\n.p2align 2\n";
        emitFunction("_minic_ginit", nullptr, prog_.globalInit, "");
        for (const auto& f : prog_.functions) emitFunction("_mc_" + f.name, &f, f.code, f.name);
        emitEntry();
        out_ << "\n.section __TEXT,__cstring,cstring_literals\n";
        for (size_t i = 0; i < strings_.size(); ++i)
            out_ << "Lstr" << i << ":\n  .asciz \"" << escapeAsciz(strings_[i]) << "\"\n";
        out_ << "\n.data\n.p2align 3\n";
        for (const auto& kv : globalSym_)
            out_ << "// " << kv.first << "\n" << kv.second << ":\n  .quad 0\n";
        out_ << ".globl _minic_main_kind\n_minic_main_kind:\n  .quad "
             << (mainReturnsFloat() ? 1 : 0) << "\n";
        out_ << ".globl _minic_checks\n_minic_checks:\n  .quad " << (checks_ ? 1 : 0) << "\n";
        return out_.str();
    }

private:
    const IRProgram& prog_;
    KindEnv env_;
    // Explorer: --isel=naive switches off everything Phases 7 and 8.5-8.7
    // added (immediates, compare-and-branch, the store-reload peephole,
    // operand forwarding, shifts for 2^k, madd): one quad at a time.
    bool naive_ = false;
    // --isel=munch, --isel=dp: tree tiling (see planTiles).
    bool tiling_ = false, dp_ = false;
    bool checks_ = false;   // --native-checks (roadmap 10.1)
    std::unordered_set<std::string> releasing_;   // 10.2: functions that restore the arena top at return
    int markOff_ = -1;                            // 10.2: frame offset of the saved top, or -1
    // --isel=dragon: the Dragon book's simple code generator (Aho et al.,
    // section 8.6). Every name lives in memory; within a basic block its value
    // is cached in a register, tracked by a register descriptor (holder_: the
    // name each register holds) and an address descriptor (cacheOf_ and
    // dirty_: whether a name's current value is in a register, and whether
    // memory is behind it). getReg is dragonReg. At a block end the dirty
    // names that are still live are stored and the cache is emptied, so every
    // block starts with everything in memory, whichever path reached it.
    bool dragon_ = false;
    std::map<std::string, std::string> cacheOf_, holder_;   // name -> register, register -> name
    std::set<std::string> dirty_, pinned_;                  // pinned: used by the current quad
    std::map<std::string, long> lastUse_;
    std::unordered_map<std::string, int> dragonEnd_;        // a name's live interval ends here
    std::vector<std::string> dragonX_, dragonD_;            // this function's pools
    const Quad* curQuad_ = nullptr;
    int curPos_ = 0;
    long useClock_ = 0;
    int dragonLoads_ = 0, dragonStores_ = 0;

    // Callee-saved only, so a call never needs the cache written back.
    static const std::vector<std::string>& dragonPool(bool fl) {
        static const std::vector<std::string> x = {"x19", "x20", "x21", "x22", "x23", "x24", "x25", "x26", "x27"};
        static const std::vector<std::string> d = {"d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15"};
        return fl ? d : x;
    }
    // Register r holds a value memory lacks that is still needed at or after
    // position p. A live interval covers every position where its name is
    // live, so a name whose interval ends before p is dead there.
    bool needsStore(const std::string& r, int p) const {
        if (!dirty_.count(r)) return false;
        auto e = dragonEnd_.find(holder_.at(r));
        return e == dragonEnd_.end() || e->second >= p;
    }
    void writeBack(const std::string& r) {
        Operand o;
        o.kind = OperandKind::TEMPORARY;
        o.name = holder_.at(r);
        ins("str " + r + ", " + mem(o));
        dirty_.erase(r);
        ++dragonStores_;
    }
    void forgetCache() { cacheOf_.clear(); holder_.clear(); dirty_.clear(); }
    // The end of the block whose last quad is at position p.
    void flushCache(int p) {
        for (const auto& kv : holder_)
            if (needsStore(kv.first, p)) writeBack(kv.first);
        forgetCache();
    }
    // A register to reuse when all are taken: one this quad does not use,
    // preferring one whose value needs no store (dead, or already in
    // memory), then the least recently used.
    std::string dragonVictim(const std::vector<std::string>& pool) {
        std::string r;
        bool rStore = true;
        long rUse = 0;
        for (const auto& c : pool) {
            if (pinned_.count(c)) continue;
            bool st = needsStore(c, curPos_);
            long u = lastUse_[c];
            if (r.empty() || (rStore && !st) || (st == rStore && u < rUse)) { r = c; rStore = st; rUse = u; }
        }
        if (r.empty()) throw std::runtime_error("internal error: every Dragon register is used by one quad");
        if (rStore) writeBack(r);
        cacheOf_.erase(holder_.at(r));
        holder_.erase(r);
        dirty_.erase(r);
        return r;
    }
    // getReg: the name's register if it is cached; else a free one; else a
    // victim's. load: the quad reads the name, so a newly assigned register
    // is loaded; a pure destination is not (unless this quad reads it too).
    std::string dragonReg(const Operand& o, bool load) {
        std::string r;
        auto it = cacheOf_.find(o.name);
        if (it != cacheOf_.end()) {
            r = it->second;
        } else {
            if (!load && curQuad_)
                for (const Operand* a : {&curQuad_->arg1, &curQuad_->arg2})
                    if ((a->kind == OperandKind::TEMPORARY || a->kind == OperandKind::VARIABLE) && a->name == o.name)
                        load = true;
            const auto& pool = isF(o) ? dragonD_ : dragonX_;
            for (const auto& c : pool) if (!holder_.count(c)) { r = c; break; }
            if (r.empty()) r = dragonVictim(pool);
            cacheOf_[o.name] = r;
            holder_[r] = o.name;
            if (load) { ins("ldr " + r + ", " + mem(o)); ++dragonLoads_; }
        }
        pinned_.insert(r);
        lastUse_[r] = ++useClock_;
        return r;
    }
    struct TilePlan {
        std::vector<char> tile;      // per parent quad: 'm' madd, 's' msub, 'a' add-lsl, 'b' sub-lsl, 0 none
        std::vector<int> child;      // per parent quad: the quad its tile absorbs
        std::vector<bool> absorbed;  // per quad: emitted as part of its parent's tile
        std::map<std::string, int> counts;
    };
    TilePlan plan_;

    static int widthOf(IntTy t) {
        return (t == IntTy::I8 || t == IntTy::U8) ? 8 : (t == IntTy::I16 || t == IntTy::U16) ? 16
             : (t == IntTy::I32 || t == IntTy::U32) ? 32 : 64;
    }
    // A constant k with 1 <= k < 63 and 2^k == v, else 0.
    static int powerOfTwo(const Operand& o) {
        if (o.kind != OperandKind::INT_CONST || o.ival < 2 || (o.ival & (o.ival - 1)) != 0) return 0;
        int k = 0;
        while ((1LL << k) != o.ival) ++k;
        return k;
    }
    // A shift count that cannot trap: a constant in [0, width).
    static bool constShift(const Quad& q) {
        return q.arg2.kind == OperandKind::INT_CONST && q.arg2.ival >= 0 && q.arg2.ival < widthOf(q.ty);
    }

    // Tree tiling over each basic block (--isel=munch|dp). A temporary
    // defined once and read once, by a later quad of the same block, is a
    // tree edge, and its definition can be moved down to its use when no quad
    // between them is a call, a store or a branch, or writes one of its
    // inputs. The tiles: madd and msub (a multiply absorbed into an add or
    // subtract), add and sub with a shifted register (x + (y << k)), and, at
    // single nodes, shifts by a constant and multiplications by 2^k as an
    // immediate lsl. Maximal munch gives each add the biggest tile it can
    // (madd first); dynamic programming gives it the cheapest cover of the
    // add and both its children, counting instructions (a multiply as 3, its
    // latency, and a constant that needs a register as 1 more).
    void planTiles(const std::vector<Quad>& code, const std::unordered_map<std::string, int>& reads) {
        size_t n = code.size();
        plan_ = TilePlan();
        plan_.tile.assign(n, 0);
        plan_.child.assign(n, -1);
        plan_.absorbed.assign(n, false);
        std::unordered_map<std::string, int> defs, defAt;
        for (size_t i = 0; i < n; ++i)
            if (definesResult(code[i]) && code[i].result.kind == OperandKind::TEMPORARY) {
                ++defs[code[i].result.name];
                defAt[code[i].result.name] = static_cast<int>(i);
            }
        auto intQuad = [&](const Quad& q) { return !isF(q.arg1) && !isF(q.arg2) && !isF(q.result); };
        // The quad defining o, if o is a single-use temporary that can move down to i.
        auto movable = [&](const Operand& o, size_t i) -> int {
            if (o.kind != OperandKind::TEMPORARY) return -1;
            auto r = reads.find(o.name);
            if (r == reads.end() || r->second != 1 || defs[o.name] != 1) return -1;
            int j = defAt[o.name];
            if (j >= static_cast<int>(i)) return -1;
            const Quad& c = code[static_cast<size_t>(j)];
            for (size_t k = static_cast<size_t>(j) + 1; k < i; ++k) {
                const Quad& m = code[k];
                if (m.op == Op::CALL || m.op == Op::STORE_INDEX || m.op == Op::COPY_BLOCK || m.op == Op::LABEL ||
                    m.op == Op::GOTO || m.op == Op::IF_FALSE || m.op == Op::RET || m.op == Op::ALLOC_ARRAY) return -1;
                if (definesResult(m))
                    for (const Operand* in : {&c.arg1, &c.arg2})
                        if ((in->kind == OperandKind::TEMPORARY || in->kind == OperandKind::VARIABLE) && in->name == m.result.name) return -1;
            }
            return j;
        };
        auto regCost = [&](const Operand& o) { return o.kind == OperandKind::INT_CONST ? 1 : 0; };
        auto mulAlone = [&](const Quad& m) {
            if (powerOfTwo(m.arg2) || powerOfTwo(m.arg1)) return 1 + (powerOfTwo(m.arg2) ? regCost(m.arg1) : regCost(m.arg2));
            return 3 + regCost(m.arg1) + regCost(m.arg2);
        };
        auto shlAlone = [&](const Quad& m) { return 1 + regCost(m.arg1); };
        for (size_t i = n; i-- > 0;) {   // roots first: top-down for munch
            const Quad& q = code[i];
            if ((q.op != Op::ADD && q.op != Op::SUB) || !intQuad(q) || q.result.isNone() || plan_.absorbed[i]) continue;
            struct Option { char tile; int child; int cost; };
            std::vector<Option> opts;
            for (int slot = 0; slot < 2; ++slot) {
                const Operand& o = slot == 0 ? q.arg1 : q.arg2;
                if (q.op == Op::SUB && slot == 0) continue;   // only c - a*b and a - (b << k)
                int j = movable(o, i);
                if (j < 0) continue;
                const Quad& c = code[static_cast<size_t>(j)];
                if (c.ty != q.ty || !intQuad(c)) continue;
                const Operand& other = slot == 0 ? q.arg2 : q.arg1;
                int otherCost = regCost(other);
                // The other child's cost if left standing (DP compares whole covers).
                int j2 = movable(other, i);
                int rest = 0;
                if (j2 >= 0) {
                    const Quad& c2 = code[static_cast<size_t>(j2)];
                    rest = c2.op == Op::MUL ? mulAlone(c2) : (c2.op == Op::SHL && constShift(c2)) ? shlAlone(c2) : 1;
                    otherCost = 0;
                }
                if (c.op == Op::MUL)
                    opts.push_back({q.op == Op::ADD ? 'm' : 's', j, 3 + regCost(c.arg1) + regCost(c.arg2) + otherCost + rest});
                else if (c.op == Op::SHL && constShift(c))
                    opts.push_back({q.op == Op::ADD ? 'a' : 'b', j, 1 + regCost(c.arg1) + otherCost + rest});
            }
            if (opts.empty()) continue;
            Option pick = opts[0];
            if (dp_) {
                for (const auto& o : opts) if (o.cost < pick.cost) pick = o;
            } else {
                for (const auto& o : opts) if ((o.tile == 'm' || o.tile == 's') && !(pick.tile == 'm' || pick.tile == 's')) pick = o;
            }
            plan_.tile[i] = pick.tile;
            plan_.child[i] = pick.child;
            plan_.absorbed[static_cast<size_t>(pick.child)] = true;
            ++plan_.counts[pick.tile == 'm' ? "madd" : pick.tile == 's' ? "msub" : pick.tile == 'a' ? "add-lsl" : "sub-lsl"];
        }
    }

    // Emits parent quad q with the tile planned for it.
    void emitTile(const Quad& q, const Quad& c, char tile) {
        std::string d;
        // The operand that is not the absorbed child (for a SUB, the child is always the second).
        const Operand& other = q.arg1.kind == OperandKind::TEMPORARY && q.arg1.name == c.result.name ? q.arg2 : q.arg1;
        if (tile == 'm' || tile == 's') {
            std::string a = srcX("x9", c.arg1);
            std::string b = srcX("x10", c.arg2);
            std::string cr = srcX("x11", other);
            d = dstX("x9", q.result);
            ins(std::string(tile == 'm' ? "madd " : "msub ") + d + ", " + a + ", " + b + ", " + cr);
        } else {
            std::string a = srcX("x9", other);
            std::string b = srcX("x10", c.arg1);
            d = dstX("x9", q.result);
            ins(std::string(tile == 'a' ? "add " : "sub ") + d + ", " + a + ", " + b + ", lsl #" + std::to_string(c.arg2.ival));
        }
        wrap(d, q.ty);
        storeX(d, q.result);
    }
    std::string regalloc_;   // --regalloc=: none, local, usage, linear, graph
    std::vector<FunctionAllocation>* allocOut_ = nullptr;   // 11.4: the Registers view's data
    std::vector<LiveInterval> lastIntervals_;                // what allocate() last worked from
    std::ostringstream out_;
    std::map<std::string, std::string> globalSym_;
    std::unordered_map<std::string, const IRFunction*> userFns_;
    std::vector<std::string> strings_;

    // per-function state
    const Kinds* kinds_ = nullptr;
    std::unordered_map<std::string, int> slotOf_;
    int outArea_ = 0, nLocals_ = 0, frame_ = 0;
    std::string fnTag_;
    std::vector<int> trapsUsed_;

    bool mainReturnsFloat() const {
        auto it = userFns_.find("main");
        return it != userFns_.end() && it->second->returnsFloat;
    }

    void ins(const std::string& s) { out_ << "  " << s << "\n"; }

    int stringIndex(const std::string& s) {
        for (size_t i = 0; i < strings_.size(); ++i) if (strings_[i] == s) return static_cast<int>(i);
        strings_.push_back(s);
        return static_cast<int>(strings_.size() - 1);
    }

    ValKind kindOf(const Operand& o) const {
        switch (o.kind) {
            case OperandKind::FLOAT_CONST: return ValKind::FLOAT;
            case OperandKind::STRING_CONST: return ValKind::STR;
            case OperandKind::INT_CONST: return ValKind::INT;
            default: break;
        }
        const Kinds& m = isGlobalName(o) ? env_.globals : *kinds_;
        auto it = m.find(o.name);
        return it == m.end() ? ValKind::INT : it->second;
    }
    bool isF(const Operand& o) const { return kindOf(o) == ValKind::FLOAT; }

    void movImm(const std::string& x, long long v) {
        unsigned long long u = static_cast<unsigned long long>(v);
        if (u < 65536) { ins("mov " + x + ", #" + std::to_string(u)); return; }
        if (v < 0 && v >= -65536) { ins("mov " + x + ", #" + std::to_string(v)); return; }
        bool first = true;
        for (int sh = 0; sh < 64; sh += 16) {
            unsigned part = static_cast<unsigned>((u >> sh) & 0xffff);
            if (part == 0) continue;
            ins(std::string(first ? "movz " : "movk ") + x + ", #" + std::to_string(part) + ", lsl #" + std::to_string(sh));
            first = false;
        }
    }

    // The memory operand of a frame offset from sp; big offsets go through x17.
    std::string spMem(int off) {
        if (off <= 32760) return "[sp, #" + std::to_string(off) + "]";
        movImm("x17", off);
        ins("add x17, sp, x17");
        return "[x17]";
    }

    // The memory operand holding a named value (a frame slot or a global).
    std::string mem(const Operand& o) {
        if (isGlobalName(o)) {
            const std::string& sym = globalSym_.at(o.name);
            ins("adrp x16, " + sym + "@PAGE");
            ins("add x16, x16, " + sym + "@PAGEOFF");
            return "[x16]";
        }
        auto it = slotOf_.find(o.name);
        if (it == slotOf_.end()) throw std::runtime_error("internal error: no frame slot for " + o.name);
        return spMem(outArea_ + 8 * it->second);
    }

    // ---- register allocation (Phase 8) ----
    //
    // Linear scan (Poletto & Sarkar 1999) over liveIntervals(), once per
    // register class. Pools exclude every register the code above uses as
    // scratch (x0-x11, x15-x17, d0-d7, d16), x18 (reserved by Apple), and
    // x28 (arena base). An interval that crosses a call may take only a
    // callee-saved register, so no call site ever saves or restores
    // anything; the function saves the callee-saved ones it uses, once, in
    // its prologue. A spilled name keeps its frame slot for its whole life.
    std::unordered_map<std::string, std::string> regOf_;
    std::vector<std::string> savedX_, savedD_;   // callee-saved registers this function uses
    int nIntervals_ = 0, nSpilled_ = 0;

    void scan(const std::vector<const LiveInterval*>& ivs, const std::vector<std::string>& callerSaved,
              const std::vector<std::string>& calleeSaved) {
        std::map<std::string, const LiveInterval*> holder;   // register -> interval in it
        for (const LiveInterval* cur : ivs) {
            for (auto it = holder.begin(); it != holder.end();)
                it = it->second->end < cur->start ? holder.erase(it) : std::next(it);
            std::vector<std::string> ok = calleeSaved;
            if (!cur->crossesCall) ok.insert(ok.begin(), callerSaved.begin(), callerSaved.end());
            std::string pick;
            for (const auto& r : ok) if (!holder.count(r)) { pick = r; break; }
            if (pick.empty()) {
                // Full: spill whichever of cur and the usable holders ends last.
                const LiveInterval* victim = nullptr;
                for (const auto& r : ok) {
                    const LiveInterval* h = holder.at(r);
                    if (!victim || h->end > victim->end) { victim = h; pick = r; }
                }
                ++nSpilled_;
                if (victim->end <= cur->end) continue;   // cur stays in its frame slot
                regOf_.erase(victim->name);
            }
            holder[pick] = cur;
            regOf_[cur->name] = pick;
        }
    }

    void allocate(const IRFunction& f) {
        regOf_.clear(); savedX_.clear(); savedD_.clear();
        nSpilled_ = 0;
        interferenceEdges_ = 0;
        std::vector<LiveInterval> all = liveIntervals(f);
        // A tile reads its absorbed child's inputs at the parent, later than
        // the child stood: they must stay live (and in their registers) until then.
        if (tiling_)
            for (size_t i = 0; i < plan_.child.size() && i < f.code.size(); ++i) {
                if (plan_.child[i] < 0) continue;
                const Quad& c = f.code[static_cast<size_t>(plan_.child[i])];
                for (auto& iv : all)
                    for (const Operand* in : {&c.arg1, &c.arg2})
                        if (isLocalName(*in) && in->name == iv.name) iv.end = std::max(iv.end, static_cast<int>(i));
            }
        // 13.2: a CALL reads its direct arguments itself, later than their
        // PARAMs stood: they too must stay live (and in their registers) until
        // then. No call lies in between, so whether an interval crosses a call
        // is unchanged.
        if (direct_.callOf.size() == f.code.size()) {
            std::unordered_map<std::string, size_t> at;
            for (size_t k = 0; k < all.size(); ++k) at[all[k].name] = k;
            for (size_t i = 0; i < f.code.size(); ++i) {
                if (direct_.callOf[i] < 0 || !isLocalName(f.code[i].arg1)) continue;
                auto it = at.find(f.code[i].arg1.name);
                if (it != at.end()) all[it->second].end = std::max(all[it->second].end, direct_.callOf[i]);
            }
        }
        nIntervals_ = static_cast<int>(all.size());
        lastIntervals_ = all;
        if (regalloc_ == "none" || dragon_) {   // every name in a slot (Dragon caches them per block itself)
            entryZero_.clear();
            nSpilled_ = nIntervals_;
            if (dragon_) {
                dragonEnd_.clear();
                for (const auto& iv : all) dragonEnd_[iv.name] = iv.end;
                // The cache holds only names its block touches, so a pool as
                // big as the most any block touches (at most 9 and 8) never
                // evicts more than the whole pool would, and the prologue
                // saves no register the body cannot use. A quad touches at
                // most four names (a fused madd), so the pool always serves it.
                // The blocks are the ones flushCache ends.
                size_t mx = 0, md = 0;
                std::set<std::string> bx, bd;
                auto endBlock = [&] {
                    mx = std::max(mx, bx.size());
                    md = std::max(md, bd.size());
                    bx.clear();
                    bd.clear();
                };
                for (const Quad& q : f.code) {
                    if (q.op == Op::LABEL) endBlock();
                    for (const Operand* o : {&q.arg1, &q.arg2, &q.result})
                        if (isLocalName(*o)) (isF(*o) ? bd : bx).insert(o->name);
                    if (q.op == Op::GOTO || q.op == Op::IF_FALSE || q.op == Op::RET) endBlock();
                }
                endBlock();
                const auto& px = dragonPool(false);
                const auto& pd = dragonPool(true);
                dragonX_.assign(px.begin(), px.begin() + static_cast<long>(std::min(px.size(), mx)));
                dragonD_.assign(pd.begin(), pd.begin() + static_cast<long>(std::min(pd.size(), md)));
                savedX_ = dragonX_;
                savedD_ = dragonD_;
            }
            return;
        }
        std::vector<const LiveInterval*> xs, ds;
        for (const auto& iv : all) {
            Operand o; o.kind = OperandKind::TEMPORARY; o.name = iv.name;
            (isF(o) ? ds : xs).push_back(&iv);
        }
        static const std::vector<std::string> xCaller = {"x12", "x13", "x14"};
        static const std::vector<std::string> xCallee = {"x19", "x20", "x21", "x22", "x23", "x24", "x25", "x26", "x27"};
        static const std::vector<std::string> dCaller = {"d17", "d18", "d19", "d20", "d21", "d22", "d23", "d24",
                                                         "d25", "d26", "d27", "d28", "d29", "d30", "d31"};
        static const std::vector<std::string> dCallee = {"d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15"};
        if (regalloc_ == "linear") {
            scan(xs, xCaller, xCallee);
            scan(ds, dCaller, dCallee);
        } else if (regalloc_ == "local") {
            // Only names whose whole life is inside one basic block.
            Shape sh = codeShape(f);
            auto local = [&](std::vector<const LiveInterval*> v) {
                std::vector<const LiveInterval*> keep;
                for (const LiveInterval* iv : v)
                    if (iv->start >= 0 && sh.block[static_cast<size_t>(iv->start)] == sh.block[static_cast<size_t>(iv->end)]) keep.push_back(iv);
                return keep;
            };
            scan(local(xs), xCaller, xCallee);
            scan(local(ds), dCaller, dCallee);
        } else {
            Shape sh = codeShape(f);
            std::unordered_map<std::string, double> w = usageWeights(f, sh);
            if (regalloc_ == "usage") {
                byUsage(xs, xCaller, xCallee, w);
                byUsage(ds, dCaller, dCallee, w);
            } else {
                chaitinBriggs(xs, xCaller, xCallee, w);
                chaitinBriggs(ds, dCaller, dCallee, w);
            }
        }
        if (regalloc_ != "linear") nSpilled_ = nIntervals_ - static_cast<int>(regOf_.size());
        std::unordered_set<std::string> used;
        for (const auto& kv : regOf_) used.insert(kv.second);
        for (const auto& r : xCallee) if (used.count(r)) savedX_.push_back(r);
        for (const auto& r : dCallee) if (used.count(r)) savedD_.push_back(r);
        // Entry-live names that are not parameters are read before any
        // write on some path; their register must start at 0, like a slot.
        entryZero_.clear();
        std::unordered_set<std::string> params(f.params.begin(), f.params.end());
        for (const auto& iv : all)
            if (iv.start == -1 && !params.count(iv.name) && regOf_.count(iv.name)) entryZero_.push_back(regOf_[iv.name]);
    }
    std::vector<std::string> entryZero_;
    int interferenceEdges_ = 0;   // --regalloc=graph, per function

    // Hull intervals that overlap cannot share a register (as in scan(),
    // where an interval ending at p is still live at p).
    static bool overlap(const LiveInterval* a, const LiveInterval* b) {
        return a->start <= b->end && b->start <= a->end;
    }

    // --regalloc=usage (Dragon book): names by descending weighted use
    // count, a use inside k loops counting 10^k; each takes the first
    // register of its class no overlapping name already holds.
    void byUsage(std::vector<const LiveInterval*> ivs, const std::vector<std::string>& caller,
                 const std::vector<std::string>& callee, const std::unordered_map<std::string, double>& w) {
        auto weight = [&](const LiveInterval* iv) { auto it = w.find(iv->name); return it == w.end() ? 0.0 : it->second; };
        std::stable_sort(ivs.begin(), ivs.end(), [&](const LiveInterval* a, const LiveInterval* b) { return weight(a) > weight(b); });
        std::vector<const LiveInterval*> placed;
        for (const LiveInterval* iv : ivs) {
            std::vector<std::string> ok = callee;
            if (!iv->crossesCall) ok.insert(ok.begin(), caller.begin(), caller.end());
            for (const auto& r : ok) {
                bool taken = false;
                for (const LiveInterval* p : placed)
                    if (regOf_[p->name] == r && overlap(p, iv)) { taken = true; break; }
                if (!taken) { regOf_[iv->name] = r; placed.push_back(iv); break; }
            }
        }
    }

    // --regalloc=graph: Chaitin's allocator with Briggs's optimistic
    // colouring. Build the interference graph; repeatedly remove a node of
    // degree < K (it can always be coloured), or, when none is left, the
    // cheapest node to spill (weight / degree), pushing it anyway; then pop
    // and colour, spilling only a node whose neighbours took every register
    // it may use (a value live across a call may use only callee-saved ones).
    void chaitinBriggs(const std::vector<const LiveInterval*>& ivs, const std::vector<std::string>& caller,
                       const std::vector<std::string>& callee, const std::unordered_map<std::string, double>& w) {
        size_t n = ivs.size();
        std::vector<std::vector<size_t>> adj(n);
        for (size_t i = 0; i < n; ++i)
            for (size_t j = i + 1; j < n; ++j)
                if (overlap(ivs[i], ivs[j])) { adj[i].push_back(j); adj[j].push_back(i); ++interferenceEdges_; }
        size_t k = caller.size() + callee.size();
        std::vector<size_t> degree(n);
        for (size_t i = 0; i < n; ++i) degree[i] = adj[i].size();
        std::vector<bool> gone(n, false);
        std::vector<size_t> stack;
        for (size_t left = n; left > 0; --left) {
            size_t pick = n;
            for (size_t i = 0; i < n; ++i)
                if (!gone[i] && degree[i] < k && (pick == n || degree[i] < degree[pick])) pick = i;
            if (pick == n) {   // blocked: the cheapest node to spill, pushed optimistically
                double best = 0;
                for (size_t i = 0; i < n; ++i) {
                    if (gone[i]) continue;
                    auto it = w.find(ivs[i]->name);
                    double cost = (it == w.end() ? 0.0 : it->second) / static_cast<double>(degree[i] + 1);
                    if (pick == n || cost < best) { pick = i; best = cost; }
                }
            }
            gone[pick] = true;
            stack.push_back(pick);
            for (size_t j : adj[pick]) if (!gone[j]) --degree[j];
        }
        while (!stack.empty()) {
            size_t i = stack.back();
            stack.pop_back();
            std::vector<std::string> ok = callee;
            if (!ivs[i]->crossesCall) ok.insert(ok.begin(), caller.begin(), caller.end());
            for (const auto& r : ok) {
                bool taken = false;
                for (size_t j : adj[i]) {
                    auto it = regOf_.find(ivs[j]->name);
                    if (it != regOf_.end() && it->second == r) { taken = true; break; }
                }
                if (!taken) { regOf_[ivs[i]->name] = r; break; }
            }
        }
    }

    // Callee-saved registers in 16-byte push groups: pairs, plus a lone last
    // one per class (sp must stay 16-byte aligned).
    std::vector<std::vector<std::string>> saveGroups() const {
        std::vector<std::vector<std::string>> g;
        for (const auto* saved : {&savedX_, &savedD_})
            for (size_t i = 0; i < saved->size(); i += 2) {
                g.push_back({(*saved)[i]});
                if (i + 1 < saved->size()) g.back().push_back((*saved)[i + 1]);
            }
        return g;
    }

    const std::string* homeReg(const Operand& o) const {
        if (!isLocalName(o)) return nullptr;
        if (dragon_) return nullptr;   // the cache is reached only through dragonReg, which keeps the descriptors
        auto it = regOf_.find(o.name);
        return it == regOf_.end() ? nullptr : &it->second;
    }
    // Raw 8-byte copy between registers of either class (fmov moves bits).
    void moveBits(const std::string& dst, const std::string& src) {
        if (dst == src) return;
        ins(std::string(dst[0] == 'x' && src[0] == 'x' ? "mov " : "fmov ") + dst + ", " + src);
    }
    // Every read and write of a name's home goes through these two.
    void ldrHome(const std::string& r, const Operand& o) {
        if (dragon_ && isLocalName(o)) { moveBits(r, dragonReg(o, true)); return; }
        if (const std::string* h = homeReg(o)) moveBits(r, *h);
        else ins("ldr " + r + ", " + mem(o));
    }
    void strHome(const std::string& r, const Operand& o) {
        if (dragon_ && isLocalName(o)) {
            std::string h = dragonReg(o, false);
            moveBits(h, r);
            dirty_.insert(h);
            return;
        }
        if (const std::string* h = homeReg(o)) moveBits(*h, r);
        else ins("str " + r + ", " + mem(o));
    }

    // Loads an operand as a 64-bit integer (a double operand is truncated, as asInt does).
    void loadX(const std::string& x, const Operand& o) {
        switch (o.kind) {
            case OperandKind::INT_CONST: movImm(x, o.ival); return;
            case OperandKind::FLOAT_CONST: movImm(x, static_cast<long long>(o.fval)); return;
            case OperandKind::STRING_CONST: {
                int i = stringIndex(o.sval);
                ins("adrp " + x + ", Lstr" + std::to_string(i) + "@PAGE");
                ins("add " + x + ", " + x + ", Lstr" + std::to_string(i) + "@PAGEOFF");
                return;
            }
            case OperandKind::NONE: movImm(x, 0); return;
            default: break;
        }
        if (!isF(o)) ldrHome(x, o);
        else if (const std::string* h = homeD(o)) ins("fcvtzs " + x + ", " + *h);
        else { ldrHome("d7", o); ins("fcvtzs " + x + ", d7"); }
    }

    // Loads an operand as a double (an integer operand is converted, as asDouble does).
    void loadD(const std::string& d, const Operand& o) {
        if (o.kind == OperandKind::FLOAT_CONST) {
            double v = o.fval; long long bits; std::memcpy(&bits, &v, 8);
            movImm("x15", bits);
            ins("fmov " + d + ", x15");
            return;
        }
        if (o.kind == OperandKind::VARIABLE || o.kind == OperandKind::TEMPORARY) {
            if (isF(o)) { ldrHome(d, o); return; }
        }
        std::string x = srcX("x15", o);
        ins("scvtf " + d + ", " + x);
    }

    // Loads an operand's raw 8-byte representation in its own kind.
    void loadBits(const std::string& x, const Operand& o) {
        if (o.kind == OperandKind::FLOAT_CONST) {
            double v = o.fval; long long bits; std::memcpy(&bits, &v, 8);
            movImm(x, bits);
        } else if (o.kind == OperandKind::VARIABLE || o.kind == OperandKind::TEMPORARY) {
            ldrHome(x, o);
        } else {
            loadX(x, o);
        }
    }

    void storeX(const std::string& x, const Operand& dst) {
        if (!isF(dst)) strHome(x, dst);
        else if (const std::string* h = homeD(dst)) ins("scvtf " + *h + ", " + x);
        else { ins("scvtf d7, " + x); strHome("d7", dst); }
    }
    void storeD(const std::string& d, const Operand& dst) {
        if (isF(dst)) strHome(d, dst);
        else if (const std::string* h = homeX(dst)) ins("fcvtzs " + *h + ", " + d);
        else { ins("fcvtzs x15, " + d); strHome("x15", dst); }
    }

    // ---- 8.5: operand forwarding ----
    //
    // src*: an operand already in its home register is used right there;
    // anything else is loaded into the scratch given. dst*: a result is
    // computed straight into its home register when it has one of the
    // right class, else into the scratch, and storeX/storeD (a no-op for a
    // home register) finish it. Two different names never share a register
    // at one quad (an interval expires only when end < start), and every
    // sequence reads all its sources before its last write, so `x = x op y`
    // is safe too.
    const std::string* homeX(const Operand& o) const {
        if (naive_) return nullptr;   // no forwarding: every operand goes through scratch
        const std::string* h = homeReg(o);
        return h && !isF(o) ? h : nullptr;
    }
    const std::string* homeD(const Operand& o) const {
        if (naive_) return nullptr;
        const std::string* h = homeReg(o);
        return h && isF(o) ? h : nullptr;
    }
    std::string srcX(const std::string& scratch, const Operand& o) {
        if (dragon_ && isLocalName(o) && !isF(o)) return dragonReg(o, true);
        if (const std::string* h = homeX(o)) return *h;
        loadX(scratch, o);
        return scratch;
    }
    std::string srcD(const std::string& scratch, const Operand& o) {
        if (dragon_ && isLocalName(o) && isF(o)) return dragonReg(o, true);
        if (const std::string* h = homeD(o)) return *h;
        loadD(scratch, o);
        return scratch;
    }
    std::string srcBits(const std::string& scratch, const Operand& o) {
        if (dragon_ && isLocalName(o)) return dragonReg(o, true);
        if (const std::string* h = naive_ ? nullptr : homeReg(o)) return *h;
        loadBits(scratch, o);
        return scratch;
    }
    std::string dstX(const std::string& scratch, const Operand& o) {
        if (dragon_ && isLocalName(o) && !isF(o)) return dragonReg(o, false);
        const std::string* h = homeX(o);
        return h ? *h : scratch;
    }
    std::string dstD(const std::string& scratch, const Operand& o) {
        if (dragon_ && isLocalName(o) && isF(o)) return dragonReg(o, false);
        const std::string* h = homeD(o);
        return h ? *h : scratch;
    }

    // Wraps x (a 64-bit result) to the C integer width the quad computes in.
    void wrap(const std::string& x, IntTy t) {
        std::string w = "w" + x.substr(1);
        switch (t) {
            case IntTy::I8:  ins("sxtb " + x + ", " + w); break;
            case IntTy::U8:  ins("and " + x + ", " + x + ", #0xff"); break;
            case IntTy::I16: ins("sxth " + x + ", " + w); break;
            case IntTy::U16: ins("and " + x + ", " + x + ", #0xffff"); break;
            case IntTy::I32: ins("sxtw " + x + ", " + w); break;
            case IntTy::U32: ins("mov " + w + ", " + w); break;
            default: break;
        }
    }

    // Conditional branches reach only +-1 MiB. A function too big for that
    // (a 200,000-element global initializer is several MiB of code) gets the
    // inverted condition around an unconditional `b`, which reaches +-128 MiB.
    bool far_ = false;
    static const char* invert(const std::string& cc) {
        static const char* pairs[][2] = {{"eq","ne"},{"ne","eq"},{"lt","ge"},{"ge","lt"},{"le","gt"},{"gt","le"},
                                         {"lo","hs"},{"hs","lo"},{"ls","hi"},{"hi","ls"},{"mi","pl"},{"pl","mi"}};
        for (auto& p : pairs) if (cc == p[0]) return p[1];
        throw std::runtime_error("internal error: no inverse for condition " + cc);
    }
    void bcond(const std::string& cc, const std::string& target) {
        if (!far_) { ins("b." + cc + " " + target); return; }
        ins(std::string("b.") + invert(cc) + " 1f");
        ins("b " + target);
        out_ << "1:\n";
    }
    void cbz(const std::string& x, const std::string& target) {
        if (!far_) { ins("cbz " + x + ", " + target); return; }
        ins("cbnz " + x + ", 1f");
        ins("b " + target);
        out_ << "1:\n";
    }

    // Roadmap 10.1, --native-checks: an indexed access must stay inside the
    // allocation its base pointer points into, as the interpreter requires.
    // The runtime's shadow table (x28 + 2^30 slots) gives that allocation's
    // start (0: none), its header slot just before the start its length.
    // Before `add x9, base, idx` overwrites a base held in x9: x16 = start,
    // x17 = one past the end. Only x15-x17 are used: scratch the allocator
    // never hands out, and nothing between the two halves touches them.
    void boundsStart(const std::string& base) {
        ins("mov x15, #0x40000000");
        ins("add x15, x15, " + base);
        ins("ldr x16, [x28, x15, lsl #3]");
        cbz("x16", trapLabel(TRAP_BOUNDS));
        ins("sub x17, x16, #1");
        ins("ldr x17, [x28, x17, lsl #3]");
        ins("add x17, x16, x17");
    }
    // After it: the slot x9 must lie in [x16, x17). Signed, so a negative index traps too.
    void boundsEnd() {
        ins("cmp x9, x16");
        bcond("lt", trapLabel(TRAP_BOUNDS));
        ins("cmp x9, x17");
        bcond("ge", trapLabel(TRAP_BOUNDS));
    }

    std::string trapLabel(int code) {
        bool seen = false;
        for (int c : trapsUsed_) seen |= (c == code);
        if (!seen) trapsUsed_.push_back(code);
        return "Ltrap" + fnTag_ + "_" + std::to_string(code);
    }
    std::string label(const std::string& n) { return "L" + fnTag_ + "_" + sanitize(n); }

    // Sets w-flag-style truthiness of operand o into x (1 if nonzero / != 0.0).
    void truthy(const std::string& x, const Operand& o) {
        if (isF(o) || o.kind == OperandKind::FLOAT_CONST) ins("fcmp " + srcD("d0", o) + ", #0.0");
        else ins("cmp " + srcX("x9", o) + ", #0");
        ins("cset " + x + ", ne");
    }

    static bool isCompare(Op op) {
        return op == Op::LT || op == Op::LE || op == Op::GT || op == Op::GE || op == Op::EQ || op == Op::NE;
    }

    // Emits the flag-setting compare for a comparison quad and returns the
    // condition code under which it is true.
    std::string compare(const Quad& q) {
        if (isF(q.arg1) || isF(q.arg2)) {
            std::string a = srcD("d0", q.arg1);
            std::string b = srcD("d1", q.arg2);
            ins("fcmp " + a + ", " + b);
            // Chosen so an unordered (NaN) compare is false, except !=, as in C.
            return q.op == Op::LT ? "mi" : q.op == Op::LE ? "ls" : q.op == Op::GT ? "gt"
                 : q.op == Op::GE ? "ge" : q.op == Op::EQ ? "eq" : "ne";
        }
        std::string a = srcX("x9", q.arg1);
        if (!naive_ && q.arg2.kind == OperandKind::INT_CONST && q.arg2.ival >= 0 && q.arg2.ival < 4096) {
            ins("cmp " + a + ", #" + std::to_string(q.arg2.ival));   // 7.1
        } else {
            std::string b = srcX("x10", q.arg2);
            ins("cmp " + a + ", " + b);
        }
        bool uns = q.ty == IntTy::U8 || q.ty == IntTy::U16 || q.ty == IntTy::U32 || q.ty == IntTy::U64;
        switch (q.op) {
            case Op::LT: return uns ? "lo" : "lt";
            case Op::LE: return uns ? "ls" : "le";
            case Op::GT: return uns ? "hi" : "gt";
            case Op::GE: return uns ? "hs" : "ge";
            case Op::EQ: return "eq";
            default:     return "ne";
        }
    }

    void binary(const Quad& q) {
        if (q.op == Op::AND || q.op == Op::OR) {
            truthy("x10", q.arg1);
            truthy("x11", q.arg2);
            std::string d = dstX("x9", q.result);
            ins(std::string(q.op == Op::AND ? "and " : "orr ") + d + ", x10, x11");
            storeX(d, q.result);
            return;
        }
        if (isCompare(q.op)) {
            std::string cc = compare(q);
            std::string d = dstX("x9", q.result);
            ins("cset " + d + ", " + cc);
            storeX(d, q.result);
            return;
        }
        bool fl = (isF(q.arg1) || isF(q.arg2)) &&
                  (q.op == Op::ADD || q.op == Op::SUB || q.op == Op::MUL || q.op == Op::DIV);
        if (fl) {
            std::string a = srcD("d0", q.arg1);
            std::string b = srcD("d1", q.arg2);
            if (q.op == Op::DIV) { ins("fcmp " + b + ", #0.0"); bcond("eq", trapLabel(TRAP_DIV)); }
            const char* m = q.op == Op::ADD ? "fadd " : q.op == Op::SUB ? "fsub " : q.op == Op::MUL ? "fmul " : "fdiv ";
            std::string d = dstD("d0", q.result);
            ins(m + d + ", " + a + ", " + b);
            storeD(d, q.result);
            return;
        }
        bool uns = q.ty == IntTy::U8 || q.ty == IntTy::U16 || q.ty == IntTy::U32 || q.ty == IntTy::U64;
        // 7.1: add/sub take a 12-bit unsigned immediate; a small negative
        // constant is the opposite instruction with its magnitude.
        if (!naive_ && (q.op == Op::ADD || q.op == Op::SUB) && q.arg2.kind == OperandKind::INT_CONST &&
            q.arg2.ival > -4096 && q.arg2.ival < 4096) {
            std::string a = srcX("x9", q.arg1);
            std::string d = dstX("x9", q.result);
            bool add = (q.op == Op::ADD) == (q.arg2.ival >= 0);
            long long mag = q.arg2.ival < 0 ? -q.arg2.ival : q.arg2.ival;
            ins(std::string(add ? "add " : "sub ") + d + ", " + a + ", #" + std::to_string(mag));
            wrap(d, q.ty);
            storeX(d, q.result);
            return;
        }
        if (int k = naive_ ? 0 : log2Divisor(q)) { divPow2(q, k, uns); return; }
        // A shift by a constant count is one immediate shift (Phase 13; a
        // count in range cannot trap, so it needs no check). Tree tiling's
        // one-node tiles also turn a multiplication by 2^k into one.
        if (!naive_ && !isF(q.arg1) && !isF(q.arg2) &&
            (((q.op == Op::SHL || q.op == Op::SHR) && constShift(q)) ||
             (tiling_ && q.op == Op::MUL && powerOfTwo(q.arg2)))) {
            int k = q.op == Op::MUL ? powerOfTwo(q.arg2) : static_cast<int>(q.arg2.ival);
            std::string a = srcX("x9", q.arg1);
            std::string d = dstX("x9", q.result);
            const char* m = q.op == Op::SHR ? (uns ? "lsr " : "asr ") : "lsl ";
            ins(m + d + ", " + a + ", #" + std::to_string(k));
            wrap(d, q.ty);
            storeX(d, q.result);
            if (tiling_) ++plan_.counts["shift-imm"];
            return;
        }
        std::string a = srcX("x9", q.arg1);
        std::string b = srcX("x10", q.arg2);
        std::string d = dstX("x9", q.result);
        switch (q.op) {
            case Op::ADD: ins("add " + d + ", " + a + ", " + b); break;
            case Op::SUB: ins("sub " + d + ", " + a + ", " + b); break;
            case Op::MUL: ins("mul " + d + ", " + a + ", " + b); break;
            case Op::DIV:
            case Op::MOD:
                // A nonzero constant divisor cannot trap, so it is not tested.
                if (naive_ || q.arg2.kind != OperandKind::INT_CONST || q.arg2.ival == 0)
                    cbz(b, trapLabel(q.op == Op::DIV ? TRAP_DIV : TRAP_MOD));
                // AArch64 sdiv already gives INT64_MIN / -1 = INT64_MIN, which is
                // what int_semantics.h computes as 0 - a.
                if (q.op == Op::DIV) ins(std::string(uns ? "udiv " : "sdiv ") + d + ", " + a + ", " + b);
                else {
                    ins(std::string(uns ? "udiv" : "sdiv") + " x11, " + a + ", " + b);
                    ins("msub " + d + ", x11, " + b + ", " + a);
                }
                break;
            case Op::BITAND: ins("and " + d + ", " + a + ", " + b); break;
            case Op::BITOR:  ins("orr " + d + ", " + a + ", " + b); break;
            case Op::BITXOR: ins("eor " + d + ", " + a + ", " + b); break;
            case Op::SHL:
            case Op::SHR: {
                int bits = (q.ty == IntTy::I8 || q.ty == IntTy::U8) ? 8
                         : (q.ty == IntTy::I16 || q.ty == IntTy::U16) ? 16
                         : (q.ty == IntTy::I32 || q.ty == IntTy::U32) ? 32 : 64;
                bool constOk = !naive_ && q.arg2.kind == OperandKind::INT_CONST && q.arg2.ival >= 0 && q.arg2.ival < bits;
                if (!constOk) {
                    movImm("x11", bits);
                    ins("cmp " + b + ", x11");
                    bcond("hs", trapLabel(TRAP_SHIFT));   // unsigned compare: negative counts trap too
                }
                ins(std::string(q.op == Op::SHL ? "lsl " : uns ? "lsr " : "asr ") + d + ", " + a + ", " + b);
                break;
            }
            default: throw std::runtime_error("internal error: unexpected binary opcode");
        }
        wrap(d, q.ty);
        storeX(d, q.result);
    }

    // 8.6: k if q divides (or takes the remainder) by a constant 2^k, else 0.
    // A positive long long power of two is at most 2^62, so k is 1..62.
    static int log2Divisor(const Quad& q) {
        if ((q.op != Op::DIV && q.op != Op::MOD) || q.arg2.kind != OperandKind::INT_CONST) return 0;
        long long v = q.arg2.ival;
        if (v < 2 || (v & (v - 1)) != 0) return 0;
        int k = 0;
        while ((1LL << k) != v) ++k;
        return k;
    }

    // Unsigned: a shift or a mask. Signed: C truncates toward zero, so a
    // negative dividend needs 2^k - 1 added before the arithmetic shift.
    // (a >> 63) shifted logically right by 64 - k is exactly that bias for
    // a < 0 and 0 otherwise, so this equals sdiv for every 64-bit a, which
    // is what the interpreter's a / b computes before wrapping.
    void divPow2(const Quad& q, int k, bool uns) {
        std::string a = srcX("x9", q.arg1);
        std::string d = dstX("x9", q.result);
        std::string K = std::to_string(k);
        if (uns) {
            if (q.op == Op::DIV) ins("lsr " + d + ", " + a + ", #" + K);
            else ins("and " + d + ", " + a + ", #" + std::to_string((1LL << k) - 1));
        } else {
            ins("asr x11, " + a + ", #63");
            ins("add x11, " + a + ", x11, lsr #" + std::to_string(64 - k));
            ins("asr " + (q.op == Op::DIV ? d : std::string("x11")) + ", x11, #" + K);
            if (q.op == Op::MOD) ins("sub " + d + ", " + a + ", x11, lsl #" + K);   // a - (a / 2^k) * 2^k
        }
        wrap(d, q.ty);
        storeX(d, q.result);
    }

    // 8.7: `t = a * b` whose only read is the ADD or SUB right after it
    // becomes one madd/msub. Integers only: a fused fmadd rounds once where
    // the interpreter rounds twice, so its output would differ. Equal types
    // only, so that the one wrap at the end equals the two it replaces (the
    // low bits of a sum depend only on the low bits of its operands).
    bool fuseMulAdd(const Quad& m, const Quad* n, const std::unordered_map<std::string, int>& reads) {
        if (naive_ || !n || m.op != Op::MUL || m.result.kind != OperandKind::TEMPORARY) return false;
        if ((n->op != Op::ADD && n->op != Op::SUB) || n->ty != m.ty) return false;
        auto r = reads.find(m.result.name);
        if (r == reads.end() || r->second != 1) return false;
        auto isT = [&](const Operand& o) { return o.kind == OperandKind::TEMPORARY && o.name == m.result.name; };
        const Operand* c;
        if (isT(n->arg2)) c = &n->arg1;                               // c + t, c - t
        else if (isT(n->arg1) && n->op == Op::ADD) c = &n->arg2;      // t + c
        else return false;
        for (const Operand* o : {&m.arg1, &m.arg2, &m.result, c})
            if (isF(*o)) return false;   // isF is also true of a float constant
        std::string a = srcX("x9", m.arg1);
        std::string b = srcX("x10", m.arg2);
        std::string cr = srcX("x11", *c);
        std::string d = dstX("x9", n->result);
        ins(std::string(n->op == Op::ADD ? "madd " : "msub ") + d + ", " + a + ", " + b + ", " + cr);
        wrap(d, n->ty);
        storeX(d, n->result);
        return true;
    }

    // ---- calls ----
    //
    // PARAM quads queue arguments; the matching CALL takes the last argc of
    // them. The queue depth at each quad is fixed by the code's shape, so it
    // is computed here once and each queued argument gets its own frame slot.
    struct Pending { std::vector<int> depthAt; int maxDepth = 0; };

    Pending pendingDepths(const std::vector<Quad>& code) {
        Pending p;
        p.depthAt.assign(code.size(), 0);
        std::unordered_map<std::string, int> atLabel;
        int d = 0;
        bool live = true;
        auto meet = [&](const std::string& lbl, int depth) {
            auto it = atLabel.find(lbl);
            if (it == atLabel.end()) atLabel[lbl] = depth;
            else if (it->second != depth)
                throw std::runtime_error("unsupported IR: argument queue depth differs at label " + lbl);
        };
        // Labels can be jumped to backwards, so pre-scan forward jumps' depths
        // in a first pass and check them in the second.
        for (int pass = 0; pass < 2; ++pass) {
            d = 0; live = true;
            for (size_t i = 0; i < code.size(); ++i) {
                const Quad& q = code[i];
                if (q.op == Op::LABEL) {
                    auto it = atLabel.find(q.result.name);
                    if (live) meet(q.result.name, d);
                    else d = it == atLabel.end() ? 0 : it->second;
                    live = true;
                }
                p.depthAt[i] = d;
                if (!live) continue;
                switch (q.op) {
                    case Op::PARAM: if (direct_.callOf[i] < 0) ++d; break;   // a direct argument is never queued
                    case Op::CALL: d -= static_cast<int>(q.arg2.ival) - directCount(i); if (d < 0) throw std::runtime_error("unsupported IR: call with too few queued arguments"); break;
                    case Op::GOTO: meet(q.result.name, d); live = false; break;
                    case Op::IF_FALSE: meet(q.result.name, d); break;
                    case Op::RET: live = false; break;
                    default: break;
                }
                if (d > p.maxDepth) p.maxDepth = d;
            }
        }
        return p;
    }

    std::vector<ValKind> paramKinds(const IRFunction& f) const {
        const Kinds& m = env_.locals.at(f.name);
        std::vector<ValKind> r;
        for (const auto& p : f.params) {
            auto it = m.find(p);
            r.push_back(it == m.end() ? ValKind::INT : it->second);
        }
        return r;
    }

    int pendingOff(int k) const { return outArea_ + 8 * (nLocals_ + k); }

    // The arguments of the CALL at quad `at`, each read either from its PARAM's
    // operand (13.2, direct_) or from its queued slot: those come last on the
    // queue, in argument order.
    struct ArgSource { const Operand* direct = nullptr; int slot = -1; };
    std::vector<ArgSource> argSources(const std::vector<Quad>& code, size_t at, int depth) const {
        int argc = static_cast<int>(code[at].arg2.ival);
        std::vector<ArgSource> r(static_cast<size_t>(std::max(argc, 0)));
        int slot = depth - (argc - directCount(at));   // this call's first queued argument
        for (size_t k = 0; k < r.size(); ++k) {
            int p = direct_.params[at].empty() ? -1 : direct_.params[at][k];
            if (p >= 0) r[k].direct = &code[static_cast<size_t>(p)].arg1;
            else r[k].slot = slot++;
        }
        return r;
    }

    // AAPCS64: the first eight integer and pointer arguments in x0-x7, the
    // first eight doubles in d0-d7, the rest on the stack in order. Nothing
    // read here lives in an argument register (the allocator's pools leave
    // x0-x7 and d0-d7 out, and the only scratch used is x9, x15-x17 and d16),
    // so placing one argument never overwrites another already placed.
    void callUser(const Quad& q, const IRFunction& callee, const std::vector<ArgSource>& args) {
        std::vector<ValKind> pk = paramKinds(callee);
        int ngr = 0, nfr = 0, nstack = 0;
        for (size_t i = 0; i < pk.size(); ++i) {
            bool fl = pk[i] == ValKind::FLOAT;
            std::string reg;   // its argument register, or "" for the stack
            if (fl && nfr < 8) reg = "d" + std::to_string(nfr++);
            else if (!fl && ngr < 8) reg = "x" + std::to_string(ngr++);
            std::string v = !reg.empty() ? reg : fl ? "d16" : "x9";   // where the value is built
            if (i >= args.size()) {   // called with fewer arguments than parameters: 0, as the interpreter does
                ins(fl ? "movi " + v + ", #0" : "mov " + v + ", #0");
            } else if (const Operand* a = args[i].direct) {
                bool srcF = isF(*a);
                if (fl && srcF)  moveBits(v, srcD(v, *a));
                else if (fl)     ins("scvtf " + v + ", " + srcX("x9", *a));
                else if (srcF)   ins("fcvtzs " + v + ", " + srcD("d16", *a));
                else             moveBits(v, srcX(v, *a));
            } else {
                int s = args[i].slot;
                bool srcF = pendingKinds_[static_cast<size_t>(s)] == ValKind::FLOAT;
                std::string m = spMem(pendingOff(s));
                if (fl == srcF) ins("ldr " + v + ", " + m);
                else if (fl)  { ins("ldr x9, " + m); ins("scvtf " + v + ", x9"); }
                else          { ins("ldr d16, " + m); ins("fcvtzs " + v + ", d16"); }
            }
            if (reg.empty()) ins("str " + v + ", [sp, #" + std::to_string(8 * nstack++) + "]");
        }
        ins("bl _mc_" + callee.name);
        if (!q.result.isNone()) {
            if (callee.returnsFloat) storeD("d0", q.result);
            else storeX("x0", q.result);
        }
    }

    // Library calls go to the runtime as (bits, kind) pairs in the outgoing area.
    void callBuiltin(const Quad& q, const std::vector<ArgSource>& args) {
        int argc = static_cast<int>(q.arg2.ival);
        for (int i = 0; i < argc; ++i) {
            const ArgSource& a = args[static_cast<size_t>(i)];
            ValKind k;
            if (a.direct) {
                ins("str " + srcBits("x9", *a.direct) + ", [sp, #" + std::to_string(16 * i) + "]");
                k = kindOf(*a.direct);
            } else {
                ins("ldr x9, " + spMem(pendingOff(a.slot)));
                ins("str x9, [sp, #" + std::to_string(16 * i) + "]");
                k = pendingKinds_[static_cast<size_t>(a.slot)];
            }
            movImm("x9", static_cast<long long>(k));
            ins("str x9, [sp, #" + std::to_string(16 * i + 8) + "]");
        }
        int s = stringIndex(q.arg1.name);
        ins("adrp x0, Lstr" + std::to_string(s) + "@PAGE");
        ins("add x0, x0, Lstr" + std::to_string(s) + "@PAGEOFF");
        ins("mov x1, sp");
        movImm("x2", argc);
        movImm("x3", q.result.isNone() ? 0 : static_cast<long long>(kindOf(q.result)));
        ins("bl _minic_rt_call");
        if (!q.result.isNone()) strHome("x0", q.result);   // already in the result's kind
    }

    std::vector<ValKind> pendingKinds_;   // kind of each queued argument, by depth
    // 13.2: which PARAMs their CALL reads directly (directArgs). The naive
    // and Dragon generators keep every argument queued: naive is one quad at
    // a time on purpose, and Dragon's cache is its own register model.
    DirectArgs direct_;
    bool readsArgsAtCall() const { return !naive_ && !dragon_; }
    int directCount(size_t call) const {
        int n = 0;
        for (int p : direct_.params[call]) n += p >= 0;
        return n;
    }

    // Kinds of queued arguments are fixed by position like their depth, so
    // one linear walk (with the same label meeting as pendingDepths) suffices.
    std::vector<std::vector<ValKind>> pendingKindsAt(const std::vector<Quad>& code, const Pending& p) {
        std::vector<std::vector<ValKind>> r(code.size());
        std::unordered_map<std::string, std::vector<ValKind>> atLabel;
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<ValKind> st;
            bool live = true;
            for (size_t i = 0; i < code.size(); ++i) {
                const Quad& q = code[i];
                if (q.op == Op::LABEL) {
                    if (live) atLabel[q.result.name] = st;
                    else { auto it = atLabel.find(q.result.name); st = it == atLabel.end() ? std::vector<ValKind>{} : it->second; }
                    live = true;
                }
                r[i] = st;
                if (!live) continue;
                if (q.op == Op::PARAM) { if (direct_.callOf[i] < 0) st.push_back(kindOf(q.arg1)); }
                else if (q.op == Op::CALL) st.resize(st.size() - static_cast<size_t>(q.arg2.ival - directCount(i)));
                else if (q.op == Op::GOTO) { atLabel[q.result.name] = st; live = false; }
                else if (q.op == Op::IF_FALSE) atLabel[q.result.name] = st;
                else if (q.op == Op::RET) live = false;
            }
        }
        (void)p;
        return r;
    }

    // ---- one function ----

    // 7.3: `str R, [sp, #n]` directly followed by `ldr R2, [sp, #n]` reloads
    // what is already in a register. No label sits between them (a label is
    // its own line), so nothing can jump in and the reload is a plain move.
    static std::string peephole(const std::string& text) {
        std::vector<std::string> in, out;
        std::istringstream ss(text);
        for (std::string line; std::getline(ss, line);) in.push_back(line);
        for (const std::string& line : in) {
            // A `// line N` marker (9.2) is not an instruction: look past it to the store.
            size_t j = out.size();
            while (j > 0 && out[j - 1].rfind("//", 0) == 0) --j;
            if (j > 0 && line.rfind("  ldr ", 0) == 0 && out[j - 1].rfind("  str ", 0) == 0) {
                const std::string& st = out[j - 1];
                size_t c1 = st.find(", "), c2 = line.find(", ");
                std::string sreg = st.substr(6, c1 - 6), smem = st.substr(c1 + 2);
                std::string lreg = line.substr(6, c2 - 6), lmem = line.substr(c2 + 2);
                if (smem == lmem && smem.rfind("[sp, #", 0) == 0) {
                    if (lreg == sreg) continue;
                    bool sx = sreg[0] == 'x', lx = lreg[0] == 'x';
                    out.push_back(std::string(sx && lx ? "  mov " : "  fmov ") + lreg + ", " + sreg);
                    continue;
                }
            }
            out.push_back(line);
        }
        std::string r;
        for (const auto& l : out) r += l + "\n";
        return r;
    }

    // Emits once with short branches; if the function came out bigger than
    // a short branch can span (counting every line as a 4-byte instruction,
    // which over-counts), emits it again with far branches.
    void emitFunction(const std::string& sym, const IRFunction* fn, const std::vector<Quad>& code,
                      const std::string& kindKey) {
        std::ostringstream whole;
        whole.swap(out_);
        far_ = false;
        emitFunctionOnce(sym, fn, code, kindKey);
        std::string text = naive_ ? out_.str() : peephole(out_.str());
        size_t lines = static_cast<size_t>(std::count(text.begin(), text.end(), '\n'));
        if (lines * 4 > (1u << 20) - 4096) {
            out_.str("");
            far_ = true;
            emitFunctionOnce(sym, fn, code, kindKey);
            text = naive_ ? out_.str() : peephole(out_.str());
        }
        out_.swap(whole);
        out_ << text;
    }

    void emitFunctionOnce(const std::string& sym, const IRFunction* fn, const std::vector<Quad>& code,
                          const std::string& kindKey) {
        kinds_ = &env_.locals[kindKey];
        fnTag_ = std::to_string(static_cast<int>(slotTagCounter_++));
        forgetCache();
        pinned_.clear();
        lastUse_.clear();
        curQuad_ = nullptr;
        dragonLoads_ = dragonStores_ = 0;
        trapsUsed_.clear();
        // 7.2 and 8.7 need every name's read count; tree tiling plans its
        // tiles before register allocation, which must see where a tile
        // moved a computation (allocate extends those inputs' intervals).
        std::unordered_map<std::string, int> reads;
        for (const Quad& q : code) {
            for (const Operand* o : {&q.arg1, &q.arg2})
                if (o->kind == OperandKind::TEMPORARY || o->kind == OperandKind::VARIABLE) ++reads[o->name];
            if ((q.op == Op::STORE_INDEX || q.op == Op::COPY_BLOCK) && !q.result.isNone()) ++reads[q.result.name];
        }
        if (tiling_) planTiles(code, reads);
        if (readsArgsAtCall()) direct_ = directArgs(code);
        else { direct_ = DirectArgs(); direct_.callOf.assign(code.size(), -1); direct_.params.resize(code.size()); }
        if (fn) allocate(*fn);
        else { IRFunction g; g.name = sym; g.code = code; allocate(g); }
        if (allocOut_) {
            FunctionAllocation fa;
            fa.function = fn ? fn->name : "<globals>";
            fa.method = dragon_ ? "dragon" : regalloc_;
            fa.quads = static_cast<int>(code.size());
            for (const LiveInterval& iv : lastIntervals_) {
                auto r = regOf_.find(iv.name);
                fa.intervals.push_back({iv.name, iv.start, iv.end, iv.crossesCall, r == regOf_.end() ? "" : r->second});
            }
            // A function emitted twice (the far-branch retry) replaces its first record.
            auto same = std::find_if(allocOut_->begin(), allocOut_->end(),
                                     [&](const FunctionAllocation& x) { return x.function == fa.function; });
            if (same != allocOut_->end()) *same = std::move(fa);
            else allocOut_->push_back(std::move(fa));
        }
        // Only names left in memory get a frame slot, so a register name that
        // reaches mem() by mistake fails loudly ("no frame slot").
        slotOf_.clear();
        auto addLocal = [&](const Operand& o) {
            if (isLocalName(o) && !regOf_.count(o.name) && !slotOf_.count(o.name)) {
                int i = static_cast<int>(slotOf_.size());
                slotOf_[o.name] = i;
            }
        };
        if (fn) for (const auto& p : fn->params) { Operand o; o.kind = OperandKind::VARIABLE; o.name = p; addLocal(o); }
        for (const Quad& q : code) { addLocal(q.arg1); addLocal(q.arg2); addLocal(q.result); }
        nLocals_ = static_cast<int>(slotOf_.size());

        Pending pend = pendingDepths(code);
        auto kindsAt = pendingKindsAt(code, pend);

        outArea_ = 0;
        for (const Quad& q : code) {
            if (q.op != Op::CALL) continue;
            int argc = static_cast<int>(q.arg2.ival);
            auto it = userFns_.find(q.arg1.name);
            int need = 16 * argc;   // a library call's (bits, kind) pairs
            if (it != userFns_.end()) {   // only arguments past x7 / d7 go on the stack
                int ni = 0, nf = 0;
                for (ValKind k : paramKinds(*it->second)) ++(k == ValKind::FLOAT ? nf : ni);
                need = 8 * (std::max(0, ni - 8) + std::max(0, nf - 8));
            }
            if (need > outArea_) outArea_ = need;
        }
        outArea_ = (outArea_ + 15) & ~15;
        bool releases = fn && releasing_.count(fn->name);
        markOff_ = releases ? outArea_ + 8 * (nLocals_ + pend.maxDepth) : -1;
        frame_ = (outArea_ + 8 * (nLocals_ + pend.maxDepth + (releases ? 1 : 0)) + 15) & ~15;

        if (dragon_) {
            out_ << "\n// " << sym << ": " << nIntervals_ << " names in memory, cached per basic block in "
                 << dragonX_.size() + dragonD_.size() << " registers (Dragon book descriptors)";
        } else {
            out_ << "\n// " << sym << ": " << nIntervals_ << " names, " << regOf_.size() << " in registers, "
                 << nSpilled_ << " spilled";
            if (regalloc_ == "graph") out_ << " (graph colouring, " << interferenceEdges_ << " interference edges)";
            else if (regalloc_ != "linear") out_ << " (" << regalloc_ << ")";
        }
        out_ << "\n";
        out_ << ".globl " << sym << "\n" << sym << ":\n";
        ins("stp x29, x30, [sp, #-16]!");
        ins("mov x29, sp");
        for (const auto& g : saveGroups())
            ins(g.size() == 2 ? "stp " + g[0] + ", " + g[1] + ", [sp, #-16]!" : "str " + g[0] + ", [sp, #-16]!");
        if (frame_ > 0) {
            if (frame_ < 4096) ins("sub sp, sp, #" + std::to_string(frame_));
            else { movImm("x16", frame_); ins("sub sp, sp, x16"); }
        }
        if (markOff_ >= 0) {   // 10.2: x0-x7 / d0-d7 still hold the arguments
            out_ << "// 10.2: nothing this call allocates escapes, so the arena top is restored at return\n";
            ins("adrp x16, _minic_top@PAGE");
            ins("ldr x9, [x16, _minic_top@PAGEOFF]");
            ins("str x9, " + spMem(markOff_));
        }
        // Zeroed frame: the interpreter reads a never-written name as 0. Queued
        // arguments need no zero: a CALL reads only slots its own PARAMs wrote
        // on the path taken (pendingDepths checks every path agrees).
        int zslots = nLocals_;
        if (zslots > 0) {
            if (outArea_ < 4096) ins("add x9, sp, #" + std::to_string(outArea_));
            else { movImm("x9", outArea_); ins("add x9, sp, x9"); }
            movImm("x10", zslots);
            out_ << "Lz" << fnTag_ << ":\n";
            ins("str xzr, [x9], #8");
            ins("subs x10, x10, #1");
            ins("b.ne Lz" + fnTag_);
        }
        if (fn) {
            std::vector<ValKind> pk = paramKinds(*fn);
            int ngr = 0, nfr = 0, nstack = 0;
            for (size_t i = 0; i < fn->params.size(); ++i) {
                Operand o; o.kind = OperandKind::VARIABLE; o.name = fn->params[i];
                bool fl = pk[i] == ValKind::FLOAT;
                // The Dragon generator starts with every name in memory.
                auto param = [&](const std::string& r) { if (dragon_) ins("str " + r + ", " + mem(o)); else strHome(r, o); };
                if (fl && nfr < 8)       param("d" + std::to_string(nfr++));
                else if (!fl && ngr < 8) param("x" + std::to_string(ngr++));
                else {
                    ins("ldr x9, [x29, #" + std::to_string(16 + 8 * nstack++) + "]");
                    param("x9");
                }
            }
        }
        for (const auto& r : entryZero_) ins(r[0] == 'x' ? "mov " + r + ", #0" : "movi " + r + ", #0");

        // 7.2: a comparison whose only use is the IF_FALSE right after it
        // becomes compare-and-branch; the 0/1 value is never materialised.
        bool retFloat = fn && fn->returnsFloat;
        std::string retLabel = "Lret" + fnTag_;
        int lastLine = 0;
        std::string fresh;                         // the array the last ALLOC_ARRAY made, while untouched
        std::unordered_set<long long> freshStored;   // its indices stored since
        for (size_t i = 0; i < code.size(); ++i) {
            const Quad& q = code[i];
            // 9.2: which source line the next instructions come from, for the app's Assembly view.
            if (q.srcLine > 0 && q.srcLine != lastLine) {
                out_ << "// line " << q.srcLine << "\n";
                lastLine = q.srcLine;
            }
            pendingKinds_ = kindsAt[i];
            int depth = pend.depthAt[i];
            if (dragon_) { pinned_.clear(); curQuad_ = &q; curPos_ = static_cast<int>(i); }
            // A fresh array is already zero: the arena is new mmap memory and
            // storage is never reused. So the zero-fill stores IRGen emits right
            // after an ALLOC_ARRAY are skipped. Without this, one global
            // `int a[25600];` was 25,600 stores and 230,000 instructions, and
            // matmul_160 took 15 s to assemble. Any other quad (a label too)
            // ends the run, so nothing can have written the array meanwhile.
            if (q.op == Op::STORE_INDEX && !fresh.empty() && q.result.name == fresh &&
                q.arg1.kind == OperandKind::INT_CONST) {
                bool zero = (q.arg2.kind == OperandKind::INT_CONST && q.arg2.ival == 0) ||
                            (q.arg2.kind == OperandKind::FLOAT_CONST && q.arg2.fval == 0.0 && !std::signbit(q.arg2.fval));
                if (zero && !freshStored.count(q.arg1.ival)) continue;
                freshStored.insert(q.arg1.ival);
            } else if (q.op != Op::ALLOC_ARRAY) {
                fresh.clear();
            }
            if (!naive_ && isCompare(q.op) && q.result.kind == OperandKind::TEMPORARY && i + 1 < code.size() &&
                code[i + 1].op == Op::IF_FALSE && code[i + 1].arg1.kind == OperandKind::TEMPORARY &&
                code[i + 1].arg1.name == q.result.name && reads[q.result.name] == 1) {
                std::string cc = compare(q);
                if (dragon_) flushCache(static_cast<int>(i) + 1);   // a block end: stores leave the flags alone
                bcond(invert(cc), label(code[i + 1].result.name));
                ++i;
                continue;
            }
            if (tiling_) {
                if (plan_.absorbed[i]) continue;   // emitted inside its parent's tile
                if (plan_.tile[i]) { emitTile(q, code[static_cast<size_t>(plan_.child[i])], plan_.tile[i]); continue; }
            } else if (fuseMulAdd(q, i + 1 < code.size() ? &code[i + 1] : nullptr, reads)) { ++i; continue; }
            switch (q.op) {
                case Op::LABEL:
                    if (dragon_) flushCache(static_cast<int>(i));   // a block starts: other paths left everything in memory
                    out_ << label(q.result.name) << ":\n";
                    break;
                case Op::GOTO:
                    if (dragon_) flushCache(static_cast<int>(i));
                    ins("b " + label(q.result.name));
                    break;
                case Op::IF_FALSE:
                    if (isF(q.arg1) || q.arg1.kind == OperandKind::FLOAT_CONST) {
                        ins("fcmp " + srcD("d0", q.arg1) + ", #0.0");
                        if (dragon_) flushCache(static_cast<int>(i));
                        bcond("eq", label(q.result.name));
                    } else {
                        std::string c = srcX("x9", q.arg1);
                        if (dragon_) flushCache(static_cast<int>(i));
                        cbz(c, label(q.result.name));
                    }
                    break;
                case Op::NOP: break;
                case Op::COPY:
                    if (isF(q.result)) {
                        std::string d = dstD("d0", q.result);
                        loadD(d, q.arg1);
                        storeD(d, q.result);
                    } else if (isF(q.arg1)) {
                        std::string d = dstX("x9", q.result);
                        loadX(d, q.arg1);
                        storeX(d, q.result);
                    } else if (const std::string* h = naive_ ? nullptr : homeReg(q.arg1)) {
                        strHome(*h, q.result);
                    } else {
                        std::string d = dstX("x9", q.result);
                        loadBits(d, q.arg1);
                        strHome(d, q.result);
                    }
                    break;
                case Op::NEG:
                    if (isF(q.arg1)) {
                        std::string a = srcD("d0", q.arg1);
                        std::string d = dstD("d0", q.result);
                        ins("fneg " + d + ", " + a);
                        storeD(d, q.result);
                    } else {
                        std::string a = srcX("x9", q.arg1);
                        std::string d = dstX("x9", q.result);
                        ins("neg " + d + ", " + a);
                        wrap(d, q.ty);
                        storeX(d, q.result);
                    }
                    break;
                case Op::NOT: {
                    std::string d = dstX("x9", q.result);
                    truthy(d, q.arg1);
                    ins("eor " + d + ", " + d + ", #1");
                    storeX(d, q.result);
                    break;
                }
                case Op::BITNOT: {
                    std::string a = srcX("x9", q.arg1);
                    std::string d = dstX("x9", q.result);
                    ins("mvn " + d + ", " + a);
                    wrap(d, q.ty);
                    storeX(d, q.result);
                    break;
                }
                case Op::TO_INT: {
                    std::string d = dstX("x9", q.result);
                    loadX(d, q.arg1);   // truncates a double, like static_cast<long long>
                    wrap(d, q.ty);
                    storeX(d, q.result);
                    break;
                }
                case Op::TO_FLOAT: {
                    std::string d = dstD("d0", q.result);
                    loadD(d, q.arg1);
                    storeD(d, q.result);
                    break;
                }
                case Op::ALLOC_ARRAY:
                    loadX("x0", q.arg1);
                    ins("bl _minic_rt_alloc");
                    strHome("x0", q.result);
                    fresh = q.result.name;
                    freshStored.clear();
                    break;
                case Op::LOAD_INDEX: {
                    std::string base = srcX("x9", q.arg1);
                    cbz(base, trapLabel(TRAP_NULL));
                    std::string idx = srcX("x10", q.arg2);
                    if (checks_) boundsStart(base);
                    ins("add x9, " + base + ", " + idx);
                    if (checks_) boundsEnd();
                    const std::string* h = naive_ ? nullptr : homeReg(q.result);   // the bits, in whatever kind they are
                    std::string d = dragon_ && isLocalName(q.result) ? dragonReg(q.result, false) : h ? *h : "x11";
                    ins("ldr " + d + ", [x28, x9, lsl #3]");
                    strHome(d, q.result);
                    break;
                }
                case Op::STORE_INDEX: {
                    std::string base = srcX("x9", q.result);
                    cbz(base, trapLabel(TRAP_NULL));
                    std::string idx = srcX("x10", q.arg1);
                    if (checks_) boundsStart(base);
                    ins("add x9, " + base + ", " + idx);
                    if (checks_) boundsEnd();   // before srcBits, which may reuse x16/x17 for a global
                    std::string v = srcBits("x11", q.arg2);
                    ins("str " + v + ", [x28, x9, lsl #3]");
                    break;
                }
                case Op::COPY_BLOCK:
                    loadX("x0", q.result);
                    loadX("x1", q.arg1);
                    loadX("x2", q.arg2);
                    ins("bl _minic_rt_copyblock");
                    break;
                case Op::PARAM: {
                    if (direct_.callOf[i] >= 0) break;   // 13.2: its CALL reads the operand itself
                    std::string v = srcBits("x9", q.arg1);
                    std::string slot = spMem(pendingOff(depth));
                    ins("str " + v + ", " + slot);
                    break;
                }
                case Op::CALL: {
                    std::vector<ArgSource> args = argSources(code, i, depth);
                    auto it = userFns_.find(q.arg1.name);
                    if (it != userFns_.end()) callUser(q, *it->second, args);
                    else callBuiltin(q, args);
                    break;
                }
                case Op::RET:
                    if (!q.arg1.isNone()) {
                        if (retFloat) loadD("d0", q.arg1);
                        else loadX("x0", q.arg1);
                    } else if (retFloat) {
                        ins("movi d0, #0");
                    } else {
                        ins("mov x0, #0");
                    }
                    if (dragon_) forgetCache();   // every local dies here
                    ins("b " + retLabel);
                    break;
                default: binary(q); break;
            }
        }
        // Falling off the end returns 0, as the interpreter does.
        if (retFloat) ins("movi d0, #0"); else ins("mov x0, #0");
        out_ << retLabel << ":\n";
        if (markOff_ >= 0) {   // x0 / d0 hold the return value; only x9, x16, x17 are touched
            ins("ldr x9, " + spMem(markOff_));
            ins("adrp x16, _minic_top@PAGE");
            ins("str x9, [x16, _minic_top@PAGEOFF]");
        }
        std::vector<std::vector<std::string>> groups = saveGroups();
        if (groups.empty()) ins("mov sp, x29");
        else ins("sub sp, x29, #" + std::to_string(16 * groups.size()));
        for (auto g = groups.rbegin(); g != groups.rend(); ++g)   // the pushes, undone in reverse
            ins(g->size() == 2 ? "ldp " + (*g)[0] + ", " + (*g)[1] + ", [sp], #16" : "ldr " + (*g)[0] + ", [sp], #16");
        ins("ldp x29, x30, [sp], #16");
        ins("ret");
        for (int c : trapsUsed_) {
            out_ << "Ltrap" << fnTag_ << "_" << c << ":\n";
            ins("mov x0, #" + std::to_string(c));
            ins("bl _minic_rt_trap");
        }
        if (dragon_) out_ << "// descriptors: " << dragonLoads_ << " loads, " << dragonStores_ << " stores\n";
        if (tiling_ && !plan_.counts.empty()) {
            out_ << "// tiles (" << (dp_ ? "dynamic programming" : "maximal munch") << "):";
            for (const auto& [name, count] : plan_.counts) out_ << " " << name << " " << count;
            out_ << "\n";
        }
    }

    int slotTagCounter_ = 0;

    void emitEntry() {
        // Called by the runtime's main(): x28 is reserved for the arena base
        // throughout generated code, and is callee-saved, so it is preserved here.
        out_ << "\n.globl _minic_entry\n_minic_entry:\n";
        ins("stp x29, x30, [sp, #-16]!");
        ins("mov x29, sp");
        ins("stp x27, x28, [sp, #-16]!");
        ins("adrp x16, _minic_arena@PAGE");
        ins("ldr x28, [x16, _minic_arena@PAGEOFF]");
        ins("bl _minic_ginit");
        if (userFns_.count("main")) {
            ins("bl _mc_main");
            if (mainReturnsFloat()) ins("fmov x0, d0");
        } else {
            ins("mov x0, #0");
        }
        ins("ldp x27, x28, [sp], #16");
        ins("ldp x29, x30, [sp], #16");
        ins("ret");
    }
};

}  // namespace

std::vector<LiveInterval> liveIntervals(const IRFunction& fn) {
    std::unordered_set<std::string> locals(fn.params.begin(), fn.params.end());
    for (const Quad& q : fn.code)
        for (const Operand* o : {&q.arg1, &q.arg2, &q.result})
            if (isLocalName(*o)) locals.insert(o->name);

    std::map<std::string, std::pair<int, int>> hull;   // ordered, so output is deterministic
    auto touch = [&](const std::string& n, int pos) {
        if (!locals.count(n)) return;   // globals live in memory, never in registers
        auto it = hull.find(n);
        if (it == hull.end()) hull[n] = {pos, pos};
        else { it->second.first = std::min(it->second.first, pos); it->second.second = std::max(it->second.second, pos); }
    };
    for (const auto& p : fn.params) touch(p, -1);

    // The CFG's blocks are consecutive slices of fn.code in order (block 0
    // is its empty synthetic entry), so a block's quads sit at pos.. in fn.code.
    CFG cfg(fn);
    DataFlowResult live = computeLiveVariables(cfg, fn);
    int pos = 0;
    for (const BasicBlock& b : cfg.blocks()) {
        size_t id = static_cast<size_t>(b.id);
        if (b.id == cfg.entry())
            for (const auto& n : live.in[id]) touch(n, -1);
        if (b.code.empty()) continue;
        int first = pos, last = pos + static_cast<int>(b.code.size()) - 1;
        for (const auto& n : live.in[id]) touch(n, first);
        for (const auto& n : live.out[id]) touch(n, last);
        for (const Quad& q : b.code) {
            for (const Operand& r : readsOf(q)) touch(r.name, pos);
            Operand w;
            if (writesOf(q, w)) touch(w.name, pos);
            ++pos;
        }
    }
    if (pos != static_cast<int>(fn.code.size()))
        throw std::runtime_error("internal error: CFG blocks do not tile the code of " + fn.name);

    std::vector<int> calls;   // ascending
    for (size_t i = 0; i < fn.code.size(); ++i) {
        Op op = fn.code[i].op;
        if (op == Op::CALL || op == Op::ALLOC_ARRAY || op == Op::COPY_BLOCK) calls.push_back(static_cast<int>(i));
    }
    std::vector<LiveInterval> r;
    for (const auto& kv : hull) {
        LiveInterval iv;
        iv.name = kv.first;
        iv.start = kv.second.first;
        iv.end = kv.second.second;
        // A call AT start defines the name after it returns, and one AT end
        // reads it before branching, so only strictly-inside calls count.
        auto c = std::upper_bound(calls.begin(), calls.end(), iv.start);
        iv.crossesCall = c != calls.end() && *c < iv.end;
        r.push_back(iv);
    }
    std::stable_sort(r.begin(), r.end(), [](const LiveInterval& a, const LiveInterval& b) { return a.start < b.start; });
    return r;
}

std::string emitArm64(const IRProgram& program, const Arm64Options& options,
                      std::vector<FunctionAllocation>* allocation) {
    KindEnv env = KindSolver(program).solve();
    return Emitter(program, std::move(env), options, allocation).run();
}

}  // namespace minic
