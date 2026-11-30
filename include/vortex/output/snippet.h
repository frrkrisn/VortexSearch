#pragma once
#include <string>
#include <unordered_set>
#include <vector>

#include "vortex/index/posting.h"

namespace vortex {

// The 14-word window holding the most query words, with hits wrapped in [ ].
std::string makeSnippet(const std::vector<std::string>& tokens, int doc,
                        const std::vector<const std::vector<Posting>*>& lists,
                        const std::unordered_set<std::string>& terms);

}  // namespace vortex
