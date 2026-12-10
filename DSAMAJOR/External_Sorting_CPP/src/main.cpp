#include "Benchmark.h"
#include "ExternalSort.h"
#include "LogRecord.h"

#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static void printFilePreview(const fs::path& path, const std::string& label, int maxLines = 12) {
    std::cout << "\n--- " << label << " (" << path.string() << ") ---\n";
    std::ifstream in(path);
    std::string line;
    int count = 0;
    while (count < maxLines && std::getline(in, line)) {
        std::cout << line << "\n";
        ++count;
    }
}

int main(int argc, char* argv[]) {
    try {
        int repeats = 3;
        bool skipBenchmarks = false;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--skip-benchmarks") {
                skipBenchmarks = true;
            } else if (arg == "--repeats" && i + 1 < argc) {
                repeats = std::stoi(argv[++i]);
                if (repeats < 1) repeats = 1;
            }
        }

        const fs::path root = fs::current_path();
        const fs::path dataDir = root / "data";
        const fs::path runsDir = root / "runs";
        const fs::path outputDir = root / "output";
        const fs::path resultsDir = root / "results";
        fs::create_directories(dataDir);
        fs::create_directories(runsDir);
        fs::create_directories(outputDir);
        fs::create_directories(resultsDir);

        std::cout << "====================================================================\n"
                  << "  EXTERNAL SORTING FOR HUGE LOG FILES (C++17 DSA IMPLEMENTATION)\n"
                  << "====================================================================\n";

        // 1. Sample demonstration
        const fs::path sampleInput = dataDir / "sample_logs.csv";
        const fs::path generatedLogs = dataDir / "generated_logs.csv";
        createCanonicalSampleFile(sampleInput);
        generateLogDataset(generatedLogs, 10000, 42ULL, "realistic");

        const fs::path sampleInMemOut = outputDir / "sample_sorted_in_memory.csv";
        const fs::path sampleExtOut = outputDir / "sample_sorted_external.csv";

        SortMetrics imSample = inMemorySort(sampleInput, sampleInMemOut);
        SortMetrics extSample = externalSort(sampleInput, sampleExtOut, 3, 2, runsDir, true);
        ValidationResult sampleVal = validateSortedOutput(sampleInput, sampleExtOut, sampleInMemOut, true);

        printFilePreview(sampleInput, "Sample Input");
        printFilePreview(sampleExtOut, "Sorted Output (External Sort, M=3, K=2)");
        std::cout << "\nSample In-Memory : " << imSample.totalRecords << " records in "
                  << std::fixed << std::setprecision(6) << imSample.executionTimeSeconds << "s\n";
        std::cout << "Sample External  : " << extSample.totalRecords << " records | runs="
                  << extSample.initialRuns << " | passes=" << extSample.mergePasses
                  << " | time=" << extSample.executionTimeSeconds << "s | validation="
                  << (sampleVal.passed ? "PASS" : "FAIL") << "\n";

        // 2. Automated correctness testing (all 10 cases)
        std::cout << "\n=== AUTOMATED CORRECTNESS TESTS (10 CASES) ===\n";
        std::vector<TestCaseReport> tests = runAllCorrectnessTests(runsDir);
        int passedCount = 0;
        for (const auto& t : tests) {
            if (t.passed) ++passedCount;
            std::cout << "[" << (t.passed ? "PASS" : "FAIL") << "] "
                      << std::left << std::setw(22) << t.testName
                      << " | N=" << std::right << std::setw(5) << t.records
                      << " M=" << std::setw(3) << t.memoryBudget
                      << " K=" << t.fanIn
                      << " runs=" << std::setw(3) << t.initialRuns
                      << " passes=" << t.mergePasses
                      << " | " << t.detail << "\n";
        }
        std::cout << "Correctness Summary: " << passedCount << "/" << tests.size() << " tests passed.\n";
        if (passedCount != static_cast<int>(tests.size())) {
            std::cerr << "ERROR: One or more correctness tests failed!\n";
            return 1;
        }

        // 3. Benchmarks
        if (!skipBenchmarks) {
            std::cout << "\n=== C++ BENCHMARK SUITE (" << repeats << " REPEATS PER CONFIGURATION) ===\n";
            runBenchmarkSuite(runsDir, resultsDir, repeats);
        }

        // Verify temporary run workspace cleanup
        std::size_t leftoverRuns = 0;
        for (const auto& entry : fs::directory_iterator(runsDir)) {
            (void)entry;
            ++leftoverRuns;
        }
        std::cout << "Temporary workspace check: runs/ contains " << leftoverRuns << " leftover entries.\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Fatal error: " << ex.what() << "\n";
        return 1;
    }
}
