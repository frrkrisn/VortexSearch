#pragma once
// Ranking quality measures. A grade is 0 (not relevant) or higher (more relevant).
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace vortex {

// Discounted cumulative gain of the first k grades: sum of (2^grade - 1) / log2(rank + 1).
inline double dcgAtK(const std::vector<int>& grades, std::size_t k) {
    double sum = 0;
    for (std::size_t i = 0; i < grades.size() && i < k; i++)
        sum += (std::pow(2.0, grades[i]) - 1) / std::log2(static_cast<double>(i) + 2);
    return sum;
}

// DCG of the ranking divided by the best possible DCG. ranked holds the grades of
// the returned documents in order; judged holds every relevant document's grade.
inline double ndcgAtK(const std::vector<int>& ranked, std::vector<int> judged, std::size_t k) {
    std::sort(judged.begin(), judged.end(), std::greater<int>());
    double ideal = dcgAtK(judged, k);
    return ideal > 0 ? dcgAtK(ranked, k) / ideal : 0;
}

// 1 / rank of the first relevant result; 0 if there is none.
inline double reciprocalRank(const std::vector<int>& ranked) {
    for (std::size_t i = 0; i < ranked.size(); i++)
        if (ranked[i] > 0) return 1.0 / static_cast<double>(i + 1);
    return 0;
}

}  // namespace vortex
