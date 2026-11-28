#pragma once

#include <string>

#include "command.h"
#include "store.h"

// Runs a parsed command against the store and returns the reply text (no trailing newline).
std::string executeCommand(Store& store, const Command& cmd);

// Convenience: parse one line, then execute it. This is the whole "brain" of the server,
// and it has no networking in it, so tests can call it directly.
std::string handleLine(Store& store, const std::string& line);
