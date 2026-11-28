#include "cli.hpp"

#include <algorithm>
#include <iostream>
#include <map>

#include "characterization.hpp"
#include "diff.hpp"
#include "graph.hpp"
#include "html_map.hpp"
#include "migration.hpp"
#include "sarif.hpp"
#include "scanner.hpp"
#include "util.hpp"

namespace rescue {

namespace {

struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> flags;
    bool has(const std::string& k) const {
        return flags.count(k) > 0;
    }
    std::string get(const std::string& k, const std::string& def = "") const {
        auto it = flags.find(k);
        return it == flags.end() ? def : it->second;
    }
};

Args parse_args(const std::vector<std::string>& argv) {
    Args a;
    for (size_t i = 0; i < argv.size(); ++i) {
        const std::string& s = argv[i];
        if (starts_with(s, "--")) {
            std::string key = s.substr(2);
            std::string value = "true";
            const auto eq = key.find('=');
            if (eq != std::string::npos) {
                value = key.substr(eq + 1);
                key = key.substr(0, eq);
            } else if (i + 1 < argv.size() && !starts_with(argv[i + 1], "--")) {
                static const std::vector<std::string> valued = {
                    "out",     "json",     "type",    "framework", "format",      "max-files",
                    "out-dir", "baseline", "current", "fail-on",   "min-severity"};
                for (const auto& v : valued) {
                    if (key == v) {
                        value = argv[++i];
                        break;
                    }
                }
            }
            a.flags[key] = value;
        } else {
            a.positional.push_back(s);
        }
    }
    return a;
}

std::string severity_label(double risk) {
    if (risk >= 55)
        return "HIGH";
    if (risk >= 30)
        return "MEDIUM";
    return "LOW";
}

} // namespace

const char* cli_usage() {
    return R"(HyperonX Rescue - make abandoned software maintainable again

USAGE:
  rescue <command> <repo-path> [options]

COMMANDS:
  scan <repo>            Analyze structure: files, functions, LOC, complexity, findings
  map <repo>             Generate a self-contained interactive HTML report
  characterize <repo>    Generate a characterization-test baseline suite (C++)
  plan <repo>            Propose small, reviewable modernization steps
  diff <baseline> <cur>  Compare two repos/snapshots and detect regressions
  sarif <repo>           Emit SARIF 2.1.0 for GitHub code scanning
  report <repo>          Run everything and write map + baseline + plan + JSON + SARIF
  help                   Show this help

OPTIONS:
  --json <file>          Write machine-readable JSON (scan/report)
  --out <file>           Output path for map (default: rescue-map.html),
                         plan (rescue-PLAN.md), characterize
                         (tests/characterization_baseline.cpp), or diff
  --type <t>             Migration type: make-to-cmake (default),
                         untested-to-tested, monolith-to-modules
  --format <fmt>         Output format: md | json | sarif (default depends on command)
  --framework <name>     Characterization framework: catch2|gtest|assert
  --out-dir <dir>        Directory for all report artifacts (default: .)
  --fail-on <sev>        diff: exit 1 on regression; sarif: exit 1 if findings >= sev
                         (sev: error|warning|note)
  --min-severity <sev>   Minimum severity to emit in SARIF (default: note)

EXIT CODES:
  0 success   1 usage/error   2 no source files found
  diff: 0 = safe, 1 = regression detected
  sarif: with --fail-on, 1 = findings at/above threshold
)";
}

