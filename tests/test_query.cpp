// Lexer, parser, filters, intersections and query evaluation.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "test_util.h"
#include "vortex/engine/engine.h"
#include "vortex/index/postings_ops.h"
#include "vortex/query/parser.h"
#include "vortex/text/tokenizer.h"

using namespace vortex;
using std::string;
using std::vector;
namespace fs = std::filesystem;

static std::mt19937 rng(777);  // fixed seed: failures are reproducible

static string tree(const string& q, bool andByDefault = false) {
    ParseResult r = parseQuery(q, andByDefault);
    return r.root ? toString(*r.root) : "error: " + r.error;
}
static bool rejects(const string& q) {
    ParseResult r = parseQuery(q);
    return !r.root && !r.error.empty();
}

static void testParser() {
    CHECK(tree("a b c") == "OR(a, b, c)");
    CHECK(tree("a OR b AND c") == "OR(a, AND(b, c))");  // AND binds tighter
    CHECK(tree("(a OR b) AND c") == "AND(OR(a, b), c)");
    CHECK(tree("a AND (b OR c) AND NOT d") == "AND(a, OR(b, c), NOT(d))");
    CHECK(tree("a b -c") == "AND(OR(a, b), NOT(c))");  // '-' restricts the group
    CHECK(tree("a NOT c") == "AND(a, NOT(c))");
    CHECK(tree("a OR NOT c") == "OR(a, NOT(c))");  // explicit OR stays boolean
    CHECK(tree("-c a") == "AND(a, NOT(c))");
    CHECK(tree("NOT NOT a") == "NOT(NOT(a))");
    CHECK(tree("-(a b) c") == "AND(c, NOT(OR(a, b)))");
    CHECK(tree("a b size>1kb") == "AND(OR(a, b), [size>1kb])");
    CHECK(tree("a b", true) == "AND(a, b)");
    CHECK(tree("a b OR c", true) == "OR(AND(a, b), c)");
    CHECK(tree("\"x y\" pre* *fix") == "OR(\"x y\", pre*, *fix)");
    CHECK(tree("and or not") == "OR(and, or, not)");  // only upper case are operators
    CHECK(tree("PRE*") == "pre*");
    CHECK(tree("a - b") == "OR(a, b)");  // lone '-' is ignored
    for (const char* bad : {"(a", "a)", "()", "AND a", "a AND", "a OR", "OR", "NOT", "a AND OR b", "\"open", "*",
                            "**", "*a*", "a*b", "a b*c", "\"a*\"", "size>abc", "size>10gb", "year:2025..2023",
                            "year>1kb", "size>1..2"})
        CHECK(rejects(bad));
    CHECK(rejects(string(500, '(') + "a" + string(500, ')')));
    string nots;
    for (int i = 0; i < 500; i++) nots += "NOT ";
    CHECK(rejects(nots + "a"));
    CHECK(!parseQuery("   ").root && parseQuery("   ").error.empty());
}

static void testFilters() {
    FilterSpec s;
    string error;
    CHECK(parseFilter("size>10kb", s, error) && s.low == 10241);
    CHECK(parseFilter("size>=10KB", s, error) && s.low == 10240);
    CHECK(parseFilter("size<500b", s, error) && s.high == 499);
    CHECK(parseFilter("size:1kb..2kb", s, error) && s.low == 1024 && s.high == 2048);
    CHECK(parseFilter("year:2023", s, error) && s.low == 2023 && s.high == 2023);

    FilterIndex index;
    index.add(0, 100, 2020);
    index.add(1, 500, 2024);
    index.add(2, 300, 2022);
    index.finish();
    auto match = [&](const string& f) {
        parseFilter(f, s, error);
        CHECK(index.count(s) == index.match(s).size());
        return index.match(s);
    };
    CHECK((match("size>100b") == vector<int>{1, 2}));
    CHECK((match("size<=300") == vector<int>{0, 2}));
    CHECK((match("year:2022..2024") == vector<int>{1, 2}));
    CHECK(match("size<0").empty());
    CHECK(match("year>2030").empty());
}

static void testIntersections() {
    for (int i = 0; i < 3000; i++) {
        std::set<int> a, b;
        int range = 1 + (int)(rng() % 2000);
        for (int n = rng() % (i % 3 ? 300 : 5); n > 0; n--) a.insert((int)(rng() % range));
        for (int n = rng() % 300; n > 0; n--) b.insert((int)(rng() % range));
        vector<int> x(a.begin(), a.end()), y(b.begin(), b.end()), expected;
        std::set_intersection(x.begin(), x.end(), y.begin(), y.end(), std::back_inserter(expected));
        CHECK(intersect(x, y) == expected);
        CHECK(gallopIntersect(x, y) == expected);
        CHECK(gallopIntersect(y, x) == expected);
    }
    CHECK(chooseIntersection(10, 79, Strategy::Adaptive) == Intersection::Merge);
    CHECK(chooseIntersection(10, 80, Strategy::Adaptive) == Intersection::Gallop);
    CHECK(chooseIntersection(80, 10, Strategy::Adaptive) == Intersection::Gallop);
    CHECK(chooseIntersection(0, 80, Strategy::Adaptive) == Intersection::Merge);
}

// ---- random queries compared with a brute-force evaluator ----

using Words = vector<string>;
using Matcher = std::function<bool(const Words&, size_t bytes)>;
struct Generated {
    string text;
    Matcher matches;
};

// Distinct words far enough apart that every query word exists (no typo correction).
static const Words VOCAB = {"stack", "queue", "graph", "binary", "search", "sorting", "hashing", "heap"};

static bool has(const Words& doc, const string& w) { return std::find(doc.begin(), doc.end(), w) != doc.end(); }

