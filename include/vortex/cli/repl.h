#pragma once
#include <iosfwd>
#include <string>

#include "vortex/engine/engine.h"

namespace vortex {

void printStats(const Engine& engine, std::ostream& out);
void printCommands(std::ostream& out);

// Reads commands until "quit" or end of input. indexDirectory is the saved index
// the engine was loaded from, which enables "sync"; empty otherwise.
void runRepl(const Engine& engine, std::istream& in, std::ostream& out, const std::string& indexDirectory = "");

}  // namespace vortex
