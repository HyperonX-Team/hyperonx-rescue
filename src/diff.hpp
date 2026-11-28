#pragma once

#include <string>
#include <vector>

#include "graph.hpp"

namespace rescue {

struct FileDelta {
    std::string path;
    std::string status;  // added | removed | modified | unchanged
    int loc_delta = 0;
    int complexity_delta = 0;
    int function_delta = 0;
    int risk_delta = 0;
    int fan_in_delta = 0;
};

struct DiffResult {
    std::string baseline_name;
    std::string current_name;
    std::vector<FileDelta> files;
    int added = 0;
    int removed = 0;
    int modified = 0;
    int health_delta = 0;
    int loc_delta = 0;
    int functions_delta = 0;
    int hotspots_delta = 0;
    int cycles_delta = 0;
    int findings_delta = 0;
    int regressions = 0;  // files whose risk went up meaningfully
    int improvements = 0;
    bool regression = false;
    std::string verdict;
};

// Compare two analyses (e.g. before/after a migration step).
DiffResult diff_analyses(const AnalysisResult& baseline, const AnalysisResult& current);

std::string diff_to_markdown(const DiffResult& diff);

// Exit code semantics: 0 no regression, 1 regression detected.
std::string diff_to_json(const DiffResult& diff);

}  // namespace rescue
