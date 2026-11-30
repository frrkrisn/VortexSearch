#pragma once
// Minimal test helpers. CHECK stays active in Release builds, unlike assert.
#include <iostream>

inline int g_checks = 0, g_failures = 0;

#define CHECK(condition)                                                              \
    do {                                                                              \
        g_checks++;                                                                   \
        if (!(condition)) {                                                           \
            g_failures++;                                                             \
            std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " #condition "\n"; \
        }                                                                             \
    } while (0)

inline int testResult() {
    std::cout << g_checks << " checks, " << g_failures << " failed\n";
    return g_failures ? 1 : 0;
}
