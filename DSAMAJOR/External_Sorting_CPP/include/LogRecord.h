#ifndef LOG_RECORD_H
#define LOG_RECORD_H

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

/**
 * Represents a single server log record.
 * Sorted primarily by timestamp and secondarily by sequenceNumber
 * so that duplicate timestamps maintain deterministic original order.
 */
struct LogRecord {
    long long timestamp = 0;
    std::string level;
    std::string message;
    long long sequenceNumber = 0;
};

/**
 * Deterministic ascending comparator for LogRecord.
 */
struct LogRecordComparator {
    bool operator()(const LogRecord& a, const LogRecord& b) const {
        if (a.timestamp != b.timestamp) {
            return a.timestamp < b.timestamp;
        }
        return a.sequenceNumber < b.sequenceNumber;
    }
};

/**
 * Execution and I/O metrics collected from sorting / benchmarking runs.
 */
struct SortMetrics {
    std::string experiment;
    std::string algorithm;
    long long totalRecords = 0;
    std::size_t memoryBudget = 0;
    std::size_t mergeFanIn = 0;
    std::size_t initialRuns = 0;
    std::size_t mergePasses = 0;
    double executionTimeSeconds = 0.0;
    double stdTimeSeconds = 0.0;
    long long estimatedReads = 0;
    long long estimatedWrites = 0;
    double peakMemoryMiB = 0.0;
    std::string correctnessStatus = "PENDING";
};

// Dataset generation utilities (implemented in generate_logs.cpp)
void generateLogDataset(
    const std::filesystem::path& outputPath,
    long long numRecords,
    unsigned long long seed = 42ULL,
    const std::string& mode = "realistic"
);

void createCanonicalSampleFile(const std::filesystem::path& outputPath);

// CSV parsing and serialization helpers
bool parseLogCsvLine(const std::string& line, LogRecord& outRecord, long long seqNum);
std::string formatLogCsvLine(const LogRecord& rec);
std::size_t estimateRecordVectorBytes(const std::vector<LogRecord>& records);

#endif // LOG_RECORD_H
