#ifndef MEMORY_MANAGER_H
#define MEMORY_MANAGER_H

#include "BackingStore.h"
#include "MemorySnapshot.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

enum class MemoryAccessStatus {
    SUCCESS,
    INVALID_PROCESS,
    INVALID_ADDRESS,
    IO_ERROR
};

struct MemoryAccessResult {
    MemoryAccessStatus status = MemoryAccessStatus::SUCCESS;

    bool success() const {
        return status == MemoryAccessStatus::SUCCESS;
    }
};

class MemoryManager {
public:
    MemoryManager(
        std::uint64_t totalMemoryBytes,
        std::uint64_t frameSizeBytes,
        const std::string& backingStoreFilename =
            "csopesy-backing-store.txt"
    );

    // Register virtual memory without occupying a physical frame.
    bool registerProcess(int pid, std::uint64_t virtualSizeBytes);

    // uint16 values are stored in little-endian byte order.
    MemoryAccessResult readUint16(
        int pid,
        std::uint64_t address,
        std::uint16_t& value
    );

    MemoryAccessResult writeUint16(
        int pid,
        std::uint64_t address,
        std::uint16_t value
    );

    // Release resident frames and saved backing-store pages.
    bool unregisterProcess(int pid);

    MemorySnapshot snapshot() const;

    std::uint64_t getTotalMemoryBytes() const;
    std::uint64_t getFrameSizeBytes() const;
    std::uint64_t getFrameCount() const;

private:
    struct PageEntry {
        std::optional<std::size_t> frameIndex;
    };

    struct ProcessMemory {
        std::uint64_t virtualSizeBytes = 0;
        std::vector<PageEntry> pages;
    };

    struct PhysicalFrame {
        std::optional<int> ownerPid;
        std::optional<std::uint64_t> ownerPage;

        std::vector<std::uint8_t> data;

        // Used to implement FIFO replacement.
        std::uint64_t loadedAt = 0;
    };

    const std::uint64_t totalMemoryBytes;
    const std::uint64_t frameSizeBytes;

    std::vector<PhysicalFrame> frames;
    std::unordered_map<int, ProcessMemory> processes;

    std::uint64_t pagedIn = 0;
    std::uint64_t pagedOut = 0;
    std::uint64_t nextLoadSequence = 0;

    BackingStore backingStore;

    mutable std::mutex memoryMutex;

    static bool isPowerOfTwo(std::uint64_t value);

    bool isValidRange(
        const ProcessMemory& process,
        std::uint64_t address
    ) const;

    std::optional<std::size_t> findFreeFrame() const;

    std::size_t selectFifoVictim() const;

    bool evictFrame(std::size_t frameIndex);

    bool loadPageIntoFrame(
        int pid,
        std::uint64_t virtualPage,
        std::size_t frameIndex
    );

    bool ensureResident(
        int pid,
        std::uint64_t virtualPage,
        std::size_t& frameIndex
    );

    bool readByte(
        int pid,
        std::uint64_t address,
        std::uint8_t& value
    );

    bool writeByte(
        int pid,
        std::uint64_t address,
        std::uint8_t value
    );
};

#endif
