// Cppify — the exact grammar Bison builds its parser from (Explorer, stage 2)
//
// src/parser/grammar_tables.cpp is generated from Bison's own report by
// scripts/extract_grammar.py; run_all regenerates it and fails if it is
// stale. Terminals are named as Bison prints them ('int', an identifier).
#pragma once
#include "token.h"
#include <string>
#include <utility>
#include <vector>

namespace minic {

struct GrammarRule {
    std::string lhs;
    std::vector<std::string> rhs;
    std::string prec;   // a %prec symbol, or "" for the last terminal's precedence
};

struct PrecLevel {
    std::string symbol;
    int level;          // higher binds tighter
    std::string assoc;  // left, right, nonassoc, precedence
};

struct BisonGrammar {
    std::vector<GrammarRule> rules;                   // rule 0 is $accept: program $end
    std::vector<PrecLevel> precedence;
    std::vector<std::pair<Tok, std::string>> tokens;  // the terminal each token kind is fed as
    std::string typedefName, lexError, end;           // what the token feed substitutes
};

const BisonGrammar& bisonGrammar();

}  // namespace minic
