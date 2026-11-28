#pragma once

#include <map>
#include <string>
#include <vector>

#include "util.hpp"

namespace rescue {

struct Function {
    std::string name;
    std::string signature;
    int line = 0;
    int end_line = 0;
    bool is_definition = false;
    int complexity = 1;
    int param_count = 0;
    int nesting_depth = 0;
    bool is_static = false;
    bool is_template = false;
    std::string return_type;
};

struct SourceFile {
    std::string relative_path;
    std::string extension;
    bool is_header = false;
    int total_lines = 0;
    int code_lines = 0;
    int comment_lines = 0;
    int blank_lines = 0;
    int max_nesting = 0;
    bool has_include_guard = false;
    bool uses_pragma_once = false;
    std::vector<std::string> includes_quoted;
    std::vector<std::string> includes_angle;
    std::vector<Function> functions;
    std::vector<std::string> todos;
    // Edges to other scanned files (resolved includes).
    std::vector<std::string> dependencies;

    int loc() const {
        return code_lines + comment_lines;
    }
};

enum class BuildSystem { None, Make, CMake, Autotools, Meson, Bazel, Other };

inline const char* build_system_name(BuildSystem bs) {
    switch (bs) {
    case BuildSystem::Make:
        return "Make";
    case BuildSystem::CMake:
        return "CMake";
    case BuildSystem::Autotools:
        return "Autotools";
    case BuildSystem::Meson:
        return "Meson";
    case BuildSystem::Bazel:
        return "Bazel";
    case BuildSystem::Other:
        return "Other";
    case BuildSystem::None:
    default:
        return "None";
    }
}

struct RepoScan {
    std::string root;
    std::string project_name;
    BuildSystem build_system = BuildSystem::None;
    std::vector<std::string> build_files;
    std::vector<SourceFile> files;
    int total_files = 0;
    int total_functions = 0;
    int total_loc = 0;
    int total_todos = 0;
    int total_headers = 0;
    int total_comments = 0;

    // path -> index into files
    std::map<std::string, int> by_path;

    const SourceFile* find(const std::string& relative_path) const;
};

struct ScanOptions {
    int max_file_bytes = 4 * 1024 * 1024;
    std::vector<std::string> exclude_dirs = {"build",        "out",         "dist",   ".git",
                                             "node_modules", "third_party", "extern", "vendor"};
};

RepoScan scan_repository(const fs::path& root, const ScanOptions& options = {});

std::string scan_to_json(const RepoScan& scan);

} // namespace rescue
