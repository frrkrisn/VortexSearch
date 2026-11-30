#pragma once
// Private to the engine: state collected while looking up a query.
#include <algorithm>
#include <string>
#include <vector>

#include "vortex/engine/engine.h"

namespace vortex {

struct Engine::Binding {
    Mode mode;
    Metric distance;
    std::vector<std::string>& notes;
    std::vector<std::string>* trace;
    std::vector<const std::vector<Posting>*> scored;  // each non-excluded term once
    std::vector<std::string> terms;                   // the same terms, for highlighting

    void use(const std::string& term, const std::vector<Posting>* list, bool negated) {
        if (negated || find(scored.begin(), scored.end(), list) != scored.end()) return;
        scored.push_back(list);
        terms.push_back(term);
    }
};

}  // namespace vortex
