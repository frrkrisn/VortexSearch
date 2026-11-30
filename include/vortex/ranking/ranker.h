#pragma once
#include <string>
#include <utility>
#include <vector>

#include "vortex/index/posting.h"

namespace vortex {

enum class Scorer { BM25, BM25Plus, TfIdf };

const char* scorerName(Scorer scorer);  // "bm25", "bm25+", "tfidf"
bool parseScorer(const std::string& name, Scorer& out);

struct RankConfig {
    Scorer scorer = Scorer::BM25;
    double titleWeight = 1.0;  // an occurrence in the title (first line) counts this many times
    double proximity = 0.0;    // largest bonus for query words appearing close together
};

class Ranker {
    static constexpr double K1 = 1.2, B = 0.75, DELTA = 1.0;  // DELTA is used by BM25+

    std::vector<int> titles;    // title length in words, per document
    std::vector<double> norms;  // K1 * (1 - B + B * length / average), computed once

    double idf(const RankConfig& config, double docsWithTerm) const;
    double weigh(const RankConfig& config, double idfValue, const Posting& p) const;

public:
    using Scored = std::pair<double, int>;  // (score, docID)
    using Lists = std::vector<const std::vector<Posting>*>;

    Ranker() = default;
    // titleLengths may be empty, meaning no document has a title.
    Ranker(const std::vector<int>& lengths, std::vector<int> titleLengths, double averageLength);

    // One term's share of a document's score; 0 if the doc lacks the term.
    double termScore(const RankConfig& config, int doc, const std::vector<Posting>& list) const;

    // config.proximity * (m - 1) / (window - 1), where m query words occur in the
    // doc and window is the shortest span of words containing all m. 0 if m < 2.
    double proximityBonus(const RankConfig& config, int doc, const Lists& lists) const;

    // The best k candidates (sorted docIDs), highest first, using a min-heap of
    // size k. Equal scores are ordered by lower docID.
    std::vector<Scored> topK(const RankConfig& config, const std::vector<int>& candidates, const Lists& lists,
                             int k) const;
};

}  // namespace vortex
