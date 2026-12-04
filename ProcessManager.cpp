
#include "ProcessManager.h"
#include "config.h"

#include <limits>
#include <utility>

ProcessManager::ProcessManager(std::uint64_t seed)
    : random(seed),
      generator(seed) {
}

void ProcessManager::setMemoryManager(
    MemoryManager* manager
) {
    std::lock_guard<std::mutex> guard(mutex);

    // Allow detachment during shutdown.
    // Otherwise, attach only before processes are created.
    if (manager == nullptr || processes.empty()) {
        memoryManager = manager;
    }
}

std::shared_ptr<Process> ProcessManager::insert(
    const std::string& name,
    std::vector<Instruction> program,
    std::uint64_t memoryBytes
) {
    const bool invalidName =
        name.empty() ||
        name.find_first_of(" \t\r\n") != std::string::npos;

    const bool exhaustedIds =
        nextPid == std::numeric_limits<int>::max();

    if (invalidName || exhaustedIds || !isValidMemorySize(memoryBytes)) {
        return nullptr;
    }

    for (const auto& existing : processes) {
        if (existing->name == name) {
            return nullptr;
        }
    }

    auto process = std::make_shared<Process>();

    process->setProgram(std::move(program));

    process->virtualMemoryBytes = memoryBytes;
    process->pid = nextPid;
    process->name = name;
    process->creationTime = std::chrono::system_clock::now();

    // Give this process access to the shared memory manager.
    process->memoryManager = memoryManager;

    // Register virtual memory before inserting the process.
    if (memoryManager != nullptr) {
        if (!memoryManager->registerProcess(
                process->pid,
                process->virtualMemoryBytes
            )) {
            return nullptr;
        }
    }

    ++nextPid;
    processes.push_back(process);

    return process;
}

std::shared_ptr<Process> ProcessManager::createProcess(
    const std::string& name,
    std::uint64_t minInstructions,
    std::uint64_t maxInstructions,
    std::uint64_t memoryBytes
) {
    if (
        !isValidMemorySize(memoryBytes) ||
        minInstructions == 0 ||
        minInstructions > maxInstructions ||
        maxInstructions > 4294967296ULL
    ) {
        return nullptr;
    }

    std::lock_guard<std::mutex> guard(mutex);

    std::uniform_int_distribution<std::uint64_t> distribution(
        minInstructions,
        maxInstructions
    );

    const std::uint64_t instructionCount =
        distribution(random);

    return insert(
        name,
        generator.generate(name, instructionCount, memoryManager ? memoryBytes : 0),
        memoryBytes
    );
}

std::shared_ptr<Process>
ProcessManager::createProcessWithProgram(
    const std::string& name,
    std::vector<Instruction> program,
    std::uint64_t memoryBytes
) {
    std::lock_guard<std::mutex> guard(mutex);

    return insert(
        name,
        std::move(program),
        memoryBytes
    );
}

bool ProcessManager::unregisterProcessMemory(int pid) {
    if (memoryManager == nullptr) {
        return true;
    }

    return memoryManager->unregisterProcess(pid);
}

std::shared_ptr<Process>
ProcessManager::findProcessByName(const std::string& name) const {
    std::lock_guard<std::mutex> guard(mutex);

    for (const auto& process : processes) {
        if (process->name == name) {
            return process;
        }
    }

    return nullptr;
}

std::shared_ptr<Process>
ProcessManager::findProcessByPid(int pid) const {
    std::lock_guard<std::mutex> guard(mutex);

    for (const auto& process : processes) {
        if (process->pid == pid) {
            return process;
        }
    }

    return nullptr;
}

std::vector<std::shared_ptr<Process>>
ProcessManager::getAllProcesses() const {
    std::lock_guard<std::mutex> guard(mutex);

    return processes;
}

std::vector<ProcessSnapshot>
ProcessManager::getSnapshots() const {
    const auto handles = getAllProcesses();

    std::vector<ProcessSnapshot> snapshots;
    snapshots.reserve(handles.size());

    for (const auto& process : handles) {
        snapshots.push_back(process->snapshot());
    }

    return snapshots;
}

bool ProcessManager::processExists(
    const std::string& name
) const {
    return static_cast<bool>(findProcessByName(name));
}

std::size_t ProcessManager::getProcessCount() const {
    std::lock_guard<std::mutex> guard(mutex);

    return processes.size();
}

MemoryManager* ProcessManager::getMemoryManager() const {
    return memoryManager;
}
