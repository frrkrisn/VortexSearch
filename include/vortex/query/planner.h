#pragma once
#include <cstddef>
#include <string>

namespace vortex {

// How AND lists are ordered and intersected.
enum class Strategy {
    Written,   // order as typed, two-pointer merge (the unoptimised baseline)
    Merge,     // smallest estimate first, two-pointer merge
    Gallop,    // smallest estimate first, galloping search
    Adaptive,  // smallest estimate first, algorithm chosen from the size ratio
    Skip,      // smallest estimate first, merge with skip pointers
};

enum class Intersection { Merge, Gallop, Skip };

// Adaptive gallops once the longer list is this many times the shorter one.
// bench/intersect_bench.cpp measures the break-even point; see the Phase 2 report.
constexpr std::size_t GALLOP_RATIO = 8;

Intersection chooseIntersection(std::size_t a, std::size_t b, Strategy strategy);

const char* strategyName(Strategy strategy);
bool parseStrategy(const std::string& name, Strategy& out);

}  // namespace vortex
