// Distance algorithms, BK-Tree kernels, ranked autocomplete, skip and compressed
// lists, scoring methods and quality metrics, mostly against simple references.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "metrics.h"
#include "test_util.h"
#include "vortex/cli/repl.h"
#include "vortex/dict/tst.h"
#include "vortex/fuzzy/bk_tree.h"
#include "vortex/fuzzy/edit_distance.h"
#include "vortex/index/compressed_list.h"
#include "vortex/index/postings_ops.h"
#include "vortex/ranking/ranker.h"

using namespace vortex;
using std::string;
using std::vector;
namespace fs = std::filesystem;

static std::mt19937 rng(4242);  // fixed seed: failures are reproducible

static string randomWord(int maxLength = 10, int letters = 4) {
    string w(1 + rng() % maxLength, 'a');
    for (char& c : w) c = static_cast<char>('a' + rng() % letters);
    return w;
}

static bool close(double a, double b) { return std::fabs(a - b) < 1e-9; }

// Reference Damerau-Levenshtein: shortest path over strings using single edits.
// Small words only.
static int slowDamerau(const string& a, const string& b) {
    std::set<string> seen{a};
    vector<string> frontier{a};
    for (int steps = 0;; steps++) {
        vector<string> next;
        for (auto& w : frontier) {
            if (w == b) return steps;
            vector<string> out;
            for (size_t i = 0; i <= w.size(); i++) {
                for (char c = 'a'; c <= 'c'; c++) {
                    out.push_back(w.substr(0, i) + c + w.substr(i));
                    if (i < w.size()) out.push_back(w.substr(0, i) + c + w.substr(i + 1));
                }
                if (i < w.size()) out.push_back(w.substr(0, i) + w.substr(i + 1));
                if (i + 1 < w.size()) {
                    string s = w;
                    std::swap(s[i], s[i + 1]);
                    out.push_back(s);
                }
            }
            for (auto& s : out)
                if (s.size() <= 6 && seen.insert(s).second) next.push_back(s);
        }
        frontier = std::move(next);
    }
}

static void testDistances() {
    for (int i = 0; i < 4000; i++) {
        int length = i % 10 == 0 ? 90 : 12;  // some words longer than 64 characters
        string a = randomWord(length), b = randomWord(length);
        int exact = editDistance(a, b);
        for (int limit : {0, 1, 2, 3, 8, 200}) CHECK(boundedDistance(a, b, limit) == std::min(exact, limit + 1));
        CHECK(MyersPattern(a).distance(b) == exact);
        CHECK(qgramLowerBound(a, b, 2) <= exact);
        CHECK(qgramLowerBound(a, b, 3) <= damerauDistance(a, b));
    }
    for (size_t size : {63u, 64u, 65u}) {
        string a(size, 'a'), b = a + "bc";
        b[0] = 'z';
        CHECK(MyersPattern(a).distance(b) == editDistance(a, b));
    }
    CHECK(MyersPattern("").distance("abc") == 3);
    CHECK(boundedDistance("", "", 0) == 0);

    CHECK(damerauDistance("recieve", "receive") == 1);
    CHECK(editDistance("recieve", "receive") == 2);
    CHECK(damerauDistance("ca", "abc") == 2);  // "optimal string alignment" would give 3
    for (int i = 0; i < 150; i++) {
        string a = randomWord(3, 3), b = randomWord(3, 3);
        CHECK(damerauDistance(a, b) == slowDamerau(a, b));
    }
    for (int i = 0; i < 20000; i++) {  // metric properties
        string a = randomWord(6, 3), b = randomWord(6, 3), c = randomWord(6, 3);
        CHECK(damerauDistance(a, b) == damerauDistance(b, a));
        CHECK((damerauDistance(a, b) == 0) == (a == b));
        CHECK(damerauDistance(a, c) <= damerauDistance(a, b) + damerauDistance(b, c));
    }
}

static void testBkKernels() {
    for (Metric metric : {Metric::Levenshtein, Metric::Damerau}) {
        BKTree tree(metric);
        std::set<string> words;
        for (int i = 0; i < 1500; i++) {
            string w = randomWord(9, 5);
            words.insert(w);
            tree.insert(w);
        }
        for (int i = 0; i < 300; i++) {
            string q = randomWord(11, 5);
            int k = (int)(rng() % 4);
            vector<std::pair<int, string>> expected;
            for (auto& w : words) {
                int d = metric == Metric::Damerau ? damerauDistance(q, w) : editDistance(q, w);
                if (d <= k) expected.push_back({d, w});
            }
            std::sort(expected.begin(), expected.end());
            FuzzyStats plain;
            CHECK(tree.query(q, k, plain, Kernel::Plain) == expected);
            for (Kernel kernel : {Kernel::Bounded, Kernel::Myers, Kernel::QGram}) {
                FuzzyStats stats;
                CHECK(tree.query(q, k, stats, kernel) == expected);
                if (kernel != Kernel::QGram) CHECK(stats.visited == plain.visited);
                CHECK(stats.computed <= stats.visited);
                CHECK(stats.visited <= plain.visited);
            }
        }
    }
}

