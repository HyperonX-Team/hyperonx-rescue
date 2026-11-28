#pragma once

#include <map>
#include <string>
#include <vector>

#include "scanner.hpp"

namespace rescue {

struct FunctionMetric {
    std::string name;
    std::string file;
    int line = 0;
    int complexity = 1;
    int params = 0;
    int nesting = 0;
};

struct FileMetrics {
    std::string path;
    int fan_in = 0;        // how many files include this one
    int fan_out = 0;       // how many files this one includes
    int instability = 0;   // 0..100, Ce / (Ca + Ce)
    int max_complexity = 0;
    int avg_complexity = 100;
    int function_count = 0;
    int loc = 0;
    int comment_ratio = 0;
    int max_nesting = 0;
    bool guarded = true;
    double risk = 0.0;     // 0..100 composite
};

struct Hotspot {
    std::string path;
    std::string reason;
    double score = 0.0;
    int complexity = 0;
    int fan_in = 0;
    int loc = 0;
};

// A single concrete finding suitable for a lint-style report (SARIF, etc).
struct Finding {
    std::string rule;       // e.g. "RESCUE001"
    std::string severity;   // error | warning | note
    std::string message;
    std::string path;
    int line = 0;
    int complexity = 0;
};

struct AnalysisResult {
    RepoScan scan;
    std::vector<FileMetrics> metrics;          // aligned with scan.files
    std::vector<Hotspot> hotspots;
    std::vector<FunctionMetric> top_functions; // most complex, sorted desc
    std::vector<Finding> findings;
    std::vector<std::string> build_order;      // topologically sorted file paths
    std::vector<std::string> cycles;
    int total_edges = 0;
    int max_depth = 0;
    double health_score = 100.0;
    double avg_complexity = 1.0;
    int max_file_complexity = 0;
    std::map<std::string, int> complexity_histogram;  // bucket -> count
};

AnalysisResult analyze(const RepoScan& scan);

std::string analysis_to_json(const AnalysisResult& result);

}  // namespace rescue
