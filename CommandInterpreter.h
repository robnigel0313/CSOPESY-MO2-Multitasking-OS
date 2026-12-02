#ifndef COMMAND_INTERPRETER_H
#define COMMAND_INTERPRETER_H

#include "config.h"
#include "ProcessManager.h"
#include "ScreenManager.h"
#include "Scheduler.h"
#include "ReportManager.h"
#include "Mo2Services.h"

#include <string>
#include <sstream>

class CommandInterpreter {
public:
    CommandInterpreter(
        ProcessManager& processManager,
        ScreenManager& screenManager,
        Scheduler& scheduler,
        ReportManager& reportManager,
        const Config& config,
        const Mo2Services& services
    );

    void executeCommand(
        const std::string& input
    );

private:
    ProcessManager& processManager;
    ScreenManager& screenManager;

    Scheduler& scheduler;
    ReportManager& reportManager;

    const Config& config;
    const Mo2Services& services;

    void handleSimpleCommand(
        const std::string& command
    );

    void handleScreenCommand(
        std::istringstream& input
    );
};

#endif
