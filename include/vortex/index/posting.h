#pragma once
#include <vector>

namespace vortex {

struct Posting {
    int docID;
    std::vector<int> positions;  // word positions of the term inside the doc
};

}  // namespace vortex
