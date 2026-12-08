// Cppify — textbook table-driven parsers (Explorer, stage 2)
//
// --parser=ll1|lr0|slr|lalr|clr builds that method's tables from the exact
// grammar Bison uses (grammar_tables.h) and parses with them. Conflicts are
// settled only the way Bison settles them (precedence, which decides the
// dangling else); a method whose table still has conflicts reports them and
// does not parse.
//
// The parser decides acceptance and reports the first syntax error, at the
// token where its table has no move. The grammar is unambiguous, so every
// method that accepts derives the same tree; it is built by the grammar's
// own actions (Bison's), so the AST is identical by construction. Typedef
// names are told apart exactly as Bison's token feed does (the "lexer hack"):
// the terminal sequence is the one Bison read.
#pragma once
#include "ast.h"
#include "diagnostic.h"
#include "token.h"
#include <memory>
#include <string>
#include <vector>

namespace minic {

struct ParserReport {
    std::string method;                   // ll1, lr0, slr, lalr, clr
    int states = 0;                       // LR: automaton states; LL(1): table cells in use
    int rules = 0;                        // productions (LL(1): after its rewriting)
    int terminals = 0, nonterminals = 0;
    int conflictCount = 0;                // unresolved: this method cannot parse the grammar
    std::vector<std::string> conflicts;   // the first few, described
    std::vector<std::string> resolved;    // settled by precedence (the dangling else)
    std::vector<std::string> notes;       // what was done to the grammar
    std::vector<std::string> steps;       // the parse, one move per line, capped
    bool parsed = false, accepted = false;
};

class TableFrontEnd {
public:
    TableFrontEnd(std::string method, std::vector<Token> tokens, std::string filename);
    // Never returns null; syntax errors (or the table's conflicts) are in errors().
    std::unique_ptr<Program> parseProgram();
    const std::vector<Diagnostic>& errors() const { return sink_.all(); }
    const ParserReport& report() const { return report_; }

private:
    std::string method_;
    std::vector<Token> toks_;
    std::string file_;
    DiagnosticSink sink_;
    ParserReport report_;
};

// The tables' facts with no program: --parser-report and the tests.
ParserReport describeTables(const std::string& method);

}  // namespace minic
