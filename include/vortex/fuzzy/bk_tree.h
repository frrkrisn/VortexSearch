#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vortex {

// Which distance defines the tree. Both are metrics.
enum class Metric { Levenshtein, Damerau };

// How a Levenshtein distance is computed during a query. Damerau trees support
// Plain and QGram; the other two fall back to Plain.
enum class Kernel {
    Plain,    // full DP
    Bounded,  // Ukkonen cutoff
    Myers,    // bit-parallel
    QGram,    // lower-bound filter first, then the cutoff DP (full DP for Damerau)
};

struct FuzzyStats {
    int visited = 0;   // nodes examined
    int computed = 0;  // nodes where a distance was computed (not filtered out)
};

// Metric tree over words, keyed by edit distance.
class BKTree {
    struct Node {
        std::string word;
        int widest = 0;  // largest child edge
        std::unordered_map<int, std::unique_ptr<Node>> children;  // edge weight = distance to child
        Node(const std::string& w) : word(w) {}
    };
    struct Search;
    std::unique_ptr<Node> root;
    Metric kind;
    int count = 0;

    int measure(const std::string& a, const std::string& b) const;
    void search(const Node* n, Search& s) const;

public:
    // One saved node. Parents come before children; the root has parent -1.
    struct Entry {
        std::string word;
        int parent = -1;
        int edge = 0;
    };
    std::vector<Entry> entries() const;
    // Rebuilds a saved tree without computing distances. Returns false if the
    // entries do not describe a tree.
    bool restore(const std::vector<Entry>& saved);

    explicit BKTree(Metric metric = Metric::Levenshtein) : kind(metric) {}
    void insert(const std::string& w);
    int size() const { return count; }
    Metric metric() const { return kind; }

    // Every word within k edits, sorted by (distance, word). All kernels return
    // the same matches and visit the same nodes (QGram may filter some out).
    std::vector<std::pair<int, std::string>> query(const std::string& q, int k, FuzzyStats& stats,
                                                   Kernel kernel = Kernel::Myers) const;  // fastest in feature_bench
    std::vector<std::pair<int, std::string>> query(const std::string& q, int k, int& visited) const;
};

}  // namespace vortex
