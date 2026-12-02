#include "ScreenManager.h"

#include <iostream>
#include <ctime>
#include <iomanip>
#include <sstream>

ScreenManager::ScreenManager(
    ProcessManager& manager
)
    : processManager(manager) {
}

bool ScreenManager::openScreen(
    const std::shared_ptr<Process>& process
) {
    if (attached || !process) {
        return false;
    }

    if (
        processManager.findProcessByPid(
            process->pid
        ) != process
    ) {
        return false;
    }

    // A tiny new process could finish before its first screen opens.
    // Allow that first screen so its final information can be viewed.
    // Reattachment separately rejects finished processes.
    currentProcess = process;
    attached = true;

    // ANSI clear-screen and cursor-home sequence.
    std::cout << "\x1b[2J\x1b[H";

    displayScreen();

    return true;
}

bool ScreenManager::reattachScreen(
    const std::shared_ptr<Process>& process
) {
    if (attached || !process) {
        return false;
    }

    const ProcessSnapshot information =
        process->snapshot();

    if (
        information.state ==
        ProcessState::TERMINATED
    ) {
        if (information.memoryViolation) {
            const auto& violation = *information.memoryViolation;
            const auto time = std::chrono::system_clock::to_time_t(violation.time);
            std::tm localTime{};
#ifdef _WIN32
            localtime_s(&localTime, &time);
#else
            localtime_r(&time, &localTime);
#endif
            std::ostringstream message;
            message << "Process " << information.name
                    << " shut down due to memory access violation error that occurred at "
                    << std::put_time(&localTime, "%H:%M:%S") << ". 0x"
                    << std::hex << std::uppercase << violation.address << " invalid.\n";
            std::cout << message.str();
        } else {
            std::cout << "Process " << information.name << " not found.\n";
        }

        return false;
    }

    return openScreen(process);
}

void ScreenManager::displayScreen() const {
    if (!attached || !currentProcess) {
        std::cout
            << "No process screen is currently open.\n";

        return;
    }

    const ProcessSnapshot process =
        currentProcess->snapshot();

    std::cout
        << "\nProcess name: "
        << process.name
        << "\nID: "
        << process.pid
        << "\nVirtual memory: " << process.virtualMemoryBytes << " bytes\n"
        << "Logs:\n";

    for (const std::string& line : process.logs) {
        std::cout << line << '\n';
    }

    std::cout
        << "Current instruction line: "
        << process.instructionPointer
        << "\nLines of code: "
        << process.totalInstructions
        << '\n';

    if (
        process.state ==
        ProcessState::TERMINATED
    ) {
        std::cout << "Finished!\n";
    }

    std::cout
        << "Commands: process-smi, help, exit\n";
}

void ScreenManager::detachScreen() {
    // Does not stop or delete the process.
    currentProcess.reset();
    attached = false;
}

bool ScreenManager::isAttached() const {
    return attached;
}

std::shared_ptr<Process>
ScreenManager::getCurrentProcess() const {
    return currentProcess;
}