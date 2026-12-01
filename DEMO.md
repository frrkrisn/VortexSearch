# VortexSearch – Demo Script & Viva Prep

## 0. Before the demo
```
cmake -S . -B build -G Ninja
cmake --build build
./build/vortex.exe
```
Run these from the project folder. Keep `src/` open in an editor next to the terminal so you can jump to code when asked. See `README.md` for compiler setup.

---

## 1. Demo script (~6–8 minutes)

### Step 1 – Intro (30 s)
> "VortexSearch is a CLI search engine that indexes a local folder of .txt files – here, 18 notes on DSA topics. It's built from scratch in C++. The core is a Ternary Search Tree, a positional inverted index, a BK-Tree for typo tolerance and a min-heap for top-K ranking, with a query parser, saved index segments and query caches on top."

Point at the startup output:
> "On startup it indexed 18 docs in a few milliseconds – 540 unique terms stored in ~1960 TST nodes, average doc length ~91 words. That average is used by BM25."

### Step 2 – Ranked search (1 min)
```
shortest path
```
> "This is an OR query. Every doc containing either word is a candidate, each is scored with BM25 and a min-heap of size 5 keeps the best. Note the microsecond timing and the snippet – matched words are in brackets."

Point out: `shortest_paths.txt` ranks 1st because it has both words, multiple times, and is short.

### Step 3 – Exclusion (30 s)
```
shortest path -dijkstra
```
> "The minus sign excludes any doc containing 'dijkstra'. 5 results become 3 – shortest_paths and heaps were removed because they mention Dijkstra."

### Step 4 – AND query (30 s)
```
and heap sort
```
> "AND requires all words. Document lists are sorted, so I intersect them with a two-pointer merge, or galloping search when one list is at least 8 times longer."

### Step 5 – Phrase search (1 min)
```
"binary search tree"
```
> "Phrase search uses the positional index. After intersecting docs, I check positions: for each position p of 'binary', 'search' must be at p+1 and 'tree' at p+2 – I use binary search on the sorted position lists."

Contrast with:
```
"tree search"
```
> "Same words, wrong order – no exact-phrase hits, or fewer."

### Step 6 – Open a result (20 s)
```
show 1
```
> "Prints the full document of result #1 from the last search."

### Step 7 – Typo tolerance (1.5 min) – the highlight
```
huffmn codng
```
> "Neither word exists. The TST lookup fails, so I query the BK-Tree with edit distance ≤ 2. It corrects to 'huffman coding' and still finds the right doc."

```
fuzzy tre 1
```
> "Here I query the BK-Tree directly. It found 'tree' and 'trie' at distance 1 and only computed distance on 70 of 540 words – the triangle inequality pruned the rest."

```
fuzzy algoritm 2
```

### Step 8 – Autocomplete (30 s)
```
prefix bin
prefix dyn
```
> "Prefix search on the TST: walk down the prefix, then find the 10 words in the most documents, skipping subtrees that cannot beat them."

### Step 9 – Wrap up (30 s)
```
stats
quit
```
> "So: TST for dictionary + autocomplete, positional inverted index for AND/phrase, BK-Tree + Levenshtein distance for typos, BM25 + min-heap for top-K ranking. All custom, no search libraries."

**Tip:** If something unexpected happens, don't panic – explain *why* from the data structure. That impresses more than a perfect run.

---

### Extra steps – saved index and cache (1 min)
Create the index before the demo (the folder must be new):
```
./build/vortex.exe index data/corpus index_data
./build/vortex.exe --index index_data
```
Then, at the prompt:
```
cache lru 50
shortest path
shortest path
cache stats
html results.html
history
```
> "The saved index is a set of immutable segment files with a checksum and a version number. `sync` writes only changed files into a new segment and marks deleted ones; a heap-based k-way merge combines them, and more than four segments are merged into one. The second search comes from the cache, which is cleared whenever the index changes."

**Q: Why LRU and LFU?** In my simulated streams LFU had more hits when the popular queries stayed the same or one-off bursts arrived. LRU did better when the popular queries changed, because LFU holds on to old counts.

**Q: How do you handle a damaged index file?** Each file has a checksum; every number is range-checked; file names that leave the indexed folder are refused. Tests cut and corrupt files and expect an error, not a crash.

