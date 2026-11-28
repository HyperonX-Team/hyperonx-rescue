// Dependency-free test harness for HyperonX Rescue core.
// No external test framework so the project builds anywhere with just a C++17 compiler.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "cli.hpp"
#include "characterization.hpp"
#include "graph.hpp"
#include "html_map.hpp"
#include "migration.hpp"
#include "scanner.hpp"
#include "util.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (cond) {                                                          \
            ++g_passed;                                                      \
        } else {                                                             \
            ++g_failed;                                                      \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__);          \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        auto _a = (a);                                                       \
        auto _b = (b);                                                       \
        if (_a == _b) {                                                      \
            ++g_passed;                                                      \
        } else {                                                             \
            ++g_failed;                                                      \
            std::printf("  FAIL: %s == %s (line %d)\n", #a, #b, __LINE__);   \
        }                                                                    \
    } while (0)

void test_util() {
    std::printf("test_util\n");
    CHECK(rescue::to_lower("ABC") == "abc");
    CHECK(rescue::ends_with("hello.cpp", ".cpp"));
    CHECK(!rescue::ends_with("hello.cpp", ".c"));
    CHECK(rescue::starts_with("--json", "--"));
    CHECK(rescue::trim("  hi  ") == "hi");
    CHECK(rescue::is_source_extension(".cpp"));
    CHECK(rescue::is_header_extension(".hpp"));
    CHECK(!rescue::is_header_extension(".cpp"));
    CHECK(rescue::escape_json("a\"b") == "a\\\"b");
    const auto lines = rescue::split_lines("a\r\nb\nc");
    CHECK_EQ(lines.size(), static_cast<size_t>(3));
    CHECK(lines[0] == "a");
    CHECK(lines[2] == "c");
}

void test_scanner_on_demo() {
    std::printf("test_scanner_on_demo\n");
    const std::string demo = std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
    rescue::ScanOptions opts;
    rescue::RepoScan scan = rescue::scan_repository(demo, opts);
    CHECK(scan.total_files > 0);
    CHECK(scan.build_system == rescue::BuildSystem::Make);
    CHECK(!scan.build_files.empty());
    CHECK(scan.total_functions > 0);

    // Every file should have a positive LOC and a path.
    for (const auto& f : scan.files) {
        CHECK(!f.relative_path.empty());
        CHECK(f.total_lines >= 0);
    }

    // Quoted includes should resolve into dependency edges.
    bool found_edge = false;
    for (const auto& f : scan.files) {
        if (!f.dependencies.empty()) found_edge = true;
    }
    CHECK(found_edge);

    // JSON must be valid-ish: starts with { and mentions project.
    const std::string json = rescue::scan_to_json(scan);
    CHECK(!json.empty());
    CHECK(json.front() == '{');
    CHECK(json.find("\"project\"") != std::string::npos);
}

void test_analysis() {
    std::printf("test_analysis\n");
    const std::string demo = std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
    const auto analysis = rescue::analyze(rescue::scan_repository(demo));
    CHECK(!analysis.metrics.empty());
    CHECK_EQ(analysis.metrics.size(), analysis.scan.files.size());
    CHECK(analysis.health_score >= 0.0);
    CHECK(analysis.health_score <= 100.0);
    CHECK_EQ(analysis.build_order.size() + analysis.cycles.size(),
             analysis.scan.files.size());

    // Build order must contain no duplicates.
    std::vector<std::string> sorted = analysis.build_order;
    std::sort(sorted.begin(), sorted.end());
    CHECK(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end());

    // Metrics invariants.
    for (const auto& m : analysis.metrics) {
        CHECK(m.fan_in >= 0);
        CHECK(m.fan_out >= 0);
        CHECK(m.instability >= 0 && m.instability <= 100);
        CHECK(m.risk >= 0.0 && m.risk <= 100.0);
    }
}

void test_html_map() {
    std::printf("test_html_map\n");
    const std::string demo = std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
    const auto analysis = rescue::analyze(rescue::scan_repository(demo));
    const std::string html = rescue::render_html_map(analysis);
    CHECK(html.find("<!DOCTYPE html>") != std::string::npos);
    CHECK(html.find("const NODES =") != std::string::npos);
    CHECK(html.find("const LINKS =") != std::string::npos);
    CHECK(html.find("canvas") != std::string::npos);
    // Must be self-contained: no external CDN/script references.
    CHECK(html.find("http://") == std::string::npos);
    CHECK(html.find("https://") == std::string::npos);
    CHECK(html.find("<script src") == std::string::npos);
}

void test_characterization() {
    std::printf("test_characterization\n");
    const std::string demo = std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
    const auto analysis = rescue::analyze(rescue::scan_repository(demo));
    const std::string suite = rescue::generate_characterization_suite(analysis);
    CHECK(suite.find("CHARACTERIZATION TESTS") != std::string::npos);
    CHECK(suite.find("int main()") != std::string::npos);
    CHECK(suite.find("kBaseline") != std::string::npos);
    CHECK(suite.find("test_file_inventory") != std::string::npos);
}

void test_migration_plan() {
    std::printf("test_migration_plan\n");
    const std::string demo = std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
    const auto analysis = rescue::analyze(rescue::scan_repository(demo));
    for (auto type : {rescue::MigrationType::MakeToCMake,
                      rescue::MigrationType::UntestedToTested,
                      rescue::MigrationType::MonolithToModules}) {
        const auto plan = rescue::build_migration_plan(analysis, type);
        CHECK(!plan.steps.empty());
        CHECK(!plan.guardrails.empty());
        CHECK(!plan.summary.empty());
        // Steps must be ordered 1..N.
        for (size_t i = 0; i < plan.steps.size(); ++i) {
            CHECK_EQ(plan.steps[i].order, static_cast<int>(i + 1));
        }
        const std::string md = rescue::plan_to_markdown(plan);
        CHECK(md.find("# Migration Plan") != std::string::npos);
        CHECK(md.find("Guardrails") != std::string::npos);
    }
}

void test_cli() {
    std::printf("test_cli\n");
    {
        auto r = rescue::run_cli({"help"});
        CHECK_EQ(r.exit_code, 0);
        CHECK(r.output.find("USAGE") != std::string::npos);
    }
    {
        auto r = rescue::run_cli({"scan"});
        CHECK_EQ(r.exit_code, 1);
        CHECK(r.error.find("missing") != std::string::npos);
    }
    {
        auto r = rescue::run_cli({"scan", "/definitely/not/a/real/path"});
        CHECK_EQ(r.exit_code, 1);
    }
    {
        const std::string demo = std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
        auto r = rescue::run_cli({"scan", demo});
        CHECK_EQ(r.exit_code, 0);
        CHECK(r.output.find("Repository:") != std::string::npos);
    }
    {
        const std::string demo = std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
        auto r = rescue::run_cli({"plan", demo, "--format", "json", "--type",
                                  "monolith-to-modules"});
        CHECK_EQ(r.exit_code, 0);
        CHECK(r.output.front() == '{');
    }
}

}  // namespace

int main() {
    std::printf("HyperonX Rescue - core test suite\n");
    std::printf("=================================\n");
    test_util();
    test_scanner_on_demo();
    test_analysis();
    test_html_map();
    test_characterization();
    test_migration_plan();
    test_cli();
    std::printf("=================================\n");
    std::printf("%d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
