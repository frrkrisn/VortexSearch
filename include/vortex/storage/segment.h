#pragma once
#include <string>
#include <vector>

#include "vortex/storage/snapshot.h"

namespace vortex {

constexpr unsigned FORMAT_VERSION = 1;

// File layout: 4-byte magic, version, body, then a 64-bit checksum of all that.
std::string sealFile(const char* magic, const std::string& body);
// Checks the magic, version and checksum and returns the body.
std::string openFile(const char* magic, const std::string& file);

// DocIDs and positions are stored as varint gaps.
std::string encodeSegment(const Segment& segment);
Segment decodeSegment(const std::string& file);  // throws StorageError

// K-way merge of segments, oldest first, using a heap with one term cursor per
// segment. The newest copy of a document wins, removals apply to older segments,
// and the result holds only live documents, ordered by path.
Segment mergeSegments(const std::vector<Segment>& segments);

}  // namespace vortex
