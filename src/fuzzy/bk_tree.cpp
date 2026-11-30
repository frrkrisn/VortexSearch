#include "vortex/fuzzy/bk_tree.h"

#include <algorithm>

#include "vortex/fuzzy/edit_distance.h"

namespace vortex {

using namespace std;

struct BKTree::Search {
    const string& query;
    int k;
    Kernel kernel;
    MyersPattern myers;
    vector<pair<int, string>> out;
    FuzzyStats stats;
};

int BKTree::measure(const string& a, const string& b) const {
    return kind == Metric::Damerau ? damerauDistance(a, b) : editDistance(a, b);
}

void BKTree::search(const Node* n, Search& s) const {
    s.stats.visited++;
    // A node matters only if d <= k (a match) or d <= widest + k (a child may be
    // in range). Beyond this limit the exact distance is not needed. Using just k
    // as the limit would wrongly skip children.
    int limit = n->widest + s.k;
    if (s.kernel == Kernel::QGram &&
        qgramLowerBound(s.query, n->word, kind == Metric::Damerau ? 3 : 2) > limit)
        return;
    s.stats.computed++;
    int d;
    if (kind == Metric::Damerau) d = damerauDistance(s.query, n->word);
    else if (s.kernel == Kernel::Plain) d = editDistance(s.query, n->word);
    else if (s.kernel == Kernel::Myers) d = s.myers.distance(n->word);
    else d = boundedDistance(s.query, n->word, limit);
    if (d > limit) return;
    if (d <= s.k) s.out.push_back({d, n->word});
    // Triangle inequality: only children with edge in [d-k, d+k] can hold matches.
    for (auto& [w, child] : n->children)
        if (w >= d - s.k && w <= d + s.k) search(child.get(), s);
}

void BKTree::insert(const string& w) {
    count++;
    if (!root) { root = make_unique<Node>(w); return; }
    Node* n = root.get();
    while (true) {
        int d = measure(w, n->word);
        if (d == 0) { count--; return; }
        auto it = n->children.find(d);
        if (it == n->children.end()) {
            n->children[d] = make_unique<Node>(w);
            n->widest = max(n->widest, d);
            return;
        }
        n = it->second.get();
    }
}

vector<BKTree::Entry> BKTree::entries() const {
    vector<Entry> out;
    if (!root) return out;
    vector<pair<const Node*, pair<int, int>>> pending{{root.get(), {-1, 0}}};  // node, (parent, edge)
    while (!pending.empty()) {
        auto [node, link] = pending.back();
        pending.pop_back();
        int index = (int)out.size();
        out.push_back({node->word, link.first, link.second});
        for (auto& [edge, child] : node->children) pending.push_back({child.get(), {index, edge}});
    }
    return out;
}

bool BKTree::restore(const vector<Entry>& saved) {
    root.reset();
    count = 0;
    vector<Node*> nodes;
    for (size_t i = 0; i < saved.size(); i++) {
        const Entry& e = saved[i];
        auto node = make_unique<Node>(e.word);
        nodes.push_back(node.get());
        if (i == 0) {
            if (e.parent != -1) return false;
            root = move(node);
        } else {
            if (e.parent < 0 || e.parent >= (int)i || e.edge <= 0) return false;
            Node* parent = nodes[e.parent];
            if (!parent->children.emplace(e.edge, move(node)).second) return false;
            parent->widest = max(parent->widest, e.edge);
        }
        count++;
    }
    return true;
}

vector<pair<int, string>> BKTree::query(const string& q, int k, FuzzyStats& stats, Kernel kernel) const {
    Search s{q, k, kernel, MyersPattern(q), {}, {}};
    if (root && k >= 0) search(root.get(), s);
    sort(s.out.begin(), s.out.end());
    stats = s.stats;
    return move(s.out);
}

vector<pair<int, string>> BKTree::query(const string& q, int k, int& visited) const {
    FuzzyStats stats;
    auto out = query(q, k, stats);
    visited = stats.visited;
    return out;
}

}  // namespace vortex
