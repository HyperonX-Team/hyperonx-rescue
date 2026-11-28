#pragma once

#include <string>
#include <vector>

namespace rescue {

struct CliResult {
    int exit_code = 0;
    std::string output;   // to stdout
    std::string error;    // to stderr
};

// Parse argv and dispatch a subcommand. Pure: performs file writes only for
// commands that produce artifacts (map/plan/characterize).
CliResult run_cli(const std::vector<std::string>& args);

const char* cli_usage();

}  // namespace rescue
