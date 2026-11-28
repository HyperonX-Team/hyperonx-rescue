#include "scanner.hpp"

#include <cstring>
#include <set>

#include "lexer.hpp"

namespace rescue {

namespace {

bool is_excluded(const fs::path& dir, const ScanOptions& options) {
    const std::string name = dir.filename().string();
    for (const auto& ex : options.exclude_dirs) {
        if (name == ex) {
            return true;
        }
    }
    return false;
}

// --- Token-driven structural analysis -------------------------------------

struct NestingTracker {
    int depth = 0;
    int max_depth = 0;
    void on_open() {
        ++depth;
        if (depth > max_depth)
            max_depth = depth;
    }
    void on_close() {
        if (depth > 0)
            --depth;
    }
};

// Scan tokens and extract function definitions and declarations.
void extract_functions(SourceFile& file, const std::vector<Token>& tokens) {
    // A function definition looks like:
    //   <type tokens> <name> ( params ) [qualifiers] { ... }
    // We walk tokens, tracking brace depth. A candidate is a `(` that is preceded
    // by an identifier which is not a control keyword, at brace depth 0 or class
    // scope, followed by a matching `)` and then (possibly after qualifiers) `{`.

    // Track brace depth, skipping string/comment/preprocessor tokens.
    std::vector<int> brace_depth_at(tokens.size(), 0);
    int depth = 0;
    NestingTracker file_nesting;
    for (size_t i = 0; i < tokens.size(); ++i) {
        brace_depth_at[i] = depth;
        const Token& t = tokens[i];
        if (t.kind == TokenKind::Punctuation) {
            if (t.text == "{") {
                ++depth;
                file_nesting.on_open();
            } else if (t.text == "}") {
                --depth;
                if (depth < 0)
                    depth = 0;
            }
        }
    }
    file.max_nesting = file_nesting.max_depth;

    for (size_t i = 1; i < tokens.size(); ++i) {
        const Token& t = tokens[i];
        if (t.kind != TokenKind::Punctuation || t.text != "(")
            continue;
        const Token& prev = tokens[i - 1];
        if (prev.kind != TokenKind::Identifier)
            continue;
        if (is_control_keyword(prev.text))
            continue;
        // Array index / macro-like `FOO(...)` at statement level is ambiguous;
        // we require the call/def to be followed by a body brace or a `;`.
        if (brace_depth_at[i] != 0) {
            // Could be a member function inside a class body (depth 1). Allow depth 1
            // when the enclosing construct looks like a type, but keep it simple:
            // only top-level and single-level (class) scopes are candidates.
            if (brace_depth_at[i] != 1)
                continue;
        }

        // Find matching ')'
        int paren = 0;
        size_t j = i;
        int param_count = 0;
        bool saw_comma = false;
        for (; j < tokens.size(); ++j) {
            const Token& tk = tokens[j];
            if (tk.kind != TokenKind::Punctuation)
                continue;
            if (tk.text == "(")
                ++paren;
            else if (tk.text == ")") {
                --paren;
                if (paren == 0)
                    break;
            } else if (tk.text == "," && paren == 1) {
                saw_comma = true;
                ++param_count;
            }
        }
        if (j >= tokens.size())
            continue;
        if (paren != 0)
            continue;

        // Count params: commas + 1 if there is a non-empty parameter list.
        bool empty_params = true;
        for (size_t k = i + 1; k < j; ++k) {
            if (!(tokens[k].kind == TokenKind::Punctuation && tokens[k].text == " ")) {
                if (tokens[k].kind != TokenKind::Comment) {
                    empty_params = false;
                    break;
                }
            }
        }
        int params = empty_params ? 0 : (saw_comma ? param_count + 1 : 1);

        // After ')', allow qualifiers (const, noexcept, override, -> ret, etc.)
        // until we hit '{' (definition), ';' (declaration), or something else.
        size_t k = j + 1;
        bool is_def = false;
        bool gave_up = false;
        int qualifier_tokens = 0;
        while (k < tokens.size()) {
            const Token& tk = tokens[k];
            if (tk.kind == TokenKind::Preprocessor || tk.kind == TokenKind::Comment) {
                ++k;
                continue;
            }
            if (tk.kind == TokenKind::Punctuation) {
                if (tk.text == "{") {
                    is_def = true;
                    break;
                }
                if (tk.text == ";") {
                    is_def = false;
                    break;
                }
                if (tk.text == "}") {
                    gave_up = true;
                    break;
                }
                if (tk.text == ":" || tk.text == ",") {
                    gave_up = true;
                    break;
                }
            }
            if (tk.kind == TokenKind::Identifier) {
                // qualifiers like const, noexcept, override, final, -> ReturnType
                ++qualifier_tokens;
                if (qualifier_tokens > 6) {
                    gave_up = true;
                    break;
                }
            }
            if (tk.kind == TokenKind::Punctuation && tk.text == "-") {
                ++k;
                continue;
            }
            if (tk.kind == TokenKind::Punctuation && tk.text == ">") {
                ++k;
                continue;
            }
            ++k;
        }
        if (gave_up || k >= tokens.size())
            continue;

        Function fn;
        fn.name = prev.text;
        fn.line = prev.line;
        fn.is_definition = is_def;
        fn.param_count = params;

        // Static detection: any identifier "static" on the declaration line(s).
        for (size_t b = i; b-- > 0;) {
            if (tokens[b].kind == TokenKind::Identifier && tokens[b].text == "static") {
                fn.is_static = true;
                break;
            }
            if (tokens[b].line < prev.line - 2)
                break;
            if (tokens[b].kind == TokenKind::Punctuation &&
                (tokens[b].text == ";" || tokens[b].text == "{" || tokens[b].text == "}")) {
                break;
            }
        }

        // Build a compact signature from the identifier and parameter tokens.
        std::string sig = prev.text + "(";
        for (size_t p = i + 1; p < j; ++p) {
            const Token& pt = tokens[p];
            if (pt.kind == TokenKind::Comment)
                continue;
            if (pt.kind == TokenKind::Preprocessor)
                continue;
            sig += pt.text;
        }
        sig += ")";
        fn.signature = sig;

        if (is_def) {
            // Compute complexity and end line by walking the body.
            int body_depth = 0;
            bool started = false;
            int complexity = 1;
            int max_nest = 0;
            for (size_t b = k; b < tokens.size(); ++b) {
                const Token& bt = tokens[b];
                if (bt.kind == TokenKind::Comment || bt.kind == TokenKind::Preprocessor)
                    continue;
                if (bt.kind == TokenKind::Punctuation) {
                    if (bt.text == "{") {
                        ++body_depth;
                        started = true;
                        if (body_depth > max_nest)
                            max_nest = body_depth;
                    } else if (bt.text == "}") {
                        --body_depth;
                        if (started && body_depth <= 0) {
                            fn.end_line = bt.line;
                            break;
                        }
                    } else if (bt.text == "?") {
                        ++complexity; // ternary
                    }
                } else if (bt.kind == TokenKind::Identifier) {
                    if (is_decision_keyword(bt.text)) {
                        // `if`, `for`, `while`, `case`, `catch`, `switch`
                        ++complexity;
                    } else if (bt.text == "else") {
                        // `else if` handled by `if`; plain `else` adds a path.
                        ++complexity;
                    } else if (bt.text == "&&") {
                        ++complexity;
                    }
                }
                // `&&` and `||` arrive as two punctuation tokens; handle here.
                if (bt.kind == TokenKind::Punctuation && bt.text == "&") {
                    if (b + 1 < tokens.size() && tokens[b + 1].kind == TokenKind::Punctuation &&
                        tokens[b + 1].text == "&") {
                        ++complexity;
                    }
                }
                if (bt.kind == TokenKind::Punctuation && bt.text == "|") {
                    if (b + 1 < tokens.size() && tokens[b + 1].kind == TokenKind::Punctuation &&
                        tokens[b + 1].text == "|") {
                        ++complexity;
                    }
                }
            }
            fn.complexity = complexity;
            fn.nesting_depth = max_nest;
            if (fn.end_line == 0)
                fn.end_line = fn.line;
        } else {
            fn.end_line = fn.line;
        }
        file.functions.push_back(fn);
        // Skip past the body so we don't mis-detect nested calls as functions.
        if (is_def) {
            i = k; // continue from the '{'; the outer loop re-checks
        }
    }
}

void analyze_file(SourceFile& file, const std::string& content) {
    const LexResult lexed = lex(content);
    // Line accounting comes from the lexer so every line falls into exactly one
    // bucket (code, comment, blank) and the totals stay self-consistent.
    file.total_lines = static_cast<int>(lexed.lines.size());

    int code = 0, comment = 0, blank = 0;
    for (const auto& li : lexed.lines) {
        if (li.blank && !li.has_code && !li.has_comment) {
            ++blank;
        } else if (li.only_comment) {
            ++comment;
        } else if (li.has_code) {
            ++code;
        } else if (li.has_comment) {
            ++comment;
        }
    }
    file.code_lines = code;
    file.comment_lines = comment;
    file.blank_lines = blank;

    // Includes + TODOs from preprocessor and comment tokens.
    for (const auto& t : lexed.tokens) {
        if (t.kind == TokenKind::Preprocessor) {
            // Join line continuations but preserve internal spacing so that
            // `#include "foo"` still matches. Only collapse the leading run.
            std::string logical;
            for (size_t k = 0; k < t.text.size(); ++k) {
                char ch = t.text[k];
                if (ch == '\\' && k + 1 < t.text.size() && t.text[k + 1] == '\n') {
                    ++k;
                    continue;
                }
                if (ch == '\n')
                    continue;
                logical.push_back(ch);
            }
            // Find `#include` then skip whitespace to the delimiter.
            auto inc_pos = logical.find("#include");
            if (inc_pos != std::string::npos) {
                size_t p = inc_pos + 8;
                while (p < logical.size() && (logical[p] == ' ' || logical[p] == '\t'))
                    ++p;
                if (p < logical.size() && logical[p] == '"') {
                    auto end = logical.find('"', p + 1);
                    if (end != std::string::npos) {
                        file.includes_quoted.push_back(logical.substr(p + 1, end - p - 1));
                        continue;
                    }
                } else if (p < logical.size() && logical[p] == '<') {
                    auto end = logical.find('>', p + 1);
                    if (end != std::string::npos) {
                        file.includes_angle.push_back(logical.substr(p + 1, end - p - 1));
                        continue;
                    }
                }
                continue;
            }
            if (logical.find("#pragma") != std::string::npos &&
                logical.find("once") != std::string::npos) {
                file.uses_pragma_once = true;
            }
        } else if (t.kind == TokenKind::Comment) {
            // Detect TODO/FIXME markers only inside comments.
            static const char* markers[] = {"TODO", "FIXME", "HACK", "XXX", "BUG", "OPTIMIZE"};
            const std::string upper = [&] {
                std::string s = t.text;
                for (auto& ch : s)
                    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                return s;
            }();
            for (const char* m : markers) {
                auto pos = upper.find(m);
                if (pos != std::string::npos) {
                    std::string rest = trim(t.text.substr(pos + std::strlen(m)));
                    if (!rest.empty() && (rest[0] == ':' || rest[0] == '('))
                        rest = trim(rest.substr(1));
                    if (!rest.empty() && rest.back() == ')')
                        rest.pop_back();
                    file.todos.push_back(std::string(m) + ": " + rest);
                    break;
                }
            }
        }
    }

    // Include guard detection: first preprocessor token is `#ifndef X` and last
    // meaningful token is `#endif`, or `#pragma once` present.
    if (file.is_header && !file.uses_pragma_once) {
        for (const auto& t : lexed.tokens) {
            if (t.kind == TokenKind::Preprocessor) {
                if (t.text.find("#ifndef") != std::string::npos ||
                    t.text.find("#if !defined") != std::string::npos) {
                    file.has_include_guard = true;
                }
                break;
            }
            if (t.kind != TokenKind::Comment)
                break;
        }
    }

    extract_functions(file, lexed.tokens);
}

} // namespace

const SourceFile* RepoScan::find(const std::string& relative_path) const {
    auto it = by_path.find(relative_path);
    if (it == by_path.end())
        return nullptr;
    return &files[static_cast<size_t>(it->second)];
}

RepoScan scan_repository(const fs::path& root, const ScanOptions& options) {
    RepoScan scan;
    scan.root = fs::absolute(root).string();
    // A bare "." or ".." has no meaningful filename; resolve to the real directory
    // name so reports and plans identify the project properly.
    std::error_code name_ec;
    fs::path canonical = fs::weakly_canonical(root, name_ec);
    if (name_ec) canonical = fs::absolute(root, name_ec);
    scan.project_name = canonical.filename().string();
    if (scan.project_name.empty()) scan.project_name = scan.root;

    std::error_code ec;
    if (!fs::exists(root, ec)) {
        return scan;
    }

    std::vector<fs::path> candidates;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path& p = it->path();
        if (it->is_directory(ec)) {
            if (is_excluded(p, options)) {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (!it->is_regular_file(ec))
            continue;
        const std::string filename = p.filename().string();
        if (filename == "Makefile" || filename == "makefile" || filename == "GNUmakefile" ||
            filename == "CMakeLists.txt" || filename == "meson.build" || filename == "BUILD" ||
            filename == "BUILD.bazel" || filename == "configure.ac" || filename == "configure.in") {
            scan.build_files.push_back(fs::relative(p, root, ec).string());
        }
        if (is_source_extension(p.extension().string())) {
            candidates.push_back(p);
        }
    }

    scan.build_system = BuildSystem::None;
    for (const auto& bf : scan.build_files) {
        const std::string name = fs::path(bf).filename().string();
        if (name == "CMakeLists.txt") {
            scan.build_system = BuildSystem::CMake;
            break;
        }
        if (name == "meson.build") {
            scan.build_system = BuildSystem::Meson;
            break;
        }
        if (name == "BUILD" || name == "BUILD.bazel") {
            scan.build_system = BuildSystem::Bazel;
            break;
        }
        if (name == "configure.ac" || name == "configure.in") {
            scan.build_system = BuildSystem::Autotools;
            break;
        }
        if (starts_with(name, "Makefile") || name == "makefile" || name == "GNUmakefile") {
            if (scan.build_system == BuildSystem::None)
                scan.build_system = BuildSystem::Make;
        }
    }

    for (const auto& p : candidates) {
        std::error_code size_ec;
        const auto size = fs::file_size(p, size_ec);
        if (size_ec || size > static_cast<uintmax_t>(options.max_file_bytes)) {
            continue;
        }
        SourceFile file;
        file.relative_path = fs::relative(p, root, ec).generic_string();
        file.extension = p.extension().string();
        file.is_header = is_header_extension(file.extension);
        analyze_file(file, read_file(p));
        scan.files.push_back(std::move(file));
    }

    std::sort(scan.files.begin(), scan.files.end(), [](const SourceFile& a, const SourceFile& b) {
        return a.relative_path < b.relative_path;
    });

    for (int i = 0; i < static_cast<int>(scan.files.size()); ++i) {
        scan.by_path[scan.files[static_cast<size_t>(i)].relative_path] = i;
    }

    // Resolve include edges between scanned files by basename or suffix match.
    std::map<std::string, std::string> by_basename;
    for (const auto& f : scan.files) {
        by_basename[fs::path(f.relative_path).filename().generic_string()] = f.relative_path;
    }
    for (auto& f : scan.files) {
        std::set<std::string> deps;
        for (const auto& inc : f.includes_quoted) {
            const std::string norm = fs::path(inc).generic_string();
            if (scan.by_path.count(norm) && norm != f.relative_path) {
                deps.insert(norm);
                continue;
            }
            const std::string base = fs::path(inc).filename().generic_string();
            auto it2 = by_basename.find(base);
            if (it2 != by_basename.end() && it2->second != f.relative_path) {
                deps.insert(it2->second);
            }
        }
        f.dependencies.assign(deps.begin(), deps.end());
        scan.total_functions += static_cast<int>(f.functions.size());
        scan.total_loc += f.loc();
        scan.total_todos += static_cast<int>(f.todos.size());
        scan.total_comments += f.comment_lines;
        if (f.is_header)
            scan.total_headers++;
    }
    scan.total_files = static_cast<int>(scan.files.size());
    return scan;
}

std::string scan_to_json(const RepoScan& scan) {
    std::ostringstream o;
    o << "{\n";
    o << "  \"project\": \"" << escape_json(scan.project_name) << "\",\n";
    o << "  \"root\": \"" << escape_json(scan.root) << "\",\n";
    o << "  \"build_system\": \"" << build_system_name(scan.build_system) << "\",\n";
    o << "  \"totals\": {\"files\": " << scan.total_files << ", \"headers\": " << scan.total_headers
      << ", \"functions\": " << scan.total_functions << ", \"loc\": " << scan.total_loc
      << ", \"comment_lines\": " << scan.total_comments << ", \"todos\": " << scan.total_todos
      << "},\n";
    o << "  \"files\": [\n";
    for (size_t i = 0; i < scan.files.size(); ++i) {
        const auto& f = scan.files[i];
        o << "    {\n";
        o << "      \"path\": \"" << escape_json(f.relative_path) << "\",\n";
        o << "      \"header\": " << (f.is_header ? "true" : "false") << ",\n";
        o << "      \"loc\": " << f.loc() << ",\n";
        o << "      \"code_lines\": " << f.code_lines << ",\n";
        o << "      \"comment_lines\": " << f.comment_lines << ",\n";
        o << "      \"blank_lines\": " << f.blank_lines << ",\n";
        o << "      \"max_nesting\": " << f.max_nesting << ",\n";
        o << "      \"guarded\": "
          << ((f.has_include_guard || f.uses_pragma_once) ? "true" : "false") << ",\n";
        o << "      \"functions\": [";
        for (size_t j = 0; j < f.functions.size(); ++j) {
            const auto& fn = f.functions[j];
            if (j)
                o << ", ";
            o << "{\"name\": \"" << escape_json(fn.name) << "\", \"line\": " << fn.line
              << ", \"end_line\": " << fn.end_line << ", \"complexity\": " << fn.complexity
              << ", \"params\": " << fn.param_count << ", \"nesting\": " << fn.nesting_depth
              << ", \"static\": " << (fn.is_static ? "true" : "false")
              << ", \"definition\": " << (fn.is_definition ? "true" : "false") << "}";
        }
        o << "],\n";
        o << "      \"includes\": [";
        for (size_t j = 0; j < f.includes_quoted.size(); ++j) {
            if (j)
                o << ", ";
            o << "\"" << escape_json(f.includes_quoted[j]) << "\"";
        }
        o << "],\n";
        o << "      \"dependencies\": [";
        for (size_t j = 0; j < f.dependencies.size(); ++j) {
            if (j)
                o << ", ";
            o << "\"" << escape_json(f.dependencies[j]) << "\"";
        }
        o << "],\n";
        o << "      \"todos\": [";
        for (size_t j = 0; j < f.todos.size(); ++j) {
            if (j)
                o << ", ";
            o << "\"" << escape_json(f.todos[j]) << "\"";
        }
        o << "]\n";
        o << "    }" << (i + 1 == scan.files.size() ? "" : ",") << "\n";
    }
    o << "  ]\n}\n";
    return o.str();
}

} // namespace rescue
