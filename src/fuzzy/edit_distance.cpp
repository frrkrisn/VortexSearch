#include "vortex/fuzzy/edit_distance.h"

#include <algorithm>
#include <vector>

namespace vortex {

using namespace std;

int editDistance(const string& a, const string& b) {
    const string& s = a.size() < b.size() ? a : b;  // shorter -> row width
    const string& t = a.size() < b.size() ? b : a;
    vector<int> prev(s.size() + 1), cur(s.size() + 1);
    for (size_t j = 0; j <= s.size(); j++) prev[j] = (int)j;
    for (size_t i = 1; i <= t.size(); i++) {
        cur[0] = (int)i;
        for (size_t j = 1; j <= s.size(); j++) {
            int sub = prev[j - 1] + (t[i - 1] != s[j - 1]);
            cur[j] = min({prev[j] + 1, cur[j - 1] + 1, sub});
        }
        swap(prev, cur);
    }
    return prev[s.size()];
}


int boundedDistance(const string& a, const string& b, int limit) {
    if (limit < 0) return 0;
    const string& s = a.size() < b.size() ? a : b;
    const string& t = a.size() < b.size() ? b : a;
    int n = (int)s.size(), m = (int)t.size();
    if (m - n > limit) return limit + 1;
    limit = min(limit, m);  // the distance can never exceed the longer length
    const int over = limit + 1;
    vector<int> prev(n + 1, over), cur(n + 1, over);
    for (int j = 0; j <= min(n, limit); j++) prev[j] = j;
    for (int i = 1; i <= m; i++) {
        int from = max(1, i - limit), to = min(n, i + limit);
        cur[from - 1] = from == 1 ? min(i, over) : over;
        int best = cur[from - 1];
        for (int j = from; j <= to; j++) {
            int value = min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (t[i - 1] != s[j - 1])});
            cur[j] = min(value, over);
            best = min(best, cur[j]);
        }
        if (to < n) cur[to + 1] = over;
        if (best >= over) return over;  // no cell in this row can recover
        swap(prev, cur);
    }
    return prev[n];
}

MyersPattern::MyersPattern(const string& p) : pattern(p) {
    for (size_t i = 0; i < p.size() && i < 64; i++) masks[(unsigned char)p[i]] |= uint64_t(1) << i;
}

int MyersPattern::distance(const string& text) const {
    size_t m = pattern.size();
    if (m == 0) return (int)text.size();
    if (m > 64) return editDistance(pattern, text);
    // positive / negative hold the +1 / -1 steps down one DP column, one bit per row.
    uint64_t positive = ~uint64_t(0), negative = 0, last = uint64_t(1) << (m - 1);
    int score = (int)m;
    for (char c : text) {
        uint64_t match = masks[(unsigned char)c];
        uint64_t zero = (((match & positive) + positive) ^ positive) | match | negative;
        uint64_t up = negative | ~(zero | positive);
        uint64_t down = positive & zero;
        if (up & last) score++;
        if (down & last) score--;
        up = (up << 1) | 1;
        down <<= 1;
        positive = down | ~(zero | up);
        negative = up & zero;
    }
    return score;
}

int damerauDistance(const string& a, const string& b) {
    int n = (int)a.size(), m = (int)b.size(), far = n + m;
    vector<int> d((n + 2) * (m + 2), 0);
    auto at = [&](int i, int j) -> int& { return d[i * (m + 2) + j]; };
    at(0, 0) = far;
    for (int i = 0; i <= n; i++) { at(i + 1, 0) = far; at(i + 1, 1) = i; }
    for (int j = 0; j <= m; j++) { at(0, j + 1) = far; at(1, j + 1) = j; }
    int lastRow[256] = {};  // last row of a in which each character appeared
    for (int i = 1; i <= n; i++) {
        int lastColumn = 0;  // last column in this row where the characters matched
        for (int j = 1; j <= m; j++) {
            int k = lastRow[(unsigned char)b[j - 1]], l = lastColumn;
            int cost = a[i - 1] != b[j - 1];
            if (!cost) lastColumn = j;
            at(i + 1, j + 1) = min({at(i, j) + cost, at(i + 1, j) + 1, at(i, j + 1) + 1,
                                    at(k, l) + (i - k - 1) + 1 + (j - l - 1)});
        }
        lastRow[(unsigned char)a[i - 1]] = i;
    }
    return at(n + 1, m + 1);
}

int qgramLowerBound(const string& a, const string& b, int editsPerPair) {
    int longer = (int)max(a.size(), b.size());
    int lengthBound = longer - (int)min(a.size(), b.size());
    if (a.size() < 2 || b.size() < 2) return lengthBound;
    auto pairs = [](const string& w) {
        vector<int> out;
        out.reserve(w.size() - 1);
        for (size_t i = 0; i + 1 < w.size(); i++)
            out.push_back((unsigned char)w[i] * 256 + (unsigned char)w[i + 1]);
        sort(out.begin(), out.end());
        return out;
    };
    vector<int> x = pairs(a), y = pairs(b);
    size_t i = 0, j = 0;
    int shared = 0;
    while (i < x.size() && j < y.size()) {
        if (x[i] == y[j]) { shared++; i++; j++; }
        else if (x[i] < y[j]) i++;
        else j++;
    }
    // Of the longer word's (longer - 1) pairs, those not shared were destroyed.
    int destroyed = longer - 1 - shared;
    int pairBound = destroyed > 0 ? (destroyed + editsPerPair - 1) / editsPerPair : 0;
    return max(lengthBound, pairBound);
}

}  // namespace vortex
