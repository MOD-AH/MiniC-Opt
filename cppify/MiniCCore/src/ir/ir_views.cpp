// Cppify — triples, indirect triples and per-block DAGs (see include/ir_views.h)
#include "ir_views.h"
#include "int_semantics.h"
#include "ir_utils.h"
#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>

namespace minic {
namespace {

bool producesValue(const Quad& q) {
    switch (q.op) {
        case Op::LABEL: case Op::GOTO: case Op::IF_FALSE: case Op::PARAM: case Op::RET:
        case Op::NOP: case Op::STORE_INDEX: case Op::COPY_BLOCK:
            return false;
        default:
            return !q.result.isNone();
    }
}

// ---- triples --------------------------------------------------------------
//
// A triple has no result field: a value is named by the number of the triple
// that computes it. So a temporary with exactly one definition becomes a
// reference "(k)". A variable, or a temporary defined more than once (as
// leaving SSA can make), still needs storage, so its assignment is a second
// triple "= x (k)", as in the Dragon book's a = b * -c example.

class Triples {
public:
    explicit Triples(const IRFunction& fn) : fn_(fn) {
        for (const Quad& q : fn.code)
            if (producesValue(q) && q.result.kind == OperandKind::TEMPORARY) ++defs_[q.result.name];
        int k = 0;   // where each label lands, in triple numbers
        for (const Quad& q : fn.code) {
            if (q.op == Op::LABEL) labelAt_[q.result.name] = k;
            else k += count(q);
        }
        total_ = k;
    }

    std::vector<std::string> rows() {
        std::vector<std::string> out;
        int k = 0;
        for (const Quad& q : fn_.code) {
            if (q.op == Op::LABEL) continue;
            emit(q, k, out);
            k += count(q);
        }
        return out;
    }

    int total() const { return total_; }

private:
    const IRFunction& fn_;
    std::unordered_map<std::string, int> defs_, labelAt_, tempTriple_;
    int total_ = 0;

    bool isRef(const Operand& o) const {
        return o.kind == OperandKind::TEMPORARY && defs_.count(o.name) && defs_.at(o.name) == 1;
    }
    int count(const Quad& q) const {
        if (q.op == Op::STORE_INDEX) return 2;
        if (q.op == Op::COPY) return 1;   // into a variable it is the assignment triple itself
        if (producesValue(q) && !isRef(q.result)) return 2;
        return 1;
    }
    std::string arg(const Operand& o) const {
        if (o.kind == OperandKind::TEMPORARY) {
            auto it = tempTriple_.find(o.name);
            if (it != tempTriple_.end()) return "(" + std::to_string(it->second) + ")";
        }
        return operandText(o);
    }
    std::string target(const Operand& label) const {
        auto it = labelAt_.find(label.name);
        return it == labelAt_.end() ? label.name : "(" + std::to_string(it->second) + ")";
    }
    static std::string row(int k, const std::string& op, const std::string& a = "", const std::string& b = "") {
        std::string s = "(" + std::to_string(k) + ")  " + op;
        if (!a.empty()) s += "  " + a;
        if (!b.empty()) s += "  " + b;
        return s;
    }

