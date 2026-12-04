#include "CustomProgram.h"
#include "Scheduler.h"

#include <iostream>
#include <stdexcept>

namespace {
void check(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

Config settings(const std::string& policy, int cores) {
    Config c{};
    c.scheduler = policy;
    c.numCpu = cores;
    c.quantumCycles = 1;
    c.delaysPerExec = 2;
    c.batchProcessFreq = 2;
    c.minIns = c.maxIns = 12;
    c.minMemPerProc = 64;
    c.maxMemPerProc = 256;
    c.maxOverallMem = c.memPerFrame = 64;
    return c;
}

void runScheduler(const std::string& policy, int cores) {
    const auto c = settings(policy, cores);
    MemoryManager pager(64, 64, "member3-test-pages.txt");
    ProcessManager processes(17);
    processes.setMemoryManager(&pager);
    Scheduler scheduler;
    check(scheduler.initialize(processes, c, false), "initialize");
    auto make = [&](const std::string& name, const std::string& source) {
        return processes.createProcessWithProgram(name,
            compileMo1Program(splitCustomProgram('"' + source + '"')), 256);
    };
    auto bad = make("bad", "DECLARE x 9; WRITE 0xff x");
    auto calc = make("calc",
        "DECLARE x 10; ADD x x 5; WRITE 0x7f x; SLEEP 3; READ y 0x7f; PRINT(\"Result: \" + y)");
    auto other = make("other",
        "READ y 0x7f; PRINT(\"zero=\" + y); WRITE 0x7f 77; READ x 0x7f; PRINT(\"own=\" + x)");
    auto limits = make("limits",
        "DECLARE a 65535; ADD a a 1; PRINT(\"max=\" + a); SUBTRACT a 0 1; "
        "FOR([ADD a a 1; PRINT(\"loop=\" + a)], 2)");
    std::string declarations;
    for (int i = 0; i < 33; ++i) declarations += "DECLARE v" + std::to_string(i) + " 9; ";
    auto symbols = make("symbols", declarations +
        "READ v0 0x40; PRINT(\"outside=\" + v0); PRINT(\"last=\" + v31)");
    check(pager.snapshot().usedBytes == 0, "creation touched a frame");
    for (int i = 0; i < 500; ++i) scheduler.tickOnce();
    const auto fault = bad->snapshot();
    check(fault.memoryViolation && fault.memoryViolation->address == 255 &&
          fault.instructionPointer == 1, "fault address or progress");
    auto logs = [](const auto& process, std::vector<std::string> expected) {
        const auto p = process->snapshot();
        check(p.state == ProcessState::TERMINATED && !p.memoryViolation &&
              p.instructionPointer == p.totalInstructions && p.logs.size() == expected.size(), p.name);
        for (std::size_t i = 0; i < expected.size(); ++i)
            check(p.logs[i].find('"' + expected[i] + '"') != std::string::npos, expected[i]);
    };
    logs(calc, {"Result: 15"});
    logs(other, {"zero=0", "own=77"});
    logs(limits, {"max=65535", "loop=1", "loop=2"});
    logs(symbols, {"outside=0", "last=9"});
    auto mem = pager.snapshot();
    check(mem.usedBytes == 0 && mem.processes.empty() && mem.pagedOut > 0, "paging or cleanup");
    std::uint64_t ticks = 0;
    for (const auto& core : scheduler.snapshot().cores) ticks += core.activeTicks + core.idleTicks;
    check(ticks == 500u * cores, "CPU accounting");
    std::cout << "PASS " << policy << ", cores=" << cores << ", one frame: in=" << mem.pagedIn
              << ", out=" << mem.pagedOut << ", Result: 15, violation=0xFF, used=0\n";
}

void inspect(const std::vector<Instruction>& program, std::uint64_t bytes, int& reads, int& writes) {
    for (const auto& instruction : program) {
        if (instruction.type == InstructionType::FOR) inspect(instruction.body, bytes, reads, writes);
        if (instruction.type == InstructionType::READ || instruction.type == InstructionType::WRITE) {
            check(instruction.address + 1 < bytes, "generated address exceeds allocation");
            if (instruction.type == InstructionType::READ) ++reads;
            else ++writes;
        }
    }
}

void batch() {
    InstructionGenerator generator(35);
    for (const unsigned bytes : {64, 128, 256, 65536}) {
        int reads = 0, writes = 0;
        const auto program = generator.generate("demo", 600, bytes);
        inspect(program, bytes, reads, writes);
        check(reads && writes && countInstructions(program) == 600, "generated workload");
        std::cout << "PASS generated " << bytes << " bytes: READ nodes=" << reads
                  << ", WRITE nodes=" << writes << ", expanded instructions=600\n";
    }
    auto c = settings("rr", 2);
    MemoryManager pager(64, 64, "member3-test-pages.txt");
    ProcessManager processes(19);
    processes.setMemoryManager(&pager);
    Scheduler scheduler;
    check(scheduler.initialize(processes, c, false) && scheduler.startGeneration(), "batch start");
    for (int i = 1; i <= 20; ++i) {
        scheduler.tickOnce();
        check(processes.getProcessCount() == static_cast<unsigned>(i / 2), "arrival frequency");
    }
    scheduler.stopGeneration();
    for (int i = 0; i < 600; ++i) scheduler.tickOnce();
    check(processes.getProcessCount() == 10, "batch stop");
    std::cout << "PASS batch arrivals every 2 ticks; stop after 10; final process sizes:";
    for (const auto& p : processes.getSnapshots()) {
        check(p.state == ProcessState::TERMINATED && !p.memoryViolation &&
              p.instructionPointer == 12 && p.virtualMemoryBytes >= 64 &&
              p.virtualMemoryBytes <= 256 && isValidMemorySize(p.virtualMemoryBytes), p.name);
        std::cout << ' ' << p.virtualMemoryBytes;
    }
    std::cout << '\n';
}
}

int main() {
    for (auto policy : {"fcfs", "rr"})
        for (int cores : {1, 2}) runScheduler(policy, cores);
    batch();
}
