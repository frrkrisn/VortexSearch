// Measures the Phase 3 data structures on the words of a corpus.
// Usage: feature_bench <corpus folder>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "vortex/dict/tst.h"
#include "vortex/fuzzy/bk_tree.h"
#include "vortex/fuzzy/edit_distance.h"
#include "vortex/index/compressed_list.h"
#include "vortex/index/postings_ops.h"
#include "vortex/text/tokenizer.h"

using namespace vortex;
using std::string;
using std::vector;
namespace fs = std::filesystem;

static std::mt19937 rng(99);
static long long sink = 0;  // printed at the end so work is not optimised away

// Median of several timed runs, in milliseconds.
static double timeMs(const std::function<void()>& work, int runs = 7) {
    vector<double> times;
    for (int i = 0; i < runs; i++) {
        auto start = std::chrono::steady_clock::now();
        work();
        times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    std::sort(times.begin(), times.end());
    return times[runs / 2];
}

int main(int argc, char** argv) {
    if (argc != 2 || !fs::is_directory(argv[1])) {
        std::cerr << "Usage: feature_bench <corpus folder>\n";
        return 2;
    }
    vector<fs::path> files;
    for (auto& entry : fs::recursive_directory_iterator(argv[1]))
        if (entry.is_regular_file() && entry.path().extension() == ".txt") files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    vector<string> tokens;
    std::map<string, vector<int>> postings;
    for (size_t d = 0; d < files.size(); d++) {
        std::ifstream in(files[d], std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        for (auto& t : tokenize(text.str())) {
            if (isStopword(t)) continue;
            vector<int>& docs = postings[t];
            if (docs.empty() || docs.back() != (int)d) docs.push_back((int)d);
            tokens.push_back(std::move(t));
        }
    }
    vector<string> words;  // in order of first appearance, as the engine inserts them
    {
        std::map<string, bool> seen;
        for (auto& t : tokens)
            if (!seen[t]) { seen[t] = true; words.push_back(t); }
    }
    if (words.empty()) { std::cerr << "No words found.\n"; return 1; }
    std::printf("documents,%zu\nwords,%zu\nunique,%zu\n", files.size(), tokens.size(), words.size());

    // 1. Node pool: building the TST from every token.
    std::printf("\n[tst_build] nodes_per_block,median_ms\n");
    for (size_t block : {1u, 1024u}) {
        double ms = timeMs([&] {
            TST tree(block);
            bool isNew;
            for (auto& t : tokens) sink += (long long)tree.getOrCreate(t, isNew).size();
        });
        std::printf("%zu,%.1f\n", (size_t)block, ms);
    }

    // 2. Fuzzy search: misspelt queries made by changing one letter of a real word.
    vector<string> queries;
    for (int i = 0; i < 200; i++) {
        string q = words[rng() % words.size()];
        q[rng() % q.size()] = static_cast<char>('a' + rng() % 26);
        queries.push_back(q);
    }
    BKTree plainTree(Metric::Levenshtein), swapTree(Metric::Damerau);
    for (auto& w : words) { plainTree.insert(w); swapTree.insert(w); }
    std::printf("\n[fuzzy] method,k,us_per_query,visited_per_query,distances_per_query\n");
    for (int k : {1, 2}) {
        double scan = timeMs([&] {
            for (auto& q : queries)
                for (auto& w : words) sink += editDistance(q, w) <= k;
        }, 3);
        std::printf("linear_scan,%d,%.1f,%zu,%zu\n", k, scan * 1000 / queries.size(), words.size(), words.size());
        struct Row { const char* name; const BKTree* tree; Kernel kernel; };
        for (const Row& row : {Row{"bk_plain", &plainTree, Kernel::Plain}, Row{"bk_cutoff", &plainTree, Kernel::Bounded},
                               Row{"bk_myers", &plainTree, Kernel::Myers}, Row{"bk_qgram", &plainTree, Kernel::QGram},
                               Row{"damerau_plain", &swapTree, Kernel::Plain},
                               Row{"damerau_qgram", &swapTree, Kernel::QGram}}) {
            long long visited = 0, computed = 0;
            double ms = timeMs([&] {
                visited = computed = 0;
                for (auto& q : queries) {
                    FuzzyStats stats;
                    sink += (long long)row.tree->query(q, k, stats, row.kernel).size();
                    visited += stats.visited;
                    computed += stats.computed;
                }
            });
            std::printf("%s,%d,%.1f,%lld,%lld\n", row.name, k, ms * 1000 / queries.size(),
                        visited / (long long)queries.size(), computed / (long long)queries.size());
        }
    }

    // 3. One distance computation by word length (random pairs, limit 2).
    std::printf("\n[distance] length,dp_ns,cutoff_ns,myers_ns\n");
    for (int length : {6, 12, 24, 48, 64}) {
        vector<std::pair<string, string>> pairs;
        for (int i = 0; i < 3000; i++) {
            string a(length, 'a'), b(length, 'a');
            for (char& c : a) c = static_cast<char>('a' + rng() % 8);
            for (char& c : b) c = static_cast<char>('a' + rng() % 8);
            pairs.push_back({a, b});
        }
        double dp = timeMs([&] { for (auto& p : pairs) sink += editDistance(p.first, p.second); });
        double cut = timeMs([&] { for (auto& p : pairs) sink += boundedDistance(p.first, p.second, 2); });
        double myers = timeMs([&] { for (auto& p : pairs) sink += MyersPattern(p.first).distance(p.second); });
        double scale = 1e6 / pairs.size();
        std::printf("%d,%.0f,%.0f,%.0f\n", length, dp * scale, cut * scale, myers * scale);
    }

    // 4. Autocomplete: pruned search against collecting and sorting every completion.
    TST dictionary;
    bool isNew;
    for (auto& w : words) dictionary.getOrCreate(w, isNew);
    for (auto& w : words) dictionary.setWeight(w, (long long)postings[w].size());
    vector<string> prefixes;
    for (int i = 0; i < 300; i++) {
        const string& w = words[rng() % words.size()];
        prefixes.push_back(w.substr(0, 1 + rng() % 3));
    }
    std::printf("\n[autocomplete] method,us_per_query,nodes_per_query\n");
    long long visitedNodes = 0;
    double pruned = timeMs([&] {
        visitedNodes = 0;
        for (auto& p : prefixes) {
            int visited = 0;
            sink += (long long)dictionary.topByWeight(p, 10, &visited).size();
            visitedNodes += visited;
        }
    });
    double full = timeMs([&] {
        for (auto& p : prefixes) {
            vector<std::pair<long long, string>> all;
            for (auto& w : dictionary.prefix(p, (size_t)-1)) all.push_back({-(long long)postings[w].size(), w});
            std::sort(all.begin(), all.end());
            sink += (long long)std::min<size_t>(10, all.size());
        }
    });
    std::printf("pruned_top10,%.1f,%lld\ncollect_and_sort,%.1f,\n", pruned * 1000 / prefixes.size(),
                visitedNodes / (long long)prefixes.size(), full * 1000 / prefixes.size());

    // 5. Compressed docID lists: size and speed.
    vector<const vector<int>*> lists;
    for (auto& entry : postings) lists.push_back(&entry.second);
    vector<CompressedList> packed;
    size_t rawBytes = 0, packedBytes = 0;
    for (auto* list : lists) {
        packed.emplace_back(*list);
        rawBytes += list->size() * sizeof(int);
        packedBytes += packed.back().memoryBytes();
    }
    std::printf("\n[compression] raw_bytes,compressed_bytes\n%zu,%zu\n", rawBytes, packedBytes);
    vector<size_t> bySize(lists.size());
    for (size_t i = 0; i < bySize.size(); i++) bySize[i] = i;
    std::sort(bySize.begin(), bySize.end(), [&](size_t a, size_t b) { return lists[a]->size() > lists[b]->size(); });
    std::printf("[compressed_intersect] other_list,raw_adaptive_us,compressed_us\n");
    size_t large = bySize[0];
    for (size_t rank : {(size_t)1, std::min<size_t>(100, bySize.size() - 1), std::min<size_t>(2000, bySize.size() - 1)}) {
        const vector<int>& other = *lists[bySize[rank]];
        double raw = timeMs([&] {
            for (int i = 0; i < 200; i++) {
                bool gallop = lists[large]->size() / std::max<size_t>(1, other.size()) >= 8;
                sink += (long long)(gallop ? gallopIntersect(other, *lists[large]) : intersect(other, *lists[large])).size();
            }
        });
        double compressed = timeMs([&] {
            for (int i = 0; i < 200; i++) sink += (long long)packed[large].intersect(other).size();
        });
        std::printf("%zu_with_%zu,%.2f,%.2f\n", other.size(), lists[large]->size(), raw * 5, compressed * 5);
    }
    std::fprintf(stderr, "checksum %lld\n", sink);
}
