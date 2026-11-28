#include "scanner.hpp"

#include <regex>
#include <set>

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

// Count braces to estimate cyclomatic complexity of a function body.
int estimate_complexity(const std::vector<std::string>& lines, int start_line) {
    static const std::regex decision(
        R"re(\b(if|else\s+if|for|while|case|catch|switch)\b|&&|\|\|)re");
    int complexity = 1;
    int depth = 0;
    bool started = false;
    for (int i = start_line; i >= 0 && i < static_cast<int>(lines.size()); ++i) {
        const std::string& line = lines[static_cast<size_t>(i)];
        std::smatch m;
        std::string::const_iterator search_start = line.cbegin();
        while (std::regex_search(search_start, line.cend(), m, decision)) {
            ++complexity;
            search_start = m.suffix().first;
        }
        for (char c : line) {
            if (c == '{') {
                ++depth;
                started = true;
            } else if (c == '}') {
                --depth;
            }
        }
        if (started && depth <= 0) {
            break;
        }
        if (!started && i - start_line > 3) {
            break;  // declaration without body
        }
    }
    return complexity;
}

bool looks_like_function(const std::string& trimmed_line) {
    if (trimmed_line.empty()) return false;
    if (trimmed_line.front() == '#' || trimmed_line.front() == '/' || trimmed_line.front() == '*') {
        return false;
    }
    static const std::vector<std::string> control = {
        "if", "for", "while", "switch", "catch", "return", "else", "do", "case", "sizeof"};
    for (const auto& c : control) {
        if (starts_with(trimmed_line, c + " ") || starts_with(trimmed_line, c + "(")) {
            return false;
        }
    }
    if (trimmed_line.find('(') == std::string::npos || trimmed_line.find(')') == std::string::npos) {
        return false;
    }
    if (trimmed_line.find('=') != std::string::npos &&
        trimmed_line.find('=') < trimmed_line.find('(')) {
        return false;
    }
    return true;
}

std::string extract_function_name(const std::string& line) {
    const auto paren = line.find('(');
    if (paren == std::string::npos) return "";
    std::string head = line.substr(0, paren);
    // Drop template args roughly and trailing qualifiers.
    const auto last_space = head.find_last_of(" \t*&:");
    if (last_space != std::string::npos) {
        head = head.substr(last_space + 1);
    }
    // Strip leading destructor/operator noise handled loosely.
    return trim(head);
}

void analyze_file(SourceFile& file, const std::string& content) {
    const auto lines = split_lines(content);
    file.total_lines = static_cast<int>(lines.size());

    static const std::regex include_quoted(R"re(^\s*#\s*include\s+"([^"]+)")re");
    static const std::regex include_angle(R"re(^\s*#\s*include\s+<([^>]+)>)re");
    static const std::regex todo_re(
        R"re((TODO|FIXME|HACK|XXX|BUG)\b[:\s]*(.*))re", std::regex::icase);

    bool in_block_comment = false;
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        const std::string& raw = lines[static_cast<size_t>(i)];
        const std::string trimmed = trim(raw);
        std::smatch m;

        if (trimmed.empty()) {
            ++file.blank_lines;
        }

        bool comment_line = in_block_comment;
        if (!comment_line && (starts_with(trimmed, "//") || starts_with(trimmed, "/*") ||
                              starts_with(trimmed, "*"))) {
            comment_line = true;
        }
        if (comment_line) {
            ++file.comment_lines;
        } else {
            ++file.code_lines;
        }

        // Track block comments across lines.
        if (raw.find("/*") != std::string::npos && raw.find("*/") == std::string::npos) {
            in_block_comment = true;
        }
        if (raw.find("*/") != std::string::npos) {
            in_block_comment = false;
        }

        if (std::regex_search(trimmed, m, include_quoted)) {
            file.includes_quoted.push_back(m[1]);
        } else if (std::regex_search(trimmed, m, include_angle)) {
            file.includes_angle.push_back(m[1]);
        }

        if (std::regex_search(trimmed, m, todo_re)) {
            std::string text = trim(m[1].str() + ":" + m[2].str());
            file.todos.push_back(text);
        }

        if (looks_like_function(trimmed)) {
            Function fn;
            fn.name = extract_function_name(trimmed);
            fn.signature = trimmed;
            fn.line = i + 1;
            fn.is_definition = raw.find('{') != std::string::npos ||
                               (i + 1 < static_cast<int>(lines.size()) &&
                                trim(lines[static_cast<size_t>(i + 1)]) == "{");
            fn.complexity = fn.is_definition ? estimate_complexity(lines, i) : 1;
            if (!fn.name.empty()) {
                file.functions.push_back(std::move(fn));
            }
        }
    }
}

}  // namespace

