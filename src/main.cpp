#include <iostream>
#include <string>
#include <vector>

#include "cli.hpp"

int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    const rescue::CliResult r = rescue::run_cli(args);
    if (!r.output.empty()) {
        std::cout << r.output;
    }
    if (!r.error.empty()) {
        std::cerr << r.error;
    }
    return r.exit_code;
}
