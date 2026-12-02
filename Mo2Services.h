#ifndef MO2_SERVICES_H
#define MO2_SERVICES_H

#include "Scheduler.h"

#include <functional>
#include <optional>

struct Mo2Services {
    // Called after config validation and before scheduler startup.
    std::function<bool(const Config&, std::string&)> initializeMemory;
    // Called by Scheduler::snapshot under the scheduler lock.
    std::function<MemorySnapshot()> snapshotMemory;
    // Receives individual validated instruction tokens in source order.
    std::function<std::vector<Instruction>(const std::vector<std::string>&)>
        compileProgram;
};

#endif
