#include "ExternalSort.h"
#include "KWayMerge.h"

#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string makeRecordKey(const LogRecord& rec) {
    return std::to_string(rec.timestamp) + "\x1F" + rec.level + "\x1F" + rec.message;
}

void writeSampleRows(const fs::path& path, const std::vector<LogRecord>& rows) {
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Cannot open test file for writing: " + path.string());
    }
    out << "timestamp,level,message\n";
    for (const auto& rec : rows) {
        out << formatLogCsvLine(rec) << "\n";
    }
}

} // namespace

ValidationResult validateSortedOutput(
    const fs::path& inputPath,
    const fs::path& outputPath,
    const fs::path& referenceOutputPath,
    bool checkEqualKeyStability
) {
    ValidationResult res;
    res.isSorted = true;
    res.deterministicEqualKeys = true;
    res.matchesReference = true;

    std::unordered_map<std::string, long long> inputMultiset;
    std::unordered_map<long long, std::vector<std::string>> inputByTimestamp;

    // 1. Stream input file for count, multiset, and equal-key sequence order
    {
        std::ifstream in(inputPath, std::ios::in);
        if (!in.is_open()) {
            res.errors.push_back("Unable to open input file for validation: " + inputPath.string());
            return res;
        }
        std::string line;
        long long seq = 0;
        bool firstNonEmpty = true;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            if (firstNonEmpty) {
                firstNonEmpty = false;
                if (line.rfind("timestamp", 0) == 0) continue;
            }
            LogRecord rec;
            if (parseLogCsvLine(line, rec, seq)) {
                ++inputMultiset[makeRecordKey(rec)];
                if (checkEqualKeyStability) {
                    inputByTimestamp[rec.timestamp].push_back(rec.level + "\x1F" + rec.message);
                }
                ++res.inputCount;
                ++seq;
            }
        }
    }

    // 2. Stream output file for monotonic sortedness, count, multiset, and stability
    std::unordered_map<std::string, long long> outputMultiset;
    std::unordered_map<long long, std::vector<std::string>> outputByTimestamp;
    {
        std::ifstream out(outputPath, std::ios::in);
        if (!out.is_open()) {
            res.errors.push_back("Unable to open output file for validation: " + outputPath.string());
            return res;
        }
        std::string line;
        long long seq = 0;
        long long prevTs = 0;
        bool hasPrev = false;
        bool firstNonEmpty = true;
        while (std::getline(out, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            if (firstNonEmpty) {
                firstNonEmpty = false;
                if (line.rfind("timestamp", 0) == 0) continue;
            }
            LogRecord rec;
            if (parseLogCsvLine(line, rec, seq)) {
                if (hasPrev && rec.timestamp < prevTs) {
                    res.isSorted = false;
                    res.errors.push_back("Sort order violation at index " + std::to_string(seq));
                }
                prevTs = rec.timestamp;
                hasPrev = true;
                ++outputMultiset[makeRecordKey(rec)];
                if (checkEqualKeyStability) {
                    outputByTimestamp[rec.timestamp].push_back(rec.level + "\x1F" + rec.message);
                }
                ++res.outputCount;
                ++seq;
            }
        }
    }

    res.countMatches = (res.inputCount == res.outputCount);
    if (!res.countMatches) {
        res.errors.push_back("Record count mismatch");
    }

    res.multisetMatches = (inputMultiset == outputMultiset);
    if (!res.multisetMatches) {
        res.errors.push_back("Multiset mismatch: lost or duplicated records detected");
    }

    if (checkEqualKeyStability) {
        if (inputByTimestamp.size() != outputByTimestamp.size()) {
            res.deterministicEqualKeys = false;
            res.errors.push_back("Timestamp key-set mismatch during stability check");
        } else {
            for (const auto& kv : inputByTimestamp) {
                auto it = outputByTimestamp.find(kv.first);
                if (it == outputByTimestamp.end() || it->second != kv.second) {
                    res.deterministicEqualKeys = false;
                    res.errors.push_back("Equal-timestamp order mismatch at ts=" + std::to_string(kv.first));
                    break;
                }
            }
        }
    }

    // 3. Compare line-by-line against reference output (e.g., In-Memory vs External)
    if (!referenceOutputPath.empty()) {
        std::ifstream fOut(outputPath, std::ios::in);
        std::ifstream fRef(referenceOutputPath, std::ios::in);
        if (!fOut.is_open() || !fRef.is_open()) {
            res.matchesReference = false;
            res.errors.push_back("Unable to open reference output for equivalence check");
        } else {
            std::string lOut, lRef;
            long long idx = 0;
            while (true) {
                bool okOut = static_cast<bool>(std::getline(fOut, lOut));
                bool okRef = static_cast<bool>(std::getline(fRef, lRef));
                if (!okOut && !okRef) break;
                if (okOut != okRef || lOut != lRef) {
                    res.matchesReference = false;
                    res.errors.push_back("Reference output mismatch at line " + std::to_string(idx));
                    break;
                }
                ++idx;
            }
        }
    }

    res.passed = res.isSorted && res.countMatches && res.multisetMatches &&
                 res.deterministicEqualKeys && res.matchesReference;
    return res;
}

