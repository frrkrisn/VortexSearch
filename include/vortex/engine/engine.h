#pragma once
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "vortex/dict/tst.h"
#include "vortex/fuzzy/bk_tree.h"
#include "vortex/query/ast.h"
#include "vortex/query/evaluator.h"
#include "vortex/query/filters.h"
#include "vortex/ranking/ranker.h"
#include "vortex/storage/snapshot.h"

namespace vortex {

// What a space between two words means.
enum class Mode { OR, AND };

struct SearchOptions {
    int k = 5;
    Strategy strategy = Strategy::Adaptive;
    bool snippets = true;
    bool explain = false;
    RankConfig rank;
    Metric distance = Metric::Levenshtein;  // used to correct typos
};

struct Hit {
    int docID;
    std::string name;
    double score;
    std::string snippet;
};

struct SearchResult {
    std::vector<std::string> notes;  // errors, corrections and "not found" messages
    bool ran = false;                // false: the query stopped before matching
    int matched = 0;
    long long micros = 0;
    long long matchNanos = 0;        // time spent finding matches, without ranking
    long long comparisons = 0;       // made while intersecting
    std::vector<Hit> hits;
    std::vector<std::string> explanation;  // filled only with SearchOptions::explain
};

struct Suggestion {
    std::string word;
    int distance;
    int documents;  // number of documents containing the word
};

class Engine {
    TST dict;
    TST reversed;  // every term spelled backwards, for *suffix queries
    BKTree bk;
    mutable std::unique_ptr<BKTree> swapTree;  // Damerau tree, built on first use
    std::vector<int> titleLen;                 // words in each document's first line
    Ranker ranker;
    std::vector<std::string> docNames;
    std::vector<int> docLen;
    std::vector<std::vector<std::string>> docTokens;  // kept for snippets
    std::vector<std::filesystem::path> docPaths;
    std::unordered_map<const std::vector<Posting>*, std::vector<int>> docLists;  // docIDs per term
    FilterIndex filters;
    std::vector<std::string> buildWarnings;
    double avgdl = 0;

    void addDocument(const DocInfo& info, const std::string& folder);
    void finishIndex();

    struct Binding;  // state while looking up a query's words (see binder.cpp)
    PlanPtr bind(const QueryNode& node, bool negated, Binding& binding) const;
    PlanPtr bindTerm(const std::string& term, bool negated, Binding& binding) const;
    PlanPtr bindPhrase(const QueryNode& node, bool negated, Binding& binding) const;
    PlanPtr bindWildcard(const QueryNode& node, bool negated, Binding& binding) const;

    // Exact TST hit, else the best BK-Tree suggestion. Empty if there is none.
    std::string resolve(const std::string& term, Metric metric, bool& corrected, int& visited) const;
    const BKTree& tree(Metric metric) const;

public:
    // Reads and indexes a folder. Call build or load once, on a new Engine.
    void build(const std::string& folder);
    // Restores a saved index without reading the original files. Throws
    // StorageError if the snapshot is inconsistent.
    void load(const Snapshot& snapshot);
    const std::vector<std::string>& warnings() const { return buildWarnings; }
    SearchResult search(const std::string& query, Mode mode, const SearchOptions& options = {}) const;

    // The most widespread terms starting with the prefix, with their document counts.
    std::vector<std::pair<std::string, long long>> complete(const std::string& prefix, std::size_t limit = 10) const {
        return dict.topByWeight(prefix, limit);
    }
    // All indexed terms ending with the suffix, in alphabetical order.
    std::vector<std::string> endingWith(const std::string& suffix) const;
    // The best `limit` terms within k edits: nearest first, then the one in more
    // documents, then alphabetical. total, if given, receives the number of matches.
    std::vector<Suggestion> suggest(const std::string& word, int k, std::size_t limit, FuzzyStats& stats,
                                    Metric metric = Metric::Levenshtein, std::size_t* total = nullptr) const;

    int documentCount() const { return (int)docNames.size(); }
    int termCount() const { return bk.size(); }
    int dictionaryNodes() const { return dict.nodes(); }
    double averageLength() const { return avgdl; }
    const std::string& documentName(int doc) const { return docNames.at(doc); }
    const std::filesystem::path& documentPath(int doc) const { return docPaths.at(doc); }
};

}  // namespace vortex
