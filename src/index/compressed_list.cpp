#include "vortex/index/compressed_list.h"

#include <algorithm>

namespace vortex {

using namespace std;

CompressedList::CompressedList(const vector<int>& docs) : count(docs.size()) {
    for (size_t i = 0; i < docs.size(); i++) {
        if (i % BLOCK == 0) {
            blocks.push_back({docs[i], (uint32_t)bytes.size()});  // stored in the skip table
            continue;
        }
        uint32_t gap = (uint32_t)(docs[i] - docs[i - 1]);
        while (gap >= 128) {
            bytes.push_back((uint8_t)(gap | 128));  // high bit: more bytes follow
            gap >>= 7;
        }
        bytes.push_back((uint8_t)gap);
    }
    bytes.shrink_to_fit();
    blocks.shrink_to_fit();
}

void CompressedList::decodeBlock(size_t index, vector<int>& out) const {
    size_t items = min(BLOCK, count - index * BLOCK);
    int value = blocks[index].first;
    size_t at = blocks[index].offset;
    out.push_back(value);
    for (size_t i = 1; i < items; i++) {
        uint32_t gap = 0;
        int shift = 0;
        uint8_t byte;
        do {
            byte = bytes[at++];
            gap |= (uint32_t)(byte & 127) << shift;
            shift += 7;
        } while (byte & 128);
        value += (int)gap;
        out.push_back(value);
    }
}

vector<int> CompressedList::decode() const {
    vector<int> out;
    out.reserve(count);
    for (size_t b = 0; b < blocks.size(); b++) decodeBlock(b, out);
    return out;
}

vector<int> CompressedList::intersect(const vector<int>& other) const {
    vector<int> out, buffer;
    size_t loaded = blocks.size();  // no block decoded yet
    size_t block = 0;
    for (int value : other) {
        while (block + 1 < blocks.size() && blocks[block + 1].first <= value) block++;
        if (blocks.empty() || value < blocks[block].first) continue;
        if (loaded != block) {
            buffer.clear();
            decodeBlock(block, buffer);
            loaded = block;
        }
        if (binary_search(buffer.begin(), buffer.end(), value)) out.push_back(value);
    }
    return out;
}

}  // namespace vortex
