#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vortex {

// A sorted docID list stored as gaps between neighbours, each written as a
// variable-length integer (7 bits per byte). The list is cut into blocks; a skip
// table keeps each block's first docID and byte offset, so a search can jump to
// one block and decode only that block.
class CompressedList {
    struct Block {
        int first;
        std::uint32_t offset;
    };
    std::vector<std::uint8_t> bytes;
    std::vector<Block> blocks;
    std::size_t count = 0;

    void decodeBlock(std::size_t index, std::vector<int>& out) const;

public:
    static constexpr std::size_t BLOCK = 128;

    explicit CompressedList(const std::vector<int>& sortedDocs);
    std::size_t size() const { return count; }
    std::size_t memoryBytes() const { return bytes.size() + blocks.size() * sizeof(Block); }
    std::vector<int> decode() const;
    // The values of a sorted list that are also stored here.
    std::vector<int> intersect(const std::vector<int>& other) const;
};

}  // namespace vortex
