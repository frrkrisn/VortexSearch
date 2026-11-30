#pragma once
#include <string>
#include <vector>

namespace vortex {

struct QueryToken {
    enum class Type { Word, Phrase, Minus, Open, Close, End };
    Type type;
    std::string text;
};

// Splits a query into tokens, ending with End. Sets error for an unclosed quote.
std::vector<QueryToken> lexQuery(const std::string& input, std::string& error);

}  // namespace vortex
