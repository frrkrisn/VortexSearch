#include "vortex/query/filters.h"

#include <algorithm>
#include <cctype>
#include <climits>

namespace vortex {

using namespace std;

bool looksLikeFilter(const string& w) {
    if (w.size() < 5) return false;
    string name = w.substr(0, 4);
    return (name == "size" || name == "year") && string(":<>=").find(w[4]) != string::npos;
}

namespace {

// A number of at most 12 digits; sizes may end in b, kb or mb.
bool parseValue(string text, bool isSize, long long& out) {
    for (char& c : text) c = (char)tolower((unsigned char)c);
    size_t digits = 0;
    while (digits < text.size() && isdigit((unsigned char)text[digits])) digits++;
    if (digits == 0 || digits > 12) return false;
    out = stoll(text.substr(0, digits));
    string unit = text.substr(digits);
    if (!isSize) return unit.empty();
    if (unit == "kb") out *= 1024;
    else if (unit == "mb") out *= 1024 * 1024;
    else if (!unit.empty() && unit != "b") return false;
    return true;
}

}  // namespace

bool parseFilter(const string& word, FilterSpec& spec, string& error) {
    error = "Bad filter '" + word + "'. Examples: size>10kb, size:1kb..2kb, year:2023..2025";
    if (!looksLikeFilter(word)) return false;
    bool isSize = word[0] == 's';
    spec.field = isSize ? FilterSpec::Field::Size : FilterSpec::Field::Year;
    spec.low = 0;
    spec.high = LLONG_MAX;

    size_t length = (word.size() > 5 && word[5] == '=' && (word[4] == '<' || word[4] == '>')) ? 2 : 1;
    string op = word.substr(4, length), value = word.substr(4 + length);
    long long a = 0, b = 0;
    size_t dots = value.find("..");
    if (dots != string::npos) {
        if (op != ":" || !parseValue(value.substr(0, dots), isSize, a) ||
            !parseValue(value.substr(dots + 2), isSize, b) || a > b)
            return false;
        spec.low = a;
        spec.high = b;
    } else {
        if (!parseValue(value, isSize, a)) return false;
        if (op == ">") spec.low = a + 1;
        else if (op == ">=") spec.low = a;
        else if (op == "<") spec.high = a - 1;
        else if (op == "<=") spec.high = a;
        else spec.low = spec.high = a;  // ':' or '='
    }
    error.clear();
    return true;
}

void FilterIndex::add(int doc, long long sizeInBytes, int year) {
    sizes.push_back({sizeInBytes, doc});
    years.push_back({year, doc});
}

void FilterIndex::finish() {
    sort(sizes.begin(), sizes.end());
    sort(years.begin(), years.end());
}

pair<size_t, size_t> FilterIndex::range(const FilterSpec& spec) const {
    const auto& values = spec.field == FilterSpec::Field::Size ? sizes : years;
    auto first = lower_bound(values.begin(), values.end(), make_pair(spec.low, INT_MIN));
    auto last = upper_bound(values.begin(), values.end(), make_pair(spec.high, INT_MAX));
    size_t a = first - values.begin(), b = last - values.begin();
    return {a, max(a, b)};  // an impossible range such as size<0 is empty
}

size_t FilterIndex::count(const FilterSpec& spec) const {
    auto r = range(spec);
    return r.second - r.first;
}

vector<int> FilterIndex::match(const FilterSpec& spec) const {
    const auto& values = spec.field == FilterSpec::Field::Size ? sizes : years;
    auto r = range(spec);
    vector<int> docs;
    for (size_t i = r.first; i < r.second; i++) docs.push_back(values[i].second);
    sort(docs.begin(), docs.end());
    return docs;
}

}  // namespace vortex
