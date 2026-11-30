#pragma once
#include <string>
#include <vector>

namespace vortex {

// Lowercase, keep only [a-z0-9], split on everything else.
std::vector<std::string> tokenize(const std::string& text);

bool isStopword(const std::string& word);

}  // namespace vortex
