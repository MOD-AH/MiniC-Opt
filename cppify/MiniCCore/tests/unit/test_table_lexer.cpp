// Unit tests for the Explorer's lexers (stage 1): the automata the NFA and
// direct-method lexers build from the same token rules.
#include "table_lexer.h"
#include "test_framework.h"

using namespace minic;

// Minimization can only shrink a DFA, and the subset DFA is no bigger than
// the set of NFA state sets it could be.
TEST(lexer_hopcroft_shrinks_the_subset_dfa) {
    LexerAutomatonInfo i = lexerAutomatonInfo();
    CHECK(i.rules > 80);
    CHECK(i.minimizedStates > 0);
    CHECK(i.minimizedStates <= i.subsetStates);
    CHECK(i.subsetStates < i.nfaStates);
}

// Two DFAs for the same language, with the same rule at every accepting
// state, minimize to the same DFA: the direct method and Thompson + subset
// must agree once both are minimized.
TEST(lexer_direct_and_subset_dfas_minimize_to_the_same_size) {
    LexerAutomatonInfo i = lexerAutomatonInfo();
    CHECK_EQ(i.directMinimizedStates, i.minimizedStates);
}

// The longest match wins, and a keyword beats an identifier of the same length.
TEST(lexer_engines_find_the_longest_match_and_the_first_rule) {
    for (const char* kind : {"nfa", "direct", "flex"}) {
        TableLexer lex(kind, "int integer <<= x", "t.c");
        auto toks = lex.tokenize();
        CHECK_EQ(toks.size(), static_cast<size_t>(5));
        CHECK(toks[0].type == Tok::KW_INT);
        CHECK(toks[1].type == Tok::IDENT && toks[1].lexeme == "integer");
        CHECK(toks[2].type == Tok::OP_SHL_ASSIGN);
        CHECK(toks[3].type == Tok::IDENT);
        CHECK(toks[4].type == Tok::END_OF_FILE);
    }
}
