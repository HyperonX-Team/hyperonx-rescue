#pragma once

#include <string>
#include <vector>

#include "graph.hpp"

namespace rescue {

enum class MigrationType { MakeToCMake, UntestedToTested, MonolithToModules };

inline const char* migration_name(MigrationType t) {
    switch (t) {
    case MigrationType::MakeToCMake:
        return "Makefile -> CMake";
    case MigrationType::UntestedToTested:
        return "Untested -> Characterization-tested";
    case MigrationType::MonolithToModules:
        return "Monolith -> Modules";
    default:
        return "Unknown";
    }
}

enum class Risk { Low, Medium, High };

inline const char* risk_name(Risk r) {
    switch (r) {
    case Risk::Low:
        return "LOW";
    case Risk::Medium:
        return "MEDIUM";
    case Risk::High:
        return "HIGH";
    default:
        return "?";
    }
}

struct MigrationStep {
    int order = 0;
    std::string title;
    std::string target;
    std::string action;
    Risk risk = Risk::Low;
    std::string verification;
    bool automated = false;
};

struct MigrationPlan {
    std::string project;
    MigrationType type = MigrationType::MakeToCMake;
    std::vector<MigrationStep> steps;
    std::vector<std::string> guardrails;
    std::string summary;
};

MigrationPlan build_migration_plan(const AnalysisResult& result, MigrationType type);

std::string plan_to_markdown(const MigrationPlan& plan);

} // namespace rescue
