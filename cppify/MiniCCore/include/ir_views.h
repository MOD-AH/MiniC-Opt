// Cppify — other printed forms of the same IR (Explorer, stage 4).
//
// --ir-view= prints the optimized IR as quadruples (the default), triples,
// indirect triples, or one DAG per basic block. These are views: every pass
// and every engine keeps working on quadruples, so no choice here can change
// what a program does.
#pragma once
#include "ir.h"
#include <string>
#include <vector>

namespace minic {

// view: "triples", "indirect" or "dag" (quads and SSA are printed elsewhere).
std::vector<std::string> irViewLines(const IRFunction& fn, const std::string& view);

}  // namespace minic
