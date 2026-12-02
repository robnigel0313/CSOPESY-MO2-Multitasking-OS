#ifndef CONFIG_H
#define CONFIG_H

#include <cstdint>
#include <string>

struct Config {
    int numCpu = 0;
    std::string scheduler;

    std::uint64_t quantumCycles;
    std::uint64_t batchProcessFreq;
    std::uint64_t minIns;
    std::uint64_t maxIns;
    std::uint64_t delaysPerExec;
    std::uint64_t maxOverallMem;
    std::uint64_t memPerFrame;
    std::uint64_t minMemPerProc;
    std::uint64_t maxMemPerProc;
};

bool isValidMemorySize(std::uint64_t bytes);

// Loads and validates the configuration file.
bool loadConfig(
    const std::string& filename,
    Config& config,
    std::string& errorMessage
);

#endif
