#pragma once
#include <memory>
#include <string>
#include <vector>

#include "vortex/index/posting.h"
#include "vortex/query/filters.h"
#include "vortex/query/planner.h"

namespace vortex {

// A query tree whose words have been looked up in the index.
struct PlanNode {
    enum class Type { Empty, Term, Phrase, Filter, And, Or, Not };
    Type type;
    std::string label;

    const std::vector<int>* docs = nullptr;  // Term: sorted docIDs

    // Phrase: one entry per indexed word, plus every word including stopwords.
    std::vector<const std::vector<Posting>*> postings;
    std::vector<const std::vector<int>*> phraseDocs;
    std::vector<int> offsets;
    std::vector<std::string> words;

    FilterSpec filter;
    std::vector<std::unique_ptr<PlanNode>> children;

    explicit PlanNode(Type t, std::string s = "") : type(t), label(std::move(s)) {}
};

using PlanPtr = std::unique_ptr<PlanNode>;

struct EvalContext {
    int documentCount;
    const std::vector<std::vector<std::string>>& docTokens;
    const FilterIndex& filters;
    Strategy strategy;
    std::vector<std::string>* trace;  // null unless explaining
    long long comparisons;            // made while intersecting
};

// Expected number of matches, used to order AND operands.
std::size_t estimateSize(const PlanNode& node, const EvalContext& context);

// Sorted docIDs matching the tree.
std::vector<int> evaluate(const PlanNode& node, EvalContext& context);

}  // namespace vortex
