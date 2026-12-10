#include "Benchmark.h"
#include "ExternalSort.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

template <typename Func>
SortMetrics runRepeated(
    const std::string& experiment,
    int repeats,
    const fs::path& inputPath,
    const fs::path& referenceOut,
    Func&& fn
) {
    std::vector<double> times;
    std::vector<double> mems;
    times.reserve(static_cast<std::size_t>(repeats));
    mems.reserve(static_cast<std::size_t>(repeats));

    SortMetrics last;
    fs::path lastOutputPath;

    for (int r = 0; r < repeats; ++r) {
        auto pairRes = fn();
        last = pairRes.first;
        lastOutputPath = pairRes.second;
        times.push_back(last.executionTimeSeconds);
        mems.push_back(last.peakMemoryMiB);
    }

    const double avgTime = std::accumulate(times.begin(), times.end(), 0.0) / static_cast<double>(times.size());
    double sqSum = 0.0;
    for (double t : times) {
        sqSum += (t - avgTime) * (t - avgTime);
    }
    const double stdTime = times.size() > 1
        ? std::sqrt(sqSum / static_cast<double>(times.size() - 1))
        : 0.0;

    const double avgMem = std::accumulate(mems.begin(), mems.end(), 0.0) / static_cast<double>(mems.size());

    const bool checkStability = (last.totalRecords <= 100000);
    ValidationResult val = validateSortedOutput(inputPath, lastOutputPath, referenceOut, checkStability);

    last.experiment = experiment;
    last.executionTimeSeconds = avgTime;
    last.stdTimeSeconds = stdTime;
    last.peakMemoryMiB = avgMem;
    last.correctnessStatus = val.passed ? "PASS" : "FAIL";
    return last;
}

} // namespace

void exportBenchmarksCsv(const std::vector<SortMetrics>& rows, const fs::path& csvPath) {
    if (csvPath.has_parent_path()) {
        fs::create_directories(csvPath.parent_path());
    }
    std::ofstream out(csvPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Unable to open benchmark CSV for writing: " + csvPath.string());
    }

    out << "experiment,algorithm,total_records,memory_budget,merge_fan_in,"
        << "initial_runs,merge_passes,avg_execution_time_s,std_execution_time_s,"
        << "estimated_reads,estimated_writes,estimated_total_io,peak_memory_mib,correctness_status\n";

    out << std::fixed << std::setprecision(6);
    for (const auto& r : rows) {
        out << r.experiment << ","
            << r.algorithm << ","
            << r.totalRecords << ","
            << r.memoryBudget << ","
            << r.mergeFanIn << ","
            << r.initialRuns << ","
            << r.mergePasses << ","
            << r.executionTimeSeconds << ","
            << r.stdTimeSeconds << ","
            << r.estimatedReads << ","
            << r.estimatedWrites << ","
            << (r.estimatedReads + r.estimatedWrites) << ","
            << std::setprecision(4) << r.peakMemoryMiB << std::setprecision(6) << ","
            << r.correctnessStatus << "\n";
    }
    out.flush();
    if (!out) {
        throw std::runtime_error("I/O error writing benchmark CSV: " + csvPath.string());
    }
}

