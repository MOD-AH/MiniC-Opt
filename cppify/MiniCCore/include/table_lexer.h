// Cppify — the Explorer's lexers (stage 1)
//
// The re2c lexer's token rules and actions, with the matching engine
// swapped: flex's compiled scanner (--lexer=flex), a DFA built by Thompson's
// construction, subset construction and Hopcroft's minimization
// (--lexer=nfa), or one built directly from the regular expressions'
// syntax tree with firstpos, lastpos and followpos (--lexer=direct). The
// rules are generated from one list (scripts/gen_lexers.py); only the way the
// longest match is found differs, and every lexer must give the hand-written
// lexer's tokens and diagnostics exactly.
#pragma once
#include "diagnostic.h"
#include "preprocessor.h"
#include "token.h"
#include <memory>
#include <string>
#include <vector>

namespace minic {

enum class RuleKind { SKIP, OPEN_COMMENT, HASH, EMIT, IDENT, HEX, FLOAT, INT, CHAR, BAD_CHAR, STRING, BAD_STRING, ANY };

struct TokenRule {
    std::string regex;   // quoted literals, [classes], ( ) | * + ?
    RuleKind kind;
    Tok tok;             // for EMIT
};
const std::vector<TokenRule>& tokenRules();   // src/lexer/token_rules.cpp (generated)

// The longest match at p (first rule on a tie): its rule, and its end.
class TokenMatcher {
public:
    virtual ~TokenMatcher() = default;
    virtual int match(const char* p, const char* end, const char*& matchEnd) = 0;
};
std::unique_ptr<TokenMatcher> makeMatcher(const std::string& kind);   // flex, nfa, direct

// The automata's sizes, for the app and the tests.
struct LexerAutomatonInfo {
    int rules = 0, byteClasses = 0;
    int nfaStates = 0, subsetStates = 0, minimizedStates = 0;   // Thompson -> subset -> Hopcroft
    int directStates = 0;                                        // followpos, before minimizing
    int directMinimizedStates = 0;   // Hopcroft on the direct DFA: equal to minimizedStates, as
                                     // two DFAs for the same language minimize to the same one
    int positions = 0;                                           // leaves of the syntax tree
};
LexerAutomatonInfo lexerAutomatonInfo();

class TableLexer {
public:
    TableLexer(std::string kind, std::string source, std::string filename);
    std::vector<Token> tokenize();   // always ends with END_OF_FILE
    const std::vector<Diagnostic>& errors() const { return errors_; }

private:
    std::string kind_;
    std::string src_;
    std::string file_;
    std::vector<Diagnostic> errors_;
    Preprocessor pp_;
    std::unique_ptr<TokenMatcher> matcher_;
    const char* cur_ = nullptr;
    const char* lineStart_ = nullptr;
    int line_ = 1;

    void moveTo(const char* p);
    bool atLineStart(const char* p) const;
    void directive(const char* p, int line, int col);
    void expandMacro(const std::string& name, int line, int col, std::vector<Token>& out);
};

}  // namespace minic
