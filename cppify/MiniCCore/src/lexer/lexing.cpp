// Cppify — choose a lexer (see include/lexing.h)
#include "lexing.h"
#include "lexer.h"
#include "lexer_re2c.h"
#include "table_lexer.h"

namespace minic {

const char* lexerName(LexerKind k) {
    switch (k) {
        case LexerKind::RE2C:   return "re2c";
        case LexerKind::FLEX:   return "flex";
        case LexerKind::NFA:    return "nfa";
        case LexerKind::DIRECT: return "direct";
        default:                return "handwritten";
    }
}

LexerKind lexerKindOf(const std::string& name) {
    for (LexerKind k : {LexerKind::RE2C, LexerKind::FLEX, LexerKind::NFA, LexerKind::DIRECT})
        if (name == lexerName(k)) return k;
    return LexerKind::HANDWRITTEN;
}

LexResult lexSource(LexerKind kind, const std::string& source, const std::string& filename) {
    LexResult r;
    if (kind == LexerKind::FLEX || kind == LexerKind::NFA || kind == LexerKind::DIRECT) {
        TableLexer lex(lexerName(kind), source, filename);
        r.tokens = lex.tokenize();
        r.errors = lex.errors();
    } else if (kind == LexerKind::RE2C) {
        Re2cLexer lex(source, filename);
        r.tokens = lex.tokenize();
        r.errors = lex.errors();
    } else {
        Lexer lex(source, filename);
        r.tokens = lex.tokenize();
        r.errors = lex.errors();
    }
    return r;
}

}  // namespace minic
