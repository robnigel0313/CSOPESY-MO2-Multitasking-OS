#include "MemoryManager.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

MemoryManager::MemoryManager(
    std::uint64_t totalMemoryBytes,
    std::uint64_t frameSizeBytes,
    const std::string& backingStoreFilename
)
    : totalMemoryBytes(totalMemoryBytes),
      frameSizeBytes(frameSizeBytes),
      backingStore(backingStoreFilename) {

    if (!isPowerOfTwo(totalMemoryBytes) ||
        !isPowerOfTwo(frameSizeBytes) ||
        totalMemoryBytes < 64 ||
        totalMemoryBytes > 65536 ||
        frameSizeBytes < 64 ||
        frameSizeBytes > 65536) {

        throw std::invalid_argument(
            "Physical memory and frame size must be powers of two "
            "between 64 and 65536 bytes."
        );
    }

    if (frameSizeBytes > totalMemoryBytes) {
        throw std::invalid_argument(
            "Frame size cannot exceed total physical memory."
        );
    }

    if (totalMemoryBytes % frameSizeBytes != 0) {
        throw std::invalid_argument(
            "Total physical memory must be divisible by frame size."
        );
    }

    if (frameSizeBytes >
        static_cast<std::uint64_t>(
            std::numeric_limits<std::size_t>::max())) {
        throw std::invalid_argument("Frame size is too large.");
    }

    const std::uint64_t frameCount =
        totalMemoryBytes / frameSizeBytes;

    if (frameCount >
        static_cast<std::uint64_t>(
            std::numeric_limits<std::size_t>::max())) {
        throw std::invalid_argument("Too many physical frames.");
    }

    frames.resize(static_cast<std::size_t>(frameCount));

    for (PhysicalFrame& frame : frames) {
        frame.data.assign(
            static_cast<std::size_t>(frameSizeBytes),
            0
        );
    }
}

bool MemoryManager::isPowerOfTwo(std::uint64_t value) {
    return value != 0 && (value & (value - 1)) == 0;
}

bool MemoryManager::registerProcess(
    int pid,
    std::uint64_t virtualSizeBytes
) {
    std::lock_guard<std::mutex> lock(memoryMutex);

    if (pid <= 0 || virtualSizeBytes == 0) {
    return false;
    }

    if (processes.find(pid) != processes.end()) {
        return false;
    }

    // Ceiling division supports a partial final virtual page.
    const std::uint64_t pageCount =
        virtualSizeBytes / frameSizeBytes +
        (virtualSizeBytes % frameSizeBytes != 0 ? 1ULL : 0ULL);

    if (pageCount >
        static_cast<std::uint64_t>(
            std::numeric_limits<std::size_t>::max())) {
        return false;
    }

    ProcessMemory process;
    process.virtualSizeBytes = virtualSizeBytes;
    process.pages.resize(static_cast<std::size_t>(pageCount));

    // No physical frames are assigned during registration.
    processes.emplace(pid, std::move(process));

    return true;
}

bool MemoryManager::isValidRange(
    const ProcessMemory& process,
    std::uint64_t address
) const {
    // Validate both bytes without calculating address + 1.
    return address < process.virtualSizeBytes &&
           process.virtualSizeBytes - address >= 2;
}

std::optional<std::size_t> MemoryManager::findFreeFrame() const {
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (!frames[i].ownerPid.has_value()) {
            return i;
        }
    }

    return std::nullopt;
}

std::size_t MemoryManager::selectFifoVictim() const {
    std::size_t victim = 0;

    for (std::size_t i = 1; i < frames.size(); ++i) {
        if (frames[i].loadedAt < frames[victim].loadedAt) {
            victim = i;
        }
    }

    return victim;
}

bool MemoryManager::evictFrame(std::size_t frameIndex) {
    if (frameIndex >= frames.size()) {
        return false;
    }

    PhysicalFrame& frame = frames[frameIndex];

    if (!frame.ownerPid.has_value() ||
        !frame.ownerPage.has_value()) {
        return true;
    }

    const int oldPid = *frame.ownerPid;
    const std::uint64_t oldPage = *frame.ownerPage;

    auto processIt = processes.find(oldPid);

    if (processIt == processes.end() ||
        oldPage >= processIt->second.pages.size()) {
        return false;
    }

    PageEntry& oldEntry =
        processIt->second.pages[static_cast<std::size_t>(oldPage)];

    // Check the mapping before modifying it.
    if (!oldEntry.frameIndex.has_value() ||
        *oldEntry.frameIndex != frameIndex) {
        return false;
    }

    // Save the page first. On failure, leave the frame resident.
    if (!backingStore.savePage(oldPid, oldPage, frame.data)) {
        return false;
    }

    oldEntry.frameIndex.reset();
    frame.ownerPid.reset();
    frame.ownerPage.reset();

    ++pagedOut;

    return true;
}

