// Tokenizer, TST, edit distance, BK-Tree and postings operations.
#include <algorithm>
#include <iterator>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "test_util.h"
#include "vortex/dict/tst.h"
#include "vortex/fuzzy/bk_tree.h"
#include "vortex/fuzzy/edit_distance.h"
#include "vortex/index/postings_ops.h"
#include "vortex/text/tokenizer.h"

using namespace vortex;
using std::string;
using std::vector;

static std::mt19937 rng(12345);  // fixed seed: failures are reproducible

static string randomWord() {
    string w(1 + rng() % 7, 'a');
    for (char& c : w) c = static_cast<char>('a' + rng() % 4);  // small alphabet: many near matches
    return w;
}

// Straightforward recursive-definition table, used as the reference.
static int slowDistance(const string& a, const string& b) {
    vector<vector<int>> d(a.size() + 1, vector<int>(b.size() + 1));
    for (size_t i = 0; i <= a.size(); i++) d[i][0] = (int)i;
    for (size_t j = 0; j <= b.size(); j++) d[0][j] = (int)j;
    for (size_t i = 1; i <= a.size(); i++)
        for (size_t j = 1; j <= b.size(); j++)
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] != b[j - 1])});
    return d[a.size()][b.size()];
}

int main() {
    // Tokenizer
    CHECK((tokenize("Dijkstra's O(V^2), BM25!") == vector<string>{"dijkstra", "s", "o", "v", "2", "bm25"}));
    CHECK(tokenize(" .,- ").empty());
    CHECK(isStopword("the"));
    CHECK(!isStopword("tree"));

    // Edit distance
    CHECK(editDistance("kitten", "sitting") == 3);
    CHECK(editDistance("", "abc") == 3);
    CHECK(editDistance("tree", "tree") == 0);
    for (int i = 0; i < 2000; i++) {
        string a = randomWord(), b = randomWord(), c = randomWord();
        CHECK(editDistance(a, b) == slowDistance(a, b));
        CHECK(editDistance(a, b) == editDistance(b, a));
        CHECK(editDistance(a, c) <= editDistance(a, b) + editDistance(b, c));
    }

    // TST and BK-Tree against a plain sorted set
    TST tst;
    BKTree bk;
    std::set<string> words;
    for (int i = 0; i < 600; i++) {
        string w = randomWord();
        bool isNew = false;
        tst.getOrCreate(w, isNew);
        CHECK(isNew == (words.count(w) == 0));
        words.insert(w);
        bk.insert(w);  // duplicates must be ignored
    }
    CHECK(bk.size() == (int)words.size());
    CHECK(tst.lookup("") == nullptr);
    for (int i = 0; i < 500; i++) {
        string q = randomWord();
        CHECK((tst.lookup(q) != nullptr) == (words.count(q) > 0));

        vector<string> expected;
        for (auto& w : words)
            if (w.compare(0, q.size(), q) == 0 && expected.size() < 10) expected.push_back(w);
        CHECK(tst.prefix(q) == expected);

        int k = (int)(rng() % 3), visited = 0;
        vector<std::pair<int, string>> matches;
        for (auto& w : words)
            if (slowDistance(q, w) <= k) matches.push_back({slowDistance(q, w), w});
        std::sort(matches.begin(), matches.end());
        CHECK(bk.query(q, k, visited) == matches);
        CHECK(visited <= bk.size());
    }
    int visited = -1;
    CHECK(BKTree().query("a", 2, visited).empty());
    CHECK(visited == 0);

    // Intersection against std::set_intersection
    for (int i = 0; i < 500; i++) {
        std::set<int> a, b;
        for (int n = rng() % 30; n > 0; n--) a.insert((int)(rng() % 50));
        for (int n = rng() % 30; n > 0; n--) b.insert((int)(rng() % 50));
        vector<int> expected;
        std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(expected));
        CHECK(intersect({a.begin(), a.end()}, {b.begin(), b.end()}) == expected);
    }

    // findPosting and phraseStarts
    vector<Posting> list{{1, {0}}, {4, {2, 9}}};
    CHECK(findPosting(list, 4) == &list[1]);
    CHECK(findPosting(list, 3) == nullptr);
    Posting first{0, {0, 5, 9}}, second{0, {2, 6, 11}};
    CHECK((phraseStarts({&first, &second}, {0, 2}) == vector<int>{0, 9}));
    CHECK((phraseStarts({&first, &second}, {0, 1}) == vector<int>{5}));
    CHECK(phraseStarts({&first}, {1}) == (vector<int>{4, 8}));  // would start before the doc at 0

    return testResult();
}
