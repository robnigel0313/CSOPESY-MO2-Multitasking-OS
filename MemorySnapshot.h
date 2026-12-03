#ifndef MEMORY_SNAPSHOT_H
#define MEMORY_SNAPSHOT_H

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

struct FrameSnapshot {
    int pid = -1;
    std::uint64_t virtualPage = 0;
};

struct ProcessMemorySnapshot {
    int pid = -1;
    std::uint64_t virtualSize = 0;
    std::uint64_t virtualPages = 0;
    std::uint64_t residentBytes = 0;
};

struct MemorySnapshot {
    std::uint64_t totalBytes = 0;
    std::uint64_t usedBytes = 0;
    std::uint64_t freeBytes = 0;
    std::uint64_t frameBytes = 0;

    std::uint64_t pagedIn = 0;
    std::uint64_t pagedOut = 0;

    // One entry per physical frame. nullopt means the frame is free.
    std::vector<std::optional<FrameSnapshot>> frames;

    // Resident physical memory grouped by PID.
    std::unordered_map<int, std::uint64_t> residentBytesByPid;

    // Information about each registered process.
    std::vector<ProcessMemorySnapshot> processes;
};

#endif
