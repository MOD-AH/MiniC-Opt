// Cppify — a stack bytecode VM (Explorer, stage 7)
//
// The textbook contrast to the register VM (vm.h): the IR is compiled to a
// stack machine, so `t1 = a + b` becomes load a; load b; add; store t1, and
// every operation takes its operands from the top of an operand stack. The
// semantics are the interpreter's own (Interp::applyBinary, callBuiltin),
// so its output must equal --run's; only the shape of the code differs.
#pragma once
#include "interp.h"
#include "ir.h"
#include <cstdint>
#include <string>
#include <vector>

namespace minic {

class StackVM {
public:
    Value run(const IRProgram& program);
    // Instructions after compiling (for the comparison with the register VM).
    size_t codeSize() const;

private:
    enum class SOp : std::uint8_t {
        PUSH_CONST, LOAD_LOCAL, LOAD_GLOBAL, STORE_LOCAL, STORE_GLOBAL, POP,
        BINARY, NEG, NOT, BITNOT, TO_INT, TO_FLOAT, ALLOC, LOAD_INDEX, STORE_INDEX, COPY_BLOCK,
        JUMP, JUMP_IF_FALSE, PARAM, CALL, RET, RET_VOID
    };
    struct Inst {
        SOp op;
        Op bin = Op::NOP;          // BINARY: which operation
        IntTy ty = IntTy::NONE;
        std::int32_t arg = 0;      // slot, constant, jump target or callee
        std::int32_t argc = 0;     // CALL
    };
    struct Function {
        std::string name;
        std::vector<Inst> code;
        int locals = 0;
        int params = 0;
    };

    std::vector<Function> functions_;   // functions_[0] is the global initializer
    std::vector<std::string> builtins_;
    std::vector<Value> consts_;
    std::vector<Value> globals_;
    std::vector<Value> pending_;
    Interp lib_;

    void compile(const IRProgram& program);
    Value execute(int fn, std::vector<Value>& locals);
};

}  // namespace minic
