// VortexSearch - a small CLI search engine over a local folder of .txt files.
// Data structures: Ternary Search Tree (dictionary + prefix), positional inverted index,
// BK-Tree (typo tolerance), BM25 scoring + min-heap top-K.
// Build: g++ -std=c++17 -O2 vortex.cpp -o vortex
// Run:   ./vortex <folder>      (defaults to ./docs)

#include <algorithm>
#include <climits>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <queue>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace std;
namespace fs = std::filesystem;

// ---------------- Tokenizer ----------------
static const unordered_set<string> STOPWORDS = {
    "a", "an", "the", "is", "are", "was", "were", "and", "or", "of", "to", "in",
    "on", "for", "with", "as", "by", "at", "it", "this", "that", "be", "from"};

// Lowercase, keep only [a-z0-9], split on everything else.
vector<string> tokenize(const string& text) {
    vector<string> out;
    string cur;
    for (char ch : text) {
        unsigned char c = (unsigned char)ch;
        if (isalnum(c)) cur += (char)tolower(c);
        else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// ---------------- Inverted index types ----------------
struct Posting {
    int docID;
    vector<int> positions;  // word positions of the term inside the doc
};

// ---------------- Ternary Search Tree ----------------
// Each node: one char, three children. Terminal nodes point at the term's postings list.
class TST {
    struct Node {
        char c;
        Node *lo = nullptr, *eq = nullptr, *hi = nullptr;
        vector<Posting>* postings = nullptr;  // non-null => end of a word
        string word;
        Node(char ch) : c(ch) {}
    };
    Node* root = nullptr;
    int nodeCount = 0;

    Node* insert(Node* n, const string& w, size_t i, Node*& endNode) {
        if (!n) { n = new Node(w[i]); nodeCount++; }
        if (w[i] < n->c) n->lo = insert(n->lo, w, i, endNode);
        else if (w[i] > n->c) n->hi = insert(n->hi, w, i, endNode);
        else if (i + 1 < w.size()) n->eq = insert(n->eq, w, i + 1, endNode);
        else endNode = n;
        return n;
    }
    Node* find(const string& w) const {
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
    void collect(Node* n, vector<string>& out, size_t limit) const {
        if (!n || out.size() >= limit) return;
        collect(n->lo, out, limit);
        if (n->postings && out.size() < limit) out.push_back(n->word);
        collect(n->eq, out, limit);
        collect(n->hi, out, limit);
    }

public:
    // Returns the postings list for w, creating it if needed. O(L) average.
    vector<Posting>& getOrCreate(const string& w, bool& isNew) {
        Node* end = nullptr;
        root = insert(root, w, 0, end);
        isNew = !end->postings;
        if (isNew) { end->postings = new vector<Posting>(); end->word = w; }
        return *end->postings;
    }
    const vector<Posting>* lookup(const string& w) const {
        if (w.empty()) return nullptr;
        Node* n = find(w);
        return n ? n->postings : nullptr;
    }
    vector<string> prefix(const string& p, size_t limit = 10) const {
        vector<string> out;
        if (p.empty()) return out;
        Node* n = find(p);
        if (!n) return out;
        if (n->postings) out.push_back(n->word);
        collect(n->eq, out, limit);
        return out;
    }
    int nodes() const { return nodeCount; }
};

// ---------------- Levenshtein (2-row DP) ----------------
int editDistance(const string& a, const string& b) {
    const string& s = a.size() < b.size() ? a : b;  // shorter -> row width
    const string& t = a.size() < b.size() ? b : a;
    vector<int> prev(s.size() + 1), cur(s.size() + 1);
    for (size_t j = 0; j <= s.size(); j++) prev[j] = (int)j;
    for (size_t i = 1; i <= t.size(); i++) {
        cur[0] = (int)i;
        for (size_t j = 1; j <= s.size(); j++) {
            int sub = prev[j - 1] + (t[i - 1] != s[j - 1]);
            cur[j] = min({prev[j] + 1, cur[j - 1] + 1, sub});
        }
        swap(prev, cur);
    }
    return prev[s.size()];
}

// ---------------- BK-Tree ----------------
class BKTree {
    struct Node {
        string word;
        unordered_map<int, Node*> children;  // edge weight = distance to child
        Node(const string& w) : word(w) {}
    };
    Node* root = nullptr;

    void search(Node* n, const string& q, int k, vector<pair<int, string>>& out, int& visited) const {
        visited++;
        int d = editDistance(q, n->word);
        if (d <= k) out.push_back({d, n->word});
        // Triangle inequality: only children with edge in [d-k, d+k] can hold matches.
        for (auto& [w, child] : n->children)
            if (w >= d - k && w <= d + k) search(child, q, k, out, visited);
    }

public:
    int size = 0;
    void insert(const string& w) {
        size++;
        if (!root) { root = new Node(w); return; }
        Node* n = root;
        while (true) {
            int d = editDistance(w, n->word);
            if (d == 0) { size--; return; }
            auto it = n->children.find(d);
            if (it == n->children.end()) { n->children[d] = new Node(w); return; }
            n = it->second;
        }
    }
    // Returns matches sorted by distance; visited = nodes whose distance was computed.
    vector<pair<int, string>> query(const string& q, int k, int& visited) const {
        vector<pair<int, string>> out;
        visited = 0;
        if (root) search(root, q, k, out, visited);
        sort(out.begin(), out.end());
        return out;
    }
};

// ---------------- Search Engine ----------------
class Engine {
    TST dict;
    BKTree bk;
    vector<string> docNames;
    vector<int> docLen;
    vector<vector<string>> docTokens;  // kept for snippets
    vector<fs::path> docPaths;
    mutable vector<int> lastResults;   // for `show <n>`
    double avgdl = 0;
    const double K1 = 1.2, B = 0.75;

    double idf(int n) const {
        double N = docNames.size();
        return log((N - n + 0.5) / (n + 0.5) + 1.0);
    }

public:
    void build(const string& folder) {
        vector<fs::path> files;
        for (auto& e : fs::recursive_directory_iterator(folder))
            if (e.is_regular_file() && e.path().extension() == ".txt") files.push_back(e.path());
        sort(files.begin(), files.end());

        long long total = 0;
        for (auto& p : files) {
            ifstream in(p, ios::binary);
            stringstream ss;
            ss << in.rdbuf();
            int id = (int)docNames.size();
            docNames.push_back(fs::relative(p, folder).string());
            docPaths.push_back(p);

            vector<string> toks = tokenize(ss.str());
            int pos = 0;
            for (auto& t : toks) {
                if (STOPWORDS.count(t)) { pos++; continue; }  // keep position gaps so phrases stay honest
                bool isNew;
                vector<Posting>& pl = dict.getOrCreate(t, isNew);
                if (isNew) bk.insert(t);
                if (pl.empty() || pl.back().docID != id) pl.push_back({id, {}});
                pl.back().positions.push_back(pos++);
            }
            docLen.push_back((int)toks.size());
            docTokens.push_back(toks);
            total += toks.size();
        }
        avgdl = docNames.empty() ? 0 : (double)total / docNames.size();
    }

    void stats() const {
        cout << "Documents: " << docNames.size() << "\n"
             << "Unique terms: " << bk.size << "\n"
             << "TST nodes: " << dict.nodes() << "\n"
             << "Avg doc length: " << avgdl << " words\n";
    }

    vector<string> complete(const string& p) const { return dict.prefix(p); }

    vector<pair<int, string>> fuzzy(const string& w, int k, int& visited) const { return bk.query(w, k, visited); }

    // Resolve a query term: exact TST hit, else nearest BK-Tree match (k<=2).
    string resolve(const string& t, bool& corrected) const {
        corrected = false;
        if (dict.lookup(t)) return t;
        int visited;
        int k = t.size() <= 4 ? 1 : 2;
        auto m = bk.query(t, k, visited);
        if (m.empty()) return "";
        corrected = true;
        return m[0].second;
    }

    // Two-pointer intersection of doc IDs (postings are sorted by docID).
    static vector<int> intersect(const vector<int>& a, const vector<int>& b) {
        vector<int> r;
        size_t i = 0, j = 0;
        while (i < a.size() && j < b.size()) {
            if (a[i] == b[j]) { r.push_back(a[i]); i++; j++; }
            else if (a[i] < b[j]) i++;
            else j++;
        }
        return r;
    }

    // Does `terms` appear consecutively in doc? pos(t_i) == pos(t_0) + i.
    bool phraseInDoc(const vector<const Posting*>& ps) const {
        for (int start : ps[0]->positions) {
            bool ok = true;
            for (size_t i = 1; i < ps.size() && ok; i++)
                ok = binary_search(ps[i]->positions.begin(), ps[i]->positions.end(), start + (int)i);
            if (ok) return true;
        }
        return false;
    }

    static const Posting* findPosting(const vector<Posting>& pl, int doc) {
        auto it = lower_bound(pl.begin(), pl.end(), doc, [](const Posting& p, int d) { return p.docID < d; });
        return (it != pl.end() && it->docID == doc) ? &*it : nullptr;
    }

    // Snippet: ~14 words around the earliest query-term hit, hits wrapped in [ ].
    string snippet(int d, const vector<const vector<Posting>*>& lists, const unordered_set<string>& terms) const {
        int first = INT_MAX;
        for (auto* pl : lists)
            if (const Posting* p = findPosting(*pl, d)) first = min(first, p->positions[0]);
        const auto& toks = docTokens[d];
        int lo = max(0, first - 5), hi = min((int)toks.size(), first + 9);
        string out = lo > 0 ? "..." : "";
        for (int i = lo; i < hi; i++) {
            if (i > lo) out += ' ';
            out += terms.count(toks[i]) ? "[" + toks[i] + "]" : toks[i];
        }
        if (hi < (int)toks.size()) out += "...";
        return out;
    }

    void show(int n) const {
        if (n < 1 || n > (int)lastResults.size()) { cout << "  No result #" << n << " from last search.\n"; return; }
        int d = lastResults[n - 1];
        cout << "  ---- " << docNames[d] << " ----\n";
        ifstream in(docPaths[d]);
        string l;
        while (getline(in, l)) cout << "  " << l << "\n";
    }

    // mode: OR (any term), AND (all terms), PHRASE (all terms adjacent).
    enum Mode { OR, AND, PHRASE };
    void search(const string& q, Mode mode, int K = 5) const {
        auto t0 = chrono::high_resolution_clock::now();

        // Words prefixed with '-' are excluded: any doc containing them is dropped.
        string kept;
        vector<const vector<Posting>*> excluded;
        stringstream qs(q);
        for (string w; qs >> w;) {
            if (w.size() > 1 && w[0] == '-') {
                for (auto& t : tokenize(w.substr(1)))
                    if (auto* pl = dict.lookup(t)) excluded.push_back(pl);
            } else kept += w + " ";
        }

        vector<string> terms;
        for (auto& raw : tokenize(kept)) {
            if (STOPWORDS.count(raw)) continue;
            bool corr;
            string r = resolve(raw, corr);
            if (r.empty()) { cout << "  '" << raw << "' not found (no close match)\n"; if (mode != OR) return; continue; }
            if (corr) cout << "  '" << raw << "' not found, using '" << r << "' (BK-Tree)\n";
            terms.push_back(r);
        }
        if (terms.empty()) { cout << "  No searchable terms.\n"; return; }

        vector<const vector<Posting>*> lists;
        for (auto& t : terms) lists.push_back(dict.lookup(t));

        // Candidate docs
        vector<int> cand;
        if (mode == OR) {
            unordered_set<int> s;
            for (auto* pl : lists) for (auto& p : *pl) s.insert(p.docID);
            cand.assign(s.begin(), s.end());
        } else {
            for (auto& p : *lists[0]) cand.push_back(p.docID);
            for (size_t i = 1; i < lists.size(); i++) {
                vector<int> other;
                for (auto& p : *lists[i]) other.push_back(p.docID);
                cand = intersect(cand, other);
            }
            if (mode == PHRASE) {
                vector<int> keep;
                for (int d : cand) {
                    vector<const Posting*> ps;
                    for (auto* pl : lists) ps.push_back(findPosting(*pl, d));
                    if (phraseInDoc(ps)) keep.push_back(d);
                }
                cand = keep;
            }
        }

        if (!excluded.empty()) {
            vector<int> keep;
            for (int d : cand) {
                bool bad = false;
                for (auto* pl : excluded) bad = bad || findPosting(*pl, d);
                if (!bad) keep.push_back(d);
            }
            cand = keep;
        }

        // BM25 + min-heap of size K
        using Item = pair<double, int>;  // (score, docID)
        priority_queue<Item, vector<Item>, greater<Item>> heap;
        for (int d : cand) {
            double score = 0;
            for (auto* pl : lists) {
                const Posting* p = findPosting(*pl, d);
                if (!p) continue;
                double f = p->positions.size();
                double norm = K1 * (1 - B + B * docLen[d] / avgdl);
                score += idf((int)pl->size()) * f * (K1 + 1) / (f + norm);
            }
            if ((int)heap.size() < K) heap.push({score, d});
            else if (score > heap.top().first) { heap.pop(); heap.push({score, d}); }
        }
        vector<Item> res;
        while (!heap.empty()) { res.push_back(heap.top()); heap.pop(); }
        reverse(res.begin(), res.end());

        auto us = chrono::duration_cast<chrono::microseconds>(chrono::high_resolution_clock::now() - t0).count();
        cout << "  " << cand.size() << " matching docs, top " << res.size() << " (" << us << " us)\n";
        unordered_set<string> termSet(terms.begin(), terms.end());
        lastResults.clear();
        for (size_t i = 0; i < res.size(); i++) {
            lastResults.push_back(res[i].second);
            printf("  %zu. %-28s score=%.4f\n", i + 1, docNames[res[i].second].c_str(), res[i].first);
            cout << "     " << snippet(res[i].second, lists, termSet) << "\n";
        }
    }
};

int main(int argc, char** argv) {
    string folder = argc > 1 ? argv[1] : "docs";
    if (!fs::is_directory(folder)) { cerr << "Folder not found: " << folder << "\n"; return 1; }

    Engine e;
    auto t0 = chrono::high_resolution_clock::now();
    e.build(folder);
    auto ms = chrono::duration_cast<chrono::milliseconds>(chrono::high_resolution_clock::now() - t0).count();
    cout << "VortexSearch - indexed '" << folder << "' in " << ms << " ms\n";
    e.stats();
    cout << "\nCommands:\n"
            "  <words>          ranked OR search (BM25)\n"
            "  and <words>      all words must appear\n"
            "  \"a phrase\"       exact phrase search\n"
            "  prefix <p>       autocomplete from TST\n"
            "  word -other      exclude docs containing 'other'\n"
            "  show <n>         print result #n of the last search\n"
            "  fuzzy <w> [k]    BK-Tree matches within k edits (default 2)\n"
            "  stats | help | quit\n";

    string line;
    while (true) {
        cout << "\n> " << flush;
        if (!getline(cin, line)) break;
        stringstream ss(line);
        string cmd;
        ss >> cmd;
        if (cmd.empty()) continue;
        string rest;
        getline(ss, rest);

        if (cmd == "quit" || cmd == "exit") break;
        else if (cmd == "stats") e.stats();
        else if (cmd == "help") cout << "  see command list above\n";
        else if (cmd == "prefix") {
            auto r = e.complete(tokenize(rest).empty() ? "" : tokenize(rest)[0]);
            if (r.empty()) cout << "  (no completions)\n";
            for (auto& w : r) cout << "  " << w << "\n";
        } else if (cmd == "fuzzy") {
            stringstream rs(rest);
            string w; int k = 2;
            rs >> w >> k;
            int visited;
            auto r = e.fuzzy(w, k, visited);
            cout << "  checked " << visited << " BK-Tree nodes\n";
            if (r.empty()) cout << "  (no matches)\n";
            for (auto& [d, s] : r) cout << "  " << s << " (distance " << d << ")\n";
        } else if (cmd == "show") e.show(atoi(rest.c_str()));
        else if (cmd == "and") e.search(rest, Engine::AND);
        else if (line.find('"') != string::npos) e.search(line, Engine::PHRASE);
        else e.search(line, Engine::OR);
    }
    return 0;
}
