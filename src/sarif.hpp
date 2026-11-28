#pragma once

#include <string>

#include "graph.hpp"

namespace rescue {

// Emit a SARIF 2.1.0 document for GitHub code scanning / any SARIF consumer.
std::string analysis_to_sarif(const AnalysisResult& result);

}  // namespace rescue
