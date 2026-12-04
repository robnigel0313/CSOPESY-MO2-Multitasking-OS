#include "InstructionExecutor.h"
#include "MemoryManager.h"

#include <algorithm>
#include <array>
#include <ctime>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

// Removes completed frames or starts their next repetition.
namespace {

void normalize(Process& process) {
    while (!process.loopStack.empty()) {
        LoopFrame& frame = process.loopStack.back();

        if (frame.index < frame.block->size()) {
            return;
        }

        if (frame.remaining > 1) {
            --frame.remaining;
            frame.index = 0;
        }
        else {
            process.loopStack.pop_back();
        }
    }
}

// Records an invalid simulated memory access.
void recordMemoryViolation(
    Process& process,
    std::uint64_t address
) {
    process.memoryViolation = MemoryViolation{
        address,
        std::chrono::system_clock::now()
    };

    process.state = ProcessState::TERMINATED;
    process.assignedCore = -1;
}

// Instructions that would implicitly or explicitly declare a 33rd variable are skipped.
bool hasSymbolSpace(const Process& process, const Instruction& instruction) {
    const std::array<const std::string*, 4> names{
        &instruction.destination, &instruction.printVariable,
        &instruction.left.variable, &instruction.right.variable
    };
    std::size_t slots = process.variableAddresses.size();
    for (auto it = names.begin(); it != names.end(); ++it) {
        const auto& name = **it;
        if (name.empty() || process.variableAddresses.count(name)) continue;
        const bool alreadyCounted = std::any_of(names.begin(), it,
            [&](const std::string* earlier) { return *earlier == name; });
        if (!alreadyCounted) ++slots;
    }
    return slots <= 32;
}

// Assigns a two-byte virtual address to a variable.
bool getVariableAddress(
    Process& process,
    const std::string& name,
    std::uint64_t& address
) {
    auto existing = process.variableAddresses.find(name);

    if (existing != process.variableAddresses.end()) {
        address = existing->second;
        return true;
    }

    const std::uint64_t next = process.nextVariableAddress;

    if (
        next > process.virtualMemoryBytes ||
        process.virtualMemoryBytes - next < 2
    ) {
        recordMemoryViolation(process, next);
        return false;
    }

    address = next;

    process.variableAddresses.emplace(name, address);

    process.nextVariableAddress += 2;

    return true;
}

// Reads a variable from simulated memory.
bool readVariable(
    Process& process,
    const std::string& name,
    std::uint16_t& value
) {
    std::uint64_t address = 0;

    if (!getVariableAddress(process, name, address)) {
        return false;
    }

    if (process.memoryManager == nullptr) {
        // Compatibility fallback if memory management is not attached.
        value = process.variables[name];
        return true;
    }

    MemoryAccessResult result =
        process.memoryManager->readUint16(
            process.pid,
            address,
            value
        );

    if (!result.success()) {
        if (result.status != MemoryAccessStatus::INVALID_ADDRESS) {
            throw std::runtime_error("Unable to access variable memory");
        }
        recordMemoryViolation(process, address);
        return false;
    }

    // Keep the existing variable map synchronized for other components.
    process.variables[name] = value;

    return true;
}

// Writes a variable to simulated memory.
bool writeVariable(
    Process& process,
    const std::string& name,
    std::uint16_t value
) {
    std::uint64_t address = 0;

    if (!getVariableAddress(process, name, address)) {
        return false;
    }

    if (process.memoryManager == nullptr) {
        process.variables[name] = value;
        return true;
    }

    MemoryAccessResult result =
        process.memoryManager->writeUint16(
            process.pid,
            address,
            value
        );

    if (!result.success()) {
        if (result.status != MemoryAccessStatus::INVALID_ADDRESS) {
            throw std::runtime_error("Unable to access variable memory");
        }
        recordMemoryViolation(process, address);
        return false;
    }

    // Keep the existing variable map synchronized for other components.
    process.variables[name] = value;

    return true;
}

// Reads either a literal or a variable operand.
bool readOperand(
    Process& process,
    const Operand& operand,
    std::uint16_t& value
) {
    if (operand.isVariable) {
        return readVariable(
            process,
            operand.variable,
            value
        );
    }

    value = operand.literal;
    return true;
}

std::string createLogLine(
    const std::string& message,
    int coreId
) {
    const auto currentTime =
        std::chrono::system_clock::to_time_t(
            std::chrono::system_clock::now()
        );

    std::tm localTime{};

#ifdef _WIN32
    localtime_s(&localTime, &currentTime);
#else
    localtime_r(&currentTime, &localTime);
#endif

    std::ostringstream output;

    output
        << '('
        << std::put_time(
            &localTime,
            "%m/%d/%Y %I:%M:%S%p"
        )
        << ") Core:"
        << coreId
        << " \""
        << message
        << '"';

    return output.str();
}

} // namespace

