#include "diff.hpp"

#include <algorithm>
#include <map>
#include <sstream>

namespace rescue {

namespace {} // namespace

DiffResult diff_analyses(const AnalysisResult& baseline, const AnalysisResult& current) {
    DiffResult d;
    d.baseline_name = baseline.scan.project_name;
    d.current_name = current.scan.project_name;

    std::map<std::string, const FileMetrics*> before;
    for (const auto& m : baseline.metrics)
        before[m.path] = &m;
    std::map<std::string, const FileMetrics*> after;
    for (const auto& m : current.metrics)
        after[m.path] = &m;

    // Union of paths, sorted.
    std::vector<std::string> paths;
    for (const auto& kv : before)
        paths.push_back(kv.first);
    for (const auto& kv : after) {
        if (!before.count(kv.first))
            paths.push_back(kv.first);
    }
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());

    for (const auto& p : paths) {
        FileDelta fd;
        fd.path = p;
        const FileMetrics* b = before.count(p) ? before[p] : nullptr;
        const FileMetrics* a = after.count(p) ? after[p] : nullptr;
        if (b && a) {
            fd.loc_delta = a->loc - b->loc;
            fd.complexity_delta = a->max_complexity - b->max_complexity;
            fd.function_delta = a->function_count - b->function_count;
            fd.risk_delta = static_cast<int>(a->risk) - static_cast<int>(b->risk);
            fd.fan_in_delta = a->fan_in - b->fan_in;
            const bool changed = fd.loc_delta != 0 || fd.complexity_delta != 0 ||
                                 fd.function_delta != 0 || fd.fan_in_delta != 0;
            fd.status = changed ? "modified" : "unchanged";
            if (changed)
                ++d.modified;
            if (fd.risk_delta >= 5)
                ++d.regressions;
            if (fd.risk_delta <= -5)
                ++d.improvements;
        } else if (a) {
            fd.status = "added";
            fd.loc_delta = a->loc;
            fd.complexity_delta = a->max_complexity;
            fd.function_delta = a->function_count;
            fd.risk_delta = static_cast<int>(a->risk);
            ++d.added;
        } else if (b) {
            fd.status = "removed";
            fd.loc_delta = -b->loc;
            fd.complexity_delta = -b->max_complexity;
            fd.function_delta = -b->function_count;
            fd.risk_delta = -static_cast<int>(b->risk);
            ++d.removed;
        }
        d.files.push_back(fd);
    }

    // Sort files: changed/added/removed first, then by absolute risk delta.
    std::sort(d.files.begin(), d.files.end(), [](const FileDelta& x, const FileDelta& y) {
        auto rank = [](const std::string& s) {
            if (s == "removed")
                return 0;
            if (s == "added")
                return 1;
            if (s == "modified")
                return 2;
            return 3;
        };
        if (rank(x.status) != rank(y.status))
            return rank(x.status) < rank(y.status);
        return std::abs(x.risk_delta) > std::abs(y.risk_delta);
    });

    d.health_delta =
        static_cast<int>(current.health_score) - static_cast<int>(baseline.health_score);
    d.loc_delta = current.scan.total_loc - baseline.scan.total_loc;
    d.functions_delta = current.scan.total_functions - baseline.scan.total_functions;
    d.hotspots_delta =
        static_cast<int>(current.hotspots.size()) - static_cast<int>(baseline.hotspots.size());
    d.cycles_delta =
        static_cast<int>(current.cycles.size()) - static_cast<int>(baseline.cycles.size());
    d.findings_delta =
        static_cast<int>(current.findings.size()) - static_cast<int>(baseline.findings.size());

    // Verdict: a migration is a regression if health fell, new cycles appeared,
    // new hotspots appeared, or too many files got riskier.
    d.regression = false;
    std::vector<std::string> reasons;
    if (d.health_delta < -3) {
        d.regression = true;
        reasons.push_back("health dropped by " + std::to_string(-d.health_delta));
    }
    if (d.cycles_delta > 0) {
        d.regression = true;
        reasons.push_back(std::to_string(d.cycles_delta) + " new cycle(s)");
    }
    if (d.hotspots_delta > 0) {
        d.regression = true;
        reasons.push_back(std::to_string(d.hotspots_delta) + " new hotspot(s)");
    }
    if (d.regressions > 3 && d.regressions > d.improvements) {
        d.regression = true;
        reasons.push_back(std::to_string(d.regressions) + " files got riskier");
    }

