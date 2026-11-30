#include "vortex/text/tokenizer.h"

#include <cctype>
#include <unordered_set>

namespace vortex {

using namespace std;

static const unordered_set<string> STOPWORDS = {
    "a", "an", "the", "is", "are", "was", "were", "and", "or", "of", "to", "in",
    "on", "for", "with", "as", "by", "at", "it", "this", "that", "be", "from"};

// Lowercase, keep only [a-z0-9], split on everything else.
vector<string> tokenize(const string& text) {
    vector<string> out;
    string cur;
    for (char ch : text) {
        unsigned char c = (unsigned char)ch;
        if (isalnum(c)) cur += (char)tolower(c);
        else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

bool isStopword(const string& word) { return STOPWORDS.count(word) > 0; }

}  // namespace vortex
