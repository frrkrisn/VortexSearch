// Creates a repeatable synthetic corpus and matching benchmark queries.
// Usage: make_dataset <new folder> [documents=5000] [seed=42]
// The words are made-up and Zipf-distributed, so a few are very common and most
// are rare. This is for timing only; it says nothing about result quality.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace fs = std::filesystem;

constexpr int VOCABULARY = 20000;

// A distinct pronounceable word for each rank: at least two consonant-vowel pairs.
static std::string wordFor(int rank) {
    static const char consonants[] = "bdfgklmnprstvz";
    static const char vowels[] = "aeiou";
    int n = rank + 70;  // 70 = 14 * 5, so every word has two syllables or more
    std::string word;
    while (n > 0) {
        int syllable = n % 70;
        word += consonants[syllable / 5];
        word += vowels[syllable % 5];
        n /= 70;
    }
    return word;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: make_dataset <new folder> [documents=5000] [seed=42]\n";
        return 2;
    }
    fs::path out = argv[1];
    int documents = argc > 2 ? std::atoi(argv[2]) : 5000;
    unsigned seed = argc > 3 ? (unsigned)std::strtoul(argv[3], nullptr, 10) : 42u;
    if (documents < 1 || documents > 1000000) {
        std::cerr << "documents must be between 1 and 1000000\n";
        return 2;
    }
    if (fs::exists(out) && !fs::is_empty(out)) {  // never overwrite existing files
        std::cerr << "Folder is not empty: " << out.string() << "\n";
        return 1;
    }
    fs::create_directories(out / "corpus");

    std::vector<double> cumulative(VOCABULARY);
    double total = 0;
    for (int r = 0; r < VOCABULARY; r++) cumulative[r] = total += 1.0 / (r + 1);

    // std::mt19937 gives the same numbers everywhere; the standard distributions
    // may not, so values are derived from it directly.
    std::mt19937 rng(seed);
    long long words = 0;
    for (int d = 0; d < documents; d++) {
        std::string text;
        int length = 50 + (int)(rng() % 301);
        for (int i = 0; i < length; i++) {
            if (rng() % 10 == 0) { text += "the "; continue; }
            double target = rng() / 4294967296.0 * total;
            int rank = (int)(std::upper_bound(cumulative.begin(), cumulative.end(), target) - cumulative.begin());
            text += wordFor(std::min(rank, VOCABULARY - 1)) + " ";
        }
        words += length;
        char name[24];
        std::snprintf(name, sizeof name, "doc%07d.txt", d);
        std::ofstream file(out / "corpus" / name, std::ios::binary);
        file << text;
        if (!file) { std::cerr << "Could not write " << name << "\n"; return 1; }
    }

    // Queries use words picked by frequency rank. Common words are written first
    // in the AND queries, which is the worst order for an unplanned search.
    auto w = [](int rank) { return wordFor(rank); };
    std::ofstream q(out / "queries.txt", std::ios::binary);
    q << "# and-skewed\n";
    for (int rare : {300, 900, 2500, 6000})
        q << "and " << w(0) << " " << w(rare) << "\n" << "and " << w(3) << " " << w(rare + 1) << "\n";
    q << "# and-three\n";
    for (int i : {0, 1, 2, 3}) q << "and " << w(i) << " " << w(10 + i) << " " << w(1000 + i * 700) << "\n";
    q << "# and-similar\n";
    for (int i : {0, 2, 4, 6}) q << "and " << w(i) << " " << w(i + 1) << "\n";
    q << "# or\n";
    for (int i : {20, 200, 2000}) q << w(i) << " " << w(i + 1) << " " << w(i + 2) << "\n";
    q << "# boolean\n";
    for (int i : {5, 50, 500})
        q << "(" << w(i) << " OR " << w(i + 1) << ") AND " << w(0) << " AND NOT " << w(2) << "\n";
    q << "# phrase\n";
    for (int i : {0, 3, 8}) q << "\"" << w(i) << " " << w(i + 1) << "\"\n";
    q << "# wildcard\n" << w(150).substr(0, 3) << "*\n" << "and " << w(1) << " *" << w(400).substr(2) << "\n";
    q << "# filter\n" << w(7) << " size>1kb\n" << "and " << w(0) << " " << w(100) << " size:500b..1kb\n";
    q << "# typo\n" << w(1234) << "x\n";
    if (!q) { std::cerr << "Could not write queries.txt\n"; return 1; }

    std::cout << "Wrote " << documents << " documents (" << words << " words, seed " << seed << ") to "
              << (out / "corpus").string() << "\n";
}
