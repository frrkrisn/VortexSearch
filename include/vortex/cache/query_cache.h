#pragma once
#include <cstddef>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

namespace vortex {

// A fixed-capacity map from a query key to a value, with hit statistics.
// get() returns null on a miss; the pointer is valid until the next put or clear.
template <class V>
class QueryCache {
protected:
    std::size_t limit;

public:
    std::size_t hits = 0, misses = 0;

    explicit QueryCache(std::size_t capacity) : limit(capacity) {}
    virtual ~QueryCache() = default;
    virtual const V* get(const std::string& key) = 0;
    virtual void put(const std::string& key, V value) = 0;
    virtual void clear() = 0;
    virtual std::size_t size() const = 0;
    virtual const char* name() const = 0;
    std::size_t capacity() const { return limit; }
};

// Least Recently Used: a doubly linked list in order of use, plus a hash map from
// key to list node. get and put are O(1) on average.
template <class V>
class LruCache : public QueryCache<V> {
    using Items = std::list<std::pair<std::string, V>>;
    Items items;  // front = used most recently
    std::unordered_map<std::string, typename Items::iterator> where;

public:
    using QueryCache<V>::QueryCache;
    const V* get(const std::string& key) override {
        auto found = where.find(key);
        if (found == where.end()) {
            this->misses++;
            return nullptr;
        }
        this->hits++;
        items.splice(items.begin(), items, found->second);
        return &found->second->second;
    }
    void put(const std::string& key, V value) override {
        if (this->limit == 0) return;
        auto found = where.find(key);
        if (found != where.end()) {
            found->second->second = std::move(value);
            items.splice(items.begin(), items, found->second);
            return;
        }
        if (items.size() == this->limit) {
            where.erase(items.back().first);
            items.pop_back();
        }
        items.emplace_front(key, std::move(value));
        where[key] = items.begin();
    }
    void clear() override {
        items.clear();
        where.clear();
    }
    std::size_t size() const override { return items.size(); }
    const char* name() const override { return "lru"; }
};

// Least Frequently Used: one list per use count, so no heap is needed and get
// and put are O(1) on average. Among equally used keys the least recent leaves.
template <class V>
class LfuCache : public QueryCache<V> {
    struct Entry {
        V value;
        std::size_t uses;
        std::list<std::string>::iterator at;
    };
    std::unordered_map<std::string, Entry> entries;
    std::unordered_map<std::size_t, std::list<std::string>> byUses;  // front = most recent
    std::size_t lowest = 0;                                          // smallest use count present

    void touch(const std::string& key, Entry& e) {
        auto& old = byUses[e.uses];
        old.erase(e.at);
        if (old.empty()) {
            byUses.erase(e.uses);
            if (lowest == e.uses) lowest++;
        }
        e.uses++;
        byUses[e.uses].push_front(key);
        e.at = byUses[e.uses].begin();
    }

public:
    using QueryCache<V>::QueryCache;
    const V* get(const std::string& key) override {
        auto found = entries.find(key);
        if (found == entries.end()) {
            this->misses++;
            return nullptr;
        }
        this->hits++;
        touch(key, found->second);
        return &found->second.value;
    }
    void put(const std::string& key, V value) override {
        if (this->limit == 0) return;
        auto found = entries.find(key);
        if (found != entries.end()) {
            found->second.value = std::move(value);
            touch(key, found->second);
            return;
        }
        if (entries.size() == this->limit) {
            auto& victims = byUses[lowest];
            entries.erase(victims.back());
            victims.pop_back();
            if (victims.empty()) byUses.erase(lowest);
        }
        byUses[1].push_front(key);
        entries.emplace(key, Entry{std::move(value), 1, byUses[1].begin()});
        lowest = 1;
    }
    void clear() override {
        entries.clear();
        byUses.clear();
        lowest = 0;
    }
    std::size_t size() const override { return entries.size(); }
    const char* name() const override { return "lfu"; }
};

}  // namespace vortex
