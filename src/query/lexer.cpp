#include "vortex/query/lexer.h"

#include <cctype>

namespace vortex {

using namespace std;

vector<QueryToken> lexQuery(const string& s, string& error) {
    using Type = QueryToken::Type;
    auto isSpace = [](char c) { return isspace((unsigned char)c) != 0; };
    vector<QueryToken> out;
    error.clear();
    size_t i = 0;
    while (i < s.size()) {
        char c = s[i];
        if (isSpace(c)) i++;
        else if (c == '(') { out.push_back({Type::Open, "("}); i++; }
        else if (c == ')') { out.push_back({Type::Close, ")"}); i++; }
        else if (c == '"') {
            size_t end = s.find('"', i + 1);
            if (end == string::npos) { error = "Missing closing quote."; break; }
            out.push_back({Type::Phrase, s.substr(i + 1, end - i - 1)});
            i = end + 1;
        } else if (c == '-') {
            // A '-' directly before something excludes it. A lone '-' is ignored.
            if (i + 1 < s.size() && !isSpace(s[i + 1]) && s[i + 1] != ')') out.push_back({Type::Minus, "-"});
            i++;
        } else {
            size_t end = i;
            while (end < s.size() && !isSpace(s[end]) && s[end] != '(' && s[end] != ')' && s[end] != '"') end++;
            out.push_back({Type::Word, s.substr(i, end - i)});
            i = end;
        }
    }
    out.push_back({Type::End, ""});
    return out;
}

}  // namespace vortex
