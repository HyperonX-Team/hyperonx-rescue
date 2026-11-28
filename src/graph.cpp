#include "graph.hpp"

#include <algorithm>
#include <functional>
#include <numeric>
#include <queue>
#include <set>

namespace rescue {

namespace {

int complexity_bucket(int c) {
    if (c <= 1)
        return 0;
    if (c <= 5)
        return 1;
    if (c <= 10)
        return 2;
    if (c <= 20)
        return 3;
    if (c <= 40)
        return 4;
    return 5;
}

double clamp100(double v) {
    return std::max(0.0, std::min(100.0, v));
}

void add_finding(AnalysisResult& r, std::string rule, std::string severity, std::string message,
                 std::string path, int line, int complexity) {
    r.findings.push_back({std::move(rule), std::move(severity), std::move(message), std::move(path),
                          line, complexity});
}

} // namespace

AnalysisResult analyze(const RepoScan& scan) {
    AnalysisResult result;
    result.scan = scan;
    result.metrics.resize(scan.files.size());

    std::map<std::string, int> fan_in;
    for (const auto& f : scan.files) {
        for (const auto& dep : f.dependencies) {
            fan_in[dep]++;
            result.total_edges++;
        }
    }

    long total_complexity = 0;
    int total_functions = 0;

    for (size_t i = 0; i < scan.files.size(); ++i) {
        const auto& f = scan.files[i];
        FileMetrics m;
        m.path = f.relative_path;
        m.fan_out = static_cast<int>(f.dependencies.size());
        m.fan_in = fan_in.count(f.relative_path) ? fan_in[f.relative_path] : 0;
        m.loc = f.loc();
        m.function_count = static_cast<int>(f.functions.size());
        m.max_nesting = f.max_nesting;
        const int total_lines = f.code_lines + f.comment_lines;
        m.comment_ratio = total_lines == 0 ? 100 : (f.comment_lines * 100) / total_lines;
        m.guarded = f.is_header ? (f.has_include_guard || f.uses_pragma_once) : true;

        int max_c = 0;
        long sum_c = 0;
        int defs = 0;
        for (const auto& fn : f.functions) {
            max_c = std::max(max_c, fn.complexity);
            sum_c += fn.complexity;
            ++defs;
            total_complexity += fn.complexity;
            ++total_functions;
            result.complexity_histogram[std::to_string(complexity_bucket(fn.complexity))]++;
            if (fn.is_definition && (fn.complexity >= 10 || fn.end_line - fn.line > 80)) {
                result.top_functions.push_back({fn.name, f.relative_path, fn.line, fn.complexity,
                                                fn.param_count, fn.nesting_depth});
            }
        }
        m.max_complexity = max_c;
        m.avg_complexity = defs > 0 ? static_cast<int>(sum_c / defs) : 100;
        result.max_file_complexity = std::max(result.max_file_complexity, max_c);

        const int total_coupling = m.fan_in + m.fan_out;
        m.instability = total_coupling == 0 ? 0 : (m.fan_out * 100) / total_coupling;

        // Composite risk: complexity dominates (cyclomatic >10 is a smell), then
        // coupling, volume, nesting, and unresolved markers (todos).
        m.risk = clamp100(0.50 * std::min(100.0, m.max_complexity * 6.0) +
                          0.18 * std::min(100.0, total_coupling * 8.0) +
                          0.14 * std::min(100.0, m.loc / 40.0) +
                          0.10 * std::min(100.0, m.max_nesting * 12.0) +
                          0.08 * std::min(100.0, static_cast<double>(f.todos.size()) * 25.0));
        result.metrics[i] = m;

        // Unguarded header is a real finding.
        if (f.is_header && !m.guarded) {
            add_finding(result, "RESCUE010", "warning",
                        "Header has no include guard or #pragma once", f.relative_path, 1, 0);
        }
        // Very long file.
        if (m.loc > 1000) {
            add_finding(result, "RESCUE011", "note",
                        "File exceeds 1000 lines of code (" + std::to_string(m.loc) + ")",
                        f.relative_path, 1, max_c);
        }
        // Deep nesting.
        if (f.max_nesting >= 5) {
            add_finding(result, "RESCUE012", "warning",
                        "Brace nesting depth " + std::to_string(f.max_nesting) +
                            " (hard to reason about)",
                        f.relative_path, 1, max_c);
        }
        // Per-function complexity findings.
        for (const auto& fn : f.functions) {
            if (!fn.is_definition)
                continue;
            if (fn.complexity >= 20) {
                add_finding(result, "RESCUE002", "error",
                            "Function '" + fn.name + "' has cyclomatic complexity " +
                                std::to_string(fn.complexity) + " (>= 20)",
                            f.relative_path, fn.line, fn.complexity);
            } else if (fn.complexity >= 10) {
                add_finding(result, "RESCUE001", "warning",
                            "Function '" + fn.name + "' has cyclomatic complexity " +
                                std::to_string(fn.complexity) + " (>= 10)",
                            f.relative_path, fn.line, fn.complexity);
            }
            if (fn.param_count >= 6) {
                add_finding(result, "RESCUE013", "note",
                            "Function '" + fn.name + "' takes " + std::to_string(fn.param_count) +
                                " parameters",
                            f.relative_path, fn.line, fn.complexity);
            }
        }
    }

    std::sort(result.top_functions.begin(), result.top_functions.end(),
              [](const FunctionMetric& a, const FunctionMetric& b) {
                  return a.complexity > b.complexity;
              });
    if (result.top_functions.size() > 25)
        result.top_functions.resize(25);

    result.avg_complexity =
        total_functions > 0 ? static_cast<double>(total_complexity) / total_functions : 1.0;

    // Hotspots: files above a risk threshold.
    for (const auto& m : result.metrics) {
        if (m.risk >= 45.0) {
            std::string reason;
            if (m.max_complexity >= 15)
                reason += "high complexity; ";
            else if (m.max_complexity >= 10)
                reason += "elevated complexity; ";
            if (m.fan_in >= 5)
                reason += "heavily depended upon; ";
            if (m.fan_out >= 8)
                reason += "wide fan-out; ";
            if (m.loc > 500)
                reason += "large file; ";
            if (m.max_nesting >= 5)
                reason += "deep nesting; ";
            if (!m.guarded)
                reason += "unguarded header; ";
            if (reason.empty())
                reason = "aggregate risk";
            result.hotspots.push_back(
                {m.path, trim(reason), m.risk, m.max_complexity, m.fan_in, m.loc});
        }
    }
    std::sort(result.hotspots.begin(), result.hotspots.end(),
              [](const Hotspot& a, const Hotspot& b) { return a.score > b.score; });

    // Topological order via Kahn's algorithm. Edge semantics: "file f depends on
    // dep" means dep must be built before f. So indegree[f] = number of deps.
    std::map<std::string, int> indegree;
    std::map<std::string, std::vector<std::string>> dependents; // dep -> files needing it
    for (const auto& f : scan.files) {
        indegree[f.relative_path] = static_cast<int>(f.dependencies.size());
        for (const auto& dep : f.dependencies) {
            dependents[dep].push_back(f.relative_path);
        }
    }
    std::queue<std::string> ready;
    for (const auto& kv : indegree) {
        if (kv.second == 0)
            ready.push(kv.first);
    }
    while (!ready.empty()) {
        const std::string cur = ready.front();
        ready.pop();
        result.build_order.push_back(cur);
        for (const auto& dependent : dependents[cur]) {
            if (--indegree[dependent] == 0) {
                ready.push(dependent);
            }
        }
    }
    std::set<std::string> ordered(result.build_order.begin(), result.build_order.end());
    for (const auto& f : scan.files) {
        if (!ordered.count(f.relative_path)) {
            result.cycles.push_back(f.relative_path);
            add_finding(result, "RESCUE020", "warning",
                        "File participates in an include cycle (cannot be topologically ordered)",
                        f.relative_path, 1, 0);
        }
    }

    // Longest dependency chain depth (DAG longest path, approximate via memoized DFS).
    std::map<std::string, int> depth_memo;
    std::function<int(const std::string&, std::set<std::string>&)> depth =
        [&](const std::string& path, std::set<std::string>& stack) -> int {
        if (depth_memo.count(path))
            return depth_memo[path];
        if (stack.count(path))
            return 0; // cycle guard
        const SourceFile* f = scan.find(path);
        if (!f)
            return 0;
        stack.insert(path);
        int best = 0;
        for (const auto& dep : f->dependencies) {
            best = std::max(best, depth(dep, stack));
        }
        stack.erase(path);
        depth_memo[path] = best + 1;
        return depth_memo[path];
    };
    for (const auto& f : scan.files) {
        std::set<std::string> stack;
        result.max_depth = std::max(result.max_depth, depth(f.relative_path, stack));
    }

    // Health score: penalize average risk, hotspots, cycles, and unguarded headers.
    if (!scan.files.empty()) {
        double avg_risk = 0;
        for (const auto& m : result.metrics)
            avg_risk += m.risk;
        avg_risk /= static_cast<double>(scan.files.size());
        int unguarded = 0;
        for (const auto& m : result.metrics)
            if (!m.guarded)
                ++unguarded;
        double penalty = avg_risk * 0.55 + result.hotspots.size() * 2.0 +
                         result.cycles.size() * 4.0 + unguarded * 1.5;
        result.health_score = clamp100(100.0 - penalty);
    }

    return result;
}

std::string analysis_to_json(const AnalysisResult& r) {
    std::ostringstream o;
    o << "{\n";
    o << "  \"project\": \"" << escape_json(r.scan.project_name) << "\",\n";
    o << "  \"health_score\": " << static_cast<int>(r.health_score) << ",\n";
    o << "  \"avg_complexity\": " << r.avg_complexity << ",\n";
    o << "  \"totals\": {\"files\": " << r.scan.total_files
      << ", \"headers\": " << r.scan.total_headers << ", \"functions\": " << r.scan.total_functions
      << ", \"loc\": " << r.scan.total_loc << ", \"edges\": " << r.total_edges
      << ", \"max_depth\": " << r.max_depth << ", \"cycles\": " << r.cycles.size()
      << ", \"hotspots\": " << r.hotspots.size() << ", \"findings\": " << r.findings.size()
      << "},\n";
    o << "  \"metrics\": [";
    for (size_t i = 0; i < r.metrics.size(); ++i) {
        const auto& m = r.metrics[i];
        if (i)
            o << ",";
        o << "\n    {\"path\": \"" << escape_json(m.path) << "\", \"fan_in\": " << m.fan_in
          << ", \"fan_out\": " << m.fan_out << ", \"instability\": " << m.instability
          << ", \"max_complexity\": " << m.max_complexity
          << ", \"avg_complexity\": " << m.avg_complexity << ", \"functions\": " << m.function_count
          << ", \"loc\": " << m.loc << ", \"comment_ratio\": " << m.comment_ratio
          << ", \"max_nesting\": " << m.max_nesting
          << ", \"guarded\": " << (m.guarded ? "true" : "false")
          << ", \"risk\": " << static_cast<int>(m.risk) << "}";
    }
    o << "\n  ],\n";
    o << "  \"hotspots\": [";
    for (size_t i = 0; i < r.hotspots.size(); ++i) {
        const auto& h = r.hotspots[i];
        if (i)
            o << ",";
        o << "\n    {\"path\": \"" << escape_json(h.path)
          << "\", \"score\": " << static_cast<int>(h.score) << ", \"reason\": \""
          << escape_json(h.reason) << "\"}";
    }
    o << "\n  ],\n";
    o << "  \"top_functions\": [";
    for (size_t i = 0; i < r.top_functions.size() && i < 15; ++i) {
        const auto& f = r.top_functions[i];
        if (i)
            o << ",";
        o << "\n    {\"name\": \"" << escape_json(f.name) << "\", \"file\": \""
          << escape_json(f.file) << "\", \"line\": " << f.line
          << ", \"complexity\": " << f.complexity << ", \"params\": " << f.params
          << ", \"nesting\": " << f.nesting << "}";
    }
    o << "\n  ],\n";
    o << "  \"build_order\": [";
    for (size_t i = 0; i < r.build_order.size(); ++i) {
        if (i)
            o << ", ";
        o << "\"" << escape_json(r.build_order[i]) << "\"";
    }
    o << "],\n";
    o << "  \"cycles\": [";
    for (size_t i = 0; i < r.cycles.size(); ++i) {
        if (i)
            o << ", ";
        o << "\"" << escape_json(r.cycles[i]) << "\"";
    }
    o << "],\n";
    o << "  \"findings\": [";
    for (size_t i = 0; i < r.findings.size() && i < 500; ++i) {
        const auto& f = r.findings[i];
        if (i)
            o << ",";
        o << "\n    {\"rule\": \"" << escape_json(f.rule) << "\", \"severity\": \""
          << escape_json(f.severity) << "\", \"message\": \"" << escape_json(f.message)
          << "\", \"path\": \"" << escape_json(f.path) << "\", \"line\": " << f.line << "}";
    }
    o << "\n  ]\n}\n";
    return o.str();
}

} // namespace rescue
