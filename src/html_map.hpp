#pragma once

#include <string>

#include "graph.hpp"

namespace rescue {

// Produce a fully self-contained interactive HTML architecture map.
std::string render_html_map(const AnalysisResult& result);

}  // namespace rescue
