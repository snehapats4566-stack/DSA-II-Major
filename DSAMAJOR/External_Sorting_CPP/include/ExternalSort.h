#ifndef EXTERNAL_SORT_H
#define EXTERNAL_SORT_H

#include "LogRecord.h"
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

/**
 * In-Memory Sorting baseline: loads all records into std::vector<LogRecord>,
 * sorts using std::sort(), measures execution time and working-set memory, and saves output.
 */
SortMetrics inMemorySort(
    const std::filesystem::path& inputPath,
    const std::filesystem::path& outputPath
);

/**
 * External Merge Sort: streams chunks of size <= memoryBudget, sorts each chunk
 * with std::sort(), writes temporary sorted run files, and merges via K-Way Merge.
 */
SortMetrics externalSort(
    const std::filesystem::path& inputPath,
    const std::filesystem::path& outputPath,
    std::size_t memoryBudget,
    std::size_t mergeFanIn,
    const std::filesystem::path& runsDir,
    bool cleanup = true
);

/**
 * Correctness validation & automated test structures (implemented in validation.cpp).
 */
struct ValidationResult {
    bool passed = false;
    bool isSorted = false;
    bool countMatches = false;
    bool multisetMatches = false;
    bool deterministicEqualKeys = false;
    bool matchesReference = true;
    long long inputCount = 0;
    long long outputCount = 0;
    std::vector<std::string> errors;
};

struct TestCaseReport {
    std::string testName;
    long long records = 0;
    std::size_t memoryBudget = 0;
    std::size_t fanIn = 0;
    std::size_t initialRuns = 0;
    std::size_t mergePasses = 0;
    bool passed = false;
    std::string detail;
};

ValidationResult validateSortedOutput(
    const std::filesystem::path& inputPath,
    const std::filesystem::path& outputPath,
    const std::filesystem::path& referenceOutputPath = std::filesystem::path(),
    bool checkEqualKeyStability = true
);

std::vector<TestCaseReport> runAllCorrectnessTests(
    const std::filesystem::path& runsDir
);

#endif // EXTERNAL_SORT_H
