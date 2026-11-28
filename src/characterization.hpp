#pragma once

#include <string>

#include "graph.hpp"

namespace rescue {

struct CharacterizationOptions {
    std::string framework = "catch2";  // catch2 | gtest | assert
    int max_files = 40;
    int max_functions = 60;
};

// Generate a single self-contained C++ test file that pins observed behavior:
// function inventory, complexity ceilings, include contracts, LOC budgets,
// per-function complexity baselines, and header guard presence.
std::string generate_characterization_suite(const AnalysisResult& result,
                                            const CharacterizationOptions& options = {});

}  // namespace rescue
