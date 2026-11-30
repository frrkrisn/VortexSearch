#include "vortex/output/html_writer.h"

#include <cstdio>

namespace vortex {

using namespace std;

string escapeHtml(const string& text) {
    string out;
    for (char c : text) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else if (c == '\'') out += "&#39;";
        else out += c;
    }
    return out;
}

string resultsToHtml(const string& query, const vector<Hit>& hits) {
    string page =
        "<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><title>VortexSearch results</title>\n"
        "<style>body{font-family:sans-serif;max-width:48rem;margin:2rem auto;padding:0 1rem}"
        "li{margin-bottom:1rem}small{color:#555}</style></head><body>\n";
    page += "<h1>Results for <code>" + escapeHtml(query) + "</code></h1>\n<ol>\n";
    for (const Hit& hit : hits) {
        char score[48];
        snprintf(score, sizeof score, "%.4f", hit.score);
        // Snippet words are letters and digits only, so brackets are always markers.
        string snippet;
        for (char c : escapeHtml(hit.snippet)) {
            if (c == '[') snippet += "<mark>";
            else if (c == ']') snippet += "</mark>";
            else snippet += c;
        }
        page += "<li><strong>" + escapeHtml(hit.name) + "</strong> <small>score " + score + "</small><br>" +
                snippet + "</li>\n";
    }
    page += "</ol>\n</body></html>\n";
    return page;
}

}  // namespace vortex
