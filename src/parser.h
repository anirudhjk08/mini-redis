#pragma once

#include <string>

#include "command.h"

// Parses one line of text (no trailing newline needed) into a Command.
// Never throws: bad input produces a Command with type == Invalid.
Command parseCommand(const std::string& line);
