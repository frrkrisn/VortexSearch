// Compares LRU and LFU hit rates, and the time saved on real searches.
// Usage: cache_bench <corpus folder>
// The query streams are simulated: popularity follows Zipf's law.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "vortex/cache/query_cache.h"
#include "vortex/cli/session_search.h"

using namespace vortex;

constexpr int DISTINCT = 2000, REQUESTS = 20000;

// Query numbers 0..DISTINCT-1; number r is requested in proportion to 1 / (r + 1).
// "shifting" renames the popular queries halfway; "scans" adds bursts of
// one-off queries.
static std::vector<int> stream(const std::string& kind, unsigned seed) {
    std::mt19937 rng(seed);
    std::vector<double> cumulative(DISTINCT);
    double total = 0;
    for (int r = 0; r < DISTINCT; r++) cumulative[r] = total += 1.0 / (r + 1);
    std::vector<int> out;
    int oneOff = DISTINCT;
    for (int i = 0; i < REQUESTS; i++) {
        double target = rng() / 4294967296.0 * total;
        int rank = (int)(std::upper_bound(cumulative.begin(), cumulative.end(), target) - cumulative.begin());
        rank = std::min(rank, DISTINCT - 1);
        if (kind == "shifting" && i >= REQUESTS / 2) rank = (rank + DISTINCT / 2) % DISTINCT;
        out.push_back(rank);
        if (kind == "scans" && i % 1000 == 999)
            for (int j = 0; j < 200; j++) out.push_back(oneOff++);
    }
    return out;
}

int main(int argc, char** argv) {
    if (argc != 2 || !std::filesystem::is_directory(argv[1])) {
        std::cerr << "Usage: cache_bench <corpus folder>\n";
        return 2;
    }
    std::printf("[hit_rate] stream,capacity,lru_percent,lfu_percent\n");
    for (const char* kind : {"steady", "shifting", "scans"}) {
        std::vector<int> requests = stream(kind, 7);
        for (std::size_t capacity : {20u, 100u, 500u}) {
            LruCache<int> lru(capacity);
            LfuCache<int> lfu(capacity);
            for (int q : requests)
                for (QueryCache<int>* cache : {static_cast<QueryCache<int>*>(&lru), static_cast<QueryCache<int>*>(&lfu)}) {
                    std::string key = std::to_string(q);
                    if (!cache->get(key)) cache->put(key, q);
                }
            std::printf("%s,%zu,%.1f,%.1f\n", kind, (std::size_t)capacity, 100.0 * lru.hits / requests.size(),
                        100.0 * lfu.hits / requests.size());
        }
    }

    Engine engine;
    engine.build(argv[1]);
    // A pool of two-word queries made from indexed words.
    std::vector<std::string> words;
    for (char a = 'a'; a <= 'z'; a++)
        for (auto& found : engine.complete(std::string(1, a), 40)) words.push_back(found.first);
    if (words.empty()) { std::cerr << "No words found.\n"; return 1; }
    std::mt19937 rng(11);
    std::vector<std::string> pool;
    for (int i = 0; i < DISTINCT; i++) pool.push_back(words[rng() % words.size()] + " " + words[rng() % words.size()]);
    std::vector<int> requests = stream("steady", 7);
    requests.resize(5000);

    std::printf("\n[search_time] cache,total_ms,hit_rate_percent\n");
    for (const char* kind : {"off", "lru", "lfu"}) {
        std::vector<double> times;
        std::size_t hits = 0;
        for (int run = 0; run < 3; run++) {
            CachedSearch searcher;
            searcher.configure(kind, 100);
            hits = 0;
            auto start = std::chrono::steady_clock::now();
            for (int q : requests) {
                bool cached = false;
                searcher.run(engine, pool[q], Mode::OR, SearchOptions(), &cached);
                hits += cached;
            }
            times.push_back(
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }
        std::sort(times.begin(), times.end());
        std::printf("%s,%.0f,%.1f\n", kind, times[1], 100.0 * hits / requests.size());
    }
}
