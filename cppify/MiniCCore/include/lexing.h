// Cppify — choose a lexer (roadmap 4.1, 4.3).
#pragma once
#include "diagnostic.h"
#include "token.h"
#include <string>
#include <vector>

namespace minic {

enum class LexerKind { HANDWRITTEN, RE2C, FLEX, NFA, DIRECT };
// --lexer= value for each kind, and back ("" / HANDWRITTEN if unknown).
const char* lexerName(LexerKind k);
LexerKind lexerKindOf(const std::string& name);

struct LexResult {
    std::vector<Token> tokens;
    std::vector<Diagnostic> errors;
};

LexResult lexSource(LexerKind kind, const std::string& source, const std::string& filename);

}  // namespace minic
