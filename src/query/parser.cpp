#include "vortex/query/parser.h"

#include <cctype>

#include "vortex/query/lexer.h"
#include "vortex/text/tokenizer.h"

namespace vortex {

using namespace std;

namespace {

using Token = QueryToken::Type;
using Type = QueryNode::Type;

constexpr int MAX_DEPTH = 100;  // limits recursion on hostile input

class Parser {
    const vector<QueryToken>& tokens;
    size_t at = 0;
    bool andByDefault;
    int depth = 0;

public:
    string error;

    Parser(const vector<QueryToken>& t, bool a) : tokens(t), andByDefault(a) {}

    const QueryToken& peek() const { return tokens[at]; }
    bool isKeyword(const char* k) const { return peek().type == Token::Word && peek().text == k; }
    bool startsUnary() const {
        Token t = peek().type;
        if (t == Token::End || t == Token::Close) return false;
        return !isKeyword("AND") && !isKeyword("OR");
    }

    QueryPtr fail(const string& message) {
        if (error.empty()) error = message;
        return nullptr;
    }

    static QueryPtr combine(Type type, vector<QueryPtr> items) {
        if (items.size() == 1) return move(items[0]);
        auto node = make_unique<QueryNode>(type);
        node->children = move(items);
        return node;
    }

    QueryPtr group() {
        vector<QueryPtr> items;
        vector<bool> joinedByOr;
        bool pendingOr = false;
        while (true) {
            QueryPtr item = conjunction();
            if (!item) return nullptr;
            items.push_back(move(item));
            joinedByOr.push_back(pendingOr);
            if (isKeyword("OR")) {
                at++;
                joinedByOr.back() = true;
                pendingOr = true;
                if (!startsUnary()) return fail("OR needs something on both sides.");
            } else if (startsUnary()) {
                pendingOr = false;
            } else break;
        }
        vector<QueryPtr> optional, required;
        for (size_t i = 0; i < items.size(); i++) {
            bool restricts = !joinedByOr[i] && (items[i]->type == Type::Not || items[i]->type == Type::Filter);
            (restricts ? required : optional).push_back(move(items[i]));
        }
        if (required.empty()) return combine(Type::Or, move(optional));
        if (!optional.empty()) required.insert(required.begin(), combine(Type::Or, move(optional)));
        return combine(Type::And, move(required));
    }

    QueryPtr conjunction() {
        vector<QueryPtr> items;
        while (true) {
            QueryPtr item = unary();
            if (!item) return nullptr;
            items.push_back(move(item));
            if (isKeyword("AND")) {
                at++;
                if (!startsUnary()) return fail("AND needs something on both sides.");
            } else if (!(andByDefault && startsUnary())) break;
        }
        return combine(Type::And, move(items));
    }

    QueryPtr unary() {
        if (peek().type == Token::Minus || isKeyword("NOT")) {
            at++;
            if (++depth > MAX_DEPTH) return fail("Query is nested too deeply.");
            QueryPtr child = unary();
            depth--;
            if (!child) return nullptr;
            auto node = make_unique<QueryNode>(Type::Not);
            node->children.push_back(move(child));
            return node;
        }
        return primary();
    }

    QueryPtr primary() {
        const QueryToken& t = peek();
        if (t.type == Token::Open) {
            at++;
            if (++depth > MAX_DEPTH) return fail("Query is nested too deeply.");
            if (peek().type == Token::Close) return fail("Empty brackets.");
            QueryPtr inner = group();
            depth--;
            if (!inner) return nullptr;
            if (peek().type != Token::Close) return fail("Missing ')'.");
            at++;
            return inner;
        }
        if (t.type == Token::Phrase) {
            at++;
            if (t.text.find('*') != string::npos) return fail("Wildcards are not supported inside phrases.");
            return make_unique<QueryNode>(Type::Phrase, t.text);
        }
        if (t.type != Token::Word || isKeyword("AND") || isKeyword("OR"))
            return fail(t.type == Token::End ? "The query ends too early." : "Unexpected '" + t.text + "'.");
        at++;
        return word(t.text);
    }

    QueryPtr word(const string& text) {
        if (looksLikeFilter(text)) {
            auto node = make_unique<QueryNode>(Type::Filter, text);
            string message;
            if (!parseFilter(text, node->filter, message)) return fail(message);
            return node;
        }
        if (text.find('*') == string::npos) return make_unique<QueryNode>(Type::Word, text);

        bool leading = text.front() == '*', trailing = text.back() == '*';
        string stem = text.size() > 1 ? text.substr(leading ? 1 : 0, text.size() - 1) : "";
        auto parts = tokenize(stem);
        string lowered = stem;
        for (char& c : lowered) c = (char)tolower((unsigned char)c);
        if (leading == trailing || parts.size() != 1 || parts[0] != lowered)
            return fail("Bad wildcard '" + text + "'. Use word* or *word.");
        return make_unique<QueryNode>(trailing ? Type::Prefix : Type::Suffix, parts[0]);
    }
};

}  // namespace

ParseResult parseQuery(const string& input, bool andByDefault) {
    ParseResult result;
    auto tokens = lexQuery(input, result.error);
    if (!result.error.empty() || tokens.size() == 1) return result;
    Parser parser(tokens, andByDefault);
    result.root = parser.group();
    if (result.root && parser.peek().type != Token::End) parser.fail("Unexpected ')'.");
    if (!parser.error.empty()) {
        result.root = nullptr;
        result.error = parser.error;
    }
    return result;
}

string toString(const QueryNode& node) {
    switch (node.type) {
        case Type::Word: return node.text;
        case Type::Phrase: return "\"" + node.text + "\"";
        case Type::Prefix: return node.text + "*";
        case Type::Suffix: return "*" + node.text;
        case Type::Filter: return "[" + node.text + "]";
        default: break;
    }
    string out = node.type == Type::And ? "AND(" : node.type == Type::Or ? "OR(" : "NOT(";
    for (size_t i = 0; i < node.children.size(); i++) out += (i ? ", " : "") + toString(*node.children[i]);
    return out + ")";
}

}  // namespace vortex
