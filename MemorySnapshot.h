#ifndef MEMORY_SNAPSHOT_H
#define MEMORY_SNAPSHOT_H

#include <cstdint>
#include <optional>
#include <vector>

struct FrameSnapshot {
    int pid;
    std::uint64_t virtualPage;
};

struct MemorySnapshot {
    std::uint64_t frameBytes = 0;
    std::uint64_t pagedIn = 0;
    std::uint64_t pagedOut = 0;
    // One entry per physical frame. Empty entries are free frames.
    std::vector<std::optional<FrameSnapshot>> frames;
};

#endif
