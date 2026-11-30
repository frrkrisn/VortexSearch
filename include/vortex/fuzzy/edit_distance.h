#pragma once
#include <cstdint>
#include <string>

namespace vortex {

// Levenshtein distance using a 2-row DP: O(m * n).
int editDistance(const std::string& a, const std::string& b);

// Ukkonen's cutoff: only the diagonal band of width 2 * limit + 1 is computed.
// Returns the exact distance if it is at most limit, otherwise limit + 1.
int boundedDistance(const std::string& a, const std::string& b, int limit);

// Myers' bit-parallel Levenshtein distance: O(n) word operations for a pattern
// of at most 64 characters. Prepare once, then compare with many words.
class MyersPattern {
    std::uint64_t masks[256] = {};
    std::string pattern;

public:
    explicit MyersPattern(const std::string& p);
    int distance(const std::string& text) const;  // falls back to the DP above 64 chars
};

// True Damerau-Levenshtein distance (Lowrance-Wagner): an adjacent swap costs 1,
// and swapped characters may be edited again. Unlike the simpler "optimal string
// alignment" version, it obeys the triangle inequality, so a BK-Tree can use it.
int damerauDistance(const std::string& a, const std::string& b);

// A cheap lower bound from the lengths and shared letter pairs. editsPerPair is
// how many pairs one edit can destroy: 2 for Levenshtein, 3 with swaps.
int qgramLowerBound(const std::string& a, const std::string& b, int editsPerPair);

}  // namespace vortex
