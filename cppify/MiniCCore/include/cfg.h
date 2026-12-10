// MiniC-Opt — basic blocks, control-flow graph, data-flow framework
// Owner: Member 3 (System Designer / Core Algorithms)
//
// STATUS: DRAFT — circulated for team review ahead of the Week-4 freeze.
//
// The data-flow solver is written ONCE, parameterised by direction, meet
// operator, boundary condition and transfer function, and instantiated four
// ways: reaching definitions, available expressions, live variables and
// dominators. That single generic solver is a direct demonstration of the
// monotone data-flow framework.
#pragma once
#include "ir.h"
#include <vector>
#include <set>
#include <map>

namespace minic {

// result = φ(args...), args[i] flowing in from preds[i]. Phis exist only
// while a function is in SSA form (src/ssa); they sit outside `code` so
// that no pass written for plain TAC can mistake one for an ordinary quad.
struct Phi {
    Operand result;
    std::vector<Operand> args;
};

// A maximal straight-line instruction sequence: one entry, one exit.
// Leaders (Aho et al. 8.4): the first instruction; any jump target;
// any instruction immediately following a jump.
struct BasicBlock {
    int               id = -1;
    std::vector<Phi>  phis;      // empty unless in SSA form
    std::vector<Quad> code;
    std::vector<int>  preds;
    std::vector<int>  succs;

    // Data-flow sets, filled in by the solver.
    std::set<int> gen, kill, in, out;
};

class CFG {
public:
    explicit CFG(const IRFunction& fn);          // runs the leader algorithm

    const std::vector<BasicBlock>& blocks() const { return blocks_; }
    BasicBlock&       block(int id)       { return blocks_[id]; }
    const BasicBlock& block(int id) const { return blocks_[id]; }
    int entry() const { return entry_; }

    // Structural analyses
    std::vector<std::set<int>> computeDominators() const;
    std::vector<std::pair<int,int>> findBackEdges() const;   // (tail, head)
    std::set<int> naturalLoop(int tail, int head) const;
    std::set<int> reachableFromEntry() const;

    // Graphviz export — minic --dump-cfg
    std::string toDot() const;

    // Set while the function is in SSA form (src/ssa/ssa.cpp): maps every
    // SSA name to the variable it is a version of. Uses of an original name
    // that survive renaming are reads of its value on entry (a parameter, or
    // an uninitialized local), so in SSA form an original name has no
    // definitions at all.
    bool inSSA = false;
    std::map<std::string, std::string> ssaOrigin;

private:
    std::vector<BasicBlock> blocks_;
    int entry_ = 0;
    std::string fnName_;
};

// ---- Generic iterative worklist solver -----------------------------------
enum class Direction { FORWARD, BACKWARD };
enum class Meet      { UNION, INTERSECTION };

struct DataFlowSpec {
    Direction direction;
    Meet      meet;
    std::set<int> boundary;    // IN[entry] for forward, OUT[exit] for backward
    // transfer: OUT = gen ∪ (IN − kill)   (supplied per-instantiation)

    // Step 5 addition (src/cfg/dataflow.cpp): the "universal set" of every
    // fact in this analysis's universe. Needed only when meet ==
    // INTERSECTION (available expressions): the standard iterative solver
    // must seed every non-boundary block's computed side to the universe,
    // not the empty set, or the very first intersection collapses the
    // lattice to empty and the fixed point never recovers real values
    // (Aho, "Compilers", 9.2.5). Unused — left default-empty — for UNION
    // analyses (reaching definitions, live variables), where the empty set
    // is already the correct bottom element to grow up from.
    std::set<int> universe;
};

// Terminates because the transfer functions are monotone over a finite
// lattice. An iteration cap is included as a defensive diagnostic only.
void solve(CFG& cfg, const DataFlowSpec& spec, int iterationCap = 10000);

// Explorer choices (--dataflow=, --dominators=). Every solver reaches the
// same fixed point (the framework is monotone, so the maximal fixed point is
// unique); they differ in how many times they apply a block's transfer
// function, which AnalysisStats counts. The dominator methods give the same
// sets: real dominators for reachable blocks, all blocks for unreachable ones.
void setDataflowSolver(const std::string& name);      // roundrobin, worklist, rpo, bitvector
void setDominatorMethod(const std::string& name);     // iterative, chk
const char* dataflowSolverName();
const char* dominatorMethodName();
struct AnalysisStats {
    long long solves = 0;        // data-flow problems solved
    long long visits = 0;        // transfer functions applied
    long long sweeps = 0;        // passes over the block list (round-robin, rpo, bitvector)
    long long domRounds = 0;     // rounds of the dominator fixed point
};
AnalysisStats& analysisStats();

} // namespace minic
