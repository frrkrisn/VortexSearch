#include "vortex/dict/tst.h"

#include <algorithm>
#include <queue>

namespace vortex {

using namespace std;

TST::Node* TST::allocate(char c) {
    if (blocks.empty() || used == blockSize) {
        blocks.push_back(make_unique<Node[]>(blockSize));
        used = 0;
    }
    Node* n = &blocks.back()[used++];
    n->c = c;
    nodeCount++;
    return n;
}

TST::Node* TST::find(const string& w) const {
    Node* n = root;
    size_t i = 0;
    while (n) {
        if (w[i] < n->c) n = n->lo;
        else if (w[i] > n->c) n = n->hi;
        else if (i + 1 == w.size()) return n;
        else { n = n->eq; i++; }
    }
    return nullptr;
}

void TST::collect(const Node* n, vector<string>& out, size_t limit) const {
    if (!n || out.size() >= limit) return;
    collect(n->lo, out, limit);
    if (n->postings && out.size() < limit) out.push_back(n->word);
    collect(n->eq, out, limit);
    collect(n->hi, out, limit);
}

vector<Posting>& TST::getOrCreate(const string& w, bool& isNew) {
    // Iterative insert: link points at the pointer that should hold the next node.
    Node** link = &root;
    size_t i = 0;
    Node* n;
    while (true) {
        if (!*link) *link = allocate(w[i]);
        n = *link;
        if (w[i] < n->c) link = &n->lo;
        else if (w[i] > n->c) link = &n->hi;
        else if (i + 1 < w.size()) { link = &n->eq; i++; }
        else break;
    }
    isNew = !n->postings;
    if (isNew) { n->postings = make_unique<vector<Posting>>(); n->word = w; }
    return *n->postings;
}

const vector<Posting>* TST::lookup(const string& w) const {
    if (w.empty()) return nullptr;
    Node* n = find(w);
    return n ? n->postings.get() : nullptr;
}

vector<string> TST::allWords() const {
    vector<string> out;
    collect(root, out, static_cast<size_t>(-1));
    return out;
}

vector<string> TST::prefix(const string& p, size_t limit) const {
    vector<string> out;
    if (p.empty() || limit == 0) return out;
    Node* n = find(p);
    if (!n) return out;
    if (n->postings) out.push_back(n->word);
    collect(n->eq, out, limit);
    return out;
}

void TST::setWeight(const string& w, long long weight) {
    if (w.empty()) return;
    vector<Node*> path;
    Node* n = root;
    size_t i = 0;
    while (n) {
        path.push_back(n);
        if (w[i] < n->c) n = n->lo;
        else if (w[i] > n->c) n = n->hi;
        else if (i + 1 == w.size()) break;
        else { n = n->eq; i++; }
    }
    if (!n || !n->postings) return;
    n->weight = weight;
    for (auto it = path.rbegin(); it != path.rend(); ++it) {  // recompute bottom-up
        Node* x = *it;
        x->best = x->postings ? x->weight : 0;
        for (Node* child : {x->lo, x->eq, x->hi})
            if (child) x->best = max(x->best, child->best);
    }
}

vector<pair<string, long long>> TST::topByWeight(const string& p, size_t limit, int* visited) const {
    using Found = pair<long long, const string*>;  // (weight, word)
    auto better = [](const Found& a, const Found& b) {
        return a.first != b.first ? a.first > b.first : *a.second < *b.second;
    };
    priority_queue<Found, vector<Found>, decltype(better)> keep(better);  // top() is the worst kept
    int seen = 0;
    if (limit == 0) {
        if (visited) *visited = 0;
        return {};
    }
    auto offer = [&](const Node* n) {
        Found f{n->weight, &n->word};
        if (keep.size() < limit) keep.push(f);
        else if (better(f, keep.top())) { keep.pop(); keep.push(f); }
    };

    Node* start = p.empty() ? nullptr : find(p);
    vector<const Node*> stack;
    if (start) {
        seen++;
        if (start->postings) offer(start);
        if (start->eq) stack.push_back(start->eq);
    }
    while (!stack.empty()) {
        const Node* n = stack.back();
        stack.pop_back();
        // Equal weights are still explored, because an earlier word wins a tie.
        if (keep.size() == limit && n->best < keep.top().first) continue;
        seen++;
        if (n->postings) offer(n);
        vector<const Node*> children;
        for (const Node* child : {n->lo, n->eq, n->hi})
            if (child) children.push_back(child);
        // Push the most promising child last so it is explored first.
        sort(children.begin(), children.end(), [](const Node* a, const Node* b) { return a->best < b->best; });
        stack.insert(stack.end(), children.begin(), children.end());
    }

    vector<pair<string, long long>> out;
    while (!keep.empty()) { out.push_back({*keep.top().second, keep.top().first}); keep.pop(); }
    reverse(out.begin(), out.end());
    if (visited) *visited = seen;
    return out;
}

}  // namespace vortex
