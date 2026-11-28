// Dependency-free test harness for HyperonX Rescue core.
// No external test framework so the project builds anywhere with just a C++17 compiler.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "characterization.hpp"
#include "cli.hpp"
#include "diff.hpp"
#include "graph.hpp"
#include "html_map.hpp"
#include "lexer.hpp"
#include "migration.hpp"
#include "sarif.hpp"
#include "scanner.hpp"
#include "util.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (cond) {                                                                                \
            ++g_passed;                                                                            \
        } else {                                                                                   \
            ++g_failed;                                                                            \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__);                                \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        auto _a = (a);                                                                             \
        auto _b = (b);                                                                             \
        if (_a == _b) {                                                                            \
            ++g_passed;                                                                            \
        } else {                                                                                   \
            ++g_failed;                                                                            \
            std::printf("  FAIL: %s == %s (line %d)\n", #a, #b, __LINE__);                         \
        }                                                                                          \
    } while (0)

std::string demo_path() {
    return std::string(RESCUE_SOURCE_DIR) + "/examples/legacy-demo";
}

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

void test_lexer() {
    std::printf("test_lexer\n");
    // Strings and comments must not be tokenized as identifiers/keywords.
    const std::string src = "#include <string>\n"
                            "// if this were code it would be a keyword\n"
                            "const char* s = \"if (x) { for } while\";\n"
                            "int f(int a) { if (a) return 1; return 0; }\n";
    const auto lx = rescue::lex(src);
    int identifiers_named_if = 0;
    int decision_count = 0;
    for (const auto& t : lx.tokens) {
        if (t.kind == rescue::TokenKind::Identifier && t.text == "if") {
            ++identifiers_named_if;
            if (rescue::is_decision_keyword(t.text))
                ++decision_count;
        }
    }
    // Only the real `if` in the function body, not the ones in the string/comment.
    CHECK_EQ(identifiers_named_if, 1);
    CHECK_EQ(decision_count, 1);

    // Preprocessor capture with line continuation.
    const auto lx2 = rescue::lex("#define FOO \\\n  42\nint x;\n");
    bool found_preproc = false;
    for (const auto& t : lx2.tokens) {
        if (t.kind == rescue::TokenKind::Preprocessor) {
            found_preproc = true;
            CHECK(t.text.find("FOO") != std::string::npos);
        }
    }
    CHECK(found_preproc);

    // Raw string with a `"` inside must not break tokenization.
    const auto lx3 = rescue::lex("auto s = R\"x(he said \"hi\")x\"; int after = 1;\n");
    bool saw_after = false;
    for (const auto& t : lx3.tokens) {
        if (t.kind == rescue::TokenKind::Identifier && t.text == "after")
            saw_after = true;
    }
    CHECK(saw_after);

    // Line classification.
    const auto lx4 = rescue::lex("int x = 0;\n\n// just a comment\n/* block */\n");
    CHECK(lx4.lines.size() >= 4);
    CHECK(lx4.lines[0].has_code);
    CHECK(lx4.lines[1].blank);
    CHECK(lx4.lines[2].only_comment);
    CHECK(lx4.lines[3].has_comment);
}

void test_scanner_on_demo() {
    std::printf("test_scanner_on_demo\n");
    rescue::ScanOptions opts;
    rescue::RepoScan scan = rescue::scan_repository(demo_path(), opts);
    CHECK(scan.total_files > 0);
    CHECK(scan.build_system == rescue::BuildSystem::Make);
    CHECK(!scan.build_files.empty());
    CHECK(scan.total_functions > 0);
    CHECK(scan.total_headers > 0);

    for (const auto& f : scan.files) {
        CHECK(!f.relative_path.empty());
        CHECK(f.total_lines >= 0);
        CHECK(f.code_lines + f.comment_lines + f.blank_lines == f.total_lines);
    }

    // Headers in the demo should be guarded.
    for (const auto& f : scan.files) {
        if (f.is_header) {
            CHECK(f.has_include_guard || f.uses_pragma_once);
        }
    }

    bool found_edge = false;
    for (const auto& f : scan.files) {
        if (!f.dependencies.empty())
            found_edge = true;
    }
    CHECK(found_edge);

    // Per-function complexity must be >= 1 and the report_module function complex.
    bool found_complex = false;
    for (const auto& f : scan.files) {
        for (const auto& fn : f.functions) {
            CHECK(fn.complexity >= 1);
            if (fn.is_definition && fn.complexity >= 10)
                found_complex = true;
        }
    }
    CHECK(found_complex);

    const std::string json = rescue::scan_to_json(scan);
    CHECK(!json.empty());
    CHECK(json.front() == '{');
    CHECK(json.find("\"project\"") != std::string::npos);
}

