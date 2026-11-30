#include "vortex/index/postings_ops.h"

#include <algorithm>
#include <cmath>

namespace vortex {

using namespace std;

vector<int> intersect(const vector<int>& a, const vector<int>& b, long long* comparisons) {
    vector<int> r;
    size_t i = 0, j = 0;
    long long steps = 0;
    while (i < a.size() && j < b.size()) {
        steps++;
        if (a[i] == b[j]) { r.push_back(a[i]); i++; j++; }
        else if (a[i] < b[j]) i++;
        else j++;
    }
    if (comparisons) *comparisons += steps;
    return r;
}

vector<int> gallopIntersect(const vector<int>& a, const vector<int>& b, long long* comparisons) {
    const vector<int>& small = a.size() <= b.size() ? a : b;
    const vector<int>& large = a.size() <= b.size() ? b : a;
    vector<int> r;
    size_t low = 0;
    long long steps = 0;
    for (int value : small) {
        // Double the step until large[low + step] is no longer below the value.
        size_t step = 1;
        while (low + step < large.size() && (steps++, large[low + step] < value)) step *= 2;
        size_t first = low + step / 2, last = min(large.size(), low + step + 1);
        while (first < last) {
            size_t middle = first + (last - first) / 2;
            steps++;
            if (large[middle] < value) first = middle + 1;
            else last = middle;
        }
        low = first;
        if (low == large.size()) break;
        steps++;
        if (large[low] == value) r.push_back(value);
    }
    if (comparisons) *comparisons += steps;
    return r;
}

vector<int> skipIntersect(const vector<int>& a, const vector<int>& b, long long* comparisons) {
    // Evenly spaced skips over an array need no extra storage.
    size_t skipA = max<size_t>(1, (size_t)sqrt((double)a.size()));
    size_t skipB = max<size_t>(1, (size_t)sqrt((double)b.size()));
    vector<int> r;
    size_t i = 0, j = 0;
    long long steps = 0;
    while (i < a.size() && j < b.size()) {
        steps++;
        if (a[i] == b[j]) { r.push_back(a[i]); i++; j++; }
        else if (a[i] < b[j]) {
            size_t from = i;
            while (i % skipA == 0 && i + skipA < a.size() && (steps++, a[i + skipA] <= b[j])) i += skipA;
            if (i == from) i++;
        } else {
            size_t from = j;
            while (j % skipB == 0 && j + skipB < b.size() && (steps++, b[j + skipB] <= a[i])) j += skipB;
            if (j == from) j++;
        }
    }
    if (comparisons) *comparisons += steps;
    return r;
}

const Posting* findPosting(const vector<Posting>& pl, int doc) {
    auto it = lower_bound(pl.begin(), pl.end(), doc, [](const Posting& p, int d) { return p.docID < d; });
    return (it != pl.end() && it->docID == doc) ? &*it : nullptr;
}

// Term i must be at start + offsets[i]. Gaps are stopwords, checked by the caller.
vector<int> phraseStarts(const vector<const Posting*>& ps, const vector<int>& offsets) {
    vector<int> starts;
    if (ps.empty()) return starts;
    for (int first : ps[0]->positions) {
        int start = first - offsets[0];
        bool ok = start >= 0;
        for (size_t i = 1; i < ps.size() && ok; i++)
            ok = binary_search(ps[i]->positions.begin(), ps[i]->positions.end(), start + offsets[i]);
        if (ok) starts.push_back(start);
    }
    return starts;
}

}  // namespace vortex
