# VortexSearch

A command-line search engine over a folder of `.txt` files, written in C++17. The search engine uses no external search libraries. It was built as a data structures and algorithms course project.

## Features

| Area | What it does |
|---|---|
| Core structures | Ternary search tree, positional inverted index, BK-tree, min-heap for the top results |
| Queries | `AND`, `OR`, `NOT`, brackets, phrases, `word*`, `*word`, size and year filters, `explain` |
| Typos and autocomplete | Levenshtein (Myers bit-parallel) or Damerau distance; completions ranked by document count |
| Ranking | BM25, BM25+, TF-IDF, title weight and proximity bonus |
| Storage and speed | Saved index with segments, k-way merge and checksums; adaptive query planner; LRU and LFU caches |

```text
> huffmn codng
  'huffmn' not found, using 'huffman' (BK-Tree)
  'codng' not found, using 'coding' (BK-Tree)
  1 matching docs, top 1
  1. heaps.txt                    score=4.6464
```

Output shortened. Built and tested on Windows with GCC (MSYS2) and Microsoft's compiler; other systems are untested.

## Documentation

- [Project guide](docs/Project_Guide.pdf): instructions, worked examples and viva notes
- [Final report](docs/Final_Report.pdf): design, measurements and limitations
- [Demo script](DEMO.md)
- Phase reports: [1](docs/Phase1_Report.pdf), [2](docs/Phase2_Report.pdf), [3](docs/Phase3_Report.pdf)

## Build and run

