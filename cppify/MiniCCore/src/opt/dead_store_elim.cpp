// Cppify — local dead-store elimination (roadmap 13.5, pass "dse")
//
// A store `a[i] = v` is dead when, later in the same basic block, the same
// a[i] is stored again before anything could read it: the second store
// overwrites the first unseen. "The same a[i]" means the same base and index
// operands with neither name redefined in between. "Could read it" is any
// indexed load, call or block copy: without alias analysis, a pointer may
// point into any array, so each of those ends every pending overwrite.
//
// Scanning each block backwards, `pending` holds the locations some later
// store overwrites. A store whose location is pending is dead and removed;
// otherwise its location joins the set. Redefining a name drops the pending
// locations that mention it, since an earlier `a[i]` may be another slot.
// Only stores are removed, and only within a block, so the CFG is unchanged.
#include "opt_passes.h"
#include "ir_utils.h"
#include <algorithm>

namespace minic {
namespace {

bool sameOperand(const Operand& a, const Operand& b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
        case OperandKind::INT_CONST: return a.ival == b.ival;
        case OperandKind::FLOAT_CONST: return a.fval == b.fval;
        case OperandKind::VARIABLE: case OperandKind::TEMPORARY: return a.name == b.name;
        default: return false;   // strings, labels, none: never a store location
    }
}

bool mentions(const Operand& o, const std::string& name) {
    return (o.kind == OperandKind::VARIABLE || o.kind == OperandKind::TEMPORARY) && o.name == name;
}

class DeadStoreElimination : public Pass {
public:
    std::string name() const override { return "dse"; }
    std::string description() const override {
        return "Local dead-store elimination: a store overwritten later in its block before any read";
    }
    std::string requiresAnalysis() const override { return "none (one basic block at a time)"; }
    int transformCount() const override { return count_; }

    bool run(CFG& cfg) override {
        count_ = 0;
        edits_.clear();
        for (size_t bi = 0; bi < cfg.blocks().size(); ++bi) {
            BasicBlock& b = cfg.block(static_cast<int>(bi));
            std::vector<std::pair<Operand, Operand>> pending;   // (base, index) a later store overwrites
            for (size_t k = b.code.size(); k-- > 0;) {
                const Quad& q = b.code[k];
                if (q.op == Op::STORE_INDEX) {
                    bool dead = false;
                    for (const auto& loc : pending)
                        dead = dead || (sameOperand(loc.first, q.result) && sameOperand(loc.second, q.arg1));
                    if (dead) {
                        TraceEdit e;
                        e.quadIndex = static_cast<int>(k);
                        e.before = q.toString();
                        e.kind = "delete";
                        e.sourceLine = q.srcLine;
                        e.reason = "Later in this block the same element " + q.result.name + "[" +
                                   (q.arg1.kind == OperandKind::INT_CONST ? std::to_string(q.arg1.ival) : q.arg1.name) +
                                   "] is stored again, and nothing between the two stores can read it "
                                   "(no indexed load, call or block copy), so this value is never seen.";
                        edits_.push_back(std::move(e));
                        b.code.erase(b.code.begin() + static_cast<long>(k));
                        ++count_;
                    } else {
                        pending.push_back({q.result, q.arg1});
                    }
                    continue;
                }
                if (q.op == Op::LOAD_INDEX || q.op == Op::CALL || q.op == Op::COPY_BLOCK) {
                    pending.clear();   // may read any array element; nothing left to invalidate
                    continue;
                }
                Operand w;
                if (writesOf(q, w))
                    pending.erase(std::remove_if(pending.begin(), pending.end(),
                                                 [&](const std::pair<Operand, Operand>& loc) {
                                                     return mentions(loc.first, w.name) || mentions(loc.second, w.name);
                                                 }),
                                  pending.end());
            }
        }
        return count_ > 0;
    }

private:
    int count_ = 0;
};

}  // namespace

std::unique_ptr<Pass> makeDeadStoreEliminationPass() { return std::make_unique<DeadStoreElimination>(); }

}  // namespace minic
