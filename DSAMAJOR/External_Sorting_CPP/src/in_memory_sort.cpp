#include "ExternalSort.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

SortMetrics inMemorySort(const fs::path& inputPath, const fs::path& outputPath) {
    if (!fs::exists(inputPath)) {
        throw std::runtime_error("Input file does not exist: " + inputPath.string());
    }
    if (outputPath.has_parent_path()) {
        fs::create_directories(outputPath.parent_path());
    }

    auto startTime = std::chrono::steady_clock::now();

    std::ifstream in(inputPath, std::ios::in);
    if (!in.is_open()) {
        throw std::runtime_error("Unable to open input file: " + inputPath.string());
    }

    std::vector<LogRecord> records;
    std::string line;
    long long seqNum = 0;
    bool firstNonEmpty = true;
    long long estimatedReads = 0;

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
            records.push_back(std::move(rec));
            ++seqNum;
            ++estimatedReads;
        }
    }
    in.close();

    // Measure exact working-set memory before sorting
    const std::size_t peakBytes = estimateRecordVectorBytes(records);

    // Deterministic O(N log N) internal sort using primary timestamp and secondary sequenceNumber
    std::sort(records.begin(), records.end(), LogRecordComparator{});

    std::ofstream out(outputPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Unable to open output file: " + outputPath.string());
    }

    out << "timestamp,level,message\n";
    long long estimatedWrites = 0;
    for (const auto& rec : records) {
        out << formatLogCsvLine(rec) << "\n";
        ++estimatedWrites;
    }
    out.flush();
    if (!out) {
        throw std::runtime_error("Write error on output file: " + outputPath.string());
    }

    auto endTime = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(endTime - startTime).count();

    SortMetrics metrics;
    metrics.algorithm = "in_memory";
    metrics.totalRecords = static_cast<long long>(records.size());
    metrics.memoryBudget = records.size();
    metrics.initialRuns = records.empty() ? 0 : 1;
    metrics.mergePasses = 0;
    metrics.mergeFanIn = 0;
    metrics.executionTimeSeconds = elapsed;
    metrics.estimatedReads = estimatedReads;
    metrics.estimatedWrites = estimatedWrites;
    metrics.peakMemoryMiB = static_cast<double>(peakBytes) / (1024.0 * 1024.0);
    return metrics;
}
