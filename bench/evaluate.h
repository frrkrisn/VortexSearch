#pragma once
#include <iosfwd>

#include "vortex/engine/engine.h"

namespace vortex {

// Scores several ranking setups with NDCG@10 and MRR. Each line of the judgment
// file is:  query | file:grade file:grade ...   (grade 1 relevant, 2 or more better).
// Files not listed count as not relevant. Returns false on a bad line or query.
bool runEvaluation(const Engine& engine, std::istream& judgments, std::ostream& out);

}  // namespace vortex
