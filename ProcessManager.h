#ifndef PROCESS_MANAGER_H
#define PROCESS_MANAGER_H

#include "ProcessControlBlock.h"
#include "InstructionGenerator.h"
#include "MemoryManager.h"

class ProcessManager {
public:
    explicit ProcessManager(
        std::uint64_t seed = std::random_device{}()
    );

    // Connects the physical and virtual memory manager.
    // Call before the scheduler starts or processes are created.
    void setMemoryManager(MemoryManager* manager);

    std::shared_ptr<Process> createProcess(
        const std::string& name,
        std::uint64_t minInstructions,
        std::uint64_t maxInstructions,
        std::uint64_t memoryBytes = 64
    );

    std::shared_ptr<Process> createProcessWithProgram(
        const std::string& name,
        std::vector<Instruction> program,
        std::uint64_t memoryBytes = 64
    );

    // Releases a process's memory after termination.
    bool unregisterProcessMemory(int pid);

    std::shared_ptr<Process> findProcessByName(
        const std::string& name
    ) const;

    std::shared_ptr<Process> findProcessByPid(
        int pid
    ) const;

    std::vector<std::shared_ptr<Process>>
    getAllProcesses() const;

    std::vector<ProcessSnapshot> getSnapshots() const;

    bool processExists(const std::string& name) const;

    std::size_t getProcessCount() const;
    MemoryManager* getMemoryManager() const;
    
private:
    std::shared_ptr<Process> insert(
        const std::string& name,
        std::vector<Instruction> program,
        std::uint64_t memoryBytes = 64
    );

    mutable std::mutex mutex;

    std::vector<std::shared_ptr<Process>> processes;

    int nextPid = 1;

    std::mt19937_64 random;
    InstructionGenerator generator;

    MemoryManager* memoryManager = nullptr;
};

#endif