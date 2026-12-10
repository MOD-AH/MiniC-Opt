// MiniC-Opt — three-address code intermediate representation
// Owner: Member 3 (System Designer / Core Algorithms)
//
// STATUS: DRAFT — circulated for team review ahead of the Week-4 freeze.
// Once frozen, changes require approval from Member 1 (IR generation) and
// Member 4 (pass manager, interpreter), who consume this interface.
#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <unordered_set>

namespace minic {

enum class Op {
    // binary
    ADD, SUB, MUL, DIV, MOD,
    LT, LE, GT, GE, EQ, NE,
    AND, OR,
    BITAND, BITOR, BITXOR, SHL, SHR,
    // unary
    NEG, NOT, BITNOT,
    // data movement
    COPY,                 // result = arg1
    LOAD_INDEX,           // result = arg1[arg2]
    STORE_INDEX,          // result[arg1] = arg2
    // Step 4 addition (IR generation, minimal + documented — see note at
    // end of file): the usual-arithmetic-conversion nodes Sema inserts
    // (ConvertExpr) need *some* opcode to carry out at runtime, and there
    // is no way to do that correctly with COPY alone, because a TAC
    // Operand carries no static type — only the interpreter's runtime
    // Value does. Two explicit, narrow opcodes are cheaper and clearer
    // than one generic CAST plus an out-of-band type tag.
    TO_INT,                // result = (int)   arg1   (truncates float; int/char passthrough)
    TO_FLOAT,               // result = (float) arg1   (promotes int/char)
    // Step 4 addition: local/global array storage needs an explicit
    // allocation point in TAC (there is no other instruction that could
    // plausibly mean "reserve N slots and bind them to this name").
    ALLOC_ARRAY,            // result = alloc arg1 slots  (arg1 = INT_CONST size)
    // Struct assignment: copy arg2 slots (INT_CONST) from the pointer arg1 to
    // the pointer named by `result`. Like STORE_INDEX it writes memory, not a
    // name, so `result` is a READ of the destination pointer.
    COPY_BLOCK,
    // control flow
    LABEL,                // label: (result names the label)
    GOTO,                 // goto result
    IF_FALSE,             // ifFalse arg1 goto result
    // calls
    PARAM,                // param arg1
    CALL,                 // result = call arg1, <argc in arg2>
    RET,                  // ret [arg1]
    NOP
};

enum class OperandKind { NONE, VARIABLE, TEMPORARY, INT_CONST, FLOAT_CONST, LABEL_REF,
                         // A printf format string. Deliberately excluded from
                         // isConst(), so constant folding never tries to
                         // evaluate an operation on it.
                         STRING_CONST };

struct Operand {
    OperandKind kind = OperandKind::NONE;
    std::string name;         // VARIABLE / TEMPORARY / LABEL_REF
    long long   ival = 0;     // INT_CONST
    double      fval = 0.0;   // FLOAT_CONST
    std::string sval;         // STRING_CONST (a printf format)

    bool isConst() const {
        return kind == OperandKind::INT_CONST || kind == OperandKind::FLOAT_CONST;
    }
    bool isNone() const { return kind == OperandKind::NONE; }
};

// The C integer type an operation computes in, as LLVM writes `add i32`.
// Arithmetic results are wrapped to it, TO_INT converts to it, and a
// comparison or DIV/MOD/SHR reads it to choose unsigned semantics. NONE means
// the interpreter's native 64-bit arithmetic with no wrapping: what pointer
// arithmetic, float operations and any quad a pass builds from scratch get.
enum class IntTy : unsigned char { NONE, I8, U8, I16, U16, I32, U32, I64, U64 };

// A quadruple: (op, arg1, arg2, result)
struct Quad {
    Op      op;
    Operand arg1;
    Operand arg2;
    Operand result;
    int     srcLine = 0;      // for diagnostics and before/after listings
    IntTy   ty = IntTy::NONE;

    std::string toString() const;   // src/ir/quad.cpp
};

// The text quads print for an operand and for an operator ("+", "<", "-"
// for negation, "(int)"), for other printers of the same IR (ir_views.cpp).
std::string operandText(const Operand& o);
std::string opText(Op op);

// A whole function's linear instruction list, prior to CFG construction.
struct IRFunction {
    std::string       name;
    std::vector<std::string> params;
    std::vector<Quad> code;
    int               tempCounter  = 0;
    int               labelCounter = 0;

    // Value kinds for the native back end (roadmap 6.x). Operands carry no
    // type and the interpreter decides float-vs-int from each runtime Value,
    // but a CPU keeps floats in different registers, so IRGen records which
    // of this function's names hold a double or a pointer. Names a pass
    // creates later are not listed; the back end infers those (backend/kinds).
    std::unordered_set<std::string> floatNames, ptrNames;
    bool returnsFloat = false;

    Operand newTemp();
    Operand newLabel();
};

struct IRProgram {
    std::vector<IRFunction> functions;
    // Step 4 addition: MiniC's grammar allows top-level (global) VarDecls,
    // but IRFunction only models one function's body. globalInit holds the
    // linear init code for every global (ALLOC_ARRAY / COPY / STORE_INDEX
    // quads, exactly as a function body would use), run once by the
    // interpreter before main() — the natural TAC analogue of C's static
    // initialization. None of the 12 committed benchmarks declare a global,
    // so this is exercised by construction rather than by the benchmark
    // suite; it exists so the front end doesn't silently mishandle a
    // grammar-legal program.
    std::vector<Quad> globalInit;
    // As IRFunction::floatNames/ptrNames, for globals and globalInit temps.
    std::unordered_set<std::string> floatGlobals, ptrGlobals;
};

} // namespace minic

// ---------------------------------------------------------------------
// Step 4 note (IR generation, src/ir/irgen.cpp): three additions were made
// to this otherwise-frozen interface — Op::TO_INT/TO_FLOAT, Op::ALLOC_ARRAY,
// and IRProgram::globalInit. Each is additive (nothing existing changed or
// was removed), narrow, and documented at its point of addition above. Per
// the freeze note at the top of this file, called out explicitly here
// rather than made silently, matching the same policy Step 5 follows for
// its one deliberate deviation (direct dominator computation).
