#ifndef CONSOLE_MANAGER_H
#define CONSOLE_MANAGER_H

#include "config.h"
#include "ProcessManager.h"
#include "ScreenManager.h"
#include "Scheduler.h"
#include "ReportManager.h"
#include "Mo2Services.h"
#include "MemoryManager.h"

#include <memory>
#include <string>

class ConsoleManager {
public:
    explicit ConsoleManager(Mo2Services services = {});
    ~ConsoleManager();

    void run();

private:
    bool initialized = false;
    bool running = true;

    Config config{};
    Mo2Services services;

    // Must outlive ProcessManager, Scheduler, and their memory callbacks.
    std::unique_ptr<MemoryManager> memoryManager;

    ProcessManager processManager;
    ScreenManager screenManager;
    Scheduler scheduler;
    ReportManager reportManager;

    void displayMainMenu() const;

    void processInput(const std::string& input);

    bool initializeSystem();

    void runProcessScreen();
};

#endif