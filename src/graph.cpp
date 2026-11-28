#include "graph.hpp"

#include <algorithm>
#include <functional>
#include <numeric>
#include <queue>
#include <set>

namespace rescue {

namespace {

int complexity_bucket(int c) {
    if (c <= 1) return 0;
    if (c <= 5) return 1;
    if (c <= 10) return 2;
    if (c <= 20) return 3;
    if (c <= 40) return 4;
    return 5;
}

}  // namespace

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

    for (size_t i = 0; i < scan.files.size(); ++i) {
        const auto& f = scan.files[i];
        FileMetrics m;
        m.path = f.relative_path;
        m.fan_out = static_cast<int>(f.dependencies.size());
        m.fan_in = fan_in.count(f.relative_path) ? fan_in[f.relative_path] : 0;
        m.loc = f.loc();
        m.function_count = static_cast<int>(f.functions.size());

        int max_c = 0;
        for (const auto& fn : f.functions) {
            max_c = std::max(max_c, fn.complexity);
            result.complexity_histogram[std::to_string(complexity_bucket(fn.complexity))]++;
        }
        m.max_complexity = max_c;

        const int total_coupling = m.fan_in + m.fan_out;
        m.instability = total_coupling == 0 ? 0 : (m.fan_out * 100) / total_coupling;

        // Composite risk: complexity dominates (cyclomatic >10 is a smell), then
        // coupling, volume, and unresolved markers (todos).
        m.risk = std::min(100.0,
                          0.55 * std::min(100.0, m.max_complexity * 6.0) +
                              0.20 * std::min(100.0, total_coupling * 8.0) +
                              0.15 * std::min(100.0, m.loc / 40.0) +
                              0.10 * std::min(100.0, static_cast<double>(f.todos.size()) * 25.0));
        result.metrics[i] = m;
    }

    // Hotspots: files above a risk threshold.
    for (const auto& m : result.metrics) {
        if (m.risk >= 55.0) {
            std::string reason;
            if (m.max_complexity >= 15) reason += "high complexity; ";
            if (m.fan_in >= 5) reason += "heavily depended upon; ";
            if (m.fan_out >= 8) reason += "wide fan-out; ";
            if (m.loc > 1000) reason += "large file; ";
            if (reason.empty()) reason = "aggregate risk";
            result.hotspots.push_back({m.path, trim(reason), m.risk});
        }
    }
    std::sort(result.hotspots.begin(), result.hotspots.end(),
              [](const Hotspot& a, const Hotspot& b) { return a.score > b.score; });

    // Topological order via Kahn's algorithm. Edge semantics: "file f depends on
    // dep" means dep must be built before f. So indegree[f] = number of deps.
    std::map<std::string, int> indegree;
    std::map<std::string, std::vector<std::string>> dependents;  // dep -> files needing it
    for (const auto& f : scan.files) {
        indegree[f.relative_path] = static_cast<int>(f.dependencies.size());
        for (const auto& dep : f.dependencies) {
            dependents[dep].push_back(f.relative_path);
        }
    }
    std::queue<std::string> ready;
    for (const auto& kv : indegree) {
        if (kv.second == 0) ready.push(kv.first);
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
        }
    }

    // Longest dependency chain depth (DAG longest path, approximate via memoized DFS).
    std::map<std::string, int> depth_memo;
    std::function<int(const std::string&, std::set<std::string>&)> depth =
        [&](const std::string& path, std::set<std::string>& stack) -> int {
        if (depth_memo.count(path)) return depth_memo[path];
        if (stack.count(path)) return 0;  // cycle guard
        const SourceFile* f = scan.find(path);
        if (!f) return 0;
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

    // Health score: penalize hotspots, cycles, unreturned risk.
    if (!scan.files.empty()) {
        double avg_risk = 0;
        for (const auto& m : result.metrics) avg_risk += m.risk;
        avg_risk /= static_cast<double>(scan.files.size());
        double penalty = avg_risk * 0.6 + result.hotspots.size() * 2.0 +
                         result.cycles.size() * 4.0;
        result.health_score = std::max(0.0, 100.0 - penalty);
    }

    return result;
}

std::string analysis_to_json(const AnalysisResult& r) {
    std::ostringstream o;
    o << "{\n";
    o << "  \"project\": \"" << escape_json(r.scan.project_name) << "\",\n";
    o << "  \"health_score\": " << static_cast<int>(r.health_score) << ",\n";
    o << "  \"totals\": {\"files\": " << r.scan.total_files
      << ", \"functions\": " << r.scan.total_functions
      << ", \"loc\": " << r.scan.total_loc
      << ", \"edges\": " << r.total_edges
      << ", \"max_depth\": " << r.max_depth
      << ", \"cycles\": " << r.cycles.size()
      << ", \"hotspots\": " << r.hotspots.size() << "},\n";
    o << "  \"metrics\": [";
    for (size_t i = 0; i < r.metrics.size(); ++i) {
        const auto& m = r.metrics[i];
        if (i) o << ",";
        o << "\n    {\"path\": \"" << escape_json(m.path) << "\", \"fan_in\": " << m.fan_in
          << ", \"fan_out\": " << m.fan_out << ", \"instability\": " << m.instability
          << ", \"max_complexity\": " << m.max_complexity
          << ", \"functions\": " << m.function_count
          << ", \"loc\": " << m.loc << ", \"risk\": " << static_cast<int>(m.risk) << "}";
    }
    o << "\n  ],\n";
    o << "  \"hotspots\": [";
    for (size_t i = 0; i < r.hotspots.size(); ++i) {
        const auto& h = r.hotspots[i];
        if (i) o << ",";
        o << "\n    {\"path\": \"" << escape_json(h.path) << "\", \"score\": "
          << static_cast<int>(h.score) << ", \"reason\": \"" << escape_json(h.reason) << "\"}";
    }
    o << "\n  ],\n";
    o << "  \"build_order\": [";
    for (size_t i = 0; i < r.build_order.size(); ++i) {
        if (i) o << ", ";
        o << "\"" << escape_json(r.build_order[i]) << "\"";
    }
    o << "],\n";
    o << "  \"cycles\": [";
    for (size_t i = 0; i < r.cycles.size(); ++i) {
        if (i) o << ", ";
        o << "\"" << escape_json(r.cycles[i]) << "\"";
    }
    o << "]\n}\n";
    return o.str();
}

}  // namespace rescue