### Extra steps – fuzzy search and ranking (1 min)
Run these before `quit`.
```
fuzzy serach 1
set distance damerau
fuzzy serach 1
set scorer bm25+
explain binary search tree
```
> "With Damerau distance, swapped letters count as one edit. I use the full version because the simpler one breaks the triangle inequality that the BK-tree depends on. Myers' bit-parallel method was the fastest for Levenshtein searches in my measurements; the cutoff and q-gram filter did not help on short words."

### Extra steps – new query language (1 min)
Run these before `quit`.
```
(heap OR stack) AND sort
dijk*
heap size>550b
explain and heap sort
```
> "Queries go through a recursive-descent parser into a syntax tree. `explain` shows the tree, the size of each list, which intersection algorithm the planner chose, the comparisons made and each word's share of the score."

---

## 2. Architecture in one picture

```
 .txt files ──► Tokenizer (lowercase, strip punctuation, positions, stopwords)
                    │
                    ├──► TST:   term ──► pointer to posting list
                    ├──► BK-Tree: every unique term (for typos)
                    └──► Posting list: [ {docID, [pos, pos, ...]}, ... ]  (sorted by docID)

 Query ──► lexer ──► recursive-descent parser ──► syntax tree
       ──► each word: TST exact lookup ──(miss, not excluded)──► BK-Tree nearest (k=1 or 2)
       ──► evaluate tree: OR = union | AND = planner (merge or gallop) | PHRASE = intersect + positions | filters = binary search
       ──► NOT lists are subtracted
       ──► BM25 score each candidate ──► min-heap size K ──► sort ──► print + snippet
```

---

## 3. Expected technical questions & answers

### A. General / design

**Q: What is an inverted index and why use it?**
A forward index maps doc → words; to search you'd scan every doc, O(total words). An inverted index maps word → list of docs, so a query only touches the posting lists of its terms. It's the same idea as the index at the back of a textbook.

**Q: Why a *positional* index?**
Storing only docIDs answers "does the doc contain X". To answer exact phrases ("binary search tree") we need to know words are adjacent, so each posting stores the word positions too. Cost: more memory (one int per word occurrence).

**Q: What exactly is a Posting?**
`struct Posting { int docID; vector<int> positions; }`. Each term has a `vector<Posting>`, sorted by docID because documents are indexed in order (docID increases), so appends keep it sorted for free. Positions within a doc are also sorted for the same reason.

**Q: Where is the inverted index stored – hash map or TST?**
In the TST. The node where a word ends holds a pointer to its posting list. So the TST is both the dictionary and the index lookup structure, and it also gives prefix search for free, which a hash map can't.

**Q: Why not just use `std::unordered_map<string, ...>`?**
A hash map gives O(1) average lookup but no ordering and no prefix search. A TST gives O(L) lookup plus prefix/autocomplete and sorted traversal. It's also the point of a DS project to implement the structure.

**Q: Why not a standard trie?**
A standard trie node has 26+ child pointers (or more for digits), most of them null – heavy memory waste. A TST node has 3 pointers, so memory is proportional to the number of nodes actually used.

### B. Ternary Search Tree

**Q: Explain TST node structure.**
One character, three children: `lo` (smaller char, same position), `eq` (next char of the word), `hi` (larger char, same position). Plus an end-of-word marker (here: the postings pointer).

**Q: Walk through inserting "cat" then "car".**
"cat": creates c →eq a →eq t (end). "car": c matches, go eq; a matches, go eq; at 't', 'r' < 't' so go lo, create 'r' and mark end.

**Q: Complexity?**
Search/insert: O(L + log σ-ish) per character comparisons — commonly stated as O(L) with a small extra cost for the lo/hi moves. Worst case is O(L · σ) if a level's BST is degenerate (σ = alphabet size). Space: O(number of nodes) ≤ total characters of all unique words.

**Q: Is your TST balanced?**
No. Its shape depends on insertion order (words are inserted in the order they appear in the docs). Since the natural word order is fairly random, it behaves reasonably. To improve, you could insert words in a shuffled or median-first order.

**Q: How does prefix search work?**
Walk the TST following the prefix characters (O(prefix length)). Each node stores the largest document count in its subtree. A heap keeps the best 10 words found, and any subtree whose maximum is below the 10th best is skipped. Results are ordered by document count, then alphabetically. In our benchmark this was about 40 times faster than collecting and sorting every completion.