    void emit(const Quad& q, int k, std::vector<std::string>& out) {
        switch (q.op) {
            case Op::GOTO:        out.push_back(row(k, "goto", target(q.result))); return;
            case Op::IF_FALSE:    out.push_back(row(k, "ifFalse", arg(q.arg1), target(q.result))); return;
            case Op::PARAM:       out.push_back(row(k, "param", arg(q.arg1))); return;
            case Op::RET:         out.push_back(row(k, "ret", q.arg1.isNone() ? "" : arg(q.arg1))); return;
            case Op::NOP:         out.push_back(row(k, "nop")); return;
            case Op::COPY_BLOCK:  out.push_back(row(k, "copyblock", arg(q.result), arg(q.arg1) + "  " + arg(q.arg2))); return;
            case Op::STORE_INDEX:
                out.push_back(row(k, "[]=", arg(q.result), arg(q.arg1)));
                out.push_back(row(k + 1, "=", "(" + std::to_string(k) + ")", arg(q.arg2)));
                return;
            default: break;
        }
        std::string text;
        switch (q.op) {
            case Op::COPY:
                if (!isRef(q.result)) { out.push_back(row(k, "=", operandText(q.result), arg(q.arg1))); return; }
                text = row(k, "copy", arg(q.arg1));
                break;
            case Op::CALL:        text = row(k, "call", operandText(q.arg1), operandText(q.arg2)); break;
            case Op::LOAD_INDEX:  text = row(k, "=[]", arg(q.arg1), arg(q.arg2)); break;
            case Op::ALLOC_ARRAY: text = row(k, "alloc", arg(q.arg1)); break;
            case Op::NEG: case Op::NOT: case Op::BITNOT: case Op::TO_INT: case Op::TO_FLOAT:
                                  text = row(k, opText(q.op), arg(q.arg1)); break;
            default:              text = row(k, opText(q.op), arg(q.arg1), arg(q.arg2)); break;
        }
        if (!producesValue(q)) { out.push_back(text); return; }   // a call whose value is unused
        out.push_back(text);
        if (isRef(q.result)) tempTriple_[q.result.name] = k;
        else out.push_back(row(k + 1, "=", operandText(q.result), "(" + std::to_string(k) + ")"));
    }
};

// ---- DAG per basic block --------------------------------------------------
//
// Value numbering, block by block: an operation whose operator and operand
// nodes match an existing node reuses it, so a common subexpression is one
// node carrying several names. A load is shareable only while no store or
// call can have changed memory (the "epoch"); calls and stores always make a
// node of their own.

struct DagNode {
    std::string label;
    std::vector<int> kids;
    std::vector<std::string> names;
    bool leaf = false;
};

bool commutative(Op op) {
    return op == Op::ADD || op == Op::MUL || op == Op::EQ || op == Op::NE || op == Op::BITAND ||
           op == Op::BITOR || op == Op::BITXOR;
}

std::vector<std::string> dagLines(const IRFunction& fn) {
    std::vector<std::string> out;
    const auto& code = fn.code;
    size_t i = 0;
    int blockNo = 0;
    while (i < code.size()) {
        size_t start = i;
        ++i;
        while (i < code.size() && code[i].op != Op::LABEL &&
               code[i - 1].op != Op::GOTO && code[i - 1].op != Op::IF_FALSE && code[i - 1].op != Op::RET)
            ++i;
        std::vector<DagNode> nodes;
        std::map<std::string, int> cur, leafOf;
        std::set<std::string> globals;   // names a call may change
        std::map<std::tuple<std::string, int, int, int>, int> table;
        std::vector<std::string> stmts;
        std::vector<int> params;
        int epoch = 0, shared = 0;
        auto nodeFor = [&](const Operand& o) {
            if (o.kind == OperandKind::VARIABLE && o.name.find('#') == std::string::npos) globals.insert(o.name);
            if (o.kind == OperandKind::VARIABLE || o.kind == OperandKind::TEMPORARY) {
                auto it = cur.find(o.name);
                if (it != cur.end()) return it->second;
            }
            std::string key = operandText(o);
            auto it = leafOf.find(key);
            if (it != leafOf.end()) return it->second;
            DagNode n;
            // A name's value on entry to the block: b0 in the Dragon book's notation.
            n.label = (o.kind == OperandKind::VARIABLE || o.kind == OperandKind::TEMPORARY) ? key + "\u2080" : key;
            n.leaf = true;
            nodes.push_back(n);
            int id = static_cast<int>(nodes.size()) - 1;
            leafOf[key] = id;
            return id;
        };
        auto attach = [&](const Operand& r, int node) {
            if (r.isNone()) return;
            if (r.kind == OperandKind::VARIABLE && r.name.find('#') == std::string::npos) globals.insert(r.name);
            auto it = cur.find(r.name);
            if (it != cur.end()) {
                auto& old = nodes[static_cast<size_t>(it->second)].names;
                old.erase(std::remove(old.begin(), old.end(), r.name), old.end());
            }
            nodes[static_cast<size_t>(node)].names.push_back(r.name);
            cur[r.name] = node;
        };
        auto make = [&](const std::string& label, std::vector<int> kids) {
            DagNode n;
            n.label = label;
            n.kids = std::move(kids);
            nodes.push_back(n);
            return static_cast<int>(nodes.size()) - 1;
        };
        auto shareable = [&](const std::string& label, int a, int b, int ep) {
            auto key = std::make_tuple(label, a, b, ep);
            auto it = table.find(key);
            if (it != table.end()) { ++shared; return it->second; }
            int id = make(label, b < 0 ? std::vector<int>{a} : std::vector<int>{a, b});
            table[key] = id;
            return id;
        };
        auto ref = [](int id) { return "n" + std::to_string(id); };
        std::string head = "B" + std::to_string(blockNo++);
        for (size_t k = start; k < i; ++k) {
            const Quad& q = code[k];
            switch (q.op) {
                case Op::LABEL: head += " (" + q.result.name + ")"; break;
                case Op::NOP: break;
                case Op::COPY: attach(q.result, nodeFor(q.arg1)); break;
                case Op::GOTO: stmts.push_back("goto " + q.result.name); break;
                case Op::IF_FALSE: stmts.push_back("ifFalse " + ref(nodeFor(q.arg1)) + " goto " + q.result.name); break;
                case Op::RET: stmts.push_back(q.arg1.isNone() ? "ret" : "ret " + ref(nodeFor(q.arg1))); break;
                case Op::PARAM: params.push_back(nodeFor(q.arg1)); break;
                case Op::CALL: {
                    int id = make("call " + q.arg1.name, params);
                    params.clear();
                    ++epoch;
                    // A call may change any global: later reads start from fresh leaves.
                    for (const auto& g : globals) { cur.erase(g); leafOf.erase(g); }
                    if (!q.result.isNone()) attach(q.result, id);
                    else stmts.push_back(ref(id));
                    break;
                }
                case Op::STORE_INDEX: {
                    int id = make("[]=", {nodeFor(q.result), nodeFor(q.arg1), nodeFor(q.arg2)});
                    ++epoch;
                    stmts.push_back(ref(id));
                    break;
                }
                case Op::COPY_BLOCK: {
                    int id = make("copyblock", {nodeFor(q.result), nodeFor(q.arg1), nodeFor(q.arg2)});
                    ++epoch;
                    stmts.push_back(ref(id));
                    break;
                }
                case Op::ALLOC_ARRAY: attach(q.result, make("alloc", {nodeFor(q.arg1)})); break;
                case Op::LOAD_INDEX: attach(q.result, shareable("=[]", nodeFor(q.arg1), nodeFor(q.arg2), epoch)); break;
                case Op::NEG: case Op::NOT: case Op::BITNOT: case Op::TO_INT: case Op::TO_FLOAT:
                    attach(q.result, shareable(opText(q.op), nodeFor(q.arg1), -1, 0));
                    break;
                default: {
                    int a = nodeFor(q.arg1), b = nodeFor(q.arg2);
                    if (commutative(q.op) && b < a) std::swap(a, b);
                    std::string label = opText(q.op);
                    if (q.ty != IntTy::NONE && q.ty != IntTy::I32) label += ":" + std::string(intTyName(q.ty));
                    attach(q.result, shareable(label, a, b, 0));
                    break;
                }
            }
        }
        out.push_back(head + ":" + (shared ? "   (" + std::to_string(shared) + " shared node" + (shared == 1 ? "" : "s") + ")" : ""));
        for (size_t n = 0; n < nodes.size(); ++n) {
            const DagNode& d = nodes[n];
            std::string s = "  " + ref(static_cast<int>(n)) + " = " + d.label;
            for (int kid : d.kids) s += " " + ref(kid);
            if (!d.names.empty()) {
                s += "      [";
                for (size_t j = 0; j < d.names.size(); ++j) s += (j ? ", " : "") + d.names[j];
                s += "]";
            }
            out.push_back(s);
        }
        for (const auto& st : stmts) out.push_back("  " + (st[0] == 'n' ? "effect " + st : st));
    }
    return out;
}

}  // namespace

std::vector<std::string> irViewLines(const IRFunction& fn, const std::string& view) {
    if (view == "dag") return dagLines(fn);
    Triples t(fn);
    std::vector<std::string> rows = t.rows();
    if (view != "indirect") return rows;
    // Indirect triples: the triples, plus the list that orders them. An
    // optimizer reorders the list, never renumbering the triples.
    std::vector<std::string> out{"triples:"};
    for (auto& r : rows) out.push_back("  " + r);
    out.push_back("execution order:");
    for (int k = 0; k < t.total(); ++k) out.push_back("  " + std::to_string(k) + ": (" + std::to_string(k) + ")");
    return out;
}

}  // namespace minic
