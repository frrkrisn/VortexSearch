// VortexSearch - a small CLI search engine over a local folder of .txt files.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "benchmark.h"
#include "evaluate.h"
#include "vortex/cli/repl.h"
#include "vortex/storage/index_store.h"

namespace {

const char* USAGE =
    "Search:\n"
    "  vortex [folder]                  index a folder and search it (default: data/corpus)\n"
    "  vortex --index <saved>           search a saved index\n"
    "Saved index:\n"
    "  vortex index <folder> <saved>    create one (saved must be new or empty)\n"
    "  vortex sync <saved>              store added, changed and deleted files\n"
    "  vortex compact <saved>           merge all segments into one\n"
    "  vortex info <saved>              show its contents\n"
    "Measurements (with either kind of search):\n"
    "  --replay <queries>               time the queries in a file\n"
    "    --repeat <n>                   timed runs per query (default 30)\n"
    "    --compare <a,b,...|all>        written, merge, gallop, adaptive, skip\n"
    "    --csv <file>                   also write per-query results\n"
    "  --evaluate <qrels>               score the ranking methods (NDCG@10, MRR)\n";

int usageError(const std::string& message) {
    std::cerr << message << "\n" << USAGE;
    return 2;
}

// index, sync, compact and info. Returns the exit code.
int runStoreCommand(const std::vector<std::string>& args) {
    const std::string& command = args[0];
    size_t expected = command == "index" ? 3 : 2;
    if (args.size() != expected) return usageError("Wrong number of arguments for " + command);
    vortex::IndexStore store(args.back());
    if (command == "compact") store.compact();
    if (command == "index" || command == "sync") {
        auto report = command == "index" ? store.create(args[1]) : store.sync();
        for (auto& warning : report.warnings) std::cerr << "Warning: " << warning << "\n";
        std::cout << "added " << report.added << ", changed " << report.changed << ", removed " << report.removed
                  << (report.compacted ? ", segments compacted" : "") << "\n";
    }
    auto info = store.info();
    std::cout << "Indexed folder: " << info.folder << "\nDocuments: " << info.documents
              << "\nSegments: " << info.segments << "\nIndex size: " << info.bytes << " bytes\n";
    return 0;
}

int run(int argc, char** argv) {
    using vortex::Strategy;
    std::vector<std::string> args(argv + 1, argv + argc);
    // A folder with one of these names can still be given as ./name
    if (!args.empty() && (args[0] == "index" || args[0] == "sync" || args[0] == "compact" || args[0] == "info"))
        return runStoreCommand(args);

    std::string folder = "data/corpus", saved, replay, judgments;
    vortex::BenchOptions bench;
    bool haveFolder = false, benchOnly = false;

    for (size_t i = 0; i < args.size(); i++) {
        const std::string arg = args[i];
        if (arg == "--help") { std::cout << USAGE; return 0; }
        if (arg.rfind("--", 0) != 0) {
            if (haveFolder) return usageError("Only one folder can be given.");
            folder = arg;
            haveFolder = true;
            continue;
        }
        if (i + 1 >= args.size()) return usageError("Missing value for " + arg);
        const std::string value = args[++i];
        if (arg == "--index") { saved = value; continue; }
        if (arg == "--replay") { replay = value; continue; }
        if (arg == "--evaluate") { judgments = value; continue; }
        benchOnly = true;
        if (arg == "--csv") bench.csvPath = value;
        else if (arg == "--repeat") {
            if (value.empty() || value.size() > 6 || value.find_first_not_of("0123456789") != std::string::npos ||
                std::stoi(value) < 1)
                return usageError("--repeat needs a whole number from 1 to 999999.");
            bench.repeats = std::stoi(value);
        } else if (arg == "--compare") {
            bench.strategies.clear();
            std::stringstream names(value == "all" ? "written,merge,gallop,adaptive,skip" : value);
            for (std::string name; std::getline(names, name, ',');) {
                Strategy s;
                if (!vortex::parseStrategy(name, s)) return usageError("Unknown strategy: " + name);
                bench.strategies.push_back(s);
            }
            if (bench.strategies.empty()) return usageError("--compare needs at least one strategy.");
        } else return usageError("Unknown option: " + arg);
    }
    if (benchOnly && replay.empty()) return usageError("--repeat, --compare and --csv need --replay.");
    if (!replay.empty() && !judgments.empty()) return usageError("Use --replay or --evaluate, not both.");
    if (haveFolder && !saved.empty()) return usageError("Give a folder or --index, not both.");

    if (saved.empty() && !std::filesystem::is_directory(folder)) {
        std::cerr << "Folder not found: " << folder << "\n";
        return 1;
    }
    std::vector<vortex::BenchQuery> queries;
    if (!replay.empty()) {
        std::ifstream in(replay);
        if (!in) { std::cerr << "Cannot open query file: " << replay << "\n"; return 1; }
        queries = vortex::loadQueries(in);
    }
    std::ifstream judgmentFile;
    if (!judgments.empty()) {
        judgmentFile.open(judgments);
        if (!judgmentFile) { std::cerr << "Cannot open judgment file: " << judgments << "\n"; return 1; }
    }

    vortex::Engine engine;
    auto t0 = std::chrono::steady_clock::now();
    if (saved.empty()) engine.build(folder);
    else engine.load(vortex::IndexStore(saved).load());
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    if (saved.empty()) std::cout << "VortexSearch - indexed '" << folder << "' in " << ms << " ms\n";
    else std::cout << "VortexSearch - loaded saved index '" << saved << "' in " << ms << " ms\n";
    for (const auto& warning : engine.warnings()) std::cerr << "Warning: " << warning << "\n";
    vortex::printStats(engine, std::cout);

    if (!replay.empty()) return vortex::runBenchmark(engine, queries, bench, std::cout) ? 0 : 1;
    if (!judgments.empty()) return vortex::runEvaluation(engine, judgmentFile, std::cout) ? 0 : 1;

    vortex::printCommands(std::cout);
    vortex::runRepl(engine, std::cin, std::cout, saved);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {  // damaged index, unreadable folder and so on
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}
