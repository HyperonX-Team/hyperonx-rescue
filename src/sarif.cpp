#include "sarif.hpp"

#include <map>
#include <sstream>

namespace rescue {

namespace {

struct RuleMeta {
    const char* id;
    const char* name;
    const char* short_desc;
    const char* help;
    const char* level;
};

const RuleMeta kRules[] = {
    {"RESCUE001", "HighComplexity", "Function cyclomatic complexity is 10 or more",
     "Functions above complexity 10 are hard to test and a common home for latent bugs. "
     "Consider extracting branches into helper functions, guided by the characterization "
     "baseline.",
     "warning"},
    {"RESCUE002", "VeryHighComplexity", "Function cyclomatic complexity is 20 or more",
     "Functions above complexity 20 should be split before any migration. Write "
     "characterization tests first, then refactor.",
     "error"},
    {"RESCUE010", "UnguardedHeader", "Header lacks an include guard or #pragma once",
     "An unguarded header can be included twice, causing redefinition errors that are "
     "painful to trace in inherited code.",
     "warning"},
    {"RESCUE011", "LargeFile", "File exceeds 1000 lines of code",
     "Large files hide coupling and slow down review. Consider splitting along the "
     "dependency graph edges.",
     "note"},
    {"RESCUE012", "DeepNesting", "Brace nesting depth is 5 or more",
     "Deep nesting raises the mental cost of every change. Flatten with early returns.", "warning"},
    {"RESCUE013", "ManyParameters", "Function takes 6 or more parameters",
     "Wide parameter lists suggest a missing struct or an over-loaded function.", "note"},
    {"RESCUE020", "IncludeCycle", "Files participate in an include cycle",
     "Cycles prevent a clean build order and usually indicate entangled responsibilities.",
     "warning"},
};

const RuleMeta* rule_by_id(const std::string& id) {
    for (const auto& r : kRules) {
        if (id == r.id)
            return &r;
    }
    return nullptr;
}

std::string uri_for(const std::string& path) {
    // SARIF wants forward-slash relative URIs.
    return path;
}

} // namespace

std::string analysis_to_sarif(const AnalysisResult& r) {
    // Collect the set of rules actually used.
    std::map<std::string, bool> used;
    for (const auto& f : r.findings)
        used[f.rule] = true;

    std::ostringstream o;
    o << "{\n";
    o << "  \"$schema\": \"https://json.schemastore.org/sarif-2.1.0.json\",\n";
    o << "  \"version\": \"2.1.0\",\n";
    o << "  \"runs\": [\n";
    o << "    {\n";
    o << "      \"tool\": {\n";
    o << "        \"driver\": {\n";
    o << "          \"name\": \"HyperonX Rescue\",\n";
    o << "          \"informationUri\": \"https://github.com/HyperonX-Team/hyperonx-rescue\",\n";
    o << "          \"version\": \"0.2.0\",\n";
    o << "          \"rules\": [\n";
    bool first_rule = true;
    for (const auto& kv : used) {
        const RuleMeta* m = rule_by_id(kv.first);
        if (!m)
            continue;
        if (!first_rule)
            o << ",\n";
        first_rule = false;
        o << "            {\n";
        o << "              \"id\": \"" << m->id << "\",\n";
        o << "              \"name\": \"" << m->name << "\",\n";
        o << "              \"shortDescription\": {\"text\": \"" << escape_json(m->short_desc)
          << "\"},\n";
        o << "              \"fullDescription\": {\"text\": \"" << escape_json(m->help) << "\"},\n";
        o << "              \"defaultConfiguration\": {\"level\": \"" << m->level << "\"}\n";
        o << "            }";
    }
    o << "\n          ]\n";
    o << "        }\n";
    o << "      },\n";
    o << "      \"results\": [\n";
    bool first = true;
    for (const auto& f : r.findings) {
        if (!first)
            o << ",\n";
        first = false;
        o << "        {\n";
        o << "          \"ruleId\": \"" << f.rule << "\",\n";
        o << "          \"level\": \"" << f.severity << "\",\n";
        o << "          \"message\": {\"text\": \"" << escape_json(f.message) << "\"},\n";
        o << "          \"locations\": [{\"physicalLocation\": {\"artifactLocation\": {\"uri\": \""
          << escape_json(uri_for(f.path))
          << "\"}, \"region\": {\"startLine\": " << (f.line > 0 ? f.line : 1) << "}}}]\n";
        o << "        }";
    }
    o << "\n      ],\n";
    o << "      \"properties\": {\n";
    o << "        \"project\": \"" << escape_json(r.scan.project_name) << "\",\n";
    o << "        \"healthScore\": " << static_cast<int>(r.health_score) << ",\n";
    o << "        \"totalFiles\": " << r.scan.total_files << ",\n";
    o << "        \"hotspots\": " << r.hotspots.size() << "\n";
    o << "      }\n";
    o << "    }\n";
    o << "  ]\n";
    o << "}\n";
    return o.str();
}

} // namespace rescue
