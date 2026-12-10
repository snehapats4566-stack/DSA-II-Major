#include "ExternalSort.h"
#include "KWayMerge.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::atomic<unsigned long long> gWorkspaceCounter{0};

/**
 * RAII guard guaranteeing temporary run directories and files are cleaned up.
 */
class TempWorkspaceGuard {
public:
    TempWorkspaceGuard(const fs::path& baseDir, bool cleanupEnabled)
        : cleanup_(cleanupEnabled) {
        fs::create_directories(baseDir);
        const auto nowTicks = std::chrono::steady_clock::now().time_since_epoch().count();
        const unsigned long long id = gWorkspaceCounter.fetch_add(1, std::memory_order_relaxed);
        dir_ = baseDir / ("ext_ws_" + std::to_string(nowTicks) + "_" + std::to_string(id));
        fs::create_directories(dir_);
    }

    ~TempWorkspaceGuard() {
        if (cleanup_ && !dir_.empty()) {
            std::error_code ec;
            fs::remove_all(dir_, ec);
        }
    }

    TempWorkspaceGuard(const TempWorkspaceGuard&) = delete;
    TempWorkspaceGuard& operator=(const TempWorkspaceGuard&) = delete;

    const fs::path& path() const { return dir_; }

private:
    fs::path dir_;
    bool cleanup_;
};

long long flushSortedChunk(const fs::path& runPath, std::vector<LogRecord>& chunk) {
    // Sort chunk independently using std::sort() and deterministic LogRecordComparator
    std::sort(chunk.begin(), chunk.end(), LogRecordComparator{});

    std::ofstream out(runPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Failed to create temporary sorted run: " + runPath.string());
    }
    out << "seq_num,timestamp,level,message\n";
    long long written = 0;
    for (const auto& rec : chunk) {
        out << rec.sequenceNumber << "," << formatLogCsvLine(rec) << "\n";
        ++written;
    }
    out.flush();
    if (!out) {
        throw std::runtime_error("Failed writing temporary run file: " + runPath.string());
    }
    return written;
}

} // namespace

SortMetrics externalSort(
    const fs::path& inputPath,
    const fs::path& outputPath,
    std::size_t memoryBudget,
    std::size_t mergeFanIn,
    const fs::path& runsDir,
    bool cleanup
) {
    if (memoryBudget < 1) {
        throw std::invalid_argument("memoryBudget must be >= 1");
    }
    if (mergeFanIn < 2) {
        throw std::invalid_argument("mergeFanIn must be >= 2");
    }
    if (!fs::exists(inputPath)) {
        throw std::runtime_error("Input file does not exist: " + inputPath.string());
    }
    if (outputPath.has_parent_path()) {
        fs::create_directories(outputPath.parent_path());
    }

    auto startTime = std::chrono::steady_clock::now();

    TempWorkspaceGuard workspace(runsDir, cleanup);
    std::ifstream in(inputPath, std::ios::in);
    if (!in.is_open()) {
        throw std::runtime_error("Unable to open input file: " + inputPath.string());
    }

    std::vector<LogRecord> chunk;
    chunk.reserve(std::min<std::size_t>(memoryBudget, 100000));
    std::vector<fs::path> runFiles;

    std::string line;
    long long seqNum = 0;
    long long totalRecords = 0;
    long long phase1Reads = 0;
    long long phase1Writes = 0;
    std::size_t peakChunkBytes = 0;
    std::size_t runCounter = 0;
    bool firstNonEmpty = true;

    // Phase 1: Stream input file line-by-line into fixed-budget chunks (never full file in RAM)
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (firstNonEmpty) {
            firstNonEmpty = false;
            if (line.rfind("timestamp", 0) == 0) {
                continue;
            }
        }

        LogRecord rec;
        if (parseLogCsvLine(line, rec, seqNum)) {
            chunk.push_back(std::move(rec));
            ++seqNum;
            ++totalRecords;
            ++phase1Reads;

            if (chunk.size() >= memoryBudget) {
                peakChunkBytes = std::max(peakChunkBytes, estimateRecordVectorBytes(chunk));
                fs::path runPath = workspace.path() / ("run_" + std::to_string(runCounter++) + ".tmp");
                phase1Writes += flushSortedChunk(runPath, chunk);
                runFiles.push_back(std::move(runPath));
                chunk.clear();
            }
        }
    }
    in.close();

    if (!chunk.empty()) {
        peakChunkBytes = std::max(peakChunkBytes, estimateRecordVectorBytes(chunk));
        fs::path runPath = workspace.path() / ("run_" + std::to_string(runCounter++) + ".tmp");
        phase1Writes += flushSortedChunk(runPath, chunk);
        runFiles.push_back(std::move(runPath));
        chunk.clear();
    }
    std::vector<LogRecord>().swap(chunk); // Release vector capacity before Phase 2

    // Phase 2: K-way merge all sorted runs using Min Heap
    MergeStats mergeStats = kWayMergeMultiPass(
        runFiles,
        outputPath,
        mergeFanIn,
        workspace.path(),
        true,
        cleanup,
        true
    );

    auto endTime = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(endTime - startTime).count();
    const double chunkPeakMiB = static_cast<double>(peakChunkBytes) / (1024.0 * 1024.0);

    SortMetrics metrics;
    metrics.algorithm = "external_sort";
    metrics.totalRecords = totalRecords;
    metrics.memoryBudget = memoryBudget;
    metrics.mergeFanIn = mergeFanIn;
    metrics.initialRuns = runFiles.size();
    metrics.mergePasses = mergeStats.mergePasses;
    metrics.executionTimeSeconds = elapsed;
    metrics.estimatedReads = phase1Reads + mergeStats.recordsRead;
    metrics.estimatedWrites = phase1Writes + mergeStats.recordsWritten;
    metrics.peakMemoryMiB = std::max(chunkPeakMiB, mergeStats.peakMergeMemoryMiB);
    return metrics;
}