void test_analysis() {
    std::printf("test_analysis\n");
    const auto analysis = rescue::analyze(rescue::scan_repository(demo_path()));
    CHECK(!analysis.metrics.empty());
    CHECK_EQ(analysis.metrics.size(), analysis.scan.files.size());
    CHECK(analysis.health_score >= 0.0);
    CHECK(analysis.health_score <= 100.0);
    CHECK_EQ(analysis.build_order.size() + analysis.cycles.size(), analysis.scan.files.size());
    CHECK(analysis.avg_complexity >= 1.0);

    std::vector<std::string> sorted = analysis.build_order;
    std::sort(sorted.begin(), sorted.end());
    CHECK(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end());

    for (const auto& m : analysis.metrics) {
        CHECK(m.fan_in >= 0);
        CHECK(m.fan_out >= 0);
        CHECK(m.instability >= 0 && m.instability <= 100);
        CHECK(m.risk >= 0.0 && m.risk <= 100.0);
        CHECK(m.comment_ratio >= 0 && m.comment_ratio <= 100);
    }

    // The demo should trigger complexity findings and at least one hotspot.
    CHECK(!analysis.findings.empty());
    CHECK(!analysis.hotspots.empty());
    CHECK(!analysis.top_functions.empty());

    // Build order must respect dependencies: every dependency appears earlier.
    std::map<std::string, int> pos;
    for (size_t i = 0; i < analysis.build_order.size(); ++i)
        pos[analysis.build_order[i]] = static_cast<int>(i);
    for (const auto& f : analysis.scan.files) {
        if (!pos.count(f.relative_path))
            continue; // cycle member
        for (const auto& dep : f.dependencies) {
            if (pos.count(dep))
                CHECK(pos[dep] < pos[f.relative_path]);
        }
    }
}

void test_html_map() {
    std::printf("test_html_map\n");
    const auto analysis = rescue::analyze(rescue::scan_repository(demo_path()));
    const std::string html = rescue::render_html_map(analysis);
    CHECK(html.find("<!DOCTYPE html>") != std::string::npos);
    CHECK(html.find("const NODES =") != std::string::npos);
    CHECK(html.find("const LINKS =") != std::string::npos);
    CHECK(html.find("const FINDINGS =") != std::string::npos);
    CHECK(html.find("const HISTOGRAM =") != std::string::npos);
    CHECK(html.find("const BUILD_ORDER =") != std::string::npos);
    CHECK(html.find("canvas") != std::string::npos);
    CHECK(html.find("data-view=\"findings\"") != std::string::npos);
    // Self-contained: no external references.
    CHECK(html.find("http://") == std::string::npos);
    CHECK(html.find("https://") == std::string::npos);
    CHECK(html.find("<script src") == std::string::npos);
    // Project name is safely embedded, not injected unquoted into JS.
    CHECK(html.find("legacy-demo / Make") != std::string::npos);
}

void test_characterization() {
    std::printf("test_characterization\n");
    const auto analysis = rescue::analyze(rescue::scan_repository(demo_path()));
    const std::string suite = rescue::generate_characterization_suite(analysis);
    CHECK(suite.find("CHARACTERIZATION TESTS") != std::string::npos);
    CHECK(suite.find("int main()") != std::string::npos);
    CHECK(suite.find("kBaseline") != std::string::npos);
    CHECK(suite.find("kFunctions") != std::string::npos);
    CHECK(suite.find("test_file_inventory") != std::string::npos);
    CHECK(suite.find("test_complexity_ceilings") != std::string::npos);
    CHECK(suite.find("test_headers_are_guarded") != std::string::npos);
}

