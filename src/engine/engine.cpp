#include "binding.h"
#include "vortex/engine/engine.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <unordered_set>

#include "vortex/output/snippet.h"
#include "vortex/query/parser.h"
#include "vortex/storage/binary_io.h"
#include "vortex/text/documents.h"
#include "vortex/text/tokenizer.h"

namespace vortex {

using namespace std;
namespace fs = std::filesystem;

void Engine::addDocument(const DocInfo& info, const string& folder) {
    int id = (int)docNames.size();
    docNames.push_back(info.name);
    docPaths.push_back(fs::path(folder) / fs::path(info.name));
    filters.add(id, info.bytes, info.year);
    docLen.push_back(info.length);
    titleLen.push_back(info.titleLength);
}

void Engine::finishIndex() {
    long long total = 0;
    for (int length : docLen) total += length;
    avgdl = docNames.empty() ? 0 : (double)total / docNames.size();
    filters.finish();

    // Plain docID lists, so queries can intersect them without copying postings.
    for (auto& word : dict.allWords()) {
        const vector<Posting>* list = dict.lookup(word);
        vector<int>& docs = docLists[list];
        for (auto& posting : *list) docs.push_back(posting.docID);
        dict.setWeight(word, (long long)list->size());  // autocomplete ranks by this
    }
    ranker = Ranker(docLen, titleLen, avgdl);
}

void Engine::build(const string& folder) {
    for (auto& path : listTextFiles(folder, buildWarnings)) {
        Document doc;
        if (!readDocument(path, folder, doc, buildWarnings)) continue;
        int id = (int)docNames.size();
        addDocument(doc.info, folder);

        int pos = 0;
        for (auto& t : doc.tokens) {
            if (isStopword(t)) { pos++; continue; }  // keep position gaps so phrases stay honest
            bool isNew;
            vector<Posting>& pl = dict.getOrCreate(t, isNew);
            if (isNew) {
                bk.insert(t);
                bool unused;
                reversed.getOrCreate(string(t.rbegin(), t.rend()), unused);
            }
            if (pl.empty() || pl.back().docID != id) pl.push_back({id, {}});
            pl.back().positions.push_back(pos++);
        }
        docTokens.push_back(move(doc.tokens));
    }
    finishIndex();
}

namespace {

// Visits sorted items middle first, which keeps each level of a TST balanced.
template <class Visit>
void middleFirst(size_t from, size_t to, const Visit& visit) {
    if (from >= to) return;
    size_t middle = from + (to - from) / 2;
    visit(middle);
    middleFirst(from, middle, visit);
    middleFirst(middle + 1, to, visit);
}

}  // namespace

void Engine::load(const Snapshot& snapshot) {
    const Segment& index = snapshot.index;
    for (const DocInfo& info : index.docs) {
        addDocument(info, snapshot.folder);
        docTokens.emplace_back(info.length);
    }

    vector<const TermPostings*> searchable;
    for (const TermPostings& entry : index.terms) {
        bool stop = isStopword(entry.first);
        for (const Posting& p : entry.second) {  // rebuild each document's words
            if (p.docID < 0 || p.docID >= documentCount()) throw StorageError("Index has a bad document number.");
            for (int position : p.positions) {
                if (position < 0 || position >= docLen[p.docID] || !docTokens[p.docID][position].empty())
                    throw StorageError("Index word positions are inconsistent.");
                docTokens[p.docID][position] = entry.first;
            }
        }
        if (!stop) searchable.push_back(&entry);
    }
    for (auto& tokens : docTokens)
        for (auto& token : tokens)
            if (token.empty()) throw StorageError("Index is missing words of a document.");

    middleFirst(0, searchable.size(), [&](size_t i) {
        bool isNew;
        dict.getOrCreate(searchable[i]->first, isNew) = searchable[i]->second;
    });
    vector<string> backwards;
    for (auto* entry : searchable) backwards.emplace_back(entry->first.rbegin(), entry->first.rend());
    sort(backwards.begin(), backwards.end());
    middleFirst(0, backwards.size(), [&](size_t i) {
        bool isNew;
        reversed.getOrCreate(backwards[i], isNew);
    });

    if (!bk.restore(snapshot.tree) || bk.size() != (int)searchable.size())
        throw StorageError("Saved BK-Tree does not match the index.");
    for (auto& e : snapshot.tree)
        if (!dict.lookup(e.word)) throw StorageError("Saved BK-Tree has an unknown word.");
    finishIndex();
}

const BKTree& Engine::tree(Metric metric) const {
    if (metric == Metric::Levenshtein) return bk;
    if (!swapTree) {
        swapTree = make_unique<BKTree>(Metric::Damerau);
        for (auto& word : dict.allWords()) swapTree->insert(word);
    }
    return *swapTree;
}

vector<Suggestion> Engine::suggest(const string& word, int k, size_t limit, FuzzyStats& stats, Metric metric,
                                   size_t* total) const {
    vector<Suggestion> found;
    for (auto& [distance, match] : tree(metric).query(word, k, stats))
        found.push_back({match, distance, (int)dict.lookup(match)->size()});
    if (total) *total = found.size();
    limit = min(limit, found.size());
    // partial_sort keeps a heap of the best `limit`: O(matches * log limit).
    partial_sort(found.begin(), found.begin() + limit, found.end(), [](const Suggestion& a, const Suggestion& b) {
        if (a.distance != b.distance) return a.distance < b.distance;
        if (a.documents != b.documents) return a.documents > b.documents;
        return a.word < b.word;
    });
    found.resize(limit);
    return found;
}

SearchResult Engine::search(const string& query, Mode mode, const SearchOptions& options) const {
    SearchResult result;
    auto t0 = chrono::steady_clock::now();

    ParseResult parsed = parseQuery(query, mode == Mode::AND);
    if (!parsed.error.empty()) { result.notes.push_back(parsed.error); return result; }

    vector<string> steps;
    vector<string>* trace = options.explain ? &steps : nullptr;
    Binding binding{mode, options.distance, result.notes, trace, {}, {}};
    PlanPtr plan = parsed.root ? bind(*parsed.root, false, binding) : nullptr;
    if (!plan) { result.notes.push_back("No searchable terms."); return result; }

    EvalContext context{documentCount(), docTokens, filters, options.strategy, trace, 0};
    auto matchStart = chrono::steady_clock::now();
    vector<int> matches = evaluate(*plan, context);
    result.matchNanos = chrono::duration_cast<chrono::nanoseconds>(chrono::steady_clock::now() - matchStart).count();
    auto scored = ranker.topK(options.rank, matches, binding.scored, options.k);

    result.micros = chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now() - t0).count();
    result.ran = true;
    result.matched = (int)matches.size();
    result.comparisons = context.comparisons;
    unordered_set<string> termSet(binding.terms.begin(), binding.terms.end());
    for (auto& [score, d] : scored) {
        string snippet = options.snippets ? makeSnippet(docTokens[d], d, binding.scored, termSet) : "";
        result.hits.push_back({d, docNames[d], score, snippet});
    }

    if (options.explain) {
        result.explanation.push_back("Parsed: " + toString(*parsed.root));
        result.explanation.push_back(string("Strategy: ") + strategyName(options.strategy) +
                                     ", scorer: " + scorerName(options.rank.scorer));
        for (auto& step : steps) result.explanation.push_back("  " + step);
        for (auto& hit : result.hits) {
            string line = "Score " + hit.name + ":";
            for (size_t i = 0; i < binding.scored.size(); i++) {
                double part = ranker.termScore(options.rank, hit.docID, *binding.scored[i]);
                if (part == 0) continue;
                char text[32];
                snprintf(text, sizeof text, "%.4f", part);
                line += " " + binding.terms[i] + "=" + text;
            }
            double bonus = ranker.proximityBonus(options.rank, hit.docID, binding.scored);
            if (bonus != 0) {
                char text[32];
                snprintf(text, sizeof text, "%.4f", bonus);
                line += string(" proximity=") + text;
            }
            result.explanation.push_back(line);
        }
    }
    return result;
}

}  // namespace vortex
