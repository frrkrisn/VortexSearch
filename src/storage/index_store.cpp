#include "vortex/storage/index_store.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>

#include "vortex/storage/segment.h"
#include "vortex/text/documents.h"
#include "vortex/text/tokenizer.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace vortex {

using namespace std;
namespace fs = std::filesystem;

namespace {

struct Manifest {
    string folder;
    uint64_t next = 1;  // number for the next file; names are never reused
    vector<string> segments;
    string tree;
};

string readFile(const fs::path& p) {
    ifstream in(p, ios::binary);
    if (!in) throw StorageError("Cannot read " + p.string());
    stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Writes a temporary file first, then renames it over the target in one step.
void writeFile(const fs::path& target, const string& data) {
    fs::path temporary = target;
    temporary += ".tmp";
    {
        ofstream out(temporary, ios::binary | ios::trunc);
        out.write(data.data(), static_cast<streamsize>(data.size()));
        out.close();
        if (!out) throw StorageError("Cannot write " + temporary.string());
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
        throw StorageError("Cannot replace " + target.string());
#else
    error_code ec;
    fs::rename(temporary, target, ec);
    if (ec) throw StorageError("Cannot replace " + target.string());
#endif
}

// A manifest may only name files directly inside the index directory.
void requirePlainName(const string& name) {
    if (name.empty() || name.find_first_of("/\\:") != string::npos || name == "." || name == "..")
        throw StorageError("Index manifest names an unsafe file.");
}

Manifest readManifest(const fs::path& dir) {
    if (!fs::exists(dir / "manifest.vx")) throw StorageError("No saved index in " + dir.string());
    string body = openFile("VXMF", readFile(dir / "manifest.vx"));
    ByteReader r(body);
    Manifest m;
    m.folder = r.text();
    m.next = r.number();
    m.segments.resize(r.count());
    for (auto& s : m.segments) {
        s = r.text();
        requirePlainName(s);
    }
    m.tree = r.text();
    requirePlainName(m.tree);
    return m;
}

void writeManifest(const fs::path& dir, const Manifest& m) {
    ByteWriter w;
    w.text(m.folder);
    w.number(m.next);
    w.number(m.segments.size());
    for (auto& s : m.segments) w.text(s);
    w.text(m.tree);
    writeFile(dir / "manifest.vx", sealFile("VXMF", w.bytes()));
}

vector<Segment> readSegments(const fs::path& dir, const Manifest& m) {
    vector<Segment> out;
    for (auto& name : m.segments) out.push_back(decodeSegment(readFile(dir / name)));
    return out;
}

// Builds the BK-Tree of the live words and saves it under a new name.
void writeTree(const fs::path& dir, Manifest& m, const Segment& live) {
    vector<const string*> words;
    for (auto& entry : live.terms)
        if (!isStopword(entry.first)) words.push_back(&entry.first);
    // Sorted insertion gives a lopsided tree, so use a repeatable shuffle.
    mt19937 rng(1);
    for (size_t i = words.size(); i > 1; i--) swap(words[i - 1], words[rng() % i]);
    BKTree tree;
    for (auto* word : words) tree.insert(*word);

    ByteWriter w;
    auto entries = tree.entries();
    w.number(entries.size());
    for (auto& e : entries) {
        w.text(e.word);
        w.number(static_cast<uint64_t>(e.parent + 1));
        w.number(e.edge);
    }
    m.tree = "tree" + to_string(m.next++) + ".vxt";
    writeFile(dir / m.tree, sealFile("VXBK", w.bytes()));
}

void addSegment(const fs::path& dir, Manifest& m, const Segment& s) {
    string name = "segment" + to_string(m.next++) + ".vxs";
    writeFile(dir / name, encodeSegment(s));
    m.segments.push_back(name);
}

// Turns files into a segment. Unreadable files are reported and left out.
Segment buildSegment(const vector<fs::path>& files, const string& folder, vector<string>& warnings) {
    Segment s;
    map<string, vector<Posting>> terms;
    for (auto& path : files) {
        Document doc;
        if (!readDocument(path, folder, doc, warnings)) continue;
        int id = static_cast<int>(s.docs.size());
        for (size_t i = 0; i < doc.tokens.size(); i++) {
            vector<Posting>& list = terms[doc.tokens[i]];
            if (list.empty() || list.back().docID != id) list.push_back({id, {}});
            list.back().positions.push_back(static_cast<int>(i));
        }
        s.docs.push_back(doc.info);
    }
    for (auto& [term, postings] : terms) s.terms.push_back({term, move(postings)});
    return s;
}

// Deletes files that the old manifest named and the new one does not.
void removeObsolete(const fs::path& dir, const Manifest& before, const Manifest& after) {
    set<string> keep(after.segments.begin(), after.segments.end());
    keep.insert(after.tree);
    vector<string> old = before.segments;
    old.push_back(before.tree);
    for (auto& name : old)
        if (!keep.count(name)) {
            error_code ignored;
            fs::remove(dir / name, ignored);
        }
}

}  // namespace

SyncReport IndexStore::create(const string& folder) {
    if (!fs::is_directory(folder)) throw StorageError("Folder not found: " + folder);
    if (fs::exists(directory) && (!fs::is_directory(directory) || !fs::is_empty(directory)))
        throw StorageError("Choose a new or empty folder for the index: " + directory.string());
    SyncReport report;
    Segment segment = buildSegment(listTextFiles(folder, report.warnings), folder, report.warnings);
    fs::create_directories(directory);
    Manifest m;
    m.folder = fs::absolute(folder).string();
    addSegment(directory, m, segment);
    writeTree(directory, m, segment);
    writeManifest(directory, m);
    report.added = static_cast<int>(segment.docs.size());
    return report;
}

SyncReport IndexStore::sync() {
    const Manifest before = readManifest(directory);
    Manifest m = before;
    if (!fs::is_directory(m.folder)) throw StorageError("The indexed folder is missing: " + m.folder);
    vector<Segment> segments = readSegments(directory, m);
    map<string, DocInfo> known;
    for (auto& d : mergeSegments(segments).docs) known[d.name] = d;

    SyncReport report;
    vector<fs::path> files = listTextFiles(m.folder, report.warnings);
    // A partial scan would look like deletions, so it must not change the index.
    if (!report.warnings.empty()) throw StorageError("Sync stopped: " + report.warnings[0]);
    vector<fs::path> toRead;
    set<string> newNames;
    for (auto& path : files) {
        string name = path.lexically_relative(m.folder).string();
        auto found = known.find(name);
        if (found == known.end()) {
            toRead.push_back(path);
            newNames.insert(name);
            continue;
        }
        DocInfo now = statDocument(path);
        if (now.bytes != found->second.bytes || now.modified != found->second.modified) toRead.push_back(path);
        known.erase(found);  // what remains afterwards was deleted
    }
    // A file that cannot be read now keeps its old indexed copy.
    Segment delta = buildSegment(toRead, m.folder, report.warnings);
    for (auto& d : delta.docs) (newNames.count(d.name) ? report.added : report.changed)++;
    for (auto& entry : known) delta.removed.push_back(entry.first);
    report.removed = static_cast<int>(delta.removed.size());
    if (delta.docs.empty() && delta.removed.empty()) return report;

    segments.push_back(delta);
    Segment live = mergeSegments(segments);
    if (segments.size() > MAX_SEGMENTS) {
        m.segments.clear();
        addSegment(directory, m, live);
        report.compacted = true;
    } else {
        addSegment(directory, m, delta);
    }
    writeTree(directory, m, live);
    writeManifest(directory, m);
    removeObsolete(directory, before, m);
    return report;
}

void IndexStore::compact() {
    const Manifest before = readManifest(directory);
    Manifest m = before;
    Segment live = mergeSegments(readSegments(directory, m));
    m.segments.clear();
    addSegment(directory, m, live);
    writeTree(directory, m, live);
    writeManifest(directory, m);
    removeObsolete(directory, before, m);
}

Snapshot IndexStore::load() const {
    Manifest m = readManifest(directory);
    Snapshot snapshot;
    snapshot.folder = m.folder;
    vector<Segment> segments = readSegments(directory, m);
    // One segment with no removals is already the merged result.
    if (segments.size() == 1 && segments[0].removed.empty()) snapshot.index = move(segments[0]);
    else snapshot.index = mergeSegments(segments);

    string body = openFile("VXBK", readFile(directory / m.tree));
    ByteReader r(body);
    snapshot.tree.resize(r.count());
    for (size_t i = 0; i < snapshot.tree.size(); i++) {
        auto& e = snapshot.tree[i];
        e.word = r.text();
        e.parent = static_cast<int>(r.bounded(i)) - 1;
        e.edge = static_cast<int>(r.bounded(1000000));
    }
    return snapshot;
}

StoreInfo IndexStore::info() const {
    Manifest m = readManifest(directory);
    StoreInfo out;
    out.folder = m.folder;
    out.segments = m.segments.size();
    out.documents = mergeSegments(readSegments(directory, m)).docs.size();
    vector<string> files = m.segments;
    files.push_back(m.tree);
    files.push_back("manifest.vx");
    for (auto& f : files) out.bytes += fs::file_size(directory / f);
    return out;
}

}  // namespace vortex