std::vector<SortMetrics> runBenchmarkSuite(
    const fs::path& runsDir,
    const fs::path& resultsDir,
    int repeats
) {
    const std::vector<long long> datasetSizes = {1000, 5000, 10000, 50000, 100000, 500000};
    const std::vector<std::size_t> memoryBudgets = {100, 500, 1000, 5000, 10000};
    const std::vector<std::size_t> fanIns = {2, 4, 8, 16, 32, 64};

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tmpDir = fs::temp_directory_path() / ("cpp_bench_" + std::to_string(stamp));
    fs::create_directories(tmpDir);
    fs::create_directories(runsDir);
    fs::create_directories(resultsDir);

    std::vector<SortMetrics> allRows;
    std::vector<fs::path> datasetPaths(datasetSizes.size());
    std::vector<fs::path> refOutPaths(datasetSizes.size());

    try {
        for (std::size_t i = 0; i < datasetSizes.size(); ++i) {
            datasetPaths[i] = tmpDir / ("logs_" + std::to_string(datasetSizes[i]) + ".csv");
            generateLogDataset(datasetPaths[i], datasetSizes[i], 42ULL, "realistic");
        }

        // 1. Input Size Scaling (In-Memory vs External at M=1,000, 5,000, 10,000)
        for (std::size_t i = 0; i < datasetSizes.size(); ++i) {
            const long long n = datasetSizes[i];
            const fs::path& inPath = datasetPaths[i];
            const fs::path imOut = tmpDir / ("im_out_" + std::to_string(n) + ".csv");
            refOutPaths[i] = imOut;

            SortMetrics imRes = runRepeated("size_scaling", repeats, inPath, fs::path(), [&]() {
                return std::make_pair(inMemorySort(inPath, imOut), imOut);
            });
            std::cout << "[SizeScaling] in_memory N=" << std::setw(7) << n
                      << " | time=" << std::fixed << std::setprecision(4) << imRes.executionTimeSeconds << "s"
                      << " | peak=" << std::setprecision(2) << imRes.peakMemoryMiB << " MiB"
                      << " | " << imRes.correctnessStatus << "\n";
            allRows.push_back(imRes);

            for (std::size_t budget : {std::size_t{1000}, std::size_t{5000}, std::size_t{10000}}) {
                const fs::path extOut = tmpDir / ("ext_out_" + std::to_string(n) + "_m" + std::to_string(budget) + ".csv");
                SortMetrics extRes = runRepeated("size_scaling", repeats, inPath, imOut, [&]() {
                    return std::make_pair(externalSort(inPath, extOut, budget, 4, runsDir, true), extOut);
                });
                std::cout << "[SizeScaling] external  N=" << std::setw(7) << n
                          << " M=" << std::setw(6) << budget << " K=4"
                          << " | runs=" << std::setw(4) << extRes.initialRuns
                          << " passes=" << extRes.mergePasses
                          << " | time=" << std::setprecision(4) << extRes.executionTimeSeconds << "s"
                          << " | peak=" << std::setprecision(2) << extRes.peakMemoryMiB << " MiB"
                          << " | " << extRes.correctnessStatus << "\n";
                allRows.push_back(extRes);
            }
        }

        // 2. Memory Budget Sweep across all 5 budgets (N=10,000, 50,000, 100,000)
        for (std::size_t idx : {std::size_t{2}, std::size_t{3}, std::size_t{4}}) {
            const long long n = datasetSizes[idx];
            const fs::path& inPath = datasetPaths[idx];
            const fs::path& refOut = refOutPaths[idx];
            for (std::size_t budget : memoryBudgets) {
                const fs::path extOut = tmpDir / ("memsweep_" + std::to_string(n) + "_m" + std::to_string(budget) + ".csv");
                SortMetrics res = runRepeated("memory_sweep", repeats, inPath, refOut, [&]() {
                    return std::make_pair(externalSort(inPath, extOut, budget, 4, runsDir, true), extOut);
                });
                std::cout << "[MemSweep]    external  N=" << std::setw(7) << n
                          << " M=" << std::setw(6) << budget << " K=4"
                          << " | runs=" << std::setw(4) << res.initialRuns
                          << " passes=" << res.mergePasses
                          << " | time=" << std::setprecision(4) << res.executionTimeSeconds << "s"
                          << " | " << res.correctnessStatus << "\n";
                allRows.push_back(res);
            }
        }

        // 3. K-Way Merge Fan-In Sweep (N=50,000, M=500 -> 100 runs)
        {
            const fs::path& inPath = datasetPaths[3];
            const fs::path& refOut = refOutPaths[3];
            for (std::size_t k : fanIns) {
                const fs::path extOut = tmpDir / ("fansweep_k" + std::to_string(k) + ".csv");
                SortMetrics res = runRepeated("fan_in_sweep", repeats, inPath, refOut, [&]() {
                    return std::make_pair(externalSort(inPath, extOut, 500, k, runsDir, true), extOut);
                });
                std::cout << "[FanInSweep]  external  N= 50000 M=   500 K=" << std::setw(2) << k
                          << " | runs=" << std::setw(4) << res.initialRuns
                          << " passes=" << res.mergePasses
                          << " | time=" << std::setprecision(4) << res.executionTimeSeconds << "s"
                          << " | " << res.correctnessStatus << "\n";
                allRows.push_back(res);
            }
        }
    } catch (...) {
        std::error_code ec;
        fs::remove_all(tmpDir, ec);
        throw;
    }

    std::error_code ec;
    fs::remove_all(tmpDir, ec);

    const fs::path csvPath = resultsDir / "benchmark_results.csv";
    exportBenchmarksCsv(allRows, csvPath);
    std::cout << "\nExported benchmark CSV -> " << csvPath.string() << "\n";
    return allRows;
}
