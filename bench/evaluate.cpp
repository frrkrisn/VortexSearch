#include "evaluate.h"

#include <cstdio>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "metrics.h"

namespace vortex {

using namespace std;

bool runEvaluation(const Engine& engine, istream& in, ostream& out) {
    set<string> known;
    for (int d = 0; d < engine.documentCount(); d++) known.insert(engine.documentName(d));

    vector<pair<string, map<string, int>>> judged;
    string line;
    for (int number = 1; getline(in, line); number++) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find_first_not_of(" \t") == string::npos || line[0] == '#') continue;
        size_t bar = line.rfind('|');
        map<string, int> grades;
        bool ok = bar != string::npos && bar > 0;
        stringstream items(ok ? line.substr(bar + 1) : "");
        for (string item; ok && items >> item;) {
            size_t colon = item.rfind(':');
            ok = colon != string::npos && colon + 2 == item.size() && item[colon + 1] >= '0' &&
                 item[colon + 1] <= '9' && known.count(item.substr(0, colon)) > 0;
            if (ok) grades[item.substr(0, colon)] = item[colon + 1] - '0';
        }
        if (!ok || grades.empty()) {
            out << "Bad judgment on line " << number << " (format: query | file:grade ...; files must be indexed)\n";
            return false;
        }
        judged.push_back({line.substr(0, bar), grades});
    }
    if (judged.empty()) { out << "No judgments found.\n"; return false; }

    struct Setup { const char* name; RankConfig rank; };
    vector<Setup> setups = {{"bm25", {}},
                            {"bm25+", {Scorer::BM25Plus, 1, 0}},
                            {"tfidf", {Scorer::TfIdf, 1, 0}},
                            {"bm25 title=3", {Scorer::BM25, 3, 0}},
                            {"bm25 proximity=1", {Scorer::BM25, 1, 1}},
                            {"bm25 title=3 prox=1", {Scorer::BM25, 3, 1}}};
    out << judged.size() << " judged queries\nsetup                  NDCG@10      MRR\n";
    for (auto& setup : setups) {
        double ndcg = 0, mrr = 0;
        for (auto& [query, grades] : judged) {
            SearchOptions options;
            options.k = 10;
            options.snippets = false;
            options.rank = setup.rank;
            SearchResult result = engine.search(query, Mode::OR, options);
            if (!result.ran) { out << "Query did not run: " << query << "\n"; return false; }
            vector<int> ranked, all;
            for (auto& hit : result.hits) ranked.push_back(grades.count(hit.name) ? grades.at(hit.name) : 0);
            for (auto& entry : grades) all.push_back(entry.second);
            ndcg += ndcgAtK(ranked, all, 10);
            mrr += reciprocalRank(ranked);
        }
        char row[100];
        snprintf(row, sizeof row, "%-22s %7.4f  %7.4f\n", setup.name, ndcg / judged.size(), mrr / judged.size());
        out << row;
    }
    return true;
}

}  // namespace vortex
