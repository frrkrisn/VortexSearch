#pragma once
#include <iosfwd>
#include <string>
#include <vector>

#include "vortex/engine/engine.h"

namespace vortex {

struct BenchQuery {
    std::string category;  // taken from the last "# name" line above the query
    std::string text;
    Mode mode = Mode::OR;  // a leading "and " selects AND mode
};

struct BenchOptions {
    int repeats = 30;
    std::vector<Strategy> strategies{Strategy::Adaptive};
    std::string csvPath;  // empty: no CSV
};

// One query per line. Blank lines are skipped.
std::vector<BenchQuery> loadQueries(std::istream& in);

// Nearest-rank percentile (0 < p <= 100) of a non-empty sample.
long long percentile(std::vector<long long> sample, double p);

// Replays the queries under each strategy and prints latency percentiles. Returns
// false if a query is invalid, strategies disagree, or the CSV cannot be written.
bool runBenchmark(const Engine& engine, const std::vector<BenchQuery>& queries, const BenchOptions& options,
                  std::ostream& out);

}  // namespace vortex
