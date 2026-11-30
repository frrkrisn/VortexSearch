#include "vortex/ranking/ranker.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <queue>

#include "vortex/index/postings_ops.h"

namespace vortex {

using namespace std;

const char* scorerName(Scorer s) {
    return s == Scorer::BM25 ? "bm25" : s == Scorer::BM25Plus ? "bm25+" : "tfidf";
}

bool parseScorer(const string& name, Scorer& out) {
    for (Scorer s : {Scorer::BM25, Scorer::BM25Plus, Scorer::TfIdf})
        if (name == scorerName(s)) { out = s; return true; }
    return false;
}

Ranker::Ranker(const vector<int>& lengths, vector<int> titleLengths, double averageLength)
    : titles(move(titleLengths)) {
    titles.resize(lengths.size(), 0);
    norms.reserve(lengths.size());
    for (int length : lengths)
        norms.push_back(K1 * (1 - B + B * length / (averageLength > 0 ? averageLength : 1)));
}

double Ranker::idf(const RankConfig& config, double n) const {
    double total = (double)norms.size();
    if (config.scorer == Scorer::BM25) return log((total - n + 0.5) / (n + 0.5) + 1.0);
    if (config.scorer == Scorer::BM25Plus) return log((total + 1) / n);
    return log(total / n);
}

double Ranker::weigh(const RankConfig& config, double idfValue, const Posting& p) const {
    double f = static_cast<double>(p.positions.size());
    if (config.titleWeight != 1.0) {
        auto inTitle = lower_bound(p.positions.begin(), p.positions.end(), titles[p.docID]) - p.positions.begin();
        f += (config.titleWeight - 1.0) * static_cast<double>(inTitle);
    }
    if (config.scorer == Scorer::TfIdf) return (1 + log(f)) * idfValue;
    double saturated = f * (K1 + 1) / (f + norms[p.docID]);
    return idfValue * (config.scorer == Scorer::BM25Plus ? saturated + DELTA : saturated);
}

double Ranker::termScore(const RankConfig& config, int doc, const vector<Posting>& list) const {
    const Posting* p = findPosting(list, doc);
    return p ? weigh(config, idf(config, (double)list.size()), *p) : 0;
}

double Ranker::proximityBonus(const RankConfig& config, int doc, const Lists& lists) const {
    if (config.proximity <= 0) return 0;
    vector<pair<int, int>> hits;  // (position, term)
    int terms = 0;
    for (auto* list : lists)
        if (const Posting* p = findPosting(*list, doc)) {
            for (int position : p->positions) hits.push_back({position, terms});
            terms++;
        }
    if (terms < 2) return 0;
    sort(hits.begin(), hits.end());
    // Sliding window: extend on the right, then shrink from the left while all terms remain.
    vector<int> inWindow(terms, 0);
    int covered = 0, best = INT_MAX;
    size_t left = 0;
    for (size_t right = 0; right < hits.size(); right++) {
        if (inWindow[hits[right].second]++ == 0) covered++;
        while (covered == terms) {
            best = min(best, hits[right].first - hits[left].first + 1);
            if (--inWindow[hits[left].second] == 0) covered--;
            left++;
        }
    }
    return config.proximity * (terms - 1) / (best - 1);
}

vector<Ranker::Scored> Ranker::topK(const RankConfig& config, const vector<int>& candidates, const Lists& lists,
                                    int k) const {
    if (k <= 0) return {};
    // Two ways to add up the term scores. Both add terms in the same order, so the
    // results are identical; the cheaper one is estimated from the list sizes.
    size_t postings = 0;
    for (auto* list : lists) postings += list->size();
    size_t searchCost = candidates.size() * lists.size() * 8;  // about 8 steps per binary search
    vector<double> scores(candidates.size(), 0.0);
    if (searchCost <= postings + norms.size()) {
        // Document at a time: search every list for every candidate.
        for (size_t c = 0; c < candidates.size(); c++)
            for (auto* list : lists) scores[c] += termScore(config, candidates[c], *list);
    } else {
        // Term at a time: walk each list once.
        vector<int> slot(norms.size(), -1);
        for (size_t c = 0; c < candidates.size(); c++) slot[candidates[c]] = (int)c;
        for (auto* list : lists) {
            double weight = idf(config, (double)list->size());
            if (config.scorer == Scorer::BM25 && config.titleWeight == 1.0) {
                // The default setup is kept as a tight loop; it is the hot path.
                for (const Posting& p : *list) {
                    int at = slot[p.docID];
                    if (at < 0) continue;
                    double f = static_cast<double>(p.positions.size());
                    scores[at] += weight * (f * (K1 + 1) / (f + norms[p.docID]));
                }
            } else {
                for (const Posting& p : *list)
                    if (slot[p.docID] >= 0) scores[slot[p.docID]] += weigh(config, weight, p);
            }
        }
    }

    auto better = [](const Scored& a, const Scored& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    };
    priority_queue<Scored, vector<Scored>, decltype(better)> heap(better);  // top() is the weakest
    for (size_t c = 0; c < candidates.size(); c++) {
        double score = scores[c];
        if (config.proximity > 0) score += proximityBonus(config, candidates[c], lists);
        Scored item{score, candidates[c]};
        if ((int)heap.size() < k) heap.push(item);
        else if (better(item, heap.top())) { heap.pop(); heap.push(item); }
    }
    vector<Scored> result;
    while (!heap.empty()) { result.push_back(heap.top()); heap.pop(); }
    reverse(result.begin(), result.end());
    return result;
}

}  // namespace vortex
