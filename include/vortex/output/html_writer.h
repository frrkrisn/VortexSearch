#pragma once
#include <string>
#include <vector>

#include "vortex/engine/engine.h"

namespace vortex {

std::string escapeHtml(const std::string& text);

// A standalone page of results; the [bracketed] words of snippets become <mark>.
std::string resultsToHtml(const std::string& query, const std::vector<Hit>& hits);

}  // namespace vortex
