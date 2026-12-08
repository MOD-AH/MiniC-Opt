// Cppify — a stack bytecode VM (see include/stack_vm.h)
#include "stack_vm.h"
#include "int_semantics.h"
#include <algorithm>
#include <memory>
#include <unordered_map>

namespace minic {
namespace {

using RuntimeError = Interp::RuntimeError;

// The same checks, in the same words, as the interpreter and the register VM.
size_t checkedSlot(const Value& base, const Value& idx) {
    if (!base.arr) {
        if (base.kind == Value::Kind::INT && base.ival == 0) throw RuntimeError{"null pointer dereference"};
        throw RuntimeError{"internal error: indexing a non-pointer value"};
    }
    long long at = base.off + idx.ival;
    if (at < 0 || static_cast<size_t>(at) >= base.arr->size()) throw RuntimeError{"array index out of bounds"};
    return static_cast<size_t>(at);
}

}  // namespace

size_t StackVM::codeSize() const {
    size_t n = 0;
    for (const auto& f : functions_) n += f.code.size();
    return n;
}

void StackVM::compile(const IRProgram& program) {
    functions_.clear();
    consts_.clear();
    std::unordered_map<std::string, int> fnIndex, globalIndex, builtinIndex;
    for (size_t i = 0; i < program.functions.size(); ++i) fnIndex[program.functions[i].name] = static_cast<int>(i) + 1;

    auto compileFn = [&](const std::string& name, const std::vector<std::string>& params, const std::vector<Quad>& code) {
        Function f;
        f.name = name;
        std::unordered_map<std::string, int> local;
        for (const auto& p : params) local.emplace(p, static_cast<int>(local.size()));
        f.params = static_cast<int>(params.size());
        auto isLocal = [](const Operand& o) {
            return o.kind == OperandKind::TEMPORARY ||
                   (o.kind == OperandKind::VARIABLE && o.name.find('#') != std::string::npos);
        };
        auto push = [&](const Operand& o) {
            Inst in{SOp::PUSH_CONST};
            switch (o.kind) {
                case OperandKind::INT_CONST:
                    consts_.push_back(Value::makeInt(o.ival)); in.arg = static_cast<int>(consts_.size()) - 1; break;
                case OperandKind::FLOAT_CONST:
                    consts_.push_back(Value::makeFloat(o.fval)); in.arg = static_cast<int>(consts_.size()) - 1; break;
                case OperandKind::STRING_CONST:
                    consts_.push_back(Value::makeString(o.sval)); in.arg = static_cast<int>(consts_.size()) - 1; break;
                case OperandKind::NONE:
                    consts_.push_back(Value::makeInt(0)); in.arg = static_cast<int>(consts_.size()) - 1; break;
                default:
                    if (isLocal(o)) { in.op = SOp::LOAD_LOCAL; in.arg = local.emplace(o.name, static_cast<int>(local.size())).first->second; }
                    else { in.op = SOp::LOAD_GLOBAL; in.arg = globalIndex.emplace(o.name, static_cast<int>(globalIndex.size())).first->second; }
            }
            f.code.push_back(in);
        };
        auto store = [&](const Operand& o) {
            Inst in{SOp::STORE_LOCAL};
            if (isLocal(o)) in.arg = local.emplace(o.name, static_cast<int>(local.size())).first->second;
            else { in.op = SOp::STORE_GLOBAL; in.arg = globalIndex.emplace(o.name, static_cast<int>(globalIndex.size())).first->second; }
            f.code.push_back(in);
        };
        auto emit = [&](SOp op, IntTy ty = IntTy::NONE) { Inst in{op}; in.ty = ty; f.code.push_back(in); };

        std::unordered_map<std::string, int> label;
        std::vector<std::pair<size_t, std::string>> fixups;   // jumps to patch once every label is placed
        for (const Quad& q : code) {
            switch (q.op) {
                case Op::LABEL: label[q.result.name] = static_cast<int>(f.code.size()); break;
                case Op::NOP: break;
                case Op::GOTO:
                    fixups.push_back({f.code.size(), q.result.name});
                    emit(SOp::JUMP);
                    break;
                case Op::IF_FALSE:
                    push(q.arg1);
                    fixups.push_back({f.code.size(), q.result.name});
                    emit(SOp::JUMP_IF_FALSE);
                    break;
                case Op::COPY: push(q.arg1); store(q.result); break;
                case Op::NEG: push(q.arg1); emit(SOp::NEG, q.ty); store(q.result); break;
                case Op::NOT: push(q.arg1); emit(SOp::NOT); store(q.result); break;
                case Op::BITNOT: push(q.arg1); emit(SOp::BITNOT, q.ty); store(q.result); break;
                case Op::TO_INT: push(q.arg1); emit(SOp::TO_INT, q.ty); store(q.result); break;
                case Op::TO_FLOAT: push(q.arg1); emit(SOp::TO_FLOAT); store(q.result); break;
                case Op::ALLOC_ARRAY: push(q.arg1); emit(SOp::ALLOC); store(q.result); break;
                case Op::LOAD_INDEX: push(q.arg1); push(q.arg2); emit(SOp::LOAD_INDEX); store(q.result); break;
                case Op::STORE_INDEX: push(q.result); push(q.arg1); push(q.arg2); emit(SOp::STORE_INDEX); break;
                case Op::COPY_BLOCK: push(q.result); push(q.arg1); push(q.arg2); emit(SOp::COPY_BLOCK); break;
                case Op::PARAM: push(q.arg1); emit(SOp::PARAM); break;
                case Op::CALL: {
                    Inst in{SOp::CALL};
                    auto fi = fnIndex.find(q.arg1.name);
                    if (fi != fnIndex.end()) in.arg = fi->second;
                    else in.arg = -1 - builtinIndex.emplace(q.arg1.name, static_cast<int>(builtinIndex.size())).first->second;
                    in.argc = static_cast<std::int32_t>(q.arg2.ival);
                    f.code.push_back(in);
                    if (q.result.isNone()) emit(SOp::POP);
                    else store(q.result);
                    break;
                }
                case Op::RET:
                    if (q.arg1.isNone()) emit(SOp::RET_VOID);
                    else { push(q.arg1); emit(SOp::RET); }
                    break;
                default: {   // ADD SUB MUL DIV MOD LT LE GT GE EQ NE AND OR BITAND BITOR BITXOR SHL SHR
                    push(q.arg1);
                    push(q.arg2);
                    Inst in{SOp::BINARY};
                    in.bin = q.op;
                    in.ty = q.ty;
                    f.code.push_back(in);
                    store(q.result);
                }
            }
        }
        for (const auto& [at, name] : fixups) {
            auto it = label.find(name);
            f.code[at].arg = it == label.end() ? -1 : it->second;
        }
        f.locals = static_cast<int>(local.size());
        functions_.push_back(std::move(f));
    };

    compileFn("<global init>", {}, program.globalInit);
    for (const IRFunction& fn : program.functions) compileFn(fn.name, fn.params, fn.code);
    builtins_.assign(builtinIndex.size(), "");
    for (const auto& kv : builtinIndex) builtins_[static_cast<size_t>(kv.second)] = kv.first;
    globals_.assign(globalIndex.size(), Value::makeInt(0));
}

Value StackVM::run(const IRProgram& program) {
    compile(program);
    lib_.resetLibrary();
    pending_.clear();
    try {
        std::vector<Value> init(static_cast<size_t>(functions_[0].locals), Value::makeInt(0));
        execute(0, init);
        for (size_t i = 1; i < functions_.size(); ++i)
            if (functions_[i].name == "main") {
                std::vector<Value> locals(static_cast<size_t>(functions_[i].locals), Value::makeInt(0));
                return execute(static_cast<int>(i), locals);
            }
        throw RuntimeError{"no function named 'main'"};
    } catch (const Interp::ProgramExit& e) {
        return Value::makeInt(e.code);
    }
}

Value StackVM::execute(int fi, std::vector<Value>& locals) {
    const Function& f = functions_[static_cast<size_t>(fi)];
    std::vector<Value> st;
    auto pop = [&]() {
        Value v = std::move(st.back());
        st.pop_back();
        return v;
    };
    size_t pc = 0, n = f.code.size();
    while (pc < n) {
        const Inst& in = f.code[pc++];
        switch (in.op) {
            case SOp::PUSH_CONST:   st.push_back(consts_[static_cast<size_t>(in.arg)]); break;
            case SOp::LOAD_LOCAL:   st.push_back(locals[static_cast<size_t>(in.arg)]); break;
            case SOp::LOAD_GLOBAL:  st.push_back(globals_[static_cast<size_t>(in.arg)]); break;
            case SOp::STORE_LOCAL:  locals[static_cast<size_t>(in.arg)] = pop(); break;
            case SOp::STORE_GLOBAL: globals_[static_cast<size_t>(in.arg)] = pop(); break;
            case SOp::POP:          st.pop_back(); break;
            case SOp::BINARY: {
                Value b = pop(), a = pop();
                st.push_back(Interp::applyBinary(in.bin, a, b, in.ty));
                break;
            }
            case SOp::NEG: {
                Value v = pop();
                st.push_back(v.kind == Value::Kind::FLOAT ? Value::makeFloat(-v.fval)
                             : Value::makeInt(wrapInt(static_cast<long long>(0 - static_cast<unsigned long long>(v.ival)), in.ty)));
                break;
            }
            case SOp::NOT:    st.push_back(Value::makeInt(pop().truthy() ? 0 : 1)); break;
            case SOp::BITNOT: st.push_back(Value::makeInt(wrapInt(~pop().ival, in.ty))); break;
            case SOp::TO_INT: {
                Value v = pop();
                st.push_back(Value::makeInt(wrapInt(v.kind == Value::Kind::FLOAT ? static_cast<long long>(v.fval) : v.ival, in.ty)));
                break;
            }
            case SOp::TO_FLOAT: {
                Value v = pop();
                st.push_back(Value::makeFloat(v.kind == Value::Kind::FLOAT ? v.fval : static_cast<double>(v.ival)));
                break;
            }
            case SOp::ALLOC: {
                long long size = pop().ival;
                st.push_back(Value::makeArray(std::make_shared<std::vector<Value>>(static_cast<size_t>(size < 0 ? 0 : size),
                                                                                   Value::makeInt(0))));
                break;
            }
            case SOp::LOAD_INDEX: {
                Value idx = pop(), base = pop();
                st.push_back((*base.arr)[checkedSlot(base, idx)]);
                break;
            }
            case SOp::STORE_INDEX: {
                Value v = pop(), idx = pop(), base = pop();
                (*base.arr)[checkedSlot(base, idx)] = std::move(v);
                break;
            }
            case SOp::COPY_BLOCK: {
                long long count = pop().ival;
                Value src = pop(), dst = pop();
                if (!dst.arr || !src.arr) {
                    bool nullish = (!dst.arr && dst.kind == Value::Kind::INT && dst.ival == 0) ||
                                   (!src.arr && src.kind == Value::Kind::INT && src.ival == 0);
                    throw RuntimeError{nullish ? "null pointer dereference" : "internal error: copying a non-pointer value"};
                }
                if (count > 0) {
                    if (src.off < 0 || static_cast<size_t>(src.off + count) > src.arr->size() ||
                        dst.off < 0 || static_cast<size_t>(dst.off + count) > dst.arr->size())
                        throw RuntimeError{"array index out of bounds"};
                    std::vector<Value> tmp(src.arr->begin() + src.off, src.arr->begin() + src.off + count);
                    std::copy(tmp.begin(), tmp.end(), dst.arr->begin() + dst.off);
                }
                break;
            }
            case SOp::JUMP:
                if (in.arg < 0) throw RuntimeError{"internal error: jump to undefined label"};
                pc = static_cast<size_t>(in.arg);
                break;
            case SOp::JUMP_IF_FALSE:
                if (!pop().truthy()) {
                    if (in.arg < 0) throw RuntimeError{"internal error: jump to undefined label"};
                    pc = static_cast<size_t>(in.arg);
                }
                break;
            case SOp::PARAM: pending_.push_back(pop()); break;
            case SOp::CALL: {
                if (in.argc < 0 || static_cast<size_t>(in.argc) > pending_.size())
                    throw RuntimeError{"internal error: call has " + std::to_string(in.argc) +
                                       " pending argument(s), only " + std::to_string(pending_.size()) + " available"};
                std::vector<Value> args(pending_.end() - in.argc, pending_.end());
                pending_.erase(pending_.end() - in.argc, pending_.end());
                if (in.arg > 0) {
                    const Function& callee = functions_[static_cast<size_t>(in.arg)];
                    std::vector<Value> frame(static_cast<size_t>(callee.locals), Value::makeInt(0));
                    for (int i = 0; i < callee.params && static_cast<size_t>(i) < args.size(); ++i)
                        frame[static_cast<size_t>(i)] = std::move(args[static_cast<size_t>(i)]);
                    st.push_back(execute(in.arg, frame));
                } else {
                    st.push_back(lib_.callBuiltin(builtins_[static_cast<size_t>(-1 - in.arg)], args));
                }
                break;
            }
            case SOp::RET: return pop();
            case SOp::RET_VOID: return Value::makeInt(0);
        }
    }
    return Value::makeInt(0);   // fell off the end: implicit return
}

}  // namespace minic