std::vector<TestCaseReport> runAllCorrectnessTests(const fs::path& runsDir) {
    std::vector<TestCaseReport> reports;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tmpDir = fs::temp_directory_path() / ("cpp_ext_tests_" + std::to_string(stamp));
    fs::create_directories(tmpDir);
    fs::create_directories(runsDir);

    auto runCase = [&](const std::string& name, const fs::path& inPath, std::size_t budget, std::size_t fanIn) {
        const fs::path imOut = tmpDir / (name + "_im.csv");
        const fs::path extOut = tmpDir / (name + "_ext.csv");

        inMemorySort(inPath, imOut);
        SortMetrics extM = externalSort(inPath, extOut, budget, fanIn, runsDir, true);
        ValidationResult val = validateSortedOutput(inPath, extOut, imOut, true);

        TestCaseReport rep;
        rep.testName = name;
        rep.records = extM.totalRecords;
        rep.memoryBudget = budget;
        rep.fanIn = fanIn;
        rep.initialRuns = extM.initialRuns;
        rep.mergePasses = extM.mergePasses;
        rep.passed = val.passed;
        rep.detail = val.passed ? "Sorted + Multiset + Equivalence PASS" :
                     (val.errors.empty() ? "Validation FAIL" : val.errors.front());
        reports.push_back(std::move(rep));
    };

    try {
        // 1. Empty input
        const fs::path p1 = tmpDir / "empty.csv";
        writeSampleRows(p1, {});
        runCase("Empty_input", p1, 5, 2);

        // 2. Single record
        const fs::path p2 = tmpDir / "single.csv";
        writeSampleRows(p2, {{1020, "INFO", "Server started", 0}});
        runCase("Single_record", p2, 5, 2);

        // 3. Already sorted input
        const fs::path p3 = tmpDir / "sorted.csv";
        generateLogDataset(p3, 120, 7ULL, "sorted");
        runCase("Already_sorted", p3, 15, 3);

        // 4. Reverse-sorted input
        const fs::path p4 = tmpDir / "reverse.csv";
        generateLogDataset(p4, 120, 11ULL, "reverse");
        runCase("Reverse_sorted", p4, 15, 3);

        // 5. Duplicate timestamps
        const fs::path p5 = tmpDir / "duplicates.csv";
        generateLogDataset(p5, 200, 19ULL, "duplicates");
        runCase("Duplicate_timestamps", p5, 17, 4);

        // 6. Equal timestamps with different messages
        const fs::path p6 = tmpDir / "equal_ts.csv";
        writeSampleRows(p6, {
            {2000, "ERROR", "Msg Alpha", 0},
            {1000, "INFO", "Msg First", 1},
            {1000, "WARNING", "Msg Second", 2},
            {1000, "ERROR", "Msg Third", 3},
            {1000, "DEBUG", "Msg Fourth", 4},
            {500, "INFO", "Msg Zero", 5},
        });
        runCase("Equal_timestamps", p6, 2, 2);

        // 7. Empty runs in K-way merge
        {
            const fs::path r0 = tmpDir / "run0.csv";
            const fs::path r1 = tmpDir / "run1_empty.csv";
            const fs::path r2 = tmpDir / "run2_empty.csv";
            const fs::path r3 = tmpDir / "run3.csv";
            const fs::path combined = tmpDir / "combined_runs.csv";
            const fs::path mergedOut = tmpDir / "merged_empty_runs.csv";

            writeSampleRows(r0, {{100, "INFO", "alpha", 0}, {300, "INFO", "gamma", 1}});
            writeSampleRows(r1, {});
            writeSampleRows(r2, {});
            writeSampleRows(r3, {{200, "WARNING", "beta", 0}, {400, "ERROR", "delta", 1}});
            writeSampleRows(combined, {
                {100, "INFO", "alpha", 0},
                {300, "INFO", "gamma", 1},
                {200, "WARNING", "beta", 2},
                {400, "ERROR", "delta", 3},
            });

            MergeStats mStats = kWayMergeMultiPass({r0, r1, r2, r3}, mergedOut, 4, tmpDir, false, true, true);
            ValidationResult vEmpty = validateSortedOutput(combined, mergedOut, fs::path(), false);

            TestCaseReport rep;
            rep.testName = "Empty_runs";
            rep.records = mStats.recordsWritten;
            rep.memoryBudget = 4;
            rep.fanIn = 4;
            rep.initialRuns = 4;
            rep.mergePasses = mStats.mergePasses;
            rep.passed = vEmpty.passed;
            rep.detail = vEmpty.passed ? "Empty runs skipped cleanly" : "Empty runs test failed";
            reports.push_back(std::move(rep));
        }

        // 8. Single run (N < M)
        const fs::path p8 = tmpDir / "single_run.csv";
        generateLogDataset(p8, 25, 99ULL, "random");
        runCase("Single_run", p8, 500, 4);

        // 9. Large dataset
        const fs::path p9 = tmpDir / "large.csv";
        generateLogDataset(p9, 5000, 42ULL, "realistic");
        runCase("Large_dataset", p9, 100, 4);

        // 10. Minimum memory budget (M = 1)
        const fs::path p10 = tmpDir / "min_budget.csv";
        writeSampleRows(p10, {
            {1045, "ERROR", "Database connection failed", 0},
            {1020, "INFO", "Server started", 1},
            {1080, "WARNING", "High memory usage", 2},
            {1010, "ERROR", "Login failed", 3},
            {1030, "INFO", "User logged in", 4},
            {1030, "DEBUG", "Tie-break verification", 5},
        });
        runCase("Min_memory_budget", p10, 1, 2);
    } catch (...) {
        std::error_code ec;
        fs::remove_all(tmpDir, ec);
        throw;
    }

    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    return reports;
}
