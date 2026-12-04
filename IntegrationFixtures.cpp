#include "ReportManager.h"
#include "ScreenManager.h"

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
}

int main() {
    Config settings{};
    settings.numCpu = 1;
    settings.scheduler = "fcfs";
    settings.quantumCycles = 1;
    settings.batchProcessFreq = 10;
    settings.minIns = 1;
    settings.maxIns = 1;

    ProcessManager processes(42);
    Scheduler scheduler;
    const auto process = processes.createProcessWithProgram(
        "faulted", {Instruction::print("fixture")}, 256);
    require(process && process->snapshot().virtualMemoryBytes == 256,
            "Process must store memory size at publication.");

    scheduler.memorySnapshotProvider = [pid = process->pid] {
        MemorySnapshot snapshot;
        snapshot.frameBytes = 64;
        snapshot.pagedIn = 5;
        snapshot.pagedOut = 3;
        snapshot.frames = {FrameSnapshot{pid, 2}, std::nullopt};
        return snapshot;
    };
    require(scheduler.initialize(processes, settings, false), "Fixture initialization failed.");
    scheduler.tickOnce();
    const auto snapshot = scheduler.snapshot();
    const ReportManager reports;
    const auto detailed = reports.formatMemoryReport(snapshot, settings, true);
    const auto summary = reports.formatMemoryReport(snapshot, settings, false);
    require(detailed.find("Active CPU ticks: 1\nIdle CPU ticks: 0\nTotal CPU ticks: 1") !=
                std::string::npos, "Detailed CPU counts differ.");
    require(detailed.find("Pages paged in: 5\nPages paged out: 3\n") != std::string::npos,
            "Paging counts differ.");
    require(detailed.find("Frame 0: PID 1, page 2\nFrame 1: Free") != std::string::npos,
            "Frame ownership differs.");
    require(summary.find("Total memory: 128 bytes\nUsed memory: 64 bytes\nFree memory: 64 bytes") !=
                std::string::npos, "Memory totals differ.");
    require(summary.find("Memory utilization: 50.00%") != std::string::npos,
            "Memory percentage differs.");
    require(summary.find("1  faulted  Terminated  64 bytes") != std::string::npos,
            "Per-process resident bytes differ.");

    {
        std::lock_guard<std::mutex> guard(process->mutex);
        process->memoryViolation = MemoryViolation{0xff, std::chrono::system_clock::time_point{}};
    }
    ScreenManager screens(processes);
    std::ostringstream captured;
    auto* previous = std::cout.rdbuf(captured.rdbuf());
    const bool attached = screens.reattachScreen(process);
    std::cout.rdbuf(previous);
    require(!attached, "A faulted process was reopened.");
    const auto error = captured.str();
    const std::string prefix =
        "Process faulted shut down due to memory access violation error that occurred at ";
    require(error.rfind(prefix, 0) == 0 && error.substr(prefix.size() + 8) == ". 0xFF invalid.\n",
            "Access violation message differs.");
    std::cout << "PASS report snapshot and access-violation fixtures\n";
}
