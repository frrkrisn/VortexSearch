#include "vortex/storage/segment.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <queue>
#include <system_error>

#include "vortex/storage/binary_io.h"

namespace vortex {

using namespace std;

namespace {

uint64_t checksum(const string& data, size_t length) {  // FNV-1a
    uint64_t hash = 1469598103934665603ULL;
    for (size_t i = 0; i < length; i++) {
        hash ^= static_cast<unsigned char>(data[i]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

// A stored name must stay inside the indexed folder, because 'show' opens it.
void requireInnerPath(const string& name) {
    bool ok = false;
    try {
        filesystem::path path(name);  // throws if the bytes are not a valid path
        ok = !name.empty() && name.find(static_cast<char>(0)) == string::npos && !path.has_root_path();
        for (auto& part : path)
            if (part == "..") ok = false;
    } catch (const system_error&) {
        ok = false;
    }
    if (!ok) throw StorageError("Index has an unsafe or invalid file name.");
}

}  // namespace

string sealFile(const char* magic, const string& body) {
    ByteWriter version;
    version.number(FORMAT_VERSION);
    string file = string(magic, 4) + version.bytes() + body;
    uint64_t sum = checksum(file, file.size());
    for (int i = 0; i < 8; i++) file += static_cast<char>((sum >> (8 * i)) & 255);
    return file;
}

string openFile(const char* magic, const string& file) {
    if (file.size() < 13 || file.compare(0, 4, magic, 4) != 0) throw StorageError("Not a VortexSearch index file.");
    size_t end = file.size() - 8;
    uint64_t stored = 0;
    for (int i = 0; i < 8; i++) stored |= static_cast<uint64_t>(static_cast<unsigned char>(file[end + i])) << (8 * i);
    ByteReader header(file, 4);
    uint64_t version = header.number();
    if (version != FORMAT_VERSION)
        throw StorageError("Index format version " + to_string(version) + " is not supported; rebuild the index.");
    if (stored != checksum(file, end)) throw StorageError("Index file is damaged (checksum mismatch).");
    return file.substr(5, end - 5);  // version 1 takes one byte
}

string encodeSegment(const Segment& segment) {
    ByteWriter w;
    w.number(segment.docs.size());
    for (const DocInfo& d : segment.docs) {
        w.text(d.name);
        w.number(static_cast<uint64_t>(d.bytes + 1));  // -1 (unknown) becomes 0
        w.number(static_cast<uint64_t>(d.modified));
        w.number(static_cast<uint64_t>(d.year + 1));
        w.number(d.length);
        w.number(d.titleLength);
    }
    w.number(segment.removed.size());
    for (auto& name : segment.removed) w.text(name);
    w.number(segment.terms.size());
    for (auto& [term, postings] : segment.terms) {
        w.text(term);
        w.number(postings.size());
        int doc = 0;
        for (const Posting& p : postings) {
            w.number(p.docID - doc);
            doc = p.docID;
            w.number(p.positions.size());
            int position = 0;
            for (int next : p.positions) {
                w.number(next - position);
                position = next;
            }
        }
    }
    return sealFile("VXSG", w.bytes());
}

Segment decodeSegment(const string& file) {
    string body = openFile("VXSG", file);
    ByteReader r(body);
    Segment s;
    constexpr uint64_t LARGEST = 2000000000;  // fits in an int
    s.docs.resize(r.count());
    uint64_t words = 0;
    for (DocInfo& d : s.docs) {
        d.name = r.text();
        requireInnerPath(d.name);
        d.bytes = static_cast<long long>(r.number()) - 1;
        d.modified = static_cast<long long>(r.number());
        d.year = static_cast<int>(r.bounded(100000)) - 1;
        d.length = static_cast<int>(r.bounded(LARGEST));
        d.titleLength = static_cast<int>(r.bounded(d.length));
        words += d.length;
    }
    // Each word needs at least one byte below, so more words than bytes is damage.
    if (words > body.size()) throw StorageError("Index file has impossible document lengths.");
    s.removed.resize(r.count());
    for (auto& name : s.removed) {
        name = r.text();
        requireInnerPath(name);
    }
    s.terms.resize(r.count());
    for (size_t t = 0; t < s.terms.size(); t++) {
        auto& [term, postings] = s.terms[t];
        term = r.text();
        if (term.empty() || (t > 0 && term <= s.terms[t - 1].first))
            throw StorageError("Index terms are not sorted.");
        postings.resize(r.count());
        if (postings.empty()) throw StorageError("Index has a term without documents.");
        long long doc = 0;
        for (size_t i = 0; i < postings.size(); i++) {
            size_t gap = r.bounded(s.docs.size());
            doc += static_cast<long long>(gap);
            if ((i > 0 && gap == 0) || doc >= static_cast<long long>(s.docs.size()))
                throw StorageError("Index has a bad document number.");
            Posting& p = postings[i];
            p.docID = static_cast<int>(doc);
            p.positions.resize(r.count());
            if (p.positions.empty()) throw StorageError("Index has a posting without positions.");
            long long position = 0;
            for (size_t j = 0; j < p.positions.size(); j++) {
                size_t step = r.bounded(LARGEST);
                position += static_cast<long long>(step);
                if ((j > 0 && step == 0) || position >= s.docs[p.docID].length)
                    throw StorageError("Index has a bad word position.");
                p.positions[j] = static_cast<int>(position);
            }
        }
    }
    if (!r.finished()) throw StorageError("Index file has unexpected extra data.");
    return s;
}

Segment mergeSegments(const vector<Segment>& segments) {
    // Which segment holds the live copy of each name. Paths sort the same way as
    // in a fresh build, so both give documents the same numbers.
    map<filesystem::path, pair<size_t, int>> live;
    for (size_t s = 0; s < segments.size(); s++) {
        for (auto& name : segments[s].removed) live.erase(filesystem::path(name));
        for (size_t d = 0; d < segments[s].docs.size(); d++)
            live[filesystem::path(segments[s].docs[d].name)] = {s, static_cast<int>(d)};
    }
    Segment out;
    vector<vector<int>> newID(segments.size());
    for (size_t s = 0; s < segments.size(); s++) newID[s].assign(segments[s].docs.size(), -1);
    for (auto& entry : live) {
        auto [s, d] = entry.second;
        newID[s][d] = static_cast<int>(out.docs.size());
        out.docs.push_back(segments[s].docs[d]);
    }

    using Cursor = pair<size_t, size_t>;  // (segment, term index)
    auto later = [&](const Cursor& a, const Cursor& b) {
        const string &x = segments[a.first].terms[a.second].first, &y = segments[b.first].terms[b.second].first;
        return x != y ? x > y : a.first > b.first;
    };
    priority_queue<Cursor, vector<Cursor>, decltype(later)> heap(later);
    for (size_t s = 0; s < segments.size(); s++)
        if (!segments[s].terms.empty()) heap.push({s, 0});

    while (!heap.empty()) {
        string term = segments[heap.top().first].terms[heap.top().second].first;
        vector<Posting> merged;
        while (!heap.empty() && segments[heap.top().first].terms[heap.top().second].first == term) {
            auto [s, t] = heap.top();
            heap.pop();
            for (const Posting& p : segments[s].terms[t].second)
                if (newID[s][p.docID] >= 0) merged.push_back({newID[s][p.docID], p.positions});
            if (t + 1 < segments[s].terms.size()) heap.push({s, t + 1});
        }
        if (merged.empty()) continue;  // only deleted documents had this word
        sort(merged.begin(), merged.end(), [](const Posting& a, const Posting& b) { return a.docID < b.docID; });
        out.terms.push_back({move(term), move(merged)});
    }
    return out;
}

}  // namespace vortex
