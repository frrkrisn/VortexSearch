#include "vortex/text/documents.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <sstream>

#include "vortex/text/tokenizer.h"

namespace vortex {

using namespace std;
namespace fs = std::filesystem;

namespace {

// Calendar year, in local time, of a file's last modification. C++17 has no direct
// conversion from the file clock, so the offset between the two clocks is used.
int yearOf(fs::file_time_type time) {
    using namespace std::chrono;
    auto system = time_point_cast<system_clock::duration>(time - fs::file_time_type::clock::now() +
                                                          system_clock::now());
    time_t seconds = system_clock::to_time_t(system);
    tm local{};
#ifdef _WIN32
    bool ok = localtime_s(&local, &seconds) == 0;
#else
    bool ok = localtime_r(&seconds, &local) != nullptr;
#endif
    return ok ? local.tm_year + 1900 : -1;
}

}  // namespace

vector<fs::path> listTextFiles(const string& folder, vector<string>& warnings) {
    vector<fs::path> files;
    error_code ec;
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        error_code typeError;
        if (it->is_regular_file(typeError) && it->path().extension() == ".txt") files.push_back(it->path());
    }
    if (ec) warnings.push_back("Stopped scanning '" + folder + "': " + ec.message());
    sort(files.begin(), files.end());
    return files;
}

DocInfo statDocument(const fs::path& path) {
    DocInfo info;
    error_code sizeError, timeError;
    auto bytes = fs::file_size(path, sizeError);
    auto modified = fs::last_write_time(path, timeError);
    if (!sizeError) info.bytes = static_cast<long long>(bytes);
    if (!timeError) {
        info.modified = static_cast<long long>(modified.time_since_epoch().count());
        info.year = yearOf(modified);
    }
    return info;
}

bool readDocument(const fs::path& path, const string& folder, Document& out, vector<string>& warnings) {
    ifstream in(path, ios::binary);
    if (!in) {
        warnings.push_back("Skipped unreadable file: " + path.string());
        return false;
    }
    stringstream stream;
    stream << in.rdbuf();
    string content = stream.str();

    out.info = statDocument(path);
    if (out.info.bytes < 0 || out.info.year < 0) warnings.push_back("No size or date for: " + path.string());
    out.info.name = path.lexically_relative(folder).string();  // text only, no disk access
    out.tokens = tokenize(content);
    out.info.length = static_cast<int>(out.tokens.size());

    size_t start = content.find_first_not_of(" \t\r\n");
    size_t lineEnd = start == string::npos ? string::npos : content.find('\n', start);
    out.info.titleLength =
        start == string::npos ? 0 : static_cast<int>(tokenize(content.substr(start, lineEnd - start)).size());
    return true;
}

}  // namespace vortex
