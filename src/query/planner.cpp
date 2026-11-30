#include "vortex/query/planner.h"

#include <algorithm>

namespace vortex {

Intersection chooseIntersection(std::size_t a, std::size_t b, Strategy strategy) {
    if (strategy == Strategy::Gallop) return Intersection::Gallop;
    if (strategy == Strategy::Skip) return Intersection::Skip;
    if (strategy != Strategy::Adaptive) return Intersection::Merge;
    std::size_t small = std::min(a, b), large = std::max(a, b);
    return small > 0 && large / small >= GALLOP_RATIO ? Intersection::Gallop : Intersection::Merge;
}

const char* strategyName(Strategy s) {
    switch (s) {
        case Strategy::Written: return "written";
        case Strategy::Merge: return "merge";
        case Strategy::Gallop: return "gallop";
        case Strategy::Skip: return "skip";
        default: return "adaptive";
    }
}

bool parseStrategy(const std::string& name, Strategy& out) {
    for (Strategy s : {Strategy::Written, Strategy::Merge, Strategy::Gallop, Strategy::Adaptive, Strategy::Skip})
        if (name == strategyName(s)) { out = s; return true; }
    return false;
}

}  // namespace vortex
