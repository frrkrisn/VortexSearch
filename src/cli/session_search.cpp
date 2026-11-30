#include "vortex/cli/session_search.h"

#include <cstdio>

namespace vortex {

using namespace std;

string cacheKey(const string& query, Mode mode, const SearchOptions& o) {
    char settings[160];
    snprintf(settings, sizeof settings, "%d|%d|%d|%d|%d|%.17g|%.17g|%d|", mode == Mode::AND, o.k,
             static_cast<int>(o.strategy), o.snippets, static_cast<int>(o.rank.scorer), o.rank.titleWeight,
             o.rank.proximity, static_cast<int>(o.distance));
    return settings + query;
}

bool CachedSearch::configure(const string& kind, size_t capacity) {
    if (kind == "off") cache.reset();
    else if (kind == "lru" && capacity > 0) cache = make_unique<LruCache<SearchResult>>(capacity);
    else if (kind == "lfu" && capacity > 0) cache = make_unique<LfuCache<SearchResult>>(capacity);
    else return false;
    return true;
}

SearchResult CachedSearch::run(const Engine& engine, const string& query, Mode mode, const SearchOptions& options,
                               bool* fromCache) {
    if (fromCache) *fromCache = false;
    // An explanation describes work actually done, so it is never cached.
    if (!cache || options.explain) return engine.search(query, mode, options);
    string key = cacheKey(query, mode, options);
    if (const SearchResult* found = cache->get(key)) {
        if (fromCache) *fromCache = true;
        return *found;
    }
    SearchResult result = engine.search(query, mode, options);
    cache->put(key, result);
    return result;
}

string CachedSearch::describe() const {
    if (!cache) return "cache off";
    size_t lookups = cache->hits + cache->misses;
    char text[160];
    snprintf(text, sizeof text, "cache %s, %zu of %zu entries, %zu hits, %zu misses, hit rate %.1f%%", cache->name(),
             cache->size(), cache->capacity(), cache->hits, cache->misses,
             lookups ? 100.0 * cache->hits / lookups : 0.0);
    return text;
}

}  // namespace vortex
