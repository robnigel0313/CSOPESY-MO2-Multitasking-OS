#ifndef CUSTOM_PROGRAM_H
#define CUSTOM_PROGRAM_H

#include "Instruction.h"

// Throws invalid_argument for malformed input.
std::vector<std::string> splitCustomProgram(const std::string& payload);
std::vector<Instruction> compileMo1Program(const std::vector<std::string>& lines);

#endif
