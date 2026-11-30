#pragma once
#include <string>
#include <utility>
#include <vector>

namespace vortex {

// An inclusive range over one piece of file metadata.
struct FilterSpec {
    enum class Field { Size, Year };
    Field field = Field::Size;
    long long low = 0, high = 0;
};

// True if the word starts like a filter: "size" or "year" followed by : < > or =.
bool looksLikeFilter(const std::string& word);

// size>10kb  size<=500b  size:1kb..2kb  year:2023  year>=2024  year:2023..2025
// Returns false and sets error if the filter is malformed.
bool parseFilter(const std::string& word, FilterSpec& spec, std::string& error);

// One array per field, sorted by value, so a range is found with two binary searches.
class FilterIndex {
    std::vector<std::pair<long long, int>> sizes, years;  // (value, docID)

    std::pair<std::size_t, std::size_t> range(const FilterSpec& spec) const;

public:
    void add(int doc, long long sizeInBytes, int year);
    void finish();  // call once after the last add
    std::size_t count(const FilterSpec& spec) const;
    std::vector<int> match(const FilterSpec& spec) const;  // sorted docIDs
};

}  // namespace vortex
