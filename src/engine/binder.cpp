// Turns a parsed query into a plan: looks up words, corrects typos, expands wildcards.
#include <algorithm>
#include <limits>

#include "binding.h"
#include "vortex/engine/engine.h"
#include "vortex/text/tokenizer.h"

namespace vortex {

using namespace std;
using Type = PlanNode::Type;


string Engine::resolve(const string& t, Metric metric, bool& corrected, int& visited) const {
    corrected = false;
    visited = 0;
    if (dict.lookup(t)) return t;
    FuzzyStats stats;
    auto best = suggest(t, t.size() <= 4 ? 1 : 2, 1, stats, metric);
    visited = stats.visited;
    if (best.empty()) return "";
    corrected = true;
    return best[0].word;
}

vector<string> Engine::endingWith(const string& suffix) const {
    string backwards(suffix.rbegin(), suffix.rend());
    auto words = reversed.prefix(backwards, numeric_limits<size_t>::max());
    for (auto& w : words) std::reverse(w.begin(), w.end());
    sort(words.begin(), words.end());
    return words;
}

// Excluded words are never typo-corrected: guessing could drop the wrong documents.
PlanPtr Engine::bindTerm(const string& word, bool negated, Binding& b) const {
    string term = word;
    if (!negated) {
        bool corrected;
        int visited;
        term = resolve(word, b.distance, corrected, visited);
        if (b.trace && visited)
            b.trace->push_back("BK-Tree lookup for '" + word + "': " + to_string(visited) + " of " +
                               to_string(bk.size()) + " nodes");
        if (term.empty()) b.notes.push_back("'" + word + "' not found (no close match)");
        else if (corrected) b.notes.push_back("'" + word + "' not found, using '" + term + "' (BK-Tree)");
    }
    const vector<Posting>* list = dict.lookup(term);
    if (!list) return make_unique<PlanNode>(Type::Empty, word);
    auto node = make_unique<PlanNode>(Type::Term, term);
    node->docs = &docLists.at(list);
    b.use(term, list, negated);
    return node;
}

PlanPtr Engine::bindPhrase(const QueryNode& source, bool negated, Binding& b) const {
    auto node = make_unique<PlanNode>(Type::Phrase, "\"" + source.text + "\"");
    node->words = tokenize(source.text);
    bool missing = false;
    for (size_t i = 0; i < node->words.size(); i++) {
        if (isStopword(node->words[i])) continue;
        PlanPtr term = bindTerm(node->words[i], negated, b);
        if (term->type == Type::Empty) { missing = true; continue; }
        const vector<Posting>* list = dict.lookup(term->label);
        node->postings.push_back(list);
        node->phraseDocs.push_back(term->docs);
        node->offsets.push_back((int)i);
    }
    if (missing) return make_unique<PlanNode>(Type::Empty, node->label);
    if (node->postings.empty()) return nullptr;  // only stopwords
    return node;
}

PlanPtr Engine::bindWildcard(const QueryNode& source, bool negated, Binding& b) const {
    bool isPrefix = source.type == QueryNode::Type::Prefix;
    string label = isPrefix ? source.text + "*" : "*" + source.text;
    auto words = isPrefix ? dict.prefix(source.text, numeric_limits<size_t>::max()) : endingWith(source.text);
    if (b.trace) b.trace->push_back("wildcard " + label + ": " + to_string(words.size()) + " terms");
    if (words.empty()) {
        if (!negated) b.notes.push_back("'" + label + "' matches no indexed word");
        return make_unique<PlanNode>(Type::Empty, label);
    }
    auto node = make_unique<PlanNode>(Type::Or, label);
    for (auto& w : words) node->children.push_back(bindTerm(w, negated, b));
    return node;
}

// Returns null for parts that contain only stopwords, which are ignored.
PlanPtr Engine::bind(const QueryNode& source, bool negated, Binding& b) const {
    using Source = QueryNode::Type;
    switch (source.type) {
        case Source::Word: {
            vector<PlanPtr> parts;  // "bellman-ford" is two indexed words
            for (auto& t : tokenize(source.text))
                if (!isStopword(t)) parts.push_back(bindTerm(t, negated, b));
            if (parts.empty()) return nullptr;
            if (parts.size() == 1) return move(parts[0]);
            // Excluding such a word drops documents that contain any of its parts.
            bool all = b.mode == Mode::AND && !negated;
            auto node = make_unique<PlanNode>(all ? Type::And : Type::Or, source.text);
            node->children = move(parts);
            return node;
        }
        case Source::Phrase: return bindPhrase(source, negated, b);
        case Source::Prefix:
        case Source::Suffix: return bindWildcard(source, negated, b);
        case Source::Filter: {
            auto node = make_unique<PlanNode>(Type::Filter, source.text);
            node->filter = source.filter;
            return node;
        }
        default: break;
    }
    bool isNot = source.type == Source::Not;
    vector<PlanPtr> children;
    for (auto& c : source.children)
        if (PlanPtr bound = bind(*c, negated != isNot, b)) children.push_back(move(bound));
    if (children.empty()) return nullptr;
    if (!isNot && children.size() == 1) return move(children[0]);
    Type type = isNot ? Type::Not : source.type == Source::And ? Type::And : Type::Or;
    auto node = make_unique<PlanNode>(type, toString(source));
    node->children = move(children);
    return node;
}

}  // namespace vortex