### C. Tokenizer

**Q: How do you tokenize?**
Read the whole file, lowercase it, treat every non-alphanumeric char as a separator. Each token gets an increasing position number.

**Q: Why do stopwords still consume a position?**
So phrase matching stays correct. The query keeps the same gaps, and stopwords inside a phrase are compared with the document's tokens. If "the" were removed and positions compacted, "data of the structures" could falsely match "data structures".

**Q: Limitations?**
No stemming ("tree" ≠ "trees"), apostrophes split words ("dijkstra's" → "dijkstra", "s"), non-English characters are dropped. Stemming was explicitly out of scope.

### D. Query processing

**Q: How does AND work?**
The planner orders the operands by estimated size, smallest first, and stops early if the result is empty. For each pair it uses a two-pointer merge, O(N + M), or galloping search, O(N log(M/N)), when one list is at least 8 times longer. In our benchmark the gain came mainly from galloping; ordering alone changed comparisons very little.

**Q: How does OR work?**
Union of all docIDs: every list marks its documents in an array of flags, which is then read in order. O(total list length + number of documents).

**Q: How does phrase search work?**
1) AND-intersect to get docs containing all terms. 2) For each such doc, for each position p of the first indexed term, check each other term is at its offset from p (as in the query) using binary search on that term's sorted positions, then compare any stopwords against the stored tokens. Cost per doc: O(occurrences of first term × terms × log occurrences).

**Q: How does exclusion (`-word`) work?**
`-word` is the same as NOT. The parser turns it into a NOT node, and the evaluator subtracts that word's sorted docID list from the matches before scoring.

**Q: How do you find a doc's posting inside a term's list?**
`lower_bound` (binary search) on the docID-sorted posting list – O(log n).

### E. Levenshtein & BK-Tree

**Q: What is Levenshtein distance?**
Minimum number of single-character insertions, deletions or substitutions to turn A into B. "aple" → "apple" = 1 (insert p).

**Q: Explain the DP.**
`dp[i][j]` = distance between first i chars of A and first j chars of B.
`dp[i][j] = min(dp[i-1][j] + 1, dp[i][j-1] + 1, dp[i-1][j-1] + (A[i]≠B[j]))`.
Base: `dp[i][0] = i`, `dp[0][j] = j`. Time O(m·n).

**Q: Why only two rows?**
Each row depends only on the previous row, so we keep `prev` and `cur` and swap. Space O(min(m, n)) – I make the shorter string the row.

**Q: Why is Levenshtein a metric, and why does that matter?**
It satisfies identity (d=0 iff equal), symmetry, and triangle inequality. The BK-Tree's pruning is only correct because of the triangle inequality.

**Q: How is the BK-Tree built?**
First word is the root. To insert w, compute d = dist(w, node). If the node has a child on edge d, move to it and repeat; otherwise attach w as child with edge label d. Duplicates (d = 0) are skipped.

**Q: How does BK-Tree search prune? Prove it.**
Query q, tolerance k, at node n with d = dist(q, n). Any word x in the child subtree on edge w has dist(x, n) = w. By triangle inequality: dist(q, x) ≥ |dist(q, n) − dist(n, x)| = |d − w|. If |d − w| > k, then dist(q, x) > k, so no match there. So we only visit edges w ∈ [d−k, d+k].

**Q: Complexity of BK search?**
Worst case O(N · m·n) (visit everything). In practice, for small k, a fraction of nodes are visited; in the demo, 70 of 540 for k=1. Larger k prunes less: k=2 visits more.

**Q: When is fuzzy triggered?**
Only when the exact TST lookup fails (no wasted work on correct words). Tolerance k=1 for words ≤ 4 chars, else k=2 – short words with k=2 match too many unrelated words. Closest match wins (ties go to the word found in more documents, then alphabetical).

**Q: Why not SymSpell or n-grams?**
Faster in production but they are precomputation/hashing tricks; BK-Tree demonstrates metric-space data structures, which fits a DS course better.

### F. Ranking: BM25 & heap

**Q: What is TF-IDF?**
TF = how often the term appears in the doc (more → more relevant). IDF = log(N / docs containing term) – rare terms are more informative. Score = TF × IDF.

