#pragma once

#include <map>
#include <string>
#include <vector>

#include "scanner.hpp"

namespace rescue {

struct FileMetrics {
    std::string path;
    int fan_in = 0;        // how many files include this one
    int fan_out = 0;       // how many files this one includes
    int instability = 0;   // 0..100, Ce / (Ca + Ce)
    int max_complexity = 0;
    int function_count = 0;
    int loc = 0;
    double risk = 0.0;     // 0..100 composite
};

struct Hotspot {
    std::string path;
    std::string reason;
    double score = 0.0;
};

// Result of full repository analysis.
struct AnalysisResult {
    RepoScan scan;
    std::vector<FileMetrics> metrics;          // aligned with scan.files
    std::vector<Hotspot> hotspots;
    std::vector<std::string> build_order;      // topologically sorted file paths
    std::vector<std::string> cycles;           // remaining cycle members (if any)
    int total_edges = 0;
    int max_depth = 0;
    double health_score = 100.0;
    std::map<std::string, int> complexity_histogram;  // bucket -> count
};

AnalysisResult analyze(const RepoScan& scan);

std::string analysis_to_json(const AnalysisResult& result);

}  // namespace rescue
