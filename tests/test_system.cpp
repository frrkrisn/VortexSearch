// Saved indexes, segment merging, damaged files, caches, history and HTML output.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <list>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "test_util.h"
#include "vortex/cache/query_cache.h"
#include "vortex/cli/repl.h"
#include "vortex/cli/session_search.h"
#include "vortex/output/html_writer.h"
#include "vortex/output/snippet.h"
#include "vortex/storage/index_store.h"
#include "vortex/storage/segment.h"

using namespace vortex;
using std::string;
using std::vector;
namespace fs = std::filesystem;

static std::mt19937 rng(31337);  // fixed seed: failures are reproducible

static const vector<string> VOCAB = {"stack", "queue",  "graph",   "binary", "search", "sorting", "hashing", "heap",
                                     "tree",  "cursor", "segment", "merge",  "the",    "of",      "and",     "in"};

static string randomText() {
    string text = "title " + VOCAB[rng() % VOCAB.size()] + "\n";
    for (int n = 1 + rng() % 40; n > 0; n--) text += VOCAB[rng() % VOCAB.size()] + (rng() % 8 ? " " : ". ");
    return text;
}

static void write(const fs::path& file, const string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// The loaded index must answer exactly as an engine built from the files.
static void checkSame(const Engine& fresh, const Engine& loaded) {
    CHECK(fresh.documentCount() == loaded.documentCount());
    CHECK(fresh.termCount() == loaded.termCount());
    CHECK(fresh.averageLength() == loaded.averageLength());
    vector<string> queries = {"\"binary search\"", "\"the graph\"", "sta* AND *ing", "heap -tree size>60b",
                              "grph", "(merge OR cursor) AND NOT stack"};
    for (int i = 0; i < 40; i++)
        queries.push_back(VOCAB[rng() % VOCAB.size()] + " " + VOCAB[rng() % VOCAB.size()]);
    for (auto& q : queries)
        for (Mode mode : {Mode::OR, Mode::AND}) {
            SearchOptions options;
            options.k = 100;
            options.rank.titleWeight = 3;
            options.rank.proximity = 1;
            SearchResult a = fresh.search(q, mode, options), b = loaded.search(q, mode, options);
            CHECK(a.ran == b.ran && a.matched == b.matched && a.notes == b.notes);
            CHECK(a.hits.size() == b.hits.size());
            for (size_t i = 0; i < a.hits.size() && i < b.hits.size(); i++)
                CHECK(a.hits[i].name == b.hits[i].name && a.hits[i].score == b.hits[i].score &&
                      a.hits[i].snippet == b.hits[i].snippet);
        }
    CHECK(fresh.complete("s") == loaded.complete("s"));
}

static void testStorage(const fs::path& scratch) {
    fs::path docs = scratch / "store_docs", saved = scratch / "store_index";
    fs::remove_all(docs);
    fs::remove_all(saved);
    std::map<string, bool> present;
    for (int i = 0; i < 25; i++) {
        string name = (i % 5 == 0 ? "sub/" : "") + std::string("d") + std::to_string(i) + ".txt";
        write(docs / name, randomText());
        present[name] = true;
    }
    write(docs / "only.txt", "zebra appears only here");
    write(docs / "empty.txt", "");

    IndexStore store(saved);
    CHECK(store.create(docs.string()).added == 27);
    auto compare = [&] {
        Engine fresh, loaded;
        fresh.build(docs.string());
        loaded.load(IndexStore(saved).load());
        checkSame(fresh, loaded);
    };
    compare();
    CHECK(store.sync().added == 0);
    CHECK(store.info().segments == 1);

    // Random additions, changes and deletions, with automatic compaction.
    bool compacted = false;
    for (int round = 0; round < 9; round++) {
        write(docs / ("new" + std::to_string(round) + ".txt"), randomText());
        string changed = "d" + std::to_string(1 + round % 4) + ".txt";
        write(docs / changed, randomText() + " extra words " + std::to_string(round) + string(round, 'x'));
        int victim = 11 + round;
        CHECK(fs::remove(docs / ((victim % 5 == 0 ? "sub/" : "") + std::string("d") + std::to_string(victim) + ".txt")));
        if (round == 2) fs::remove(docs / "only.txt");
        SyncReport report = store.sync();
        CHECK(report.added == 1);
        CHECK(report.removed >= 1);
        compacted = compacted || report.compacted;
        CHECK(store.info().segments <= IndexStore::MAX_SEGMENTS);
        compare();
    }
    CHECK(compacted);
    // A word found only in a deleted file is gone, also from typo suggestions.
    Engine loaded;
    loaded.load(store.load());
    FuzzyStats stats;
    CHECK(loaded.suggest("zebra", 0, 5, stats).empty());

    // A deleted file that comes back is live again.
    write(docs / "only.txt", "zebra returns");
    store.sync();
    compare();

    store.compact();
    CHECK(store.info().segments == 1);
    compare();
    size_t files = std::distance(fs::directory_iterator(saved), fs::directory_iterator{});
    CHECK(files == 3);  // manifest, one segment, one tree: nothing left behind

    bool refused = false;
    try { IndexStore(docs).create(docs.string()); } catch (const StorageError&) { refused = true; }
    CHECK(refused);  // never writes into a folder that already has files
}

// Every damaged form of a segment must raise StorageError, never crash.
static void testDamage(const fs::path& scratch) {
    Segment s;
    s.docs = {{"a.txt", 10, 1, 2025, 3, 1}, {"b.txt", 12, 2, 2026, 2, 2}};
    s.terms = {{"alpha", {{0, {0, 2}}, {1, {1}}}}, {"beta", {{0, {1}}, {1, {0}}}}};
    string good = encodeSegment(s);
    Segment back = decodeSegment(good);
    CHECK(back.docs.size() == 2 && back.terms.size() == 2 && back.terms[0].second[0].positions == vector<int>({0, 2}));

    auto rejected = [](const string& bytes) {
        try { decodeSegment(bytes); } catch (const StorageError&) { return true; }
        return false;
    };
    for (size_t length = 0; length < good.size(); length++) CHECK(rejected(good.substr(0, length)));
    for (size_t i = 0; i < good.size(); i++) {
        string bad = good;
        bad[i] = static_cast<char>(bad[i] ^ (1 + rng() % 255));
        CHECK(rejected(bad));
    }
    // Damage with a correct checksum must still be caught by the field checks,
    // or give a segment the engine can accept or refuse without crashing.
    string body = openFile("VXSG", good);
    for (int i = 0; i < 4000; i++) {
        string bad = body;
        for (int n = 1 + rng() % 3; n > 0; n--) bad[rng() % bad.size()] = static_cast<char>(rng() % 256);
        try {
            Snapshot snapshot;
            snapshot.index = decodeSegment(sealFile("VXSG", bad));
            Engine engine;
            engine.load(snapshot);
        } catch (const StorageError&) {
        }
        CHECK(true);
    }
    for (const char* name : {"../secret.txt", "a/../../b.txt", "/etc/passwd", "C:/windows/x.txt", ""}) {
        Segment bad = s;
        bad.docs[0].name = name;
        CHECK(rejected(encodeSegment(bad)));
    }
    string future = good;
    future[4] = 9;
    try { decodeSegment(future); CHECK(false); }
    catch (const StorageError& e) { CHECK(string(e.what()).find("version 9") != string::npos); }

    // A manifest must not point outside its folder.
    fs::path unsafe = scratch / "unsafe_index";
    fs::create_directories(unsafe);
    ByteWriter w;
    w.text("x");
    w.number(1);
    w.number(1);
    w.text("../outside.vxs");
    w.text("tree.vxt");
    write(unsafe / "manifest.vx", sealFile("VXMF", w.bytes()));
    try { IndexStore(unsafe).load(); CHECK(false); }
    catch (const StorageError& e) { CHECK(string(e.what()).find("unsafe") != string::npos); }
}

// Straightforward reference caches, compared operation by operation.
static void testCaches() {
    for (int round = 0; round < 200; round++) {
        size_t capacity = rng() % 6;
        LruCache<int> lru(capacity);
        LfuCache<int> lfu(capacity);
        struct Ref { int value; size_t uses; long long last; };
        std::map<string, Ref> recent, frequent;
        long long clock = 0;
        auto evict = [&](std::map<string, Ref>& m, bool byUses) {
            auto victim = m.begin();
            for (auto it = m.begin(); it != m.end(); ++it) {
                bool worse = byUses && it->second.uses != victim->second.uses ? it->second.uses < victim->second.uses
                                                                              : it->second.last < victim->second.last;
                if (worse) victim = it;
            }
            m.erase(victim);
        };
        for (int step = 0; step < 300; step++) {
            string key = "k" + std::to_string(rng() % 10);
            bool isPut = rng() % 2;
            int value = (int)(rng() % 1000);
            clock++;
            for (int which = 0; which < 2; which++) {
                QueryCache<int>& cache = which ? static_cast<QueryCache<int>&>(lfu) : lru;
                auto& model = which ? frequent : recent;
                auto found = model.find(key);
                if (isPut) {
                    cache.put(key, value);
                    if (capacity == 0) continue;
                    if (found != model.end()) found->second = {value, found->second.uses + 1, clock};
                    else {
                        if (model.size() == capacity) evict(model, which == 1);
                        model[key] = {value, 1, clock};
                    }
                } else {
                    const int* got = cache.get(key);
                    CHECK((got != nullptr) == (found != model.end()));
                    if (got && found != model.end()) {
                        CHECK(*got == found->second.value);
                        found->second.uses++;
                        found->second.last = clock;
                    }
                }
                CHECK(cache.size() == model.size());
            }
        }
        lfu.clear();
        lfu.put("a", 1);
        CHECK(lfu.size() == (capacity ? 1u : 0u));
    }
    // Different settings must never share a cache entry.
    SearchOptions a, b = a, c = a, d = a;
    b.rank.scorer = Scorer::TfIdf;
    c.rank.proximity = 0.5;
    d.k = 6;
    string base = cacheKey("q", Mode::OR, a);
    CHECK(base != cacheKey("q", Mode::AND, a));
    CHECK(base != cacheKey("q", Mode::OR, b));
    CHECK(base != cacheKey("q", Mode::OR, c));
    CHECK(base != cacheKey("q", Mode::OR, d));
    CHECK(base == cacheKey("q", Mode::OR, a));
}

static string session(const Engine& e, const string& commands, const string& index = "") {
    std::istringstream in(commands);
    std::ostringstream out;
    runRepl(e, in, out, index);
    return out.str();
}

static size_t occurrences(const string& text, const string& part) {
    size_t n = 0;
    for (size_t at = text.find(part); at != string::npos; at = text.find(part, at + 1)) n++;
    return n;
}

static void testCommands(const fs::path& scratch) {
    fs::path docs = scratch / "command_docs", saved = scratch / "command_index";
    fs::remove_all(docs);
    fs::remove_all(saved);
    write(docs / "a.txt", "alpha history cache");
    write(docs / "b.txt", "beta only");
    Engine e;
    e.build(docs.string());

    string text = session(e, "cache lru 4\nalpha\nalpha\ncache stats\n");
    CHECK(occurrences(text, "from cache") == 1);
    CHECK(text.find("1 hits, 1 misses") != string::npos);
    CHECK(session(e, "cache fifo 3\n").find("Usage: cache") != string::npos);
    CHECK(session(e, "cache lfu 0\n").find("Usage: cache") != string::npos);
    CHECK(occurrences(session(e, "search history\nsearch and cache alpha\n"), "1 matching docs") == 2);

    text = session(e, "alpha\n!!\n!1\n!9\nhistory\n");
    CHECK(occurrences(text, "1 matching docs") == 3);
    CHECK(text.find("No such history entry") != string::npos);
    CHECK(text.find("  3  alpha") != string::npos);
    string many;
    for (int i = 0; i < 105; i++) many += "settings\n";
    text = session(e, many + "!1\nhistory\n");
    CHECK(text.find("No such history entry") != string::npos);  // left the ring buffer
    CHECK(text.find("  105  settings") != string::npos);
    CHECK(text.find("  5  settings\n") == string::npos);

    CHECK(session(e, "sync\n").find("sync needs a saved index") != string::npos);

    // sync reloads the index and drops cached results.
    IndexStore store(saved);
    store.create(docs.string());
    Engine loaded;
    loaded.load(store.load());
    std::stringstream in;
    std::ostringstream out;
    in << "cache lru 4\nbeta\nsync\nbeta\n";
    write(docs / "c.txt", "beta again");
    runRepl(loaded, in, out, saved.string());
    CHECK(out.str().find("added 1, changed 0, removed 0") != string::npos);
    CHECK(out.str().find("2 matching docs") != string::npos);
    CHECK(out.str().find("from cache") == string::npos);

    fs::path page = scratch / "results.html";
    fs::remove(page);
    text = session(e, "html x.txt\nhtml " + page.string() + "\nalpha\nhtml " + page.string() + "\nhtml " +
                          page.string() + "\n");
    CHECK(text.find("Usage: html") != string::npos);
    CHECK(text.find("No results to save") != string::npos);
    CHECK(text.find("already exists") != string::npos);
    std::ifstream saveFile(page);
    string html((std::istreambuf_iterator<char>(saveFile)), std::istreambuf_iterator<char>());
    CHECK(html.find("<mark>alpha</mark>") != string::npos);
    CHECK(escapeHtml("<a href=\"x\">&'") == "&lt;a href=&quot;x&quot;&gt;&amp;&#39;");
    CHECK(resultsToHtml("<script>", {}).find("<script>") == string::npos);

    // The snippet picks the window with both words, not the first single hit.
    vector<string> tokens(60, "filler");
    tokens[2] = "red";
    tokens[40] = "red";
    tokens[43] = "blue";
    vector<Posting> red{{0, {2, 40}}}, blue{{0, {43}}};
    string snippet = makeSnippet(tokens, 0, {&red, &blue}, {"red", "blue"});
    CHECK(snippet.find("[red] filler filler [blue]") != string::npos);
}

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: test_system <scratch folder>\n"; return 2; }
    testStorage(argv[1]);
    testDamage(argv[1]);
    testCaches();
    testCommands(argv[1]);
    return testResult();
}
