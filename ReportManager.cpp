#include "ReportManager.h"

#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace {

std::string formatTimestamp(
    std::chrono::system_clock::time_point point
) {
    const auto rawTime =
        std::chrono::system_clock::to_time_t(point);

    std::tm localTime{};

#ifdef _WIN32
    localtime_s(&localTime, &rawTime);
#else
    localtime_r(&rawTime, &localTime);
#endif

    std::ostringstream output;

    output << std::put_time(
        &localTime,
        "%m/%d/%Y %I:%M:%S%p"
    );

    return output.str();
}

} // namespace

std::string ReportManager::formatReport(
    const SystemSnapshot& system
) const {
    std::ostringstream output;

    output
        << "========== CPU UTILIZATION REPORT ==========\n"
        << std::fixed
        << std::setprecision(2)
        << "CPU utilization: "
        << system.utilization
        << "%\nCores used: "
        << system.coresUsed
        << "\nCores available: "
        << system.coresAvailable
        << "\nCPU tick: "
        << system.tick
        << '\n';

    if (!system.error.empty()) {
        output
            << "Scheduler error: "
            << system.error
            << '\n';
    }

    output
        << "\nRunning and unfinished processes:\n";

    for (
        const ProcessSnapshot& process :
        system.processes
    ) {
        if (
            process.state ==
            ProcessState::TERMINATED
        ) {
            continue;
        }

        output
            << process.name
            << " ("
            << formatTimestamp(process.creationTime)
            << ") PID:"
            << process.pid
            << ' ';

        if (
            process.state ==
            ProcessState::RUNNING
        ) {
            output
                << "Core:"
                << process.assignedCore;
        }
        else if (
            process.state ==
            ProcessState::WAITING
        ) {
            output << "Sleeping";
        }
        else {
            output << "Ready";
        }

        output
            << ' '
            << process.instructionPointer
            << " / "
            << process.totalInstructions
            << '\n';
    }

    output << "\nFinished processes:\n";

    for (
        const ProcessSnapshot& process :
        system.processes
    ) {
        if (
            process.state !=
            ProcessState::TERMINATED
        ) {
            continue;
        }

        output
            << process.name
            << " ("
            << formatTimestamp(process.creationTime)
            << ") PID:"
            << process.pid
            << " Finished "
            << process.instructionPointer
            << " / "
            << process.totalInstructions
            << '\n';
    }

    output
        << "============================================\n";

    return output.str();
}

bool ReportManager::generateReport(
    const Scheduler& scheduler,
    const ProcessManager&,
    const std::string& filename,
    std::string& errorMessage
) const {
    std::ofstream file(filename);

    if (!file) {
        errorMessage =
            "Unable to create report file: " +
            filename;

        return false;
    }

    file << formatReport(
        scheduler.snapshot()
    );

    file.flush();

    if (!file) {
        errorMessage =
            "Error writing report: " +
            filename;

        return false;
    }

    file.close();

    if (file.fail()) {
        errorMessage =
            "Error closing report: " +
            filename;

        return false;
    }

    errorMessage.clear();

    return true;
}
std::string ReportManager::formatMemoryReport(
    const SystemSnapshot& system, const Config& config, bool detailed
) const {
    std::ostringstream output;
    output << (detailed ? "========== vmstat ==========\n" :
                          "========== process-smi ==========\n");
    if (detailed) {
        std::uint64_t active = 0;
        std::uint64_t idle = 0;
        for (const auto& core : system.cores) {
            active += core.activeTicks;
            idle += core.idleTicks;
        }
        output << "Active CPU ticks: " << active << "\nIdle CPU ticks: "
               << idle << "\nTotal CPU ticks: " << active + idle << '\n';
    } else {
        output << std::fixed << std::setprecision(2)
               << "CPU utilization: " << system.utilization << "%\n";
    }
    if (!system.memory) {
        output << "Total memory: " << config.maxOverallMem << " bytes (configured)\n"
               << "Physical memory usage and paging counters unavailable until pager integration.\n";
    } else {
        const auto& memory = *system.memory;
        std::unordered_map<int, std::uint64_t> resident;
        std::uint64_t used = 0;
        const auto total = memory.frames.size() * memory.frameBytes;
        for (const auto& frame : memory.frames) {
            if (frame) {
                resident[frame->pid] += memory.frameBytes;
                used += memory.frameBytes;
            }
        }
        output << "Total memory: " << total << " bytes\nUsed memory: " << used
               << " bytes\nFree memory: " << total - used << " bytes\n";
        if (detailed) {
            output << "Pages paged in: " << memory.pagedIn
                   << "\nPages paged out: " << memory.pagedOut << '\n';
            for (std::size_t i = 0; i < memory.frames.size(); ++i) {
                output << "Frame " << i << ": ";
                if (const auto& frame = memory.frames[i]) {
                    output << "PID " << frame->pid << ", page " << frame->virtualPage;
                } else {
                    output << "Free";
                }
                output << '\n';
            }
        } else {
            output << "Memory utilization: " << (total ? 100.0 * used / total : 0.0) << "%\n";
        }
        output << "PID  Process  State  Resident memory\n";
        for (const auto& process : system.processes) {
            const char* state = "New";
            switch (process.state) {
                case ProcessState::READY: state = "Ready"; break;
                case ProcessState::RUNNING: state = "Running"; break;
                case ProcessState::WAITING: state = "Waiting"; break;
                case ProcessState::TERMINATED: state = "Terminated"; break;
                case ProcessState::NEW: break;
            }
            output << process.pid << "  " << process.name << "  " << state
                   << "  " << resident[process.pid] << " bytes\n";
        }
    }
    if (!system.error.empty()) {
        output << "Scheduler error: " << system.error << '\n';
    }
    return output.str();
}
