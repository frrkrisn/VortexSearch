// Times merge against galloping intersection at different list-size ratios.
// Used to choose GALLOP_RATIO. Output is CSV.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <set>
#include <vector>

#include "vortex/index/postings_ops.h"

using Intersect = std::vector<int> (*)(const std::vector<int>&, const std::vector<int>&, long long*);

static std::mt19937 rng(2024);

static std::vector<int> randomList(std::size_t size, int universe) {
    std::set<int> values;
    while (values.size() < size) values.insert((int)(rng() % universe));
    return {values.begin(), values.end()};
}

int main() {
    constexpr int UNIVERSE = 400000, PAIRS = 20, ROUNDS = 15;
    constexpr std::size_t LARGE = 100000;
    std::printf("ratio,small,large,merge_us,gallop_us,skip_us,merge_comparisons,gallop_comparisons,skip_comparisons\n");
    std::size_t sink = 0;
    for (int ratio : {1, 2, 4, 6, 8, 12, 16, 24, 32, 64, 128, 256, 1024}) {
        std::vector<std::pair<std::vector<int>, std::vector<int>>> pairs;
        for (int i = 0; i < PAIRS; i++)
            pairs.push_back({randomList(LARGE / ratio, UNIVERSE), randomList(LARGE, UNIVERSE)});
        double micros[3];
        long long comparisons[3];
        Intersect methods[3] = {vortex::intersect, vortex::gallopIntersect, vortex::skipIntersect};
        std::vector<double> times[3];
        for (int round = 0; round < ROUNDS; round++)
            for (int i = 0; i < 3; i++) {
                int m = (i + round) % 3;
                auto start = std::chrono::steady_clock::now();
                for (auto& p : pairs) sink += methods[m](p.first, p.second, nullptr).size();
                times[m].push_back(std::chrono::duration<double, std::micro>(
                                       std::chrono::steady_clock::now() - start).count() / PAIRS);
            }
        for (int m = 0; m < 3; m++) {
            std::sort(times[m].begin(), times[m].end());
            micros[m] = times[m][ROUNDS / 2];  // median
            comparisons[m] = 0;
            for (auto& p : pairs) methods[m](p.first, p.second, &comparisons[m]);
            comparisons[m] /= PAIRS;
        }
        std::printf("%d,%zu,%zu,%.1f,%.1f,%.1f,%lld,%lld,%lld\n", ratio, LARGE / ratio, LARGE, micros[0], micros[1],
                    micros[2], comparisons[0], comparisons[1], comparisons[2]);
    }
    std::fprintf(stderr, "checksum %zu\n", sink);
}
