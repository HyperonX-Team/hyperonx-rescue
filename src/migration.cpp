#include "migration.hpp"

#include <algorithm>
#include <sstream>

namespace rescue {

namespace {

std::string basename_of(const std::string& p) {
    return fs::path(p).filename().string();
}

} // namespace

MigrationPlan build_migration_plan(const AnalysisResult& r, MigrationType type) {
    MigrationPlan plan;
    plan.project = r.scan.project_name;
    plan.type = type;

    // If the caller asked for Make->CMake but the project already builds with
    // CMake (or another modern system), say so rather than proposing a no-op.
    const bool already_cmake = r.scan.build_system == BuildSystem::CMake;
    const bool already_modern = already_cmake || r.scan.build_system == BuildSystem::Meson ||
                                r.scan.build_system == BuildSystem::Bazel;
    if (type == MigrationType::MakeToCMake && already_modern) {
        plan.steps = {};
        plan.guardrails = {
            "This project already uses a modern build system; Make->CMake does not apply.",
        };
        std::ostringstream s;
        s << "'" << r.scan.project_name << "' already builds with "
          << build_system_name(r.scan.build_system)
          << ". Pick a migration that matches its current state (e.g. untested-to-tested or "
             "monolith-to-modules), or regenerate with --type.";
        plan.summary = s.str();
        return plan;
    }

    int order = 1;
    auto add = [&](std::string title, std::string target, std::string action, Risk risk,
                   std::string verification, bool automated) {
        MigrationStep s;
        s.order = order++;
        s.title = std::move(title);
        s.target = std::move(target);
        s.action = std::move(action);
        s.risk = risk;
        s.verification = std::move(verification);
        s.automated = automated;
        plan.steps.push_back(std::move(s));
    };

    // Every plan starts with a safe, verifiable baseline.
    add("Establish characterization baseline", "tests/characterization_baseline.cpp",
        "Run `rescue characterize` and commit the generated suite. It pins file "
        "inventory, LOC budget, and function counts so any structural drift fails CI.",
        Risk::Low, "rescue_tests exit code 0; baseline suite compiles and passes", true);

    switch (type) {
    case MigrationType::MakeToCMake: {
        add("Inventory current Make targets", "Makefile",
            "List every phony target and what it produces. Map each to a CMake "
            "target (executable, static lib, shared lib). Do not delete the Makefile yet.",
            Risk::Low, "Manual review: 100% of Make targets accounted for in a mapping table",
            false);

        add("Introduce minimal CMakeLists.txt alongside Make", "CMakeLists.txt",
            "Create CMakeLists that builds the same artifacts. Keep both build systems "
            "for one full release cycle - this is the dual-build safety net.",
            Risk::Medium, "cmake --build build succeeds AND produces artifacts equivalent to make",
            false);

        if (!r.scan.build_files.empty()) {
            std::ostringstream targets;
            for (const auto& bf : r.scan.build_files) {
                if (targets.tellp() > 0)
                    targets << ", ";
                targets << bf;
            }
            add("Translate build files", targets.str(),
                "Translate compiler flags, include dirs, defines, and link libraries "
                "verbatim before refactoring any of them. Preserve -O levels and defines.",
                Risk::High, "Byte-compare produced binaries' symbol tables against Make output",
                false);
        }

        if (!r.cycles.empty()) {
            add("Break dependency cycles before porting",
                "(" + std::to_string(r.cycles.size()) + " cyclic files)",
                "CMake target graphs cannot express cycles. Extract shared declarations "
                "into a header or introduce an interface layer before defining targets.",
                Risk::High, "remainder cycle list (rescue scan) is empty", false);
        }

        add("Flip CI to CMake, retire Make", ".github/workflows (or your CI config)",
            "Switch CI to the CMake build. Keep the Makefile in the tree for one more "
            "release, then delete it once release validation is green.",
            Risk::Medium, "CI green on all target platforms for two consecutive releases", false);
        break;
    }
    case MigrationType::UntestedToTested: {
        for (size_t i = 0; i < r.hotspots.size() && i < 6; ++i) {
            const auto& h = r.hotspots[i];
            add("Pin behavior of hotspot: " + basename_of(h.path), h.path,
                "Write focused tests that capture current outputs for the highest-"
                "complexity functions in this file. Record real observed values - never "
                "assert what you *think* is correct.",
                Risk::Medium,
                "New tests fail when the function's behavior is intentionally changed", false);
        }
        add("Add CI gate for baseline drift", "CI configuration",
            "Run the characterization suite in CI. A drift failure must require an "
            "explicit baseline regeneration, never an auto-fix.",
            Risk::Low, "CI blocks merges that change baseline without regeneration", true);
        break;
    }
    case MigrationType::MonolithToModules: {
        add("Map the dependency core", "(build order)",
            "Use the topologically sorted build order from `rescue plan --json`. "
            "Files early in the order are foundations; later files depend on them.",
            Risk::Low, "Build order contains every file exactly once OR cycles are documented",
            true);

        std::string deepest;
        for (const auto& f : r.scan.files) {
            if (f.dependencies.size() > 6) {
                deepest = f.relative_path;
                break;
            }
        }
        add("Extract the highest fan-out file into a library",
            deepest.empty() ? "largest-fanout file" : deepest,
            "Move a wide-dependency file into its own CMake library target. This "
            "shrinks the blast radius for later changes.",
            Risk::Medium, "File compiles as its own target; dependents link the new library",
            false);

        add("Repeat extraction in build-order batches", "(remaining files)",
            "Extract one module per reviewable PR, always following build order so "
            "dependencies already exist as targets.",
            Risk::Medium, "Each PR builds and passes characterization suite independently", false);
        break;
    }
    }

    // Universal guardrails.
    plan.guardrails = {
        "Never auto-apply a migration step. Every change is a human-reviewed PR.",
        "The characterization baseline must pass before AND after each step.",
        "Keep a dual-build path until the replacement has shipped one full release.",
        "Record observed behavior, not intended behavior. If unsure, write a test first.",
        "High-risk steps touching build flags or cycles need a second reviewer.",
    };

    std::ostringstream summary;
    summary << "Migrating '" << r.scan.project_name << "' (" << migration_name(type) << ") in "
            << plan.steps.size() << " small, reviewable steps. "
            << "Current system health: " << static_cast<int>(r.health_score) << "/100 across "
            << r.scan.total_files << " files, " << r.scan.total_functions << " functions, "
            << r.hotspots.size() << " hotspots and " << r.cycles.size() << " cycles.";
    plan.summary = summary.str();
    return plan;
}

std::string plan_to_markdown(const MigrationPlan& plan) {
    std::ostringstream o;
    o << "# Migration Plan: " << plan.project << "\n\n";
    o << "**Strategy:** " << migration_name(plan.type) << "  \n";
    o << plan.summary << "\n\n";
    o << "> Generated by HyperonX Rescue. This plan proposes *small, reviewable* steps.\n";
    o << "> It never claims an automated change is safe - each step needs human review.\n\n";

    o << "## Steps\n\n";
    for (const auto& s : plan.steps) {
        o << "### " << s.order << ". " << s.title << "\n\n";
        o << "- **Target:** `" << s.target << "`\n";
        o << "- **Risk:** " << risk_name(s.risk) << "\n";
        o << "- **Automated:** " << (s.automated ? "yes (generator only)" : "no - manual") << "\n";
        if (!s.action.empty())
            o << "- **Action:** " << s.action << "\n";
        o << "- **Verify by:** " << s.verification << "\n\n";
    }

    o << "## Guardrails\n\n";
    for (const auto& g : plan.guardrails) {
        o << "- " << g << "\n";
    }
    o << "\n---\n\n";
    o << "Regenerate this plan after structural changes: `rescue plan <repo> --type ";
    switch (plan.type) {
    case MigrationType::MakeToCMake:
        o << "make-to-cmake";
        break;
    case MigrationType::UntestedToTested:
        o << "untested-to-tested";
        break;
    case MigrationType::MonolithToModules:
        o << "monolith-to-modules";
        break;
    }
    o << "`\n";
    return o.str();
}

} // namespace rescue
