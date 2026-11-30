// Query splitting, ranking, search behaviour and the command loop.
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "test_util.h"
#include "vortex/cli/repl.h"
#include "vortex/ranking/ranker.h"

using namespace vortex;
using std::string;
namespace fs = std::filesystem;

static string run(const Engine& e, const string& commands) {
    std::istringstream in(commands);
    std::ostringstream out;
    runRepl(e, in, out);
    return out.str();
}

static bool contains(const string& text, const string& part) { return text.find(part) != string::npos; }

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: test_engine <scratch folder>\n"; return 2; }

    // BM25: hand-computed score for one term in one of two equal-length docs
    std::vector<Posting> list{{0, {0}}};
    Ranker ranker({4, 4}, {}, 4.0);
    auto top = ranker.topK({}, {0}, {&list}, 5);
    CHECK(top.size() == 1);
    CHECK(std::fabs(top[0].first - std::log(2.0)) < 1e-9);
    CHECK(ranker.topK({}, {0}, {&list}, 0).empty());

    // Engine on a small fixed corpus
    fs::path dir = fs::path(argv[1]) / "engine_corpus";
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "a.txt") << "A stack is last in first out. Data of the structures.";
    std::ofstream(dir / "b.txt") << "Last on first out is not a rule. Data structures and trees.";
    std::ofstream(dir / "c.txt") << "tree tree graph";

    Engine e;
    e.build(dir.string());
    CHECK(e.documentCount() == 3);
    CHECK(e.warnings().empty());

    auto count = [&](const string& q, Mode m = Mode::OR) { return e.search(q, m).matched; };

    // Phrases containing stopwords
    CHECK(count("\"last in first out\"") == 1);
    CHECK(count("\"last on first out\"") == 1);
    CHECK(count("\"last at first out\"") == 0);
    CHECK(count("\"data structures\"") == 1);  // "data of the structures" must not match
    CHECK(count("\"data of the structures\"") == 1);
    CHECK(count("\"a stack\"") == 1);          // leading stopword
    CHECK(count("\"the stack\"") == 0);
    CHECK(count("\"first out is\"") == 1);     // trailing stopword
    CHECK(count("\"graph of\"") == 0);         // runs past the end of the doc
    CHECK(count("\"tree tree\"") == 1);        // repeated word stays significant in phrases

    // Repeated words are scored once
    auto once = e.search("tree", Mode::OR), twice = e.search("tree tree", Mode::OR);
    CHECK(once.hits.size() == 1 && twice.hits.size() == 1);
    CHECK(once.hits[0].score == twice.hits[0].score);

    // AND, OR, exclusion, typo correction, empty queries
    CHECK(count("stack structures", Mode::AND) == 1);
    CHECK(count("stack structures") == 2);
    CHECK(count("structures -stack") == 1);
    CHECK(count("\"first out\" -stack") == 1);
    CHECK(contains(e.search("grpah", Mode::OR).notes.at(0), "using 'graph'"));
    CHECK(!e.search("the of", Mode::OR).ran);
    CHECK(count("zzzzzzzz stack", Mode::AND) == 0);
    SearchOptions noHits;
    noHits.k = 0;
    CHECK(e.search("tree", Mode::OR, noHits).hits.empty());

    // Command loop
    CHECK(contains(run(e, "fuzzy TREE 0\n"), "tree (distance 0, 1 docs)"));
    CHECK(contains(run(e, "fuzzy tree abc\n"), "Usage: fuzzy"));
    CHECK(contains(run(e, "fuzzy tree -1\n"), "Usage: fuzzy"));
    CHECK(contains(run(e, "fuzzy tree 1 2\n"), "Usage: fuzzy"));
    CHECK(contains(run(e, "fuzzy\n"), "Usage: fuzzy"));
    CHECK(contains(run(e, "help\n"), "prefix <p>"));
    CHECK(contains(run(e, "stack\nshow 1\n"), "---- a.txt ----"));
    CHECK(contains(run(e, "stack\nzzzzzzzz\nshow 1\n"), "No result #1"));
    CHECK(contains(run(e, "stack\n\"open\nshow 1\n"), "No result #1"));
    CHECK(contains(run(e, "show abc\n"), "Usage: show"));
    CHECK(contains(run(e, "and \"first out\"\n"), "2 matching docs"));

    // Empty corpus
    fs::path empty = fs::path(argv[1]) / "empty_corpus";
    fs::create_directories(empty);
    Engine none;
    none.build(empty.string());
    CHECK(none.documentCount() == 0);
    CHECK(none.search("anything", Mode::OR).hits.empty());

    return testResult();
}
