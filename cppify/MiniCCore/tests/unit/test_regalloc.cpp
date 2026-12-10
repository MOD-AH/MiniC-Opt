// Unit tests for the native back end's live intervals (roadmap 8.1).
//
// Each function is built quad by quad, not from source, so the expected
// intervals can be worked out by hand from the listing in the comment:
// a source program's temporaries and labels would depend on IRGen's naming.
#include "arm64.h"
#include "test_framework.h"

#include <string>
#include <vector>

using namespace minic;

namespace {

Operand var(const std::string& n) { Operand o; o.kind = OperandKind::VARIABLE; o.name = n; return o; }
Operand tmp(const std::string& n) { Operand o; o.kind = OperandKind::TEMPORARY; o.name = n; return o; }
Operand lbl(const std::string& n) { Operand o; o.kind = OperandKind::LABEL_REF; o.name = n; return o; }
Operand imm(long long v) { Operand o; o.kind = OperandKind::INT_CONST; o.ival = v; return o; }

Quad q(Op op, Operand a1, Operand a2, Operand r) {
    Quad x; x.op = op; x.arg1 = a1; x.arg2 = a2; x.result = r; x.ty = IntTy::I32; return x;
}

const LiveInterval* find(const std::vector<LiveInterval>& v, const std::string& n) {
    for (const auto& iv : v) if (iv.name == n) return &iv;
    return nullptr;
}

#define CHECK_IV(ivs, n, s, e, call)                     \
    do {                                                 \
        const LiveInterval* iv_ = find(ivs, n);          \
        REQUIRE(iv_ != nullptr);                         \
        CHECK_EQ(iv_->start, s);                         \
        CHECK_EQ(iv_->end, e);                           \
        CHECK_EQ(iv_->crossesCall, call);                \
    } while (0)

}  // namespace

// 0: t1 = a#0 + 1
// 1: t2 = t1 * 2
// 2: ret t2
TEST(regalloc_intervals_straight_line) {
    IRFunction f;
    f.name = "f";
    f.params = {"a#0"};
    f.code = {q(Op::ADD, var("a#0"), imm(1), tmp("t1")),
              q(Op::MUL, tmp("t1"), imm(2), tmp("t2")),
              q(Op::RET, tmp("t2"), {}, {})};
    std::vector<LiveInterval> ivs = liveIntervals(f);
    CHECK_EQ(ivs.size(), static_cast<size_t>(3));
    CHECK_IV(ivs, "a#0", -1, 0, false);   // a parameter is defined in the prologue
    CHECK_IV(ivs, "t1", 0, 1, false);
    CHECK_IV(ivs, "t2", 1, 2, false);
}

// 0: i#1 = 0
// 1: s#2 = 0
// 2: L0:
// 3: t1 = i#1 < 10
// 4: iffalse t1 goto L1
// 5: s#2 = s#2 + i#1
// 6: i#1 = i#1 + 1
// 7: goto L0
// 8: L1:
// 9: ret s#2
// i#1 is never read after the loop, but it is live around the back edge
// (7 -> 2), so its interval must reach the goto at 7, not stop at its
// last textual use at 6.
TEST(regalloc_intervals_cover_the_loop_back_edge) {
    IRFunction f;
    f.name = "f";
    f.code = {q(Op::COPY, imm(0), {}, var("i#1")),
              q(Op::COPY, imm(0), {}, var("s#2")),
              q(Op::LABEL, {}, {}, lbl("L0")),
              q(Op::LT, var("i#1"), imm(10), tmp("t1")),
              q(Op::IF_FALSE, tmp("t1"), {}, lbl("L1")),
              q(Op::ADD, var("s#2"), var("i#1"), var("s#2")),
              q(Op::ADD, var("i#1"), imm(1), var("i#1")),
              q(Op::GOTO, {}, {}, lbl("L0")),
              q(Op::LABEL, {}, {}, lbl("L1")),
              q(Op::RET, var("s#2"), {}, {})};
    std::vector<LiveInterval> ivs = liveIntervals(f);
    CHECK_EQ(ivs.size(), static_cast<size_t>(3));
    CHECK_IV(ivs, "i#1", 0, 7, false);
    CHECK_IV(ivs, "s#2", 1, 9, false);
    CHECK_IV(ivs, "t1", 3, 4, false);
}

// 0: param x#0
// 1: t1 = call g, 1
// 2: t2 = t1 + x#0
// 3: t3 = t2 + y#1      (y#1 is never written: read as 0)
// 4: ret t3
// x#0 and y#1 are live across the call; t1 is born at it, which does not count.
TEST(regalloc_intervals_mark_values_live_across_a_call) {
    IRFunction f;
    f.name = "f";
    f.params = {"x#0"};
    f.code = {q(Op::PARAM, var("x#0"), {}, {}),
              q(Op::CALL, lbl("g"), imm(1), tmp("t1")),
              q(Op::ADD, tmp("t1"), var("x#0"), tmp("t2")),
              q(Op::ADD, tmp("t2"), var("y#1"), tmp("t3")),
              q(Op::RET, tmp("t3"), {}, {})};
    std::vector<LiveInterval> ivs = liveIntervals(f);
    CHECK_EQ(ivs.size(), static_cast<size_t>(5));
    CHECK_IV(ivs, "x#0", -1, 2, true);
    CHECK_IV(ivs, "y#1", -1, 3, true);    // live on entry: the read-before-write case
    CHECK_IV(ivs, "t1", 1, 2, false);
    CHECK_IV(ivs, "t2", 2, 3, false);
    CHECK_IV(ivs, "t3", 3, 4, false);
}

// Globals live in memory; they must never get an interval (or a register).
TEST(regalloc_intervals_skip_globals) {
    IRFunction f;
    f.name = "f";
    f.code = {q(Op::ADD, var("g"), imm(1), var("g")),
              q(Op::RET, var("g"), {}, {})};
    CHECK(liveIntervals(f).empty());
}