static void testAutocomplete() {
    for (size_t block : {1u, 7u, 1024u}) {  // node pool block sizes
        TST tree(block);
        std::map<string, long long> weights;
        for (int i = 0; i < 800; i++) {
            string w = randomWord(7);
            bool isNew;
            tree.getOrCreate(w, isNew);
            weights[w] = 0;
        }
        for (int round = 0; round < 2; round++)  // the second round changes (and lowers) weights
            for (auto& [w, weight] : weights) {
                weight = rng() % 6;  // few values, so ties are common
                tree.setWeight(w, weight);
            }
        for (int i = 0; i < 400; i++) {
            string p = randomWord(3);
            size_t limit = rng() % 12;
            vector<std::pair<string, long long>> expected;
            for (auto& entry : weights)
                if (entry.first.compare(0, p.size(), p) == 0) expected.push_back(entry);
            std::sort(expected.begin(), expected.end(), [](const auto& a, const auto& b) {
                return a.second != b.second ? a.second > b.second : a.first < b.first;
            });
            if (expected.size() > limit) expected.resize(limit);
            CHECK(tree.topByWeight(p, limit) == expected);
        }
    }
}

static void testLists() {
    for (int i = 0; i < 2000; i++) {
        std::set<int> a, b;
        int range = 1 + (int)(rng() % (i % 5 == 0 ? 3000000 : 3000));  // wide ranges need multi-byte gaps
        for (int n = rng() % 700; n > 0; n--) a.insert((int)(rng() % range));
        for (int n = rng() % (i % 2 ? 700 : 6); n > 0; n--) b.insert((int)(rng() % range));
        vector<int> x(a.begin(), a.end()), y(b.begin(), b.end()), expected;
        std::set_intersection(x.begin(), x.end(), y.begin(), y.end(), std::back_inserter(expected));
        CHECK(skipIntersect(x, y) == expected);
        CHECK(skipIntersect(y, x) == expected);
        CompressedList packed(x);
        CHECK(packed.size() == x.size());
        CHECK(packed.decode() == x);
        CHECK(packed.intersect(y) == expected);
    }
    vector<int> dense(10000);
    for (int i = 0; i < 10000; i++) dense[i] = i;
    CHECK(CompressedList(dense).memoryBytes() < dense.size() * sizeof(int) / 3);
}

