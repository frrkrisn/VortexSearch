#pragma once
#include <string>
#include <utility>
#include <vector>

#include "vortex/fuzzy/bk_tree.h"
#include "vortex/index/posting.h"

namespace vortex {

struct DocInfo {
    std::string name;        // path relative to the indexed folder
    long long bytes = -1;    // file size
    long long modified = 0;  // file time in clock ticks, to detect changes
    int year = -1;
    int length = 0;          // words, including stopwords
    int titleLength = 0;     // words in the first line
};

using TermPostings = std::pair<std::string, std::vector<Posting>>;

// A set of documents and the postings of every word in them, stopwords included,
// so each document's words can be rebuilt. Terms are sorted; posting docIDs
// index into docs.
struct Segment {
    std::vector<DocInfo> docs;
    std::vector<std::string> removed;  // names deleted from older segments
    std::vector<TermPostings> terms;
};

// Everything the engine needs to start without reading the original files.
struct Snapshot {
    std::string folder;
    Segment index;                    // live documents only
    std::vector<BKTree::Entry> tree;  // saved BK-Tree; empty means rebuild it
};

}  // namespace vortex
