#include "benchmark.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>

namespace vortex {

using namespace std;

vector<BenchQuery> loadQueries(istream& in) {
    vector<BenchQuery> queries;
    string line, category = "general";
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find_first_not_of(" \t") == string::npos) continue;
        if (line[0] == '#') {
            size_t start = line.find_first_not_of("# \t");
            if (start != string::npos) category = line.substr(start);
            continue;
        }
        BenchQuery q{category, line, Mode::OR};
        if (line.rfind("and ", 0) == 0) q = {category, line.substr(4), Mode::AND};
        queries.push_back(q);
    }
    return queries;
}

long long percentile(vector<long long> sample, double p) {
    sort(sample.begin(), sample.end());
    size_t rank = (size_t)ceil(p / 100.0 * sample.size());
    return sample[min(sample.size() - 1, rank == 0 ? 0 : rank - 1)];
}

namespace {

string microseconds(long long nanos) {
    char text[32];
    snprintf(text, sizeof text, "%.1f", nanos / 1000.0);
    return text;
}

string csvField(const string& s) {
    string out = "\"";
    for (char c : s) out += c == '"' ? string("\"\"") : string(1, c);
    return out + "\"";
}

struct Samples {
    vector<long long> total, matching;
    long long comparisons = 0;
    int matched = 0;
};

}  // namespace

bool runBenchmark(const Engine& engine, const vector<BenchQuery>& queries, const BenchOptions& options,
                  ostream& out) {
    size_t configs = options.strategies.size();
    if (queries.empty() || configs == 0 || options.repeats < 1) {
        out << "Nothing to run.\n";
        return false;
    }
    vector<vector<Samples>> data(queries.size(), vector<Samples>(configs));

    for (size_t q = 0; q < queries.size(); q++) {
        // Round -1 warms the caches, checks the query and compares the results.
        vector<pair<int, double>> reference;
        int referenceMatched = 0;
        for (int round = -1; round < options.repeats; round++) {
            for (size_t i = 0; i < configs; i++) {
                size_t c = (i + (size_t)(round + 1)) % configs;  // rotate to spread order effects
                SearchOptions search;
                search.strategy = options.strategies[c];
                search.snippets = false;
                auto start = chrono::steady_clock::now();
                SearchResult r = engine.search(queries[q].text, queries[q].mode, search);
                auto nanos = chrono::duration_cast<chrono::nanoseconds>(chrono::steady_clock::now() - start).count();
                if (!r.ran) {
                    out << "Query did not run: " << queries[q].text << "\n";
                    for (auto& note : r.notes) out << "  " << note << "\n";
                    return false;
                }
                if (round < 0) {
                    vector<pair<int, double>> hits;
                    for (auto& h : r.hits) hits.push_back({h.docID, h.score});
                    if (i == 0) { reference = hits; referenceMatched = r.matched; }
                    else if (hits != reference || r.matched != referenceMatched) {
                        out << "Strategies disagree on: " << queries[q].text << "\n";
                        return false;
                    }
                    continue;
                }
                Samples& s = data[q][c];
                s.total.push_back(nanos);
                s.matching.push_back(r.matchNanos);
                s.comparisons = r.comparisons;
                s.matched = r.matched;
            }
        }
    }

    out << queries.size() << " queries x " << options.repeats << " repeats, snippets off, times in microseconds\n";
    out << "strategy    total p50      p95      max   match p50      p95      max   comparisons/pass\n";
    for (size_t c = 0; c < configs; c++) {
        vector<long long> total, matching;
        long long comparisons = 0;
        for (auto& perQuery : data) {
            total.insert(total.end(), perQuery[c].total.begin(), perQuery[c].total.end());
            matching.insert(matching.end(), perQuery[c].matching.begin(), perQuery[c].matching.end());
            comparisons += perQuery[c].comparisons;
        }
        char row[200];
        snprintf(row, sizeof row, "%-10s %10s %8s %8s %11s %8s %8s %18lld\n", strategyName(options.strategies[c]),
                 microseconds(percentile(total, 50)).c_str(), microseconds(percentile(total, 95)).c_str(),
                 microseconds(percentile(total, 100)).c_str(), microseconds(percentile(matching, 50)).c_str(),
                 microseconds(percentile(matching, 95)).c_str(), microseconds(percentile(matching, 100)).c_str(),
                 comparisons);
        out << row;
    }

    if (options.csvPath.empty()) return true;
    ofstream csv(options.csvPath);
    csv << "category,query,mode,strategy,matched,comparisons,total_p50_us,total_p95_us,total_max_us,"
           "match_p50_us,match_p95_us,match_max_us\n";
    for (size_t q = 0; q < queries.size(); q++)
        for (size_t c = 0; c < configs; c++) {
            const Samples& s = data[q][c];
            csv << csvField(queries[q].category) << "," << csvField(queries[q].text) << ","
                << (queries[q].mode == Mode::AND ? "and" : "or") << "," << strategyName(options.strategies[c]) << ","
                << s.matched << "," << s.comparisons;
            for (const auto* sample : {&s.total, &s.matching})
                for (double p : {50.0, 95.0, 100.0}) csv << "," << microseconds(percentile(*sample, p));
            csv << "\n";
        }
    csv.close();
    if (!csv) {
        out << "Could not write " << options.csvPath << "\n";
        return false;
    }
    out << "CSV written to " << options.csvPath << "\n";
    return true;
}

}  // namespace vortex