You need CMake 3.16 or later and a C++17 compiler. With MSYS2 (UCRT64), add its tools to the PATH for the current PowerShell window:

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
```

Then, from this folder:

```powershell
cmake -S . -B build -G Ninja
```

```powershell
cmake --build build
```

```powershell
.\build\vortex.exe
```

Pass another folder as the first argument to index it. The default is `data/corpus`.

With Visual Studio's compiler, leave out `-G Ninja`, build with `--config Release`, and run `.\build\Release\vortex.exe`.

## Test

```powershell
ctest --test-dir build --output-on-failure
```

With Visual Studio's compiler, add `-C Release`.

| Test | What it covers |
|---|---|
| `structures` | Tokenizer, TST, edit distance, BK-tree and postings, including random comparisons with brute-force versions |
| `engine` | BM25, phrase search, exclusion, typo correction and commands |
| `query` | Parser, filters, intersections, and random queries checked against brute force |
| `system` | Saved index against fresh builds, sync and compaction, damaged files, caches, history and HTML |
| `advanced` | Distance algorithms, BK-tree methods, autocomplete, skip and compressed lists, ranking and metrics |
| `golden_session` | A recorded command session, compared line by line with timings removed |

If you change output on purpose, regenerate the expected file, then review the change before keeping it:

```powershell
cmake "-DVORTEX=$PWD\build\vortex.exe" "-DROOT=$PWD" -DUPDATE=ON -P tests/run_golden.cmake
```

## Commands

| Command | Action |
|---|---|
| `<query>` | Ranked search; a space between words means OR |
| `and <query>` | A space between words means AND |
| `explain <query>` | Show the parse, plan steps and score parts (also `explain and ...`) |
| `prefix p` | Autocomplete, words found in the most documents first |
| `fuzzy w [k]` | Top 10 words within `k` edits (default 2) |
| `set <name> <value>`, `settings` | Change or show ranking and typo settings |
| `show n` | Print result `n` of the last search |
| `html file.html` | Save the last results, highlighted, to a new file |
| `cache lru 100`, `cache lfu 100`, `cache off`, `cache stats` | Result cache |
| `history`, `!!`, `!n` | List the last 100 commands or run one again |
| `sync` | Update a saved index (only with `--index`) |
| `search <query>` | Search for text that starts with a command word, such as `cache` |
| `stats`, `help`, `quit` | Statistics, command list, exit |

## Saved index

```powershell
.\build\vortex.exe index data/corpus index_data
```

```powershell
.\build\vortex.exe --index index_data
```

| Command | Action |
|---|---|
| `vortex index <folder> <saved>` | Create a saved index in a new or empty folder |
| `vortex sync <saved>` | Store added, changed and deleted files |
| `vortex compact <saved>` | Merge all segments into one |
| `vortex info <saved>` | Show documents, segments and size |

- A file counts as changed when its size or modification time differs.
- `sync` reads only changed files, but merges all segments to rebuild the tree of words.
- More than four segments are merged into one automatically.
- Only one program should change a saved index at a time.
- `show` reads the original file, so it displays the current text even before a `sync`.
- To index a folder literally named `index`, `sync`, `compact` or `info`, write it as `./index`.

## Query language

| Syntax | Meaning |
|---|---|
| `a AND b`, `a OR b`, `NOT a` | Boolean operators, in capitals. Priority: NOT, then AND, then OR |
| `( ... )` | Grouping |
| `"a phrase"` | Exact phrase, stopwords included |
| `-a` | Exclude |
| `word*`, `*word` | Words starting or ending with the text |
| `size>1kb`, `size<=500b`, `size:1kb..2kb` | File size (1 kb = 1024 bytes) |
| `year:2024`, `year>=2023`, `year:2023..2025` | Year the file was last modified, in local time |

- In a list such as `a b -c size>1kb`, exclusions and filters restrict the whole list: (a or b), without c, over 1 kb. Written with an explicit OR, as in `a OR -c`, they are ordinary boolean terms.
- Excluded words are never typo-corrected.
- A query with only exclusions or filters lists every matching file, each with score 0.
- A wildcard adds the score of every word it matches, so it can outrank a single exact word.
- Copying or checking out files can change their modification year.

## Settings

| Setting | Values (default first) | Effect |
|---|---|---|
| `set scorer` | `bm25`, `bm25+`, `tfidf` | Ranking formula |
| `set title` | `1` to `100` | How many times a word in a file's first line counts |
| `set proximity` | `0` to `100` | Largest bonus for query words that appear close together |
| `set distance` | `levenshtein`, `damerau` | With `damerau`, swapping two adjacent letters is one edit |

The proximity bonus only looks at the query words a document contains. Two adjacent words therefore earn the same maximum bonus as three. The first `damerau` search builds a second BK-tree.

## Ranking quality

```powershell
.\build\vortex.exe data/corpus --evaluate data/qrels.txt
```

`data/qrels.txt` was drafted by an AI assistant for the 18 sample documents. Review it before quoting any score.

## Benchmarks

Replay the sample queries:

```powershell
.\build\vortex.exe --replay data/queries.txt --compare all
```

Create the larger synthetic dataset (the folder must be new or empty):

```powershell
.\build\make_dataset.exe data/generated 5000 42
```

```powershell
.\build\vortex.exe data/generated/corpus --replay data/generated/queries.txt --compare all --csv results.csv
```

```powershell
.\build\intersect_bench.exe
```

```powershell
.\build\feature_bench.exe data/generated/corpus
```

```powershell
.\build\cache_bench.exe data/generated/corpus
```

`cache_bench` compares LRU and LFU on simulated query streams. `feature_bench` compares the node pool, fuzzy search methods, autocomplete and compressed lists. Compressed lists are measured there only; live search uses plain lists.

| Strategy | AND operand order | Intersection |
|---|---|---|
| `written` | As typed | Two-pointer merge |
| `merge` | Smallest estimate first | Two-pointer merge |
| `gallop` | Smallest estimate first | Galloping search |
| `adaptive` (default) | Smallest estimate first | Gallops when one list is at least 8 times longer |
| `skip` | Smallest estimate first | Merge with skip pointers |

The synthetic words are made up, so this dataset measures speed only, not result quality.

## Layout

| Folder | Contents |
|---|---|
| `include/vortex/`, `src/text` | Tokenizer and stopwords |
| `src/query` | Lexer, parser, filters, planner and evaluator |
| `src/dict` | Ternary search tree |
| `src/fuzzy` | Distance algorithms and BK-tree |
| `src/index` | Postings, intersections, compressed lists and phrase positions |
| `src/ranking` | Ranking formulas, title weight, proximity and top-K |
| `src/output` | Best-window snippets and HTML export |
| `src/engine` | Indexing and search |
| `src/cli` | Command table, history and cached search |
| `src/storage` | Segment format, k-way merge and saved index |
| `include/vortex/cache` | LRU and LFU caches |
| `tests/` | Tests and the recorded session |
| `bench/` | Query replay and intersection benchmarks |
| `tools/` | Synthetic dataset generator |
| `data/` | Sample documents and benchmark queries |
| `docs/` | Project reports and benchmark results |
| `legacy/` | Original single-file version, kept for comparison |
