#include "vortex/cli/repl.h"

#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "vortex/cli/session_search.h"
#include "vortex/output/html_writer.h"
#include "vortex/storage/index_store.h"
#include "vortex/text/tokenizer.h"

namespace vortex {

using namespace std;

void printStats(const Engine& e, ostream& out) {
    out << "Documents: " << e.documentCount() << "\n"
        << "Unique terms: " << e.termCount() << "\n"
        << "TST nodes: " << e.dictionaryNodes() << "\n"
        << "Avg doc length: " << e.averageLength() << " words\n";
}

void printCommands(ostream& out) {
    out << "\nCommands:\n"
           "  <query>          ranked search; spaces mean OR\n"
           "  search <query>   same, for queries that start with a command word\n"
           "  and <query>      spaces mean AND\n"
           "    operators      AND  OR  NOT  ( )  -word  \"a phrase\"\n"
           "    wildcards      word*  *word\n"
           "    filters        size>1kb  size:500b..2kb  year:2023..2025\n"
           "  explain <query>  show the parse, plan steps and score parts\n"
           "  prefix <p>       autocomplete, most widespread words first\n"
           "  show <n>         print result #n of the last search\n"
           "  html <file>      save the last results as a new .html file\n"
           "  fuzzy <w> [k]    top 10 words within k edits (default 2)\n"
           "  set <name> <v>   scorer, title, proximity or distance; settings shows them\n"
           "  cache lru|lfu <size>, cache off, cache stats\n"
           "  history          past commands; !n or !! runs one again\n"
           "  sync             update a saved index after files change\n"
           "  stats | help | quit\n";
}

namespace {

constexpr size_t HISTORY_SIZE = 100;

struct Session {
    const Engine* engine;
    unique_ptr<Engine> reloaded;  // replaces the first engine after a sync
    string indexDirectory;
    ostream& out;

    SearchOptions options;  // changed with `set`
    CachedSearch searcher;
    vector<Hit> last;  // results of the last search, for `show` and `html`
    string lastQuery;