bool MemoryManager::loadPageIntoFrame(
    int pid,
    std::uint64_t virtualPage,
    std::size_t frameIndex
) {
    auto processIt = processes.find(pid);

    if (processIt == processes.end() ||
        virtualPage >= processIt->second.pages.size() ||
        frameIndex >= frames.size()) {
        return false;
    }

    PhysicalFrame& frame = frames[frameIndex];

    if (frame.ownerPid.has_value() ||
        frame.ownerPage.has_value()) {
        return false;
    }

    // First-touch pages are initialized to zero.
    std::vector<std::uint8_t> pageData(
        static_cast<std::size_t>(frameSizeBytes),
        0
    );

    std::vector<std::uint8_t> savedData;

    BackingStoreLoadStatus status =
        backingStore.loadPage(pid, virtualPage, savedData);

    if (status == BackingStoreLoadStatus::IO_ERROR) {
        return false;
    }

    if (status == BackingStoreLoadStatus::FOUND) {
        if (savedData.size() != frameSizeBytes) {
            return false;
        }

        // Remove the saved record before installing the restored page.
        if (!backingStore.erasePage(pid, virtualPage)) {
            return false;
        }

        pageData = std::move(savedData);
    }

    // No file operations remain after this point.
    frame.data = std::move(pageData);
    frame.ownerPid = pid;
    frame.ownerPage = virtualPage;
    frame.loadedAt = nextLoadSequence++;

    processIt->second.pages[
        static_cast<std::size_t>(virtualPage)
    ].frameIndex = frameIndex;

    ++pagedIn;

    return true;
}

bool MemoryManager::ensureResident(
    int pid,
    std::uint64_t virtualPage,
    std::size_t& frameIndex
) {
    auto processIt = processes.find(pid);

    if (processIt == processes.end() ||
        virtualPage >= processIt->second.pages.size()) {
        return false;
    }

    PageEntry& entry =
        processIt->second.pages[static_cast<std::size_t>(virtualPage)];

    if (entry.frameIndex.has_value()) {
        const std::size_t residentFrame = *entry.frameIndex;

        if (residentFrame >= frames.size()) {
            return false;
        }

        const PhysicalFrame& frame = frames[residentFrame];

        if (!frame.ownerPid.has_value() ||
            !frame.ownerPage.has_value() ||
            *frame.ownerPid != pid ||
            *frame.ownerPage != virtualPage) {
            return false;
        }

        frameIndex = residentFrame;
        return true;
    }

    std::optional<std::size_t> available = findFreeFrame();

    if (!available.has_value()) {
        const std::size_t victim = selectFifoVictim();

        if (!evictFrame(victim)) {
            return false;
        }

        available = victim;
    }

    frameIndex = *available;

    return loadPageIntoFrame(pid, virtualPage, frameIndex);
}

bool MemoryManager::readByte(
    int pid,
    std::uint64_t address,
    std::uint8_t& value
) {
    auto processIt = processes.find(pid);

    if (processIt == processes.end() ||
        address >= processIt->second.virtualSizeBytes) {
        return false;
    }

    const std::uint64_t virtualPage =
        address / frameSizeBytes;

    const std::uint64_t offset =
        address % frameSizeBytes;

    std::size_t frameIndex = 0;

    if (!ensureResident(pid, virtualPage, frameIndex)) {
        return false;
    }

    value = frames[frameIndex].data[
        static_cast<std::size_t>(offset)
    ];

    return true;
}

bool MemoryManager::writeByte(
    int pid,
    std::uint64_t address,
    std::uint8_t value
) {
    auto processIt = processes.find(pid);

    if (processIt == processes.end() ||
        address >= processIt->second.virtualSizeBytes) {
        return false;
    }

    const std::uint64_t virtualPage =
        address / frameSizeBytes;

    const std::uint64_t offset =
        address % frameSizeBytes;

    std::size_t frameIndex = 0;

    if (!ensureResident(pid, virtualPage, frameIndex)) {
        return false;
    }

    frames[frameIndex].data[
        static_cast<std::size_t>(offset)
    ] = value;

    return true;
}