static Generated randomQuery(int depth) {
    int kind = (int)(rng() % (depth > 2 ? 5 : 8));
    string w = VOCAB[rng() % VOCAB.size()];
    if (kind == 0) return {w, [w](const Words& d, size_t) { return has(d, w); }};
    if (kind == 1) {  // phrase, sometimes with a stopword inside
        string second = VOCAB[rng() % VOCAB.size()];
        Words phrase = {w, second};
        if (rng() % 2) phrase = {w, "the", second};
        string text = "\"";
        for (auto& p : phrase) text += p + " ";
        return {text + "\"", [phrase](const Words& d, size_t) {
                    return std::search(d.begin(), d.end(), phrase.begin(), phrase.end()) != d.end();
                }};
    }
    if (kind == 2 || kind == 3) {  // wildcard
        string part = kind == 2 ? w.substr(0, 1 + rng() % 3) : w.substr(w.size() - 1 - rng() % 3);
        bool prefix = kind == 2;
        return {prefix ? part + "*" : "*" + part, [part, prefix](const Words& d, size_t) {
                    for (auto& t : d)
                        if (!isStopword(t) && t.size() >= part.size() &&
                            t.compare(prefix ? 0 : t.size() - part.size(), part.size(), part) == 0)
                            return true;
                    return false;
                }};
    }
    if (kind == 4) {
        size_t limit = rng() % 150;
        return {"size>" + std::to_string(limit), [limit](const Words&, size_t bytes) { return bytes > limit; }};
    }
    Generated a = randomQuery(depth + 1);
    if (kind == 5) return {"NOT (" + a.text + ")", [a](const Words& d, size_t n) { return !a.matches(d, n); }};
    Generated b = randomQuery(depth + 1), c = randomQuery(depth + 1);
    bool isAnd = kind == 6;
    string op = isAnd ? " AND " : " OR ";
    return {"(" + a.text + ")" + op + "(" + b.text + ")" + op + "(" + c.text + ")",
            [a, b, c, isAnd](const Words& d, size_t n) {
                bool x = a.matches(d, n), y = b.matches(d, n), z = c.matches(d, n);
                return isAnd ? x && y && z : x || y || z;
            }};
}

static void testAgainstBruteForce(const fs::path& scratch) {
    fs::path dir = scratch / "query_corpus";
    fs::remove_all(dir);
    fs::create_directories(dir);
    vector<Words> docs;
    vector<size_t> bytes;
    for (int i = 0; i < 40; i++) {
        string text;
        // The first document holds every word, so none needs typo correction.
        if (i == 0)
            for (auto& v : VOCAB) text += v + " ";
        for (int n = rng() % 25; n > 0; n--) text += (rng() % 5 ? VOCAB[rng() % VOCAB.size()] : "the") + " ";
        char name[16];
        std::snprintf(name, sizeof name, "d%02d.txt", i);
        std::ofstream(dir / name, std::ios::binary) << text;
        docs.push_back(tokenize(text));
        bytes.push_back(text.size());
    }
    Engine engine;
    engine.build(dir.string());

    for (int i = 0; i < 1500; i++) {
        Generated q = randomQuery(0);
        std::set<int> expected;
        for (size_t d = 0; d < docs.size(); d++)
            if (q.matches(docs[d], bytes[d])) expected.insert((int)d);

        vector<double> referenceScores;
        for (Strategy s : {Strategy::Written, Strategy::Merge, Strategy::Gallop, Strategy::Adaptive}) {
            SearchOptions options;
            options.k = 1000;
            options.strategy = s;
            options.snippets = false;
            SearchResult r = engine.search(q.text, Mode::OR, options);
            std::set<int> actual;
            vector<double> scores;
            for (auto& hit : r.hits) {
                actual.insert(hit.docID);
                scores.push_back(hit.score);
            }
            if (actual != expected) std::cerr << "query: " << q.text << " strategy " << strategyName(s) << "\n";
            CHECK(r.ran);
            CHECK(actual == expected);
            if (s == Strategy::Written) referenceScores = scores;
            else CHECK(scores == referenceScores);  // the plan must not change ranking
        }
    }

    // Excluded words are never typo-corrected.
    CHECK(engine.search("stack -stak", Mode::OR).matched == engine.search("stack", Mode::OR).matched);
    // A query made only of exclusions matches the complement.
    CHECK(engine.search("stack", Mode::OR).matched + engine.search("-stack", Mode::OR).matched == 40);
    CHECK(engine.search("the AND of", Mode::OR).ran == false);

    SearchOptions explain;
    explain.explain = true;
    SearchResult r = engine.search("stack AND queu", Mode::OR, explain);
    string all;
    for (auto& line : r.explanation) all += line + "\n";
    CHECK(all.find("Parsed: AND(stack, queu)") != string::npos);
    CHECK(all.find("BK-Tree lookup for 'queu'") != string::npos);
    CHECK(all.find("comparisons") != string::npos);
    CHECK(all.find("Score d") != string::npos);

    // Year filters use the file's modification date.
    int everything = engine.search("year:1970..2999", Mode::OR).matched;
    CHECK(everything == 40);
    fs::last_write_time(dir / "d00.txt", fs::file_time_type::clock::now() - std::chrono::hours(24 * 365 * 10));
    Engine again;
    again.build(dir.string());
    CHECK(again.search("year<2020", Mode::OR).matched == 1);
    CHECK(again.search("year>=2020", Mode::OR).matched == 39);
}

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: test_query <scratch folder>\n"; return 2; }
    testParser();
    testFilters();
    testIntersections();
    testAgainstBruteForce(argv[1]);
    return testResult();
}
