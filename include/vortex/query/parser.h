#pragma once
#include <string>

#include "vortex/query/ast.h"

namespace vortex {

struct ParseResult {
    QueryPtr root;      // null for an empty query or on error
    std::string error;  // non-empty if the query is invalid
};

// Recursive-descent parser.
//   group := and ( [OR] and )*
//   and   := unary ( AND unary )*           (andByDefault: AND is optional)
//   unary := ( NOT | - ) unary | primary
//   primary := '(' group ')' | "phrase" | word | prefix* | *suffix | filter
// Inside a group, an exclusion or filter that is not joined by an explicit OR
// restricts the whole group: "a b -c" means (a OR b) AND NOT c.
ParseResult parseQuery(const std::string& input, bool andByDefault = false);

}  // namespace vortex