**Q: Why BM25 over TF-IDF?**
Two fixes: (1) TF **saturation** – the term `f·(k1+1)/(f+k1·…)` grows quickly at first then flattens, so repeating a word 50 times doesn't win (keyword stuffing). (2) **Length normalization** – long docs naturally contain more words, so their TF is scaled down by |D|/avgdl.

**Q: Explain the formula and parameters.**
`score = Σ IDF(q) · f·(k1+1) / (f + k1·(1 − b + b·|D|/avgdl))`
- f = term frequency in doc (= number of positions in the posting).
- k1 = 1.2 controls saturation (0 = binary presence; larger = more linear).
- b = 0.75 controls length normalization (0 = none, 1 = full).
- IDF = ln((N − n + 0.5)/(n + 0.5) + 1), n = docs containing term. The "+1" keeps it positive even for very common terms.

**Q: Where do |D| and avgdl come from?**
Computed while indexing: docLen[d] = token count, avgdl = total tokens / N (corpus metadata).

**Q: Why a min-heap for top K, not a max-heap?**
We want to keep the K *largest*, so we need fast access to the *smallest* of the kept ones to evict it. Min-heap top = weakest of the current top-K. If a new score beats it: pop, push. Each op O(log K) → O(N log K) total vs O(N log N) for sorting all. At the end I pop all K and reverse for descending order.

**Q: Why not `nth_element` / partial sort?**
Also valid (O(N) average). The heap is streaming – it works without storing all scores – and is the classic DS answer.

### G. Snippets & show

**Q: How are snippets made?**
Each document's words are kept in memory. A sliding window over the positions of all query words picks the 14-word stretch with the most different query words, then the most hits. Hits are wrapped in `[ ]`. Words are lowercase without punctuation.

**Q: Cost of keeping tokens?**
Roughly doubles memory (positions + token strings). A real engine would store byte offsets and read the original file.

### H. Complexity summary

| Operation | Complexity |
|---|---|
| Index build | O(T · L) T = total tokens, L = avg word length (+ BK insert per unique word, O(depth · L²)) |
| TST lookup | O(L) avg |
| Prefix, top 10 | Walk the prefix, then a pruned search with a heap; worst case visits the whole subtree |
| Levenshtein | O(m·n) time, O(min(m,n)) space |
| BK search | sub-linear in practice, O(V) worst |
| AND intersect | Merge O(N + M), or galloping O(N log(M/N)) for uneven lists |
| Phrase check | O(p₁ · t · log p) per doc |
| Ranking | Whichever is cheaper: search each list per candidate, or walk each list once |
| Top-K | O(C log K) |

### I. Limitations & improvements (they *will* ask)

- **Sync is only partly incremental:** only changed files are read and tokenized, but all segments are merged and the in-memory index is rebuilt.
- **One writer at a time:** two programs must not change the same saved index together.
- **Phrase queries** are the slowest kind on large data, because positions must be checked in every candidate.
- **TST balance:** after a fresh build its shape depends on insertion order; a loaded saved index inserts words middle-first.
- **No stemming** – "tree" vs "trees" are separate terms.
- **Snippets** show normalized words, not the original capitals and punctuation.
- **Automatic correction picks one word;** `fuzzy` shows up to 10 alternatives.
- **Scale:** the whole index is held in memory; much larger collections would need disk-based searching.
- **Compression** is implemented and measured but not used by live search: it saves space but makes searching slower.
- **Wildcard scoring** adds every matching word, which favours documents with many variants.

### J. Curveball questions

**Q: What if the query is all stopwords?**
They're skipped; it prints "No searchable terms."

**Q: What happens with an empty folder?**
0 docs, avgdl = 0; searches find nothing (no terms in the dictionary).

**Q: Is the search case-sensitive?**
No – everything is lowercased at index and query time.

**Q: Why are some scores the same across queries?**
BM25 is a per-term sum; a doc that only matches one term gets the same contribution regardless of other terms in the query.

**Q: Why did `shortest path -dijkstra` change shortest_paths.txt ranking?**
It didn't change scores – it removed docs. The remaining docs keep their scores.

**Q: How would you add a new data structure / feature?**
E.g. stemming, a Bloom filter in front of the TST to reject unknown words, or size-tiered segment merging.

**Q: What is your hardest bug / design decision?**
Good answer: keeping stopword positions so phrase search is correct; or choosing k by word length for fuzzy matching so short words don't get wrong corrections.
