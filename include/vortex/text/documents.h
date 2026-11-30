#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "vortex/storage/snapshot.h"

namespace vortex {

struct Document {
    DocInfo info;
    std::vector<std::string> tokens;  // every word, in order
};

// All .txt files under the folder, sorted by path. Scan errors become warnings.
std::vector<std::filesystem::path> listTextFiles(const std::string& folder, std::vector<std::string>& warnings);

// Size and modification time only; -1 and 0 if unknown.
DocInfo statDocument(const std::filesystem::path& path);

// Reads and tokenizes one file. Returns false, with a warning, if unreadable.
bool readDocument(const std::filesystem::path& path, const std::string& folder, Document& out,
                  std::vector<std::string>& warnings);

}  // namespace vortex
