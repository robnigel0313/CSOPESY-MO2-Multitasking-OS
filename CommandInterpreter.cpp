#include "CommandInterpreter.h"

#include "CustomProgram.h"

#include <charconv>
#include <iostream>
#include <sstream>

CommandInterpreter::CommandInterpreter(
    ProcessManager& manager,
    ScreenManager& screens,
    Scheduler& schedulerInstance,
    ReportManager& reports,
    const Config& configuration,
    const Mo2Services& callbacks
)
    : processManager(manager),
      screenManager(screens),
      scheduler(schedulerInstance),
      reportManager(reports),
      config(configuration), services(callbacks) {
}

void CommandInterpreter::executeCommand(const std::string& input) {
    std::istringstream stream(input);
    std::string command;
    if (!(stream >> command)) {
        return;
    }

    std::string extra;
    if (command == "screen") {
        handleScreenCommand(stream);
    } else if (stream >> extra) {
        std::cout << "Unexpected command arguments.\n";
    } else {
        handleSimpleCommand(command);
    }
}

void CommandInterpreter::handleSimpleCommand(
    const std::string& command
) {
    if (command == "scheduler-start") {
        if (scheduler.startGeneration()) {
            std::cout
                << "Automatic process generation started.\n";
        }
        else {
            std::cout
                << "Generation already active "
                << "or scheduler unavailable.\n";
        }
    }
    else if (command == "scheduler-stop") {
        scheduler.stopGeneration();

        std::cout
            << "Automatic process generation stopped. "
            << "Existing processes continue.\n";
    }
    else if (command == "process-smi" || command == "vmstat") {
        std::cout << reportManager.formatMemoryReport(
            scheduler.snapshot(), config, command == "vmstat");
    }
    else if (command == "report-util") {
        std::string errorMessage;

        const bool saved =
            reportManager.generateReport(
                scheduler,
                processManager,
                "csopesy-log.txt",
                errorMessage
            );

        if (saved) {
            std::cout
                << "Report generated at csopesy-log.txt\n";
        }
        else {
            std::cout
                << "Report generation failed: "
                << errorMessage
                << '\n';
        }
    }
    else {
        std::cout
            << "Unknown command: "
            << command
            << '\n';
    }
}

void CommandInterpreter::handleScreenCommand(std::istringstream& input) {
    std::string option;
    std::string name;
    input >> option;
    if (option == "-ls" && !(input >> name)) {
        std::cout << reportManager.formatReport(scheduler.snapshot());
        return;
    }
    if (!(input >> name) || (option != "-r" && option != "-c" && option != "-s")) {
        std::cout << "invalid command\n";
        return;
    }

    if (option == "-r") {
        std::string extra;
        if (input >> extra) {
            std::cout << "invalid command\n";
        } else if (auto process = processManager.findProcessByName(name)) {
            screenManager.reattachScreen(process);
        } else {
            std::cout << "Process " << name << " not found.\n";
        }
        return;
    }

    std::string memoryToken;
    input >> memoryToken;
    std::uint64_t bytes = 0;
    const auto end = memoryToken.data() + memoryToken.size();
    const auto parsed = std::from_chars(memoryToken.data(), end, bytes);
    if (
        parsed.ec != std::errc{} ||
        parsed.ptr != end ||
        !isValidMemorySize(bytes) ||
        bytes < config.minMemPerProc ||
        bytes > config.maxMemPerProc
) {
    std::cout
        << "invalid memory allocation\n"
        << "Allowed process memory: "
        << config.minMemPerProc
        << " to "
        << config.maxMemPerProc
        << " bytes.\n";
    return;
}
    std::string payload;
    std::getline(input >> std::ws, payload);
    if (option == "-s" && !payload.empty()) {
        std::cout << "invalid command\n";
        return;
    }

    try {
        std::shared_ptr<Process> process;
        if (option == "-c") {
            const auto lines = splitCustomProgram(payload);
            auto program = services.compileProgram
                ? services.compileProgram(lines) : compileMo1Program(lines);
            process = processManager.createProcessWithProgram(name, std::move(program), bytes);
        } else {
            process = processManager.createProcess(name, config.minIns, config.maxIns, bytes);
        }
        if (!process) {
            std::cout << "Process creation failed. The name may already exist.\n"<< "Check whether the process name already exists "
        << "or memory registration failed.\n";
        } else {
            screenManager.openScreen(process);
        }
    } catch (const std::invalid_argument&) {
        std::cout << "invalid command\n";
    } catch (const std::exception& exception) {
        std::cout << "Process creation failed: " << exception.what() << '\n';
    }
}
