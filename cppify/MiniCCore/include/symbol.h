// MiniC-Opt — symbol table
// Owner: Member 2 (Background / Requirements Analyst)
//
// A stack of scoped hash tables, exactly as the report describes: each
// enterScope() pushes a fresh table, each exitScope() pops it, and lookup
// walks the stack from the innermost scope outward so an inner declaration
// shadows an outer one of the same name. Used internally by Sema (Step 3)
// to check the program; it does not need to outlive analysis — offsets and
// resolved types it computes are written back onto the AST itself (see
// VarDecl::storageOffset, Param::storageOffset and Expr::resolvedType in
// ast.h) for IR generation (Step 4) to read directly.
#pragma once
#include "ast.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace minic {

enum class SymbolKind { VARIABLE, PARAMETER, FUNCTION };

struct Symbol {
    SymbolKind  kind;
    TypeSpec    type;              // for FUNCTION: the return type
    std::string name;
    int         scopeLevel = 0;
    int         offset     = 0;    // meaningless for FUNCTION
    std::vector<TypeSpec> paramTypes;   // only populated for FUNCTION
    // Points at the VarDecl::addressTaken / Param::addressTaken of the
    // declaration this symbol came from, so `&x` can flag it from anywhere.
    bool*       addrFlag = nullptr;
};

// Explorer stage 4's view (--dump-scopes, the app's Scopes tab): every scope
// as it was entered, what it was for, and what it declared, kept after the
// scope is popped. Lookups never read it, so it cannot change what Sema decides.
struct ScopeRecord {
    int parent = -1;               // index into SymbolTable::records(); -1 for the global scope
    std::string what;              // "global", "function main", "block", "switch"
    int line = 0;
    std::vector<Symbol> symbols;   // in declaration order
};

class SymbolTable {
public:
    SymbolTable() { enterScope("global"); }   // the outermost (global) scope

    void enterScope(std::string what = "block", int line = 0) {
        scopes_.emplace_back();
        records_.push_back({open_.empty() ? -1 : open_.back(), std::move(what), line, {}});
        open_.push_back(static_cast<int>(records_.size()) - 1);
    }
    void exitScope()  { scopes_.pop_back(); open_.pop_back(); }
    int  currentLevel() const { return static_cast<int>(scopes_.size()) - 1; }

    // Declares `sym` in the innermost scope. False (no insertion) means the
    // name is already declared in THIS scope — a redeclaration, which the
    // caller (Sema) reports; shadowing an outer scope is fine and not
    // reported.
    bool declare(Symbol sym) {
        auto& innermost = scopes_.back();
        if (innermost.count(sym.name)) return false;
        sym.scopeLevel = currentLevel();
        records_[static_cast<size_t>(open_.back())].symbols.push_back(sym);
        innermost.emplace(sym.name, std::move(sym));
        return true;
    }

    // Records a symbol that lives in another table (a function signature)
    // in the current scope's record, without declaring it here.
    void note(Symbol sym) {
        sym.scopeLevel = currentLevel();
        records_[static_cast<size_t>(open_.back())].symbols.push_back(std::move(sym));
    }
    const std::vector<ScopeRecord>& records() const { return records_; }

    // Innermost-outward lookup. Null if not declared in any enclosing scope.
    Symbol* lookup(const std::string& name) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) return &found->second;
        }
        return nullptr;
    }

    // Hands out the next storage slot in the CURRENT function's frame.
    // Reset with resetOffsets() at the start of each FuncDecl (Sema does
    // this) so offsets are function-local, matching one activation record
    // per call rather than one global counter for the whole program.
    int nextOffset() { return offsetCounter_++; }
    void resetOffsets() { offsetCounter_ = 0; }

private:
    std::vector<std::unordered_map<std::string, Symbol>> scopes_;
    int offsetCounter_ = 0;
    std::vector<ScopeRecord> records_;
    std::vector<int> open_;   // records_ index of each scope in scopes_
};

} // namespace minic
