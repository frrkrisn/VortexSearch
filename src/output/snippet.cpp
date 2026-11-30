#include "vortex/output/snippet.h"

#include <algorithm>

#include "vortex/index/postings_ops.h"

namespace vortex {

using namespace std;

string makeSnippet(const vector<string>& toks, int d, const vector<const vector<Posting>*>& lists,
                   const unordered_set<string>& terms) {
    constexpr int WINDOW = 14;
    vector<pair<int, int>> hits;  // (position, which query word)
    for (size_t i = 0; i < lists.size(); i++)
        if (const Posting* p = findPosting(*lists[i], d))
            for (int position : p->positions) hits.push_back({position, (int)i});
    sort(hits.begin(), hits.end());

    // Slide a window over the hits. Prefer the most different query words, then
    // the most hits, then the earliest place.
    vector<int> inWindow(lists.size(), 0);
    int distinct = 0, bestDistinct = 0, bestHits = 0, first = 0, last = 0;
    size_t left = 0;
    for (size_t right = 0; right < hits.size(); right++) {
        if (inWindow[hits[right].second]++ == 0) distinct++;
        while (hits[right].first - hits[left].first >= WINDOW)
            if (--inWindow[hits[left++].second] == 0) distinct--;
        int count = (int)(right - left + 1);
        if (distinct > bestDistinct || (distinct == bestDistinct && count > bestHits)) {
            bestDistinct = distinct;
            bestHits = count;
            first = hits[left].first;
            last = hits[right].first;
        }
    }
    // Share the spare room between the words before and after the hits.
    int lo = max(0, first - (WINDOW - (last - first + 1)) / 2);
    int hi = min((int)toks.size(), lo + WINDOW);
    lo = max(0, hi - WINDOW);
    string out = lo > 0 ? "..." : "";
    for (int i = lo; i < hi; i++) {
        if (i > lo) out += ' ';
        out += terms.count(toks[i]) ? "[" + toks[i] + "]" : toks[i];
    }
    if (hi < (int)toks.size()) out += "...";
    return out;
}

}  // namespace vortex