CliResult run_cli(const std::vector<std::string>& argv) {
    CliResult result;
    if (argv.empty()) {
        result.output = cli_usage();
        return result;
    }

    const std::string command = argv[0];
    if (command == "help" || command == "--help" || command == "-h") {
        result.output = cli_usage();
        return result;
    }
    if (command == "--version" || command == "version") {
        result.output = "hyperonx-rescue 0.2.0\n";
        return result;
    }

    std::vector<std::string> rest(argv.begin() + 1, argv.end());

    // `diff` takes two positional repo paths.
    if (command == "diff") {
        Args args = parse_args(rest);
        if (args.positional.size() < 2) {
            result.exit_code = 1;
            result.error = "error: diff requires <baseline-repo> <current-repo>\n";
            return result;
        }
        const std::string base = args.positional[0];
        const std::string cur = args.positional[1];
        for (const auto& p : {base, cur}) {
            if (!fs::exists(p)) {
                result.exit_code = 1;
                result.error = "error: path does not exist: " + p + "\n";
                return result;
            }
        }
        const AnalysisResult a = analyze(scan_repository(base));
        const AnalysisResult b = analyze(scan_repository(cur));
        const DiffResult d = diff_analyses(a, b);

        if (args.get("format") == "json") {
            result.output = diff_to_json(d) + "\n";
        } else {
            const std::string out = args.get("out", "");
            if (!out.empty()) {
                if (!write_file(out, diff_to_markdown(d))) {
                    result.exit_code = 1;
                    result.error = "error: could not write " + out + "\n";
                    return result;
                }
                std::ostringstream o;
                o << d.verdict << "\nDiff written to " << out << "\n";
                result.output = o.str();
            } else {
                result.output = diff_to_markdown(d);
            }
        }
        result.exit_code = d.regression ? 1 : 0;
        return result;
    }

    if (command == "sarif") {
        Args args = parse_args(rest);
        if (args.positional.empty()) {
            result.exit_code = 1;
            result.error = "error: sarif requires <repo-path>\n";
            return result;
        }
        const std::string repo = args.positional.front();
        if (!fs::exists(repo)) {
            result.exit_code = 1;
            result.error = "error: path does not exist: " + repo + "\n";
            return result;
        }
        const AnalysisResult analysis = analyze(scan_repository(repo));
        if (analysis.scan.files.empty()) {
            result.exit_code = 2;
            result.error = "error: no C/C++ source files found in " + repo + "\n";
            return result;
        }
        const std::string sarif = analysis_to_sarif(analysis);
        if (args.has("out")) {
            const std::string out = args.get("out");
            if (!write_file(out, sarif)) {
                result.exit_code = 1;
                result.error = "error: could not write " + out + "\n";
                return result;
            }
            std::ostringstream o;
            o << "SARIF written to " << out << " (" << analysis.findings.size() << " findings)\n";
            result.output = o.str();
        } else {
            result.output = sarif;
        }
        if (args.has("fail-on")) {
            const std::string sev = args.get("fail-on");
            int thresh = 3;
            if (sev == "error")
                thresh = 1;
            else if (sev == "warning")
                thresh = 2;
            int worst = 99;
            for (const auto& f : analysis.findings) {
                int s = f.severity == "error" ? 1 : f.severity == "warning" ? 2 : 3;
                worst = std::min(worst, s);
            }
            if (worst <= thresh)
                result.exit_code = 1;
        }
        return result;
    }

    Args args = parse_args(rest);
    if (args.positional.empty()) {
        result.exit_code = 1;
        result.error = "error: missing <repo-path>\n\n" + std::string(cli_usage());
        return result;
    }
    const std::string repo = args.positional.front();

    if (!fs::exists(repo)) {
        result.exit_code = 1;
        result.error = "error: path does not exist: " + repo + "\n";
        return result;
    }

    const AnalysisResult analysis = analyze(scan_repository(repo));
    if (analysis.scan.files.empty()) {
        result.exit_code = 2;
        result.error = "error: no C/C++ source files found in " + repo + "\n";
        return result;
    }

    if (command == "scan") {
        std::ostringstream o;
        o << "Repository: " << analysis.scan.project_name << "\n";
        o << "Build system: " << build_system_name(analysis.scan.build_system) << "\n";
        o << "Health: " << static_cast<int>(analysis.health_score) << "/100\n\n";
        o << "Files: " << analysis.scan.total_files << " (headers: " << analysis.scan.total_headers
          << ")"
          << "  Functions: " << analysis.scan.total_functions
          << "  LOC: " << analysis.scan.total_loc << "  Edges: " << analysis.total_edges << "\n";
        o << "Avg complexity: " << analysis.avg_complexity
          << "  Max: " << analysis.max_file_complexity << "  Depth: " << analysis.max_depth
          << "  Cycles: " << analysis.cycles.size() << "\n";
        o << "Findings: " << analysis.findings.size() << "\n\n";

        o << "Top hotspots by risk:\n";
        if (analysis.hotspots.empty()) {
            o << "  (none above threshold)\n";
        }
        for (size_t i = 0; i < analysis.hotspots.size() && i < 10; ++i) {
            const auto& h = analysis.hotspots[i];
            o << "  [" << severity_label(h.score) << " " << static_cast<int>(h.score) << "] "
              << h.path << "  (" << h.reason << ")\n";
        }
        if (!analysis.top_functions.empty()) {
            o << "\nMost complex functions:\n";
            for (size_t i = 0; i < analysis.top_functions.size() && i < 8; ++i) {
                const auto& fn = analysis.top_functions[i];
                o << "  cx=" << fn.complexity << "  " << fn.name << "  (" << fn.file << ":"
                  << fn.line << ")\n";
            }
        }
        if (args.has("json")) {
            const std::string out = args.get("json");
            if (!write_file(out, analysis_to_json(analysis))) {
                result.exit_code = 1;
                result.error = "error: could not write " + out + "\n";
                return result;
            }
            o << "\nJSON written to " << out << "\n";
        }
        result.output = o.str();
        return result;
    }

    if (command == "map") {
        const std::string out = args.get("out", "rescue-map.html");
        if (!write_file(out, render_html_map(analysis))) {
            result.exit_code = 1;
            result.error = "error: could not write " + out + "\n";
            return result;
        }
        std::ostringstream o;
        o << "Interactive report written to " << out << "\n";
        o << "  " << analysis.scan.total_files << " files, " << analysis.total_edges << " edges, "
          << analysis.hotspots.size() << " hotspots, " << analysis.findings.size() << " findings\n";
        o << "  Open it in a browser to explore the architecture.\n";
        result.output = o.str();
        return result;
    }

    if (command == "characterize") {
        const std::string out = args.get("out", "tests/characterization_baseline.cpp");
        CharacterizationOptions opts;
        opts.framework = args.get("framework", "catch2");
        if (args.has("max-files")) {
            opts.max_files = std::max(1, std::stoi(args.get("max-files", "40")));
        }
        if (!write_file(out, generate_characterization_suite(analysis, opts))) {
            result.exit_code = 1;
            result.error = "error: could not write " + out + "\n";
            return result;
        }
        std::ostringstream o;
        o << "Characterization baseline written to " << out << "\n";
        o << "  Pins " << analysis.scan.total_files << " files, " << analysis.scan.total_functions
          << " functions, " << analysis.scan.total_loc << " LOC, " << analysis.top_functions.size()
          << " complexity ceilings.\n";
        o << "  Compile and run it, then commit BEFORE changing any code.\n";
        result.output = o.str();
        return result;
    }

    if (command == "plan") {
        MigrationType type = MigrationType::MakeToCMake;
        const std::string t = args.get("type", "make-to-cmake");
        if (t == "untested-to-tested")
            type = MigrationType::UntestedToTested;
        else if (t == "monolith-to-modules")
            type = MigrationType::MonolithToModules;
        else if (t != "make-to-cmake") {
            result.exit_code = 1;
            result.error = "error: unknown --type '" + t + "'\n";
            return result;
        }

        const MigrationPlan plan = build_migration_plan(analysis, type);
        if (args.get("format") == "json") {
            std::ostringstream o;
            o << "{\"project\":\"" << escape_json(plan.project) << "\","
              << "\"type\":\"" << migration_name(plan.type) << "\","
              << "\"summary\":\"" << escape_json(plan.summary) << "\",\"steps\":[";
            for (size_t i = 0; i < plan.steps.size(); ++i) {
                const auto& s = plan.steps[i];
                if (i)
                    o << ",";
                o << "{\"order\":" << s.order << ",\"title\":\"" << escape_json(s.title)
                  << "\",\"target\":\"" << escape_json(s.target) << "\",\"risk\":\""
                  << risk_name(s.risk) << "\",\"automated\":" << (s.automated ? "true" : "false")
                  << "}";
            }
            o << "]}\n";
            result.output = o.str();
            return result;
        }

        const std::string out = args.get("out", "rescue-PLAN.md");
        if (!write_file(out, plan_to_markdown(plan))) {
            result.exit_code = 1;
            result.error = "error: could not write " + out + "\n";
            return result;
        }
        std::ostringstream o;
        o << "Migration plan written to " << out << "\n";
        o << "  Strategy: " << migration_name(plan.type) << "\n";
        o << "  " << plan.steps.size() << " steps\n";
        result.output = o.str();
        return result;
    }

    if (command == "report") {
        const std::string dir = args.get("out-dir", ".");
        const fs::path base(dir);
        const fs::path map_path = base / "rescue-map.html";
        const fs::path plan_path = base / "rescue-PLAN.md";
        const fs::path json_path = base / "rescue-scan.json";
        const fs::path sarif_path = base / "rescue.sarif";
        const fs::path test_path = base / "tests" / "characterization_baseline.cpp";

        MigrationType type = MigrationType::MakeToCMake;
        const std::string t = args.get("type", "make-to-cmake");
        if (t == "untested-to-tested")
            type = MigrationType::UntestedToTested;
        else if (t == "monolith-to-modules")
            type = MigrationType::MonolithToModules;

        bool ok = true;
        ok = write_file(map_path, render_html_map(analysis)) && ok;
        ok = write_file(json_path, analysis_to_json(analysis)) && ok;
        ok = write_file(sarif_path, analysis_to_sarif(analysis)) && ok;
        ok = write_file(plan_path, plan_to_markdown(build_migration_plan(analysis, type))) && ok;
        ok = write_file(test_path, generate_characterization_suite(analysis)) && ok;

        if (!ok) {
            result.exit_code = 1;
            result.error = "error: failed writing one or more report artifacts\n";
            return result;
        }
        std::ostringstream o;
        o << "Rescue report generated in " << dir << "\n\n";
        o << "  " << map_path.string() << "  (open in a browser)\n";
        o << "  " << json_path.string() << "\n";
        o << "  " << sarif_path.string() << "  (GitHub code scanning)\n";
        o << "  " << plan_path.string() << "\n";
        o << "  " << test_path.string() << "\n\n";
        o << "System health: " << static_cast<int>(analysis.health_score) << "/100, "
          << analysis.findings.size() << " findings\n";
        result.output = o.str();
        return result;
    }

    result.exit_code = 1;
    result.error = "error: unknown command '" + command + "'\n\n" + cli_usage();
    return result;
}

} // namespace rescue