MemoryAccessResult MemoryManager::readUint16(
    int pid,
    std::uint64_t address,
    std::uint16_t& value
) {
    std::lock_guard<std::mutex> lock(memoryMutex);

    auto processIt = processes.find(pid);

    if (processIt == processes.end()) {
        return {MemoryAccessStatus::INVALID_PROCESS};
    }

    if (!isValidRange(processIt->second, address)) {
        return {MemoryAccessStatus::INVALID_ADDRESS};
    }

    std::uint8_t lowByte = 0;
    std::uint8_t highByte = 0;

    // Sequential access works even when the bytes cross pages
    // and only one physical frame exists.
    if (!readByte(pid, address, lowByte)) {
        return {MemoryAccessStatus::IO_ERROR};
    }

    if (!readByte(pid, address + 1, highByte)) {
        return {MemoryAccessStatus::IO_ERROR};
    }

    value =
        static_cast<std::uint16_t>(lowByte) |
        static_cast<std::uint16_t>(
            static_cast<std::uint16_t>(highByte) << 8
        );

    return {MemoryAccessStatus::SUCCESS};
}

MemoryAccessResult MemoryManager::writeUint16(
    int pid,
    std::uint64_t address,
    std::uint16_t value
) {
    std::lock_guard<std::mutex> lock(memoryMutex);

    auto processIt = processes.find(pid);

    if (processIt == processes.end()) {
        return {MemoryAccessStatus::INVALID_PROCESS};
    }

    // Reject an invalid two-byte range before writing either byte.
    if (!isValidRange(processIt->second, address)) {
        return {MemoryAccessStatus::INVALID_ADDRESS};
    }

    const std::uint8_t lowByte =
        static_cast<std::uint8_t>(value & 0x00FFU);

    const std::uint8_t highByte =
        static_cast<std::uint8_t>((value >> 8) & 0x00FFU);

    if (!writeByte(pid, address, lowByte)) {
        return {MemoryAccessStatus::IO_ERROR};
    }

    // May evict the first page in a one-frame configuration.
    if (!writeByte(pid, address + 1, highByte)) {
        return {MemoryAccessStatus::IO_ERROR};
    }

    return {MemoryAccessStatus::SUCCESS};
}

bool MemoryManager::unregisterProcess(int pid) {
    std::lock_guard<std::mutex> lock(memoryMutex);

    auto processIt = processes.find(pid);

    if (processIt == processes.end()) {
        return false;
    }

    // Remove saved pages first. If this fails, leave memory unchanged.
    if (!backingStore.eraseProcess(pid)) {
        return false;
    }

    for (PhysicalFrame& frame : frames) {
        if (frame.ownerPid.has_value() &&
            *frame.ownerPid == pid) {

            frame.ownerPid.reset();
            frame.ownerPage.reset();
            frame.loadedAt = 0;

            std::fill(
                frame.data.begin(),
                frame.data.end(),
                0
            );
        }
    }

    processes.erase(processIt);

    return true;
}

MemorySnapshot MemoryManager::snapshot() const {
    std::lock_guard<std::mutex> lock(memoryMutex);

    MemorySnapshot result;

    result.totalBytes = totalMemoryBytes;
    result.frameBytes = frameSizeBytes;
    result.pagedIn = pagedIn;
    result.pagedOut = pagedOut;

    result.frames.reserve(frames.size());

    for (const PhysicalFrame& frame : frames) {
        if (frame.ownerPid.has_value() &&
            frame.ownerPage.has_value()) {

            result.frames.push_back(
                FrameSnapshot{
                    *frame.ownerPid,
                    *frame.ownerPage
                }
            );

            result.usedBytes += frameSizeBytes;

            result.residentBytesByPid[*frame.ownerPid] +=
                frameSizeBytes;
        } else {
            result.frames.push_back(std::nullopt);
        }
    }

    result.freeBytes = result.totalBytes - result.usedBytes;

    result.processes.reserve(processes.size());

    for (const auto& entry : processes) {
        ProcessMemorySnapshot processSnapshot;

        processSnapshot.pid = entry.first;
        processSnapshot.virtualSize =
            entry.second.virtualSizeBytes;

        processSnapshot.virtualPages =
            entry.second.pages.size();

        auto residentIt =
            result.residentBytesByPid.find(entry.first);

        if (residentIt != result.residentBytesByPid.end()) {
            processSnapshot.residentBytes = residentIt->second;
        }

        result.processes.push_back(processSnapshot);
    }

    return result;
}

std::uint64_t MemoryManager::getTotalMemoryBytes() const {
    return totalMemoryBytes;
}

std::uint64_t MemoryManager::getFrameSizeBytes() const {
    return frameSizeBytes;
}

std::uint64_t MemoryManager::getFrameCount() const {
    return static_cast<std::uint64_t>(frames.size());
}