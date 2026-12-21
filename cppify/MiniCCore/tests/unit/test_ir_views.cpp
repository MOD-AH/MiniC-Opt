// Unit tests for the Explorer's IR views (stage 4): triples, indirect
// triples and DAGs, on the Dragon book's example a = b * -c + b * -c,
// built quad by quad so the expected rows can be worked out by hand.
#include "ir_views.h"
#include "test_framework.h"

#include <string>
#include <vector>

using namespace minic;

namespace {
Operand v(const std::string& n) { Operand o; o.kind = OperandKind::VARIABLE; o.name = n; return o; }
Operand t(const std::string& n) { Operand o; o.kind = OperandKind::TEMPORARY; o.name = n; return o; }
Operand k(long long x) { Operand o; o.kind = OperandKind::INT_CONST; o.ival = x; return o; }
Quad q(Op op, Operand a1, Operand a2, Operand r) {
    Quad x; x.op = op; x.arg1 = a1; x.arg2 = a2; x.result = r; x.ty = IntTy::I32; return x;
}
// t0 = -c; t1 = b * t0; t2 = -c; t3 = b * t2; t4 = t1 + t3; a = t4
IRFunction example() {
    IRFunction f;
    f.name = "f";
    f.code = {q(Op::NEG, v("c#1"), {}, t("t0")), q(Op::MUL, v("b#0"), t("t0"), t("t1")),
              q(Op::NEG, v("c#1"), {}, t("t2")), q(Op::MUL, v("b#0"), t("t2"), t("t3")),
              q(Op::ADD, t("t1"), t("t3"), t("t4")), q(Op::COPY, t("t4"), {}, v("a#2"))};
    return f;
}
}  // namespace

// The Dragon book's figure: six triples, temporaries replaced by numbers.
TEST(irview_triples_number_values_instead_of_naming_them) {
    std::vector<std::string> r = irViewLines(example(), "triples");
    std::vector<std::string> want = {"(0)  -  c#1", "(1)  *  b#0  (0)", "(2)  -  c#1", "(3)  *  b#0  (2)",
                                     "(4)  +  (1)  (3)", "(5)  =  a#2  (4)"};
    CHECK_EQ(r.size(), want.size());
    for (size_t i = 0; i < want.size() && i < r.size(); ++i) CHECK_EQ(r[i], want[i]);
}

// Indirect triples: the same triples, plus a separate execution order.
TEST(irview_indirect_triples_list_the_order_separately) {
    std::vector<std::string> r = irViewLines(example(), "indirect");
    CHECK_EQ(r.front(), std::string("triples:"));
    CHECK_EQ(r[7], std::string("execution order:"));
    CHECK_EQ(r.back(), std::string("  5: (5)"));
}

// The DAG shares -c and b * -c: two shared nodes, each carrying two names.
TEST(irview_dag_shares_common_subexpressions) {
    std::vector<std::string> r = irViewLines(example(), "dag");
    CHECK(r[0].find("(2 shared nodes)") != std::string::npos);
    bool negShared = false, mulShared = false;
    for (const auto& l : r) {
        if (l.find("= - ") != std::string::npos && l.find("[t0, t2]") != std::string::npos) negShared = true;
        if (l.find("= * ") != std::string::npos && l.find("[t1, t3]") != std::string::npos) mulShared = true;
    }
    CHECK(negShared);
    CHECK(mulShared);
}

// A load after a store to the same array must not reuse the earlier load.
TEST(irview_dag_does_not_share_loads_across_a_store) {
    IRFunction f;
    f.name = "g";
    f.code = {q(Op::LOAD_INDEX, v("a"), k(1), t("t0")), q(Op::STORE_INDEX, k(1), k(5), v("a")),
              q(Op::LOAD_INDEX, v("a"), k(1), t("t1"))};
    std::vector<std::string> r = irViewLines(f, "dag");
    CHECK(r[0].find("shared") == std::string::npos);
    int loads = 0;
    for (const auto& l : r) if (l.find("= =[] ") != std::string::npos) ++loads;
    CHECK_EQ(loads, 2);
}
