#include "vortex/query/evaluator.h"

#include <algorithm>
#include <iterator>
#include <numeric>

#include "vortex/index/postings_ops.h"
#include "vortex/text/tokenizer.h"

namespace vortex {

using namespace std;
using Type = PlanNode::Type;

size_t estimateSize(const PlanNode& node, const EvalContext& ctx) {
    size_t all = (size_t)ctx.documentCount;
    switch (node.type) {
        case Type::Empty: return 0;
        case Type::Term: return node.docs->size();
        case Type::Filter: return ctx.filters.count(node.filter);
        case Type::Not: return all - min(all, estimateSize(*node.children[0], ctx));
        case Type::Phrase: {
            size_t best = all;
            for (auto* docs : node.phraseDocs) best = min(best, docs->size());
            return best;
        }
        case Type::And: {
            size_t best = all;
            for (auto& c : node.children)
                if (c->type != Type::Not) best = min(best, estimateSize(*c, ctx));
            return best;
        }
        case Type::Or: {
            size_t sum = 0;
            for (auto& c : node.children) sum += estimateSize(*c, ctx);
            return min(sum, all);
        }
    }
    return all;
}

namespace {

// Borrows a term's docID list instead of copying it; owns computed results.
struct DocSet {
    const vector<int>* borrowed = nullptr;
    vector<int> owned;
    const vector<int>& get() const { return borrowed ? *borrowed : owned; }
};

DocSet eval(const PlanNode& node, EvalContext& ctx);

DocSet intersectSets(DocSet a, const DocSet& b, EvalContext& ctx) {
    const vector<int>&x = a.get(), &y = b.get();
    Intersection how = chooseIntersection(x.size(), y.size(), ctx.strategy);
    long long before = ctx.comparisons;
    DocSet out;
    auto run = how == Intersection::Gallop ? gallopIntersect : how == Intersection::Skip ? skipIntersect : intersect;
    out.owned = run(x, y, &ctx.comparisons);
    if (ctx.trace)
        ctx.trace->push_back(string(how == Intersection::Gallop ? "gallop " : how == Intersection::Skip ? "skip   " : "merge  ") + to_string(x.size()) +
                             " x " + to_string(y.size()) + " -> " + to_string(out.owned.size()) + " (" +
                             to_string(ctx.comparisons - before) + " comparisons)");
    return out;
}

DocSet allDocuments(const EvalContext& ctx) {
    DocSet out;
    out.owned.resize(ctx.documentCount);
    iota(out.owned.begin(), out.owned.end(), 0);
    return out;
}

DocSet subtract(const DocSet& from, const DocSet& remove) {
    DocSet out;
    set_difference(from.get().begin(), from.get().end(), remove.get().begin(), remove.get().end(),
                   back_inserter(out.owned));
    return out;
}

// True if some start position also has the phrase's stopwords in the right places.
bool stopwordsMatch(const vector<string>& tokens, const vector<string>& phrase, const vector<int>& starts) {
    for (int start : starts) {
        bool ok = start + phrase.size() <= tokens.size();
        for (size_t i = 0; i < phrase.size() && ok; i++)
            ok = !isStopword(phrase[i]) || tokens[start + i] == phrase[i];
        if (ok) return true;
    }
    return false;
}

DocSet evalPhrase(const PlanNode& node, EvalContext& ctx) {
    vector<const vector<int>*> lists = node.phraseDocs;
    if (ctx.strategy != Strategy::Written)
        stable_sort(lists.begin(), lists.end(),
                    [](const vector<int>* a, const vector<int>* b) { return a->size() < b->size(); });
    DocSet candidates;
    candidates.borrowed = lists[0];
    for (size_t i = 1; i < lists.size() && !candidates.get().empty(); i++) {
        DocSet next;
        next.borrowed = lists[i];
        candidates = intersectSets(move(candidates), next, ctx);
    }
    DocSet out;
    vector<size_t> cursor(node.postings.size(), 0);  // candidates ascend, so cursors only move forward
    vector<const Posting*> ps(node.postings.size());
    for (int d : candidates.get()) {
        for (size_t i = 0; i < node.postings.size(); i++) {
            const vector<Posting>& list = *node.postings[i];
            size_t& at = cursor[i];
            size_t step = 1;
            while (at + step < list.size() && list[at + step].docID < d) step *= 2;
            auto first = list.begin() + at, last = list.begin() + min(list.size(), at + step + 1);
            at = lower_bound(first, last, d, [](const Posting& p, int id) { return p.docID < id; }) - list.begin();
            ps[i] = &list[at];  // every candidate is in every list
        }
        if (stopwordsMatch(ctx.docTokens[d], node.words, phraseStarts(ps, node.offsets))) out.owned.push_back(d);
    }
    if (ctx.trace)
        ctx.trace->push_back("positions " + node.label + ": " + to_string(candidates.get().size()) +
                             " candidates -> " + to_string(out.owned.size()));
    return out;
}

DocSet evalAnd(const PlanNode& node, EvalContext& ctx) {
    vector<pair<size_t, const PlanNode*>> required;
    vector<const PlanNode*> negated;
    for (auto& c : node.children) {
        if (c->type == Type::Not) negated.push_back(c->children[0].get());
        else required.push_back({estimateSize(*c, ctx), c.get()});
    }
    if (ctx.strategy != Strategy::Written)
        stable_sort(required.begin(), required.end(),
                    [](const auto& a, const auto& b) { return a.first < b.first; });

    DocSet result = required.empty() ? allDocuments(ctx) : eval(*required[0].second, ctx);
    for (size_t i = 1; i < required.size(); i++) {
        if (result.get().empty()) {
            if (ctx.trace) ctx.trace->push_back("stop early: nothing left to match");
            break;
        }
        DocSet next = eval(*required[i].second, ctx);
        result = intersectSets(move(result), next, ctx);
    }
    for (const PlanNode* n : negated) {
        if (result.get().empty()) break;
        DocSet remove = eval(*n, ctx);
        size_t before = result.get().size();
        result = subtract(result, remove);
        if (ctx.trace)
            ctx.trace->push_back("exclude " + n->label + ": " + to_string(before) + " -> " +
                                 to_string(result.get().size()));
    }
    return result;
}

DocSet eval(const PlanNode& node, EvalContext& ctx) {
    DocSet out;
    switch (node.type) {
        case Type::Empty: break;
        case Type::Term:
            out.borrowed = node.docs;
            if (ctx.trace) ctx.trace->push_back("term " + node.label + ": " + to_string(node.docs->size()) + " docs");
            break;
        case Type::Phrase: return evalPhrase(node, ctx);
        case Type::Filter:
            out.owned = ctx.filters.match(node.filter);
            if (ctx.trace) ctx.trace->push_back("filter " + node.label + ": " + to_string(out.owned.size()) + " docs");
            break;
        case Type::And: return evalAnd(node, ctx);
        case Type::Not: return subtract(allDocuments(ctx), eval(*node.children[0], ctx));
        case Type::Or: {
            vector<char> seen(ctx.documentCount, 0);  // O(total list length + documents)
            for (auto& c : node.children) {
                DocSet part = eval(*c, ctx);
                for (int d : part.get()) seen[d] = 1;
            }
            for (int d = 0; d < ctx.documentCount; d++)
                if (seen[d]) out.owned.push_back(d);
            if (ctx.trace)
                ctx.trace->push_back("union of " + to_string(node.children.size()) + " -> " +
                                     to_string(out.owned.size()) + " docs");
            break;
        }
    }
    return out;
}

}  // namespace

vector<int> evaluate(const PlanNode& node, EvalContext& ctx) {
    DocSet result = eval(node, ctx);
    return result.borrowed ? *result.borrowed : move(result.owned);
}

}  // namespace vortex