    deque<string> history;  // ring buffer of the latest commands
    size_t dropped = 0;     // entries that have left it, so numbers stay stable
};

// Whole non-negative number of at most 6 digits, or -1.
int parseNumber(const string& s) {
    if (s.empty() || s.size() > 6 || s.find_first_not_of("0123456789") != string::npos) return -1;
    return stoi(s);
}

vector<string> words(const string& s) {
    stringstream ss(s);
    vector<string> out;
    for (string w; ss >> w;) out.push_back(w);
    return out;
}

void runSearch(Session& s, const string& query, Mode mode, bool explain) {
    s.last.clear();  // 'show' must never open a result from an earlier search
    s.lastQuery = query;
    SearchOptions options = s.options;
    options.explain = explain;
    bool cached = false;
    SearchResult r = s.searcher.run(*s.engine, query, mode, options, &cached);
    for (auto& text : r.explanation) s.out << "  " << text << "\n";
    for (auto& note : r.notes) s.out << "  " << note << "\n";
    if (!r.ran) return;
    s.out << "  " << r.matched << " matching docs, top " << r.hits.size() << " (";
    if (cached) s.out << "from cache)\n";
    else s.out << r.micros << " us)\n";
    s.last = r.hits;
    for (size_t i = 0; i < r.hits.size(); i++) {
        char score[64];
        snprintf(score, sizeof score, "%.4f", r.hits[i].score);
        string name = r.hits[i].name;
        if (name.size() < 28) name.resize(28, ' ');
        s.out << "  " << i + 1 << ". " << name << " score=" << score << "\n"
              << "     " << r.hits[i].snippet << "\n";
    }
}

// "and ..." selects AND mode; used by both search and explain.
void runModed(Session& s, const string& rest, bool explain) {
    stringstream args(rest);
    string first, remainder;
    args >> first;
    getline(args, remainder);
    bool all = first == "and";
    runSearch(s, all ? remainder : rest, all ? Mode::AND : Mode::OR, explain);
}

void showCommand(Session& s, const string& rest) {
    auto args = words(rest);
    int n = args.size() == 1 ? parseNumber(args[0]) : -1;
    if (n < 0) { s.out << "  Usage: show <n>\n"; return; }
    if (n < 1 || n > (int)s.last.size()) { s.out << "  No result #" << n << " from last search.\n"; return; }
    int d = s.last[n - 1].docID;
    s.out << "  ---- " << s.engine->documentName(d) << " ----\n";
    ifstream in(s.engine->documentPath(d));
    if (!in) { s.out << "  Could not open the file.\n"; return; }
    for (string line; getline(in, line);) s.out << "  " << line << "\n";
}

void htmlCommand(Session& s, const string& rest) {
    size_t from = rest.find_first_not_of(" \t"), to = rest.find_last_not_of(" \t\r");
    string path = from == string::npos ? "" : rest.substr(from, to - from + 1);
    if (path.size() < 6 || path.compare(path.size() - 5, 5, ".html") != 0) {
        s.out << "  Usage: html <file.html>\n";
    } else if (s.last.empty()) {
        s.out << "  No results to save.\n";
    } else if (filesystem::exists(path)) {
        s.out << "  That file already exists; choose a new name.\n";
    } else {
        ofstream file(path, ios::binary);
        file << resultsToHtml(s.lastQuery, s.last);
        file.close();
        if (file) s.out << "  Saved " << s.last.size() << " results to " << path << "\n";
        else s.out << "  Could not write the file.\n";
    }
}

void prefixCommand(Session& s, const string& rest) {
    auto tokens = tokenize(rest);
    auto found = s.engine->complete(tokens.empty() ? "" : tokens[0]);
    if (found.empty()) s.out << "  (no completions)\n";
    for (auto& [w, documents] : found) s.out << "  " << w << " (" << documents << " docs)\n";
}

void fuzzyCommand(Session& s, const string& rest) {
    auto args = words(rest);
    auto tokens = tokenize(args.empty() ? "" : args[0]);  // same normalisation as indexing
    int k = args.size() < 2 ? 2 : parseNumber(args[1]);
    if (tokens.size() != 1 || k < 0 || args.size() > 2) {
        s.out << "  Usage: fuzzy <word> [k]   (k is a whole number, 0 or more)\n";
        return;
    }
    FuzzyStats stats;
    size_t total = 0;
    auto found = s.engine->suggest(tokens[0], k, 10, stats, s.options.distance, &total);
    s.out << "  checked " << stats.visited << " BK-Tree nodes\n";
    if (found.empty()) s.out << "  (no matches)\n";
    for (auto& f : found) s.out << "  " << f.word << " (distance " << f.distance << ", " << f.documents << " docs)\n";
    if (total > found.size()) s.out << "  ... " << total - found.size() << " more\n";
}

void printSettings(Session& s) {
    const SearchOptions& o = s.options;
    s.out << "  scorer " << scorerName(o.rank.scorer) << ", title " << o.rank.titleWeight << ", proximity "
          << o.rank.proximity << ", distance " << (o.distance == Metric::Damerau ? "damerau" : "levenshtein") << "\n";
}

// A plain decimal number such as 2 or 0.5, within [low, high].
bool parseDecimal(const string& s, double low, double high, double& out) {
    if (s.empty() || s.size() > 6 || s.find_first_not_of("0123456789.") != string::npos ||
        s.find('.') != s.rfind('.') || s == ".")
        return false;
    double value = stod(s);
    if (value < low || value > high) return false;
    out = value;
    return true;
}

void setCommand(Session& s, const string& rest) {
    auto args = words(rest);
    bool ok = args.size() == 2;
    if (ok) {
        const string &name = args[0], &value = args[1];
        if (name == "scorer") ok = parseScorer(value, s.options.rank.scorer);
        else if (name == "title") ok = parseDecimal(value, 1, 100, s.options.rank.titleWeight);
        else if (name == "proximity") ok = parseDecimal(value, 0, 100, s.options.rank.proximity);
        else if (name == "distance" && (value == "levenshtein" || value == "damerau"))
            s.options.distance = value == "damerau" ? Metric::Damerau : Metric::Levenshtein;
        else ok = false;
    }
    if (ok) printSettings(s);
    else s.out << "  Usage: set scorer bm25|bm25+|tfidf, set title 1..100, set proximity 0..100,\n"
                  "         set distance levenshtein|damerau\n";
}

void cacheCommand(Session& s, const string& rest) {
    auto args = words(rest);
    bool ok = false;
    if (args.size() == 1 && args[0] == "stats") ok = true;
    else if (args.size() == 1 && args[0] == "off") ok = s.searcher.configure("off", 0);
    else if (args.size() == 2) {
        int size = parseNumber(args[1]);
        ok = size > 0 && size <= 100000 && s.searcher.configure(args[0], (size_t)size);
    }
    if (ok) s.out << "  " << s.searcher.describe() << "\n";
    else s.out << "  Usage: cache lru|lfu <size 1..100000>, cache off, cache stats\n";
}

void historyCommand(Session& s, const string&) {
    for (size_t i = 0; i < s.history.size(); i++) s.out << "  " << s.dropped + i + 1 << "  " << s.history[i] << "\n";
}

void syncCommand(Session& s, const string&) {
    if (s.indexDirectory.empty()) {
        s.out << "  sync needs a saved index: start with vortex --index <folder>\n";
        return;
    }
    try {
        IndexStore store(s.indexDirectory);
        SyncReport report = store.sync();
        auto fresh = make_unique<Engine>();
        fresh->load(store.load());
        s.reloaded = move(fresh);
        s.engine = s.reloaded.get();
        s.last.clear();
        s.searcher.invalidate();  // cached results belong to the old index
        for (auto& warning : report.warnings) s.out << "  Warning: " << warning << "\n";
        s.out << "  added " << report.added << ", changed " << report.changed << ", removed " << report.removed
              << (report.compacted ? ", segments compacted" : "") << "\n";
    } catch (const exception& error) {
        s.out << "  Sync failed: " << error.what() << "\n";
    }
}

using Handler = void (*)(Session&, const string&);

// The command table. Anything not listed here is a search query.
const map<string, Handler> COMMANDS = {
    {"stats", [](Session& s, const string&) { printStats(*s.engine, s.out); }},
    {"help", [](Session& s, const string&) { printCommands(s.out); }},
    {"search", [](Session& s, const string& rest) { runModed(s, rest, false); }},
    {"and", [](Session& s, const string& rest) { runSearch(s, rest, Mode::AND, false); }},
    {"explain", [](Session& s, const string& rest) { runModed(s, rest, true); }},
    {"prefix", prefixCommand},
    {"fuzzy", fuzzyCommand},
    {"show", showCommand},
    {"html", htmlCommand},
    {"set", setCommand},
    {"settings", [](Session& s, const string&) { printSettings(s); }},
    {"cache", cacheCommand},
    {"history", historyCommand},
    {"sync", syncCommand},
};

// Expands !! and !n from the history. Returns false if there is no such entry.
bool expandHistory(const Session& s, string& line) {
    if (line.empty() || line[0] != '!') return true;
    if (line == "!!") {
        if (s.history.empty()) return false;
        line = s.history.back();
        return true;
    }
    int n = parseNumber(line.substr(1));
    if (n < 1 || (size_t)n <= s.dropped || (size_t)n > s.dropped + s.history.size()) return false;
    line = s.history[n - s.dropped - 1];
    return true;
}

}  // namespace

void runRepl(const Engine& engine, istream& in, ostream& out, const string& indexDirectory) {
    Session s{&engine, nullptr, indexDirectory, out, {}, {}, {}, {}, {}, 0};
    string line;
    while (true) {
        out << "\n> " << flush;
        if (!getline(in, line)) break;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!expandHistory(s, line)) {
            out << "  No such history entry.\n";
            continue;
        }
        stringstream ss(line);
        string command;
        ss >> command;
        if (command.empty()) continue;
        string rest;
        getline(ss, rest);
        if (command == "quit" || command == "exit") break;

        if (command != "history") {
            s.history.push_back(line);
            if (s.history.size() > HISTORY_SIZE) {
                s.history.pop_front();
                s.dropped++;
            }
        }
        auto found = COMMANDS.find(command);
        if (found != COMMANDS.end()) found->second(s, rest);
        else runSearch(s, line, Mode::OR, false);
    }
}

}  // namespace vortex