const SourceFile* RepoScan::find(const std::string& relative_path) const {
    auto it = by_path.find(relative_path);
    if (it == by_path.end()) return nullptr;
    return &files[static_cast<size_t>(it->second)];
}

RepoScan scan_repository(const fs::path& root, const ScanOptions& options) {
    RepoScan scan;
    scan.root = fs::absolute(root).string();
    scan.project_name = fs::absolute(root).filename().string();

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
        if (!it->is_regular_file(ec)) continue;
        const std::string filename = p.filename().string();
        if (filename == "Makefile" || filename == "makefile" || filename == "GNUmakefile" ||
            filename == "CMakeLists.txt" || filename == "meson.build" ||
            filename == "BUILD" || filename == "BUILD.bazel" || filename == "configure.ac" ||
            filename == "configure.in") {
            scan.build_files.push_back(fs::relative(p, root, ec).string());
        }
        if (is_source_extension(p.extension().string())) {
            candidates.push_back(p);
        }
    }

    scan.build_system = BuildSystem::None;
    for (const auto& bf : scan.build_files) {
        const std::string name = fs::path(bf).filename().string();
        if (name == "CMakeLists.txt") { scan.build_system = BuildSystem::CMake; break; }
        if (name == "meson.build") { scan.build_system = BuildSystem::Meson; break; }
        if (name == "BUILD" || name == "BUILD.bazel") { scan.build_system = BuildSystem::Bazel; break; }
        if (name == "configure.ac" || name == "configure.in") { scan.build_system = BuildSystem::Autotools; break; }
        if (starts_with(name, "Makefile") || name == "makefile" || name == "GNUmakefile") {
            if (scan.build_system == BuildSystem::None) scan.build_system = BuildSystem::Make;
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

    std::sort(scan.files.begin(), scan.files.end(),
              [](const SourceFile& a, const SourceFile& b) {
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
    o << "  \"totals\": {\"files\": " << scan.total_files << ", \"functions\": "
      << scan.total_functions << ", \"loc\": " << scan.total_loc << ", \"todos\": "
      << scan.total_todos << "},\n";
    o << "  \"files\": [\n";
    for (size_t i = 0; i < scan.files.size(); ++i) {
        const auto& f = scan.files[i];
        o << "    {\n";
        o << "      \"path\": \"" << escape_json(f.relative_path) << "\",\n";
        o << "      \"header\": " << (f.is_header ? "true" : "false") << ",\n";
        o << "      \"loc\": " << f.loc() << ",\n";
        o << "      \"code_lines\": " << f.code_lines << ",\n";
        o << "      \"comment_lines\": " << f.comment_lines << ",\n";
        o << "      \"functions\": [";
        for (size_t j = 0; j < f.functions.size(); ++j) {
            const auto& fn = f.functions[j];
            if (j) o << ", ";
            o << "{\"name\": \"" << escape_json(fn.name) << "\", \"line\": " << fn.line
              << ", \"complexity\": " << fn.complexity
              << ", \"definition\": " << (fn.is_definition ? "true" : "false") << "}";
        }
        o << "],\n";
        o << "      \"includes\": [";
        for (size_t j = 0; j < f.includes_quoted.size(); ++j) {
            if (j) o << ", ";
            o << "\"" << escape_json(f.includes_quoted[j]) << "\"";
        }
        o << "],\n";
        o << "      \"dependencies\": [";
        for (size_t j = 0; j < f.dependencies.size(); ++j) {
            if (j) o << ", ";
            o << "\"" << escape_json(f.dependencies[j]) << "\"";
        }
        o << "],\n";
        o << "      \"todos\": [";
        for (size_t j = 0; j < f.todos.size(); ++j) {
            if (j) o << ", ";
            o << "\"" << escape_json(f.todos[j]) << "\"";
        }
        o << "]\n";
        o << "    }" << (i + 1 == scan.files.size() ? "" : ",") << "\n";
    }
    o << "  ]\n}\n";
    return o.str();
}

}  // namespace rescue
