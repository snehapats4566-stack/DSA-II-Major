#ifndef K_WAY_MERGE_H
#define K_WAY_MERGE_H

#include "LogRecord.h"
#include <cstddef>
#include <filesystem>
#include <vector>

/**
 * Entry stored inside the std::priority_queue Min Heap during K-way merge.
 */
struct HeapNode {
    long long timestamp = 0;
    long long sequenceNumber = 0;
    std::size_t runIndex = 0;
    LogRecord record;
};

/**
 * Custom Min-Heap comparator for std::priority_queue (which is a max-heap by default).
 * Returns true if 'a' has LOWER priority (i.e., larger key) than 'b'.
 */
struct MinHeapComparator {
    bool operator()(const HeapNode& a, const HeapNode& b) const {
        if (a.timestamp != b.timestamp) {
            return a.timestamp > b.timestamp;
        }
        if (a.sequenceNumber != b.sequenceNumber) {
            return a.sequenceNumber > b.sequenceNumber;
        }
        return a.runIndex > b.runIndex;
    }
};

struct MergeStats {
    std::size_t mergePasses = 0;
    std::size_t fanIn = 0;
    long long recordsRead = 0;
    long long recordsWritten = 0;
    std::size_t peakHeapSize = 0;
    double peakMergeMemoryMiB = 0.0;
};

/**
 * Merge up to batch.size() sorted run files in one pass using a Min Heap.
 */
MergeStats kWayMergeSinglePass(
    const std::vector<std::filesystem::path>& runPaths,
    const std::filesystem::path& outputPath,
    bool hasSeqColumn = false,
    bool writeSeqColumn = false,
    bool writeHeader = true
);

/**
 * Perform balanced multi-pass K-way merge across arbitrary sorted run files.
 * Handles 0 runs, 1 run, empty runs, and duplicate timestamps deterministically.
 */
MergeStats kWayMergeMultiPass(
    const std::vector<std::filesystem::path>& runPaths,
    const std::filesystem::path& outputPath,
    std::size_t fanInK,
    const std::filesystem::path& tempDir,
    bool hasSeqColumn = true,
    bool cleanup = true,
    bool writeHeader = true
);

#endif // K_WAY_MERGE_H
