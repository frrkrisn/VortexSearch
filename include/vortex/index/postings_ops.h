#pragma once
#include <vector>

#include "vortex/index/posting.h"

namespace vortex {

// Both intersections take sorted, duplicate-free lists. If comparisons is not
// null, the number of element comparisons is added to it.

// Two-pointer merge: O(n + m).
std::vector<int> intersect(const std::vector<int>& a, const std::vector<int>& b, long long* comparisons = nullptr);

// For each item of the shorter list, doubles a step through the longer list and
// then binary searches: O(n log(m / n)).
std::vector<int> gallopIntersect(const std::vector<int>& a, const std::vector<int>& b,
                                 long long* comparisons = nullptr);

// Merge with skip pointers every sqrt(length) items: a pointer jumps a whole
// stretch while the item it lands on is still too small.
std::vector<int> skipIntersect(const std::vector<int>& a, const std::vector<int>& b,
                               long long* comparisons = nullptr);

// Binary search for a doc in a docID-sorted posting list; nullptr if absent.
const Posting* findPosting(const std::vector<Posting>& pl, int doc);

// Phrase start positions that fit the indexed words. ps[i] is term i's posting for
// one doc, and offsets[i] is that term's word offset inside the phrase.
std::vector<int> phraseStarts(const std::vector<const Posting*>& ps, const std::vector<int>& offsets);

}  // namespace vortex
