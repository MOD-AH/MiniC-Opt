// Unit tests for the Explorer's table-driven parsers (stage 2). The LR state
// counts are pinned against Bison 3.8's own for the same grammar: 334 LALR
// states (equal to the LR(0) automaton's) and 1,606 canonical LR(1) states.
#include "table_parsers.h"
#include "test_framework.h"

using namespace minic;

TEST(tables_lalr_matches_bisons_state_count_and_has_no_conflicts) {
    ParserReport r = describeTables("lalr");
    CHECK_EQ(r.states, 334);
    CHECK_EQ(r.conflictCount, 0);
    CHECK_EQ(r.rules, 200);
}

TEST(tables_canonical_lr1_matches_bisons_state_count) {
    ParserReport r = describeTables("clr");
    CHECK_EQ(r.states, 1606);
    CHECK_EQ(r.conflictCount, 0);
}

// The dangling else is settled by precedence, exactly once per LALR state.
TEST(tables_dangling_else_is_settled_by_precedence) {
    ParserReport r = describeTables("lalr");
    CHECK_EQ(r.resolved.size(), static_cast<size_t>(1));
    CHECK(r.resolved[0].find("'else'") != std::string::npos);
    CHECK(r.resolved[0].find("as shift") != std::string::npos);
}

// The textbook hierarchy on a real grammar: LR(0) and SLR(1) cannot parse it.
TEST(tables_lr0_and_slr_have_conflicts) {
    ParserReport lr0 = describeTables("lr0"), slr = describeTables("slr");
    CHECK_EQ(lr0.states, 334);
    CHECK(lr0.conflictCount > 0);
    CHECK_EQ(slr.conflictCount, 2);   // a label `x :` against `a ? x : y`
    CHECK(slr.conflicts[0].find("':'") != std::string::npos);
}

// C needs more than one token of lookahead: a label against an expression.
TEST(tables_ll1_reports_the_label_conflict) {
    ParserReport r = describeTables("ll1");
    CHECK(r.conflictCount > 0);
    bool label = false;
    for (const auto& c : r.conflicts)
        if (c.find("statement on an identifier") != std::string::npos) label = true;
    CHECK(label);
}