    if (d.regression) {
        d.verdict = "REGRESSION: " + [&] {
            std::string s;
            for (size_t i = 0; i < reasons.size(); ++i) {
                if (i)
                    s += "; ";
                s += reasons[i];
            }
            return s;
        }();
    } else if (d.added || d.removed || d.modified) {
        d.verdict = "SAFE: changes are within tolerances";
    } else {
        d.verdict = "NO CHANGE: identical structure";
    }
    return d;
}

std::string diff_to_markdown(const DiffResult& d) {
    std::ostringstream o;
    o << "# Structural Diff\n\n";
    o << "Comparing `" << d.baseline_name << "` (baseline) to `" << d.current_name
      << "` (current).\n\n";
    const bool ok = !d.regression;
    o << "## Verdict: " << (ok ? "SAFE" : "REGRESSION") << "\n\n";
    o << d.verdict << "\n\n";

    o << "## Summary\n\n";
    auto row = [&](const std::string& label, int v) {
        o << "| " << label << " | " << (v > 0 ? "+" : "") << v << " |\n";
    };
    o << "| Metric | Delta |\n|---|---:|\n";
    row("Health score", d.health_delta);
    row("Lines of code", d.loc_delta);
    row("Functions", d.functions_delta);
    row("Hotspots", d.hotspots_delta);
    row("Cycles", d.cycles_delta);
    row("Findings", d.findings_delta);
    o << "\nFiles: " << d.added << " added, " << d.removed << " removed, " << d.modified
      << " modified. " << d.regressions << " riskier, " << d.improvements << " improved.\n\n";

    o << "## Changed files\n\n";
    o << "| Status | File | LOC | Complexity | Risk |\n|---|---|---:|---:|---:|\n";
    int shown = 0;
    for (const auto& f : d.files) {
        if (f.status == "unchanged")
            continue;
        auto sgn = [](int v) { return std::string(v > 0 ? "+" : "") + std::to_string(v); };
        o << "| " << f.status << " | `" << f.path << "` | " << sgn(f.loc_delta) << " | "
          << sgn(f.complexity_delta) << " | " << sgn(f.risk_delta) << " |\n";
        if (++shown >= 100) {
            o << "\n_(truncated at 100 files)_\n";
            break;
        }
    }
    if (shown == 0)
        o << "| — | _no structural changes_ | 0 | 0 | 0 |\n";
    o << "\n---\n\nGenerated by HyperonX Rescue `diff`.\n";
    return o.str();
}

std::string diff_to_json(const DiffResult& d) {
    std::ostringstream o;
    o << "{\"baseline\":\"" << escape_json(d.baseline_name) << "\",\"current\":\""
      << escape_json(d.current_name) << "\",\"regression\":" << (d.regression ? "true" : "false")
      << ",\"verdict\":\"" << escape_json(d.verdict)
      << "\",\"summary\":{\"health_delta\":" << d.health_delta << ",\"loc_delta\":" << d.loc_delta
      << ",\"functions_delta\":" << d.functions_delta << ",\"hotspots_delta\":" << d.hotspots_delta
      << ",\"cycles_delta\":" << d.cycles_delta << ",\"findings_delta\":" << d.findings_delta
      << ",\"added\":" << d.added << ",\"removed\":" << d.removed << ",\"modified\":" << d.modified
      << ",\"regressions\":" << d.regressions << ",\"improvements\":" << d.improvements
      << "},\"files\":[";
    bool first = true;
    for (const auto& f : d.files) {
        if (f.status == "unchanged")
            continue;
        if (!first)
            o << ",";
        first = false;
        o << "{\"path\":\"" << escape_json(f.path) << "\",\"status\":\"" << f.status
          << "\",\"loc_delta\":" << f.loc_delta << ",\"complexity_delta\":" << f.complexity_delta
          << ",\"function_delta\":" << f.function_delta << ",\"risk_delta\":" << f.risk_delta
          << "}";
    }
    o << "]}";
    return o.str();
}

} // namespace rescue
