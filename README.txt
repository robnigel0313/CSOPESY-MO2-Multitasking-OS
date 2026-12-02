CSOPESY MO2 | MEMBER 1 HANDOFF
Group 8
FERRER, ANGEL JUNE
RODRIGO, BETINA HEART
ROB NIGEL ROGACION

Entry point
  SOURCE/main.cpp

Requirements
  A C++17 toolchain with std::thread support.
  CMake 3.16+ for the CMake build, or GCC/MinGW-w64 for the direct build.
  Python 3 for the optional verification script.

Build and run
  From the package root:
    cmake -S SOURCE -B build -DBUILD_TESTING=OFF
    cmake --build build
    cd build
    ./CSOPESY

  On Windows with Visual Studio, build with --config Release and start
  CSOPESY.exe from build/Release. On a single-configuration MinGW build,
  run .\CSOPESY.exe from build. Run from the working directory containing
  config.txt. CMake copies the configuration into the executable directory.

  Direct GCC/MinGW build (Bash or MSYS2):
    cd SOURCE
    g++ -std=c++17 -pthread -Wall -Wextra -Wpedantic *.cpp -o CSOPESY
    ./CSOPESY

  On Windows PowerShell, from SOURCE:
    $sources = (Get-ChildItem -File -Filter *.cpp).Name
    g++ -std=c++17 -pthread -Wall -Wextra -Wpedantic $sources -o CSOPESY.exe
    .\CSOPESY.exe

  To rerun verification from the package root:
    python3 tests/verify.py
  Set CXX to a GCC-compatible compiler path if needed.

Configuration
  config.txt is space-separated and read on initialize. The seven MO1
  keys and four MO2 keys are all required. The four memory settings are
  powers of two between 64 and 65536 bytes, inclusive. mem-per-frame
  must be at most max-overall-mem, and min-mem-per-proc must be at most
  max-mem-per-proc. Edit the copy of config.txt in the working directory
  and relaunch the executable to try a different configuration.

Commands
  initialize
  screen -s <name> <bytes>
  screen -c <name> <bytes> "<semicolon-separated instructions>"
  screen -r <name>
  screen -ls
  scheduler-start
  scheduler-stop
  process-smi
  vmstat
  report-util
  exit

  initialize starts the existing CPU scheduler. scheduler-start starts
  automatic batch generation, and scheduler-stop stops future arrivals.
  The process-screen exit detaches the console. The main-menu exit stops
  the scheduler and quits, and is also available before initialization.
  report-util writes csopesy-log.txt into the working directory.

Quick Member 1 demonstration
  Type the following commands directly at the emulator prompt:
    initialize
    screen -c calc 256 "DECLARE n 10; ADD n n 5; PRINT("Result: " + n)"
  After the PROCESS> prompt appears, type process-smi to view Result: 15.
  Type exit to return to the main menu, then run:
    screen -r calc
    process-smi
    vmstat
    screen -ls
    report-util
    exit

Integration status and interface
  The standalone executable uses the uploaded MO1 execution engine. Its
  custom-program compiler supports PRINT, DECLARE, ADD, SUBTRACT, and
  SLEEP. READ, WRITE, and custom FOR require the team compiler. Existing
  generated MO1 programs still support FOR. Standalone memory reports show
  the configured capacity and identify unavailable physical usage counters.

  Members 2 and 3 integrate through SOURCE/Mo2Services.h and the process
  and scheduler interfaces. Wire Mo2Services into ConsoleManager at main:
    - initializeMemory(config, error) runs before the scheduler starts.
    - snapshotMemory() returns frame sizes, frame ownership and page counters
      after initialization. Hold any pager lock inside this callback and do
      not call back into the Scheduler. The scheduler lock is already held.
    - compileProgram(lines) receives 1–50 trimmed top-level instructions
      and returns parsed Instruction objects. Throw std::invalid_argument
      for invalid syntax. The scheduler must support the resulting opcodes.

  ProcessManager accepts virtual size at creation and publishes it with the
  process. Member 3 must wire this size and the configured batch bounds to
  the pager and generator. When a memory access violation terminates a
  process, set Process::memoryViolation with address/time under the
  process mutex, then preserve those details through cleanup. Keep any
  injected services alive until ConsoleManager has stopped the scheduler.

  The regression suite checks report formatting with supplied frame data
  and reattachment with a supplied fault record. Physical paging, real
  backing-store I/O, and execution of memory opcodes require team integration.
