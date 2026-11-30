#pragma once
#include <memory>
#include <string>

#include "vortex/cache/query_cache.h"
#include "vortex/engine/engine.h"

namespace vortex {

// Everything that can change a result, so two different searches never share it.
std::string cacheKey(const std::string& query, Mode mode, const SearchOptions& options);

// Searches through an optional result cache. invalidate() must be called when
// the index changes.
class CachedSearch {
    std::unique_ptr<QueryCache<SearchResult>> cache;

public:
    // kind is "lru", "lfu" or "off". Returns false for anything else.
    bool configure(const std::string& kind, std::size_t capacity);
    SearchResult run(const Engine& engine, const std::string& query, Mode mode, const SearchOptions& options,
                     bool* fromCache = nullptr);
    void invalidate() {
        if (cache) cache->clear();
    }
    std::string describe() const;
};

}  // namespace vortex