StepResult InstructionExecutor::executeStep(
    Process& process,
    std::uint64_t tick,
    int coreId
) {
    std::lock_guard<std::mutex> guard(process.mutex);

    if (process.state == ProcessState::TERMINATED) {
        return StepResult::FINISHED;
    }

    if (
        process.state == ProcessState::WAITING &&
        tick < process.wakeUpTick
    ) {
        return StepResult::SLEEPING;
    }

    if (!process.instructions) {
        throw std::logic_error("Process has no program");
    }

    normalize(process);

    const Instruction* nextInstruction = nullptr;

    // Traverse FOR metadata until one executable instruction is found.
    while (!process.loopStack.empty()) {
        LoopFrame& frame = process.loopStack.back();

        const Instruction& instruction =
            (*frame.block)[frame.index++];

        if (instruction.type == InstructionType::FOR) {
            const bool hasExecutableBody =
                instruction.repeats != 0 &&
                countInstructions(instruction.body) > 0;

            if (hasExecutableBody) {
                process.loopStack.push_back({
                    &instruction.body,
                    0,
                    instruction.repeats
                });
            }

            normalize(process);
        }
        else {
            nextInstruction = &instruction;
            break;
        }
    }

    if (nextInstruction == nullptr) {
        process.state = ProcessState::TERMINATED;
        process.assignedCore = -1;

        process.variables.clear();
        process.variableAddresses.clear();
        process.loopStack.clear();

        return StepResult::FINISHED;
    }

    process.state = ProcessState::RUNNING;
    process.assignedCore = coreId;

    const Instruction& instruction = *nextInstruction;

    if (hasSymbolSpace(process, instruction)) {
        switch (instruction.type) {
            case InstructionType::READ:
            case InstructionType::WRITE: {
                if (!process.memoryManager) {
                    throw std::logic_error("Memory instruction requires an attached pager");
                }
                std::uint16_t value = 0;
                MemoryAccessResult access;
                if (instruction.type == InstructionType::READ) {
                    access = process.memoryManager->readUint16(process.pid, instruction.address, value);
                } else {
                    if (!readOperand(process, instruction.left, value)) return StepResult::FINISHED;
                    access = process.memoryManager->writeUint16(process.pid, instruction.address, value);
                }
                if (!access.success()) {
                    if (access.status != MemoryAccessStatus::INVALID_ADDRESS) {
                        throw std::runtime_error("Unable to access process memory");
                    }
                    recordMemoryViolation(process, instruction.address);
                    return StepResult::FINISHED;
                }
                if (instruction.type == InstructionType::READ &&
                    !writeVariable(process, instruction.destination, value)) return StepResult::FINISHED;
                break;
            }


            case InstructionType::PRINT: {
                std::string message = instruction.message;

                if (!instruction.printVariable.empty()) {
                    std::uint16_t value = 0;

                    if (!readVariable(
                            process,
                            instruction.printVariable,
                            value
                        )) {
                        return StepResult::FINISHED;
                    }

                    message += std::to_string(value);
                }

                process.logs.push_back(
                    createLogLine(message, coreId)
                );

                break;
            }

            case InstructionType::DECLARE: {
                if (!writeVariable(
                        process,
                        instruction.destination,
                        instruction.initialValue
                    )) {
                    return StepResult::FINISHED;
                }

                break;
            }

            case InstructionType::ADD: {
                std::uint16_t left = 0;
                std::uint16_t right = 0;

                if (
                    !readOperand(process, instruction.left, left) ||
                    !readOperand(process, instruction.right, right)
                ) {
                    return StepResult::FINISHED;
                }

                const unsigned int result =
                    static_cast<unsigned int>(left) + right;

                const std::uint16_t finalValue =
                    static_cast<std::uint16_t>(
                        std::min(65535u, result)
                    );

                if (!writeVariable(
                        process,
                        instruction.destination,
                        finalValue
                    )) {
                    return StepResult::FINISHED;
                }

                break;
            }

            case InstructionType::SUBTRACT: {
                std::uint16_t left = 0;
                std::uint16_t right = 0;

                if (
                    !readOperand(process, instruction.left, left) ||
                    !readOperand(process, instruction.right, right)
                ) {
                    return StepResult::FINISHED;
                }

                const int result =
                    static_cast<int>(left) -
                    static_cast<int>(right);

                const std::uint16_t finalValue =
                    static_cast<std::uint16_t>(
                        std::max(0, result)
                    );

                if (!writeVariable(
                        process,
                        instruction.destination,
                        finalValue
                    )) {
                    return StepResult::FINISHED;
                }

                break;
            }

            case InstructionType::SLEEP: {
                const std::uint64_t maximumTick =
                    std::numeric_limits<std::uint64_t>::max();

                if (
                    tick >
                    maximumTick - instruction.sleepTicks
                ) {
                    process.wakeUpTick = maximumTick;
                }
                else {
                    process.wakeUpTick =
                        tick + instruction.sleepTicks;
                }

                process.state = ProcessState::WAITING;
                process.assignedCore = -1;

                break;
            }

            case InstructionType::FOR:
                throw std::logic_error(
                    "Unexpected FOR dispatch"
                );
        }
    }

    ++process.instructionPointer;

    normalize(process);

    if (
        process.instructionPointer ==
        process.totalInstructions
    ) {
        process.state = ProcessState::TERMINATED;
        process.assignedCore = -1;

        process.variables.clear();
        process.variableAddresses.clear();
        process.loopStack.clear();

        return StepResult::FINISHED;
    }

    if (process.state == ProcessState::WAITING) {
        return StepResult::SLEEPING;
    }

    return StepResult::CONTINUE;
}