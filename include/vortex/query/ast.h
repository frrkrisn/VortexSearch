#pragma once
#include <memory>
#include <string>
#include <vector>

#include "vortex/query/filters.h"

namespace vortex {

struct QueryNode {
    enum class Type { Word, Phrase, Prefix, Suffix, Filter, And, Or, Not };
    Type type;
    std::string text;  // word, phrase, wildcard stem or filter as typed
    FilterSpec filter;
    std::vector<std::unique_ptr<QueryNode>> children;

    explicit QueryNode(Type t, std::string s = "") : type(t), text(std::move(s)) {}
};

using QueryPtr = std::unique_ptr<QueryNode>;

// Compact form for tests and `explain`, for example AND(OR(a, b), NOT(c)).
std::string toString(const QueryNode& node);

}  // namespace vortex