static void testRanking() {
    // Two documents of 4 words; the term occurs once in the first.
    std::vector<Posting> list{{0, {0}}};
    Ranker ranker({4, 4}, {1, 0}, 4.0);
    RankConfig config;
    CHECK(close(ranker.termScore(config, 0, list), std::log(2.0)));
    config.scorer = Scorer::BM25Plus;
    CHECK(close(ranker.termScore(config, 0, list), std::log(3.0) * 2));  // saturation 1 + delta 1
    config.scorer = Scorer::TfIdf;
    CHECK(close(ranker.termScore(config, 0, list), std::log(2.0)));
    config.titleWeight = 3;  // the occurrence is in the title, so it counts 3 times
    CHECK(close(ranker.termScore(config, 0, list), (1 + std::log(3.0)) * std::log(2.0)));
    CHECK(ranker.termScore(config, 1, list) == 0);

    // Proximity: windows of 2 and 5 words for two terms; one term gives nothing.
    std::vector<Posting> a{{0, {0, 20}}, {1, {0}}}, b{{0, {21}}, {1, {4}}}, c{{1, {9}}};
    Ranker near({30, 30}, {}, 30.0);
    RankConfig bonus;
    bonus.proximity = 2.0;
    CHECK(close(near.proximityBonus(bonus, 0, {&a, &b}), 2.0));
    CHECK(close(near.proximityBonus(bonus, 1, {&a, &b}), 0.5));
    CHECK(close(near.proximityBonus(bonus, 1, {&a, &b, &c}), 2.0 * 2 / 9));
    CHECK(near.proximityBonus(bonus, 0, {&a, &c}) == 0);
    CHECK(near.proximityBonus({}, 0, {&a, &b}) == 0);

    // topK must equal sorting every score, whichever way it adds them up.
    std::vector<int> lengths(200);
    for (int& n : lengths) n = 20 + (int)(rng() % 50);
    Ranker big(lengths, vector<int>(200, 5), 45.0);
    for (int round = 0; round < 600; round++) {
        vector<std::vector<Posting>> lists(1 + rng() % 6);
        for (auto& l : lists)
            for (int d = 0; d < 200; d++)
                if (rng() % (1 + round % 5) == 0) l.push_back({d, {(int)(rng() % 8), 10 + (int)(rng() % 9)}});
        Ranker::Lists pointers;
        for (auto& l : lists)
            if (!l.empty()) pointers.push_back(&l);
        vector<int> candidates;
        int keep = round % 2 ? 2 : 60;  // few candidates or many
        for (int d = 0; d < 200; d++)
            if ((int)(rng() % 100) < keep) candidates.push_back(d);
        RankConfig random;
        random.scorer = static_cast<Scorer>(round % 3);
        random.titleWeight = 1 + round % 3;
        random.proximity = round % 2;
        vector<Ranker::Scored> all;
        for (int d : candidates) {
            double score = 0;
            for (auto* l : pointers) score += big.termScore(random, d, *l);
            all.push_back({score + big.proximityBonus(random, d, pointers), d});
        }
        std::sort(all.begin(), all.end(), [](const auto& x, const auto& y) {
            return x.first != y.first ? x.first > y.first : x.second < y.second;
        });
        int k = (int)(rng() % 12);
        if ((int)all.size() > k) all.resize(k);
        CHECK(big.topK(random, candidates, pointers, k) == all);
    }

    // Metrics, computed by hand.
    CHECK(close(ndcgAtK({2, 1}, {1, 2}, 10), 1.0));
    CHECK(close(ndcgAtK({0, 1}, {1}, 10), 1.0 / std::log2(3.0)));
    CHECK(ndcgAtK({0, 0}, {1}, 10) == 0);
    CHECK(ndcgAtK({1}, {}, 10) == 0);
    CHECK(ndcgAtK({0, 1}, {1}, 1) == 0);
    CHECK(close(reciprocalRank({0, 0, 2}), 1.0 / 3));
    CHECK(reciprocalRank({0}) == 0);
}

static void testEngineOptions(const fs::path& scratch) {
    fs::path dir = scratch / "advanced_corpus";
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "a.txt") << "Graphs\nwe receive data and sort data";
    std::ofstream(dir / "b.txt") << "Notes\ngraphs graphs and more text to read about them";
    std::ofstream(dir / "c.txt") << "Other\nreceive receipt graph";
    Engine e;
    e.build(dir.string());

    SearchOptions plain, titled;
    titled.rank.titleWeight = 10;
    CHECK(e.search("graphs", Mode::OR, plain).hits.at(0).name == "b.txt");
    CHECK(e.search("graphs", Mode::OR, titled).hits.at(0).name == "a.txt");

    // A swapped pair is one Damerau edit but two Levenshtein edits.
    FuzzyStats stats;
    CHECK(e.suggest("recieve", 1, 5, stats, Metric::Levenshtein).empty());
    auto swapped = e.suggest("recieve", 1, 5, stats, Metric::Damerau);
    CHECK(swapped.size() == 1 && swapped[0].word == "receive" && swapped[0].documents == 2);
    // At equal distance, the word found in more documents comes first.
    auto ranked = e.suggest("receivt", 2, 2, stats);
    CHECK(ranked.size() == 2 && ranked[0].word == "receive");
    size_t total = 0;
    CHECK(e.suggest("graph", 2, 1, stats, Metric::Levenshtein, &total).size() == 1 && total >= 2);

    auto done = e.complete("gra");
    CHECK(done.size() == 2 && done[0].first == "graphs" && done[0].second == 2);

    std::istringstream in("set scorer tfidf\nset title 4\nsettings\nset title 0\nset scorer x\nset a b c\n"
                          "set distance damerau\nrecieve\n");
    std::ostringstream out;
    runRepl(e, in, out);
    string text = out.str();
    CHECK(text.find("scorer tfidf, title 4, proximity 0, distance levenshtein") != string::npos);
    CHECK(text.find("Usage: set") != string::npos);
    CHECK(text.find("using 'receive'") != string::npos);
}

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: test_advanced <scratch folder>\n"; return 2; }
    testDistances();
    testBkKernels();
    testAutocomplete();
    testLists();
    testRanking();
    testEngineOptions(argv[1]);
    return testResult();
}
