#pragma once
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "vortex/index/posting.h"

namespace vortex {

// Ternary Search Tree: one char and three children per node.
// A node that ends a word owns that term's postings list.
// Nodes come from a pool: blocks of many nodes are allocated at once and freed
// together with the tree.
class TST {
    struct Node {
        char c = 0;
        Node *lo = nullptr, *eq = nullptr, *hi = nullptr;
        std::unique_ptr<std::vector<Posting>> postings;  // non-null => end of a word
        std::string word;
        long long weight = 0;  // this word's weight
        long long best = 0;    // largest weight in this subtree (lo, eq, hi and itself)
    };
    std::vector<std::unique_ptr<Node[]>> blocks;
    std::size_t blockSize, used = 0;
    Node* root = nullptr;
    int nodeCount = 0;

    Node* allocate(char c);
    Node* find(const std::string& w) const;
    void collect(const Node* n, std::vector<std::string>& out, std::size_t limit) const;

public:
    // nodesPerBlock = 1 allocates every node separately (for the benchmark).
    explicit TST(std::size_t nodesPerBlock = 1024) : blockSize(nodesPerBlock ? nodesPerBlock : 1) {}

    // Returns the postings list for a non-empty w, creating it if needed.
    std::vector<Posting>& getOrCreate(const std::string& w, bool& isNew);
    const std::vector<Posting>* lookup(const std::string& w) const;
    // The first `limit` words starting with p, in alphabetical order.
    std::vector<std::string> prefix(const std::string& p, std::size_t limit = 10) const;
    std::vector<std::string> allWords() const;  // every word, in order

    // Sets the weight (>= 0) of a stored word and updates the subtree maximums.
    void setWeight(const std::string& w, long long weight);
    // The `limit` heaviest words starting with p, heaviest first, ties in
    // alphabetical order. Subtrees that cannot beat the current worst are skipped.
    // If visited is not null it receives the number of nodes examined.
    std::vector<std::pair<std::string, long long>> topByWeight(const std::string& p, std::size_t limit,
                                                               int* visited = nullptr) const;
    int nodes() const { return nodeCount; }
};

}  // namespace vortex