void test_migration_plan() {
    std::printf("test_migration_plan\n");
    const auto analysis = rescue::analyze(rescue::scan_repository(demo_path()));
    for (auto type : {rescue::MigrationType::MakeToCMake, rescue::MigrationType::UntestedToTested,
                      rescue::MigrationType::MonolithToModules}) {
        const auto plan = rescue::build_migration_plan(analysis, type);
        CHECK(!plan.steps.empty());
        CHECK(!plan.guardrails.empty());
        CHECK(!plan.summary.empty());
        for (size_t i = 0; i < plan.steps.size(); ++i) {
            CHECK_EQ(plan.steps[i].order, static_cast<int>(i + 1));
        }
        const std::string md = rescue::plan_to_markdown(plan);
        CHECK(md.find("# Migration Plan") != std::string::npos);
        CHECK(md.find("Guardrails") != std::string::npos);
    }
}

void test_diff() {
    std::printf("test_diff\n");
    const auto a = rescue::analyze(rescue::scan_repository(demo_path()));
    // Diffing a repo against itself must be a no-regression, no-change result.
    const auto self = rescue::diff_analyses(a, a);
    CHECK(!self.regression);
    CHECK_EQ(self.added, 0);
    CHECK_EQ(self.removed, 0);
    CHECK_EQ(self.modified, 0);
    CHECK_EQ(self.health_delta, 0);
    CHECK(self.verdict.find("NO CHANGE") != std::string::npos);

    const std::string md = rescue::diff_to_markdown(self);
    CHECK(md.find("Structural Diff") != std::string::npos);
    CHECK(md.find("Verdict") != std::string::npos);

    const std::string json = rescue::diff_to_json(self);
    CHECK(json.front() == '{');
    CHECK(json.find("\"regression\":false") != std::string::npos);
}

void test_sarif() {
    std::printf("test_sarif\n");
    const auto analysis = rescue::analyze(rescue::scan_repository(demo_path()));
    const std::string sarif = rescue::analysis_to_sarif(analysis);
    CHECK(sarif.front() == '{');
    CHECK(sarif.find("\"version\": \"2.1.0\"") != std::string::npos);
    CHECK(sarif.find("\"name\": \"HyperonX Rescue\"") != std::string::npos);
    CHECK(sarif.find("\"ruleId\"") != std::string::npos);
    CHECK(sarif.find("\"locations\"") != std::string::npos);
    // Every used rule must be declared in the driver's rules array.
    if (sarif.find("\"ruleId\": \"RESCUE001\"") != std::string::npos ||
        sarif.find("\"ruleId\": \"RESCUE002\"") != std::string::npos) {
        CHECK(sarif.find("\"id\": \"RESCUE001\"") != std::string::npos);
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
        auto r = rescue::run_cli({"scan", demo_path()});
        CHECK_EQ(r.exit_code, 0);
        CHECK(r.output.find("Repository:") != std::string::npos);
        CHECK(r.output.find("Most complex functions:") != std::string::npos);
    }
    {
        auto r = rescue::run_cli(
            {"plan", demo_path(), "--format", "json", "--type", "monolith-to-modules"});
        CHECK_EQ(r.exit_code, 0);
        CHECK(r.output.front() == '{');
    }
    {
        auto r = rescue::run_cli({"diff", demo_path(), demo_path(), "--format", "json"});
        CHECK_EQ(r.exit_code, 0);
        CHECK(r.output.find("\"regression\":false") != std::string::npos);
    }
    {
        auto r = rescue::run_cli({"diff", demo_path()});
        CHECK_EQ(r.exit_code, 1);
        CHECK(r.error.find("two") != std::string::npos ||
              r.error.find("baseline") != std::string::npos);
    }
    {
        auto r = rescue::run_cli({"sarif", demo_path()});
        CHECK_EQ(r.exit_code, 0);
        CHECK(r.output.find("\"version\": \"2.1.0\"") != std::string::npos);
    }
    {
        auto r = rescue::run_cli({"sarif", demo_path(), "--fail-on", "error"});
        // The demo has at least one complexity>=20 function => error-level finding.
        CHECK_EQ(r.exit_code, 1);
    }
}

} // namespace

int main() {
    std::printf("HyperonX Rescue - core test suite\n");
    std::printf("=================================\n");
    test_util();
    test_lexer();
    test_scanner_on_demo();
    test_analysis();
    test_html_map();
    test_characterization();
    test_migration_plan();
    test_diff();
    test_sarif();
    test_cli();
    std::printf("=================================\n");
    std::printf("%d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
