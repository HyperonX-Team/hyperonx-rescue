#pragma once

#include <string>
#include <vector>

namespace rescue {

// A hand-written C/C++ lexer. Regex scanning of source text is wrong: it counts
// keywords inside strings, comments and preprocessor lines, and mis-detects
// functions split across lines. This tokenizer is the foundation for every
// metric in Rescue, so it must be exactly right.

enum class TokenKind {
    Identifier,
    Number,
    StringLiteral,
    CharLiteral,
    Punctuation,
    Preprocessor,   // whole `#...` logical line (continuations joined)
    Comment,
    Whitespace,
};

struct Token {
    TokenKind kind;
    std::string text;   // raw text (for Preprocessor/Comment the full span)
    int line = 0;       // 1-based line where the token starts
    int column = 0;     // 1-based column
};

// Per-line classification produced alongside tokens.
struct LineInfo {
    bool has_code = false;
    bool has_comment = false;
    bool only_comment = false;  // comment with no code
    bool blank = true;
};

struct LexResult {
    std::vector<Token> tokens;
    std::vector<LineInfo> lines;   // index 0 == line 1
    bool ok = true;
};

LexResult lex(const std::string& source);

// True if the token is a C/C++ keyword that opens a decision point.
bool is_decision_keyword(const std::string& ident);

// True if the identifier is a control-flow keyword (never a function name).
bool is_control_keyword(const std::string& ident);

}  // namespace rescue
