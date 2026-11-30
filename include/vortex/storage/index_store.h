#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "vortex/storage/binary_io.h"
#include "vortex/storage/snapshot.h"

namespace vortex {

struct SyncReport {
    int added = 0, changed = 0, removed = 0;
    bool compacted = false;
    std::vector<std::string> warnings;
};

struct StoreInfo {
    std::string folder;
    std::size_t segments = 0;
    std::size_t documents = 0;
    std::uintmax_t bytes = 0;  // all index files
};

// A saved index: a manifest naming immutable segment files (oldest first) and a
// saved BK-Tree. Changes add a segment; compaction merges all of them into one.
// The manifest is replaced last, so an interrupted write leaves the old index.
// Only one process may change an index at a time.
class IndexStore {
    std::filesystem::path directory;

public:
    static constexpr std::size_t MAX_SEGMENTS = 4;  // more than this triggers compaction

    explicit IndexStore(std::filesystem::path dir) : directory(std::move(dir)) {}

    // Indexes a folder into a new index. The directory must be new or empty.
    SyncReport create(const std::string& folder);
    // Stores files added or changed since the last sync, and notes deletions.
    // A change is a different file size or modification time.
    SyncReport sync();
    void compact();
    Snapshot load() const;
    StoreInfo info() const;
};

}  // namespace vortex
