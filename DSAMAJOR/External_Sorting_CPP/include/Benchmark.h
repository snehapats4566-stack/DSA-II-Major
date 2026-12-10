#ifndef BENCHMARK_H
#define BENCHMARK_H

#include "LogRecord.h"
#include <filesystem>
#include <vector>

/**
 * Run all reproducible benchmark suites (Dataset Size Scaling, Memory Budget Sweep,
 * and K-Way Fan-In Sweep), repeating each configuration `repeats` times, and
 * export results to CSV in resultsDir.
 */
std::vector<SortMetrics> runBenchmarkSuite(
    const std::filesystem::path& runsDir,
    const std::filesystem::path& resultsDir,
    int repeats = 3
);

void exportBenchmarksCsv(
    const std::vector<SortMetrics>& rows,
    const std::filesystem::path& csvPath
);

#endif // BENCHMARK_H
