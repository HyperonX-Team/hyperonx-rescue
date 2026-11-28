#include "lexer.hpp"

#include <cctype>
#include <unordered_set>

namespace rescue {

namespace {

const std::unordered_set<std::string>& decision_keywords() {
    static const std::unordered_set<std::string> kws = {"if",   "for",   "while",
                                                        "case", "catch", "switch"};
    return kws;
}

const std::unordered_set<std::string>& control_keywords() {
    static const std::unordered_set<std::string> kws = {
        "if",       "else",     "for",       "while",    "switch",        "case",
        "default",  "do",       "return",    "break",    "continue",      "goto",
        "sizeof",   "alignof",  "delete",    "new",      "throw",         "try",
        "catch",    "co_await", "co_return", "co_yield", "static_assert", "decltype",
        "noexcept", "typeid",   "using",     "typedef",  "namespace"};
    return kws;
}

bool is_ident_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '$';
}

bool is_ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$';
}

} // namespace

bool is_decision_keyword(const std::string& ident) {
    return decision_keywords().count(ident) > 0;
}

bool is_control_keyword(const std::string& ident) {
    return control_keywords().count(ident) > 0;
}

LexResult lex(const std::string& src) {
    LexResult result;
    const size_t n = src.size();
    size_t i = 0;
    int line = 1;
    int col = 1;

    while (i < n) {
        const char c = src[i];

        // Newline
        if (c == '\n') {
            while (static_cast<int>(result.lines.size()) < line) {
                result.lines.push_back(LineInfo{});
            }
            ++i;
            ++line;
            col = 1;
            continue;
        }

        // Whitespace (other than newline)
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            ++i;
            ++col;
            continue;
        }

        // Line continuation backslash-newline is consumed inside preprocessor
        // and string handling; at top level it is just whitespace.
        if (c == '\\' && i + 1 < n && src[i + 1] == '\n') {
            i += 2;
            ++line;
            col = 1;
            continue;
        }

        const int start_line = line;
        const int start_col = col;

        // Preprocessor directive: `#` at line start (after optional whitespace,
        // already skipped). Capture the full logical line with continuations.
        if (c == '#') {
            size_t j = i;
            std::string text;
            while (j < n) {
                if (src[j] == '\\' && j + 1 < n && src[j + 1] == '\n') {
                    text.push_back('\\');
                    text.push_back('\n');
                    j += 2;
                    ++line;
                    continue;
                }
                if (src[j] == '\n') {
                    break;
                }
                text.push_back(src[j]);
                ++j;
            }
            // Strip a trailing \r if present.
            if (!text.empty() && text.back() == '\r')
                text.pop_back();
            result.tokens.push_back({TokenKind::Preprocessor, text, start_line, start_col});
            while (static_cast<int>(result.lines.size()) < line) {
                result.lines.push_back(LineInfo{});
            }
            // Preprocessor lines count as code, not blank.
            result.lines[static_cast<size_t>(start_line - 1)].blank = false;
            result.lines[static_cast<size_t>(start_line - 1)].has_code = true;
            i = j;
            col = 1;
            continue;
        }

        // Block comment
        if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            size_t j = i + 2;
            int comment_start_line = line;
            while (j + 1 < n && !(src[j] == '*' && src[j + 1] == '/')) {
                if (src[j] == '\n') {
                    while (static_cast<int>(result.lines.size()) < line) {
                        result.lines.push_back(LineInfo{});
                    }
                    result.lines[static_cast<size_t>(line - 1)].has_comment = true;
                    ++line;
                }
                ++j;
            }
            if (j + 1 < n)
                j += 2; // consume */
            while (static_cast<int>(result.lines.size()) < line) {
                result.lines.push_back(LineInfo{});
            }
            result.lines[static_cast<size_t>(comment_start_line - 1)].has_comment = true;
            result.lines[static_cast<size_t>(comment_start_line - 1)].blank = false;
            result.lines[static_cast<size_t>(line - 1)].has_comment = true;
            result.lines[static_cast<size_t>(line - 1)].blank = false;
            result.tokens.push_back({TokenKind::Comment,
                                     std::string(src.begin() + i, src.begin() + j), start_line,
                                     start_col});
            i = j;
            col = 1;
            continue;
        }

        // Line comment
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            size_t j = i;
            while (j < n && src[j] != '\n')
                ++j;
            while (static_cast<int>(result.lines.size()) < line) {
                result.lines.push_back(LineInfo{});
            }
            result.lines[static_cast<size_t>(line - 1)].has_comment = true;
            result.lines[static_cast<size_t>(line - 1)].blank = false;
            result.tokens.push_back({TokenKind::Comment,
                                     std::string(src.begin() + i, src.begin() + j), start_line,
                                     start_col});
            i = j;
            continue;
        }

        // String literal (with optional prefixes like u8, L, R for raw strings)
        {
            size_t p = i;
            bool is_string = false;
            bool raw = false;
            if (c == '"') {
                is_string = true;
            } else if (c == 'R' && p + 1 < n && src[p + 1] == '"') {
                is_string = true;
                raw = true;
                ++p;
            } else if ((c == 'L' || c == 'u' || c == 'U') && p + 1 < n &&
                       (src[p + 1] == '"' || src[p + 1] == '\'')) {
                is_string = true;
                ++p;
                if (src[p] == '\'')
                    is_string = false; // handled as char literal
            }
            if (is_string && src[p] == '"') {
                size_t j = p + 1;
                if (raw) {
                    // Raw string: R"delim(...)delim"
                    size_t delim_start = j;
                    size_t paren = src.find('(', j);
                    std::string delim = paren != std::string::npos
                                            ? src.substr(delim_start, paren - delim_start)
                                            : "";
                    std::string close = ")" + delim + "\"";
                    size_t end = src.find(close, paren == std::string::npos ? j : paren + 1);
                    j = (end == std::string::npos) ? n : end + close.size();
                } else {
                    while (j < n && src[j] != '"') {
                        if (src[j] == '\\' && j + 1 < n) {
                            if (src[j + 1] == '\n') {
                                ++line;
                            }
                            j += 2;
                            continue;
                        }
                        if (src[j] == '\n')
                            ++line;
                        ++j;
                    }
                    if (j < n)
                        ++j; // closing quote
                }
                while (static_cast<int>(result.lines.size()) < line) {
                    result.lines.push_back(LineInfo{});
                }
                result.lines[static_cast<size_t>(start_line - 1)].has_code = true;
                result.lines[static_cast<size_t>(start_line - 1)].blank = false;
                result.tokens.push_back({TokenKind::StringLiteral,
                                         std::string(src.begin() + i, src.begin() + j), start_line,
                                         start_col});
                i = j;
                col = 1;
                continue;
            }
        }

        // Char literal
        if (c == '\'' || ((c == 'L' || c == 'u' || c == 'U') && i + 1 < n && src[i + 1] == '\'')) {
            size_t j = (c == '\'') ? i + 1 : i + 2;
            while (j < n && src[j] != '\'') {
                if (src[j] == '\\' && j + 1 < n) {
                    j += 2;
                    continue;
                }
                ++j;
            }
            if (j < n)
                ++j;
            while (static_cast<int>(result.lines.size()) < line) {
                result.lines.push_back(LineInfo{});
            }
            result.lines[static_cast<size_t>(start_line - 1)].has_code = true;
            result.lines[static_cast<size_t>(start_line - 1)].blank = false;
            result.tokens.push_back({TokenKind::CharLiteral,
                                     std::string(src.begin() + i, src.begin() + j), start_line,
                                     start_col});
            i = j;
            continue;
        }

        // Number
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            (c == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(src[i + 1])))) {
            size_t j = i;
            while (j < n && (std::isalnum(static_cast<unsigned char>(src[j])) || src[j] == '.' ||
                             src[j] == '\'' || src[j] == '_')) {
                ++j;
            }
            while (static_cast<int>(result.lines.size()) < line) {
                result.lines.push_back(LineInfo{});
            }
            result.lines[static_cast<size_t>(start_line - 1)].has_code = true;
            result.lines[static_cast<size_t>(start_line - 1)].blank = false;
            result.tokens.push_back({TokenKind::Number,
                                     std::string(src.begin() + i, src.begin() + j), start_line,
                                     start_col});
            col += static_cast<int>(j - i);
            i = j;
            continue;
        }

        // Identifier / keyword
        if (is_ident_start(c)) {
            size_t j = i + 1;
            while (j < n && is_ident_char(src[j]))
                ++j;
            while (static_cast<int>(result.lines.size()) < line) {
                result.lines.push_back(LineInfo{});
            }
            result.lines[static_cast<size_t>(start_line - 1)].has_code = true;
            result.lines[static_cast<size_t>(start_line - 1)].blank = false;
            result.tokens.push_back({TokenKind::Identifier,
                                     std::string(src.begin() + i, src.begin() + j), start_line,
                                     start_col});
            col += static_cast<int>(j - i);
            i = j;
            continue;
        }

        // Punctuation (single char; multi-char operators are split, which is fine
        // for structural analysis — `::`, `&&`, `->` are handled where needed).
        while (static_cast<int>(result.lines.size()) < line) {
            result.lines.push_back(LineInfo{});
        }
        result.lines[static_cast<size_t>(start_line - 1)].has_code = true;
        result.lines[static_cast<size_t>(start_line - 1)].blank = false;
        result.tokens.push_back({TokenKind::Punctuation, std::string(1, c), start_line, start_col});
        ++i;
        ++col;
    }

    while (static_cast<int>(result.lines.size()) < line) {
        result.lines.push_back(LineInfo{});
    }

    // Finalize comment-only lines: a line with a comment but no code is "only comment".
    for (auto& li : result.lines) {
        li.only_comment = li.has_comment && !li.has_code;
    }

    return result;
}

} // namespace rescue
