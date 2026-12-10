#include "KWayMerge.h"

#include <algorithm>
#include <fstream>
#include <memory>
#include <queue>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

bool readNextRunRecord(
    std::ifstream& stream,
    bool hasSeqColumn,
    long long& localSeq,
    char& checkedHeader,
    LogRecord& outRec
) {
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (!checkedHeader) {
            checkedHeader = 1;
            if (line.rfind("timestamp", 0) == 0 || line.rfind("seq_num", 0) == 0) {
                continue;
            }
        }

        if (hasSeqColumn) {
            // Internal run format: seq_num,timestamp,level,message
            const std::size_t firstComma = line.find(',');
            if (firstComma == std::string::npos) {
                throw std::runtime_error("Malformed internal run record: " + line);
            }
            const long long origSeq = std::stoll(line.substr(0, firstComma));
            if (parseLogCsvLine(line.substr(firstComma + 1), outRec, origSeq)) {
                return true;
            }
        } else {
            if (parseLogCsvLine(line, outRec, localSeq)) {
                ++localSeq;
                return true;
            }
        }
    }
    return false;
}

void writeRunRecord(std::ofstream& out, const LogRecord& rec, bool writeSeqColumn) {
    if (writeSeqColumn) {
        out << rec.sequenceNumber << "," << formatLogCsvLine(rec) << "\n";
    } else {
        out << formatLogCsvLine(rec) << "\n";
    }
}

MergeStats copySingleRun(
    const fs::path& runPath,
    const fs::path& outputPath,
    bool hasSeqColumn,
    bool writeHeader
) {
    if (outputPath.has_parent_path()) {
        fs::create_directories(outputPath.parent_path());
    }
    std::ifstream in(runPath, std::ios::in);
    if (!in.is_open()) {
        throw std::runtime_error("Failed to open single run file: " + runPath.string());
    }
    std::ofstream out(outputPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Failed to open output file: " + outputPath.string());
    }
    if (writeHeader) {
        out << "timestamp,level,message\n";
    }

    MergeStats stats;
    long long localSeq = 0;
    char checkedHeader = 0;
    LogRecord rec;
    std::size_t maxRecBytes = 0;

    while (readNextRunRecord(in, hasSeqColumn, localSeq, checkedHeader, rec)) {
        ++stats.recordsRead;
        writeRunRecord(out, rec, false);
        ++stats.recordsWritten;
        maxRecBytes = std::max(maxRecBytes, sizeof(LogRecord) + rec.level.capacity() + rec.message.capacity());
    }
    stats.peakHeapSize = stats.recordsWritten > 0 ? 1 : 0;
    stats.peakMergeMemoryMiB = static_cast<double>(maxRecBytes) / (1024.0 * 1024.0);
    return stats;
}

} // namespace

MergeStats kWayMergeSinglePass(
    const std::vector<fs::path>& runPaths,
    const fs::path& outputPath,
    bool hasSeqColumn,
    bool writeSeqColumn,
    bool writeHeader
) {
    if (outputPath.has_parent_path()) {
        fs::create_directories(outputPath.parent_path());
    }

    const std::size_t numRuns = runPaths.size();
    std::vector<std::unique_ptr<std::ifstream>> streams;
    streams.reserve(numRuns);
    std::vector<long long> localSeqs(numRuns, 0);
    std::vector<char> checkedHeaders(numRuns, 0);

    // Min Heap ordered by (timestamp, sequenceNumber, runIndex)
    std::priority_queue<HeapNode, std::vector<HeapNode>, MinHeapComparator> minHeap;

    MergeStats stats;
    stats.fanIn = numRuns;
    std::vector<std::size_t> activeRunBytes(numRuns, 0);
    std::size_t activeNodeBytes = 0;
    std::size_t peakBytes = 0;

    // Seed Min Heap with the leading record of every non-empty run
    for (std::size_t i = 0; i < numRuns; ++i) {
        if (!fs::exists(runPaths[i])) {
            throw std::runtime_error("Run file missing during K-way merge: " + runPaths[i].string());
        }
        auto stream = std::make_unique<std::ifstream>(runPaths[i], std::ios::in);
        if (!stream->is_open()) {
            throw std::runtime_error("Unable to open run file: " + runPaths[i].string());
        }

        LogRecord firstRec;
        if (readNextRunRecord(*stream, hasSeqColumn, localSeqs[i], checkedHeaders[i], firstRec)) {
            ++stats.recordsRead;
            HeapNode node;
            node.timestamp = firstRec.timestamp;
            node.sequenceNumber = firstRec.sequenceNumber;
            node.runIndex = i;
            node.record = std::move(firstRec);
            const std::size_t bytes =
                sizeof(HeapNode) + node.record.level.capacity() + node.record.message.capacity();
            activeRunBytes[i] = bytes;
            activeNodeBytes += bytes;
            minHeap.push(std::move(node));
        }
        streams.push_back(std::move(stream));
    }

    stats.peakHeapSize = minHeap.size();
    peakBytes = activeNodeBytes;

    std::ofstream out(outputPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Unable to open merge destination: " + outputPath.string());
    }
    if (writeHeader) {
        out << (writeSeqColumn ? "seq_num,timestamp,level,message\n" : "timestamp,level,message\n");
    }

    while (!minHeap.empty()) {
        HeapNode smallest = minHeap.top();
        minHeap.pop();

        const std::size_t rIdx = smallest.runIndex;
        activeNodeBytes -= activeRunBytes[rIdx];
        activeRunBytes[rIdx] = 0;

        writeRunRecord(out, smallest.record, writeSeqColumn);
        ++stats.recordsWritten;

        LogRecord nextRec;
        if (readNextRunRecord(*streams[rIdx], hasSeqColumn, localSeqs[rIdx], checkedHeaders[rIdx], nextRec)) {
            ++stats.recordsRead;
            HeapNode nextNode;
            nextNode.timestamp = nextRec.timestamp;
            nextNode.sequenceNumber = nextRec.sequenceNumber;
            nextNode.runIndex = rIdx;
            nextNode.record = std::move(nextRec);
            const std::size_t bytes =
                sizeof(HeapNode) + nextNode.record.level.capacity() + nextNode.record.message.capacity();
            activeRunBytes[rIdx] = bytes;
            activeNodeBytes += bytes;
            minHeap.push(std::move(nextNode));
            stats.peakHeapSize = std::max(stats.peakHeapSize, minHeap.size());
            peakBytes = std::max(peakBytes, activeNodeBytes);
        }
    }

    out.flush();
    if (!out) {
        throw std::runtime_error("I/O error while writing merged output: " + outputPath.string());
    }

    stats.peakMergeMemoryMiB = static_cast<double>(peakBytes) / (1024.0 * 1024.0);
    return stats;
}

MergeStats kWayMergeMultiPass(
    const std::vector<fs::path>& runPaths,
    const fs::path& outputPath,
    std::size_t fanInK,
    const fs::path& tempDir,
    bool hasSeqColumn,
    bool cleanup,
    bool writeHeader
) {
    if (fanInK < 2) {
        throw std::invalid_argument("Merge fan-in K must be at least 2");
    }

    MergeStats totalStats;
    totalStats.fanIn = fanInK;

    if (runPaths.empty()) {
        if (outputPath.has_parent_path()) {
            fs::create_directories(outputPath.parent_path());
        }
        std::ofstream out(outputPath, std::ios::out | std::ios::trunc);
        if (!out.is_open()) {
            throw std::runtime_error("Unable to create empty output file: " + outputPath.string());
        }
        if (writeHeader) {
            out << "timestamp,level,message\n";
        }
        return totalStats;
    }

    if (runPaths.size() == 1) {
        MergeStats single = copySingleRun(runPaths[0], outputPath, hasSeqColumn, writeHeader);
        single.fanIn = fanInK;
        single.mergePasses = 0;
        return single;
    }

    fs::create_directories(tempDir);
    std::vector<fs::path> currentRuns = runPaths;
    std::set<fs::path> intermediateOwned;
    bool currentHasSeq = hasSeqColumn;

    try {
        while (currentRuns.size() > 1) {
            ++totalStats.mergePasses;
            const bool isFinalPass = (currentRuns.size() <= fanInK);
            std::vector<fs::path> nextRuns;
            std::vector<fs::path> obsoleteThisPass;

            std::size_t batchIndex = 0;
            for (std::size_t start = 0; start < currentRuns.size(); start += fanInK, ++batchIndex) {
                const std::size_t end = std::min(start + fanInK, currentRuns.size());
                std::vector<fs::path> batch(currentRuns.begin() + static_cast<std::ptrdiff_t>(start),
                                            currentRuns.begin() + static_cast<std::ptrdiff_t>(end));

                // Carry forward trailing single run without redundant disk I/O
                if (batch.size() == 1 && !isFinalPass) {
                    nextRuns.push_back(batch[0]);
                    continue;
                }

                fs::path dest;
                MergeStats batchStats;
                if (isFinalPass) {
                    dest = outputPath;
                    batchStats = kWayMergeSinglePass(batch, dest, currentHasSeq, false, writeHeader);
                } else {
                    dest = tempDir / ("merge_p" + std::to_string(totalStats.mergePasses) +
                                      "_b" + std::to_string(batchIndex) + ".tmp");
                    intermediateOwned.insert(dest);
                    batchStats = kWayMergeSinglePass(batch, dest, currentHasSeq, true, true);
                }

                totalStats.recordsRead += batchStats.recordsRead;
                totalStats.recordsWritten += batchStats.recordsWritten;
                totalStats.peakHeapSize = std::max(totalStats.peakHeapSize, batchStats.peakHeapSize);
                totalStats.peakMergeMemoryMiB = std::max(totalStats.peakMergeMemoryMiB, batchStats.peakMergeMemoryMiB);
                nextRuns.push_back(dest);

                for (const auto& used : batch) {
                    if (intermediateOwned.count(used) > 0) {
                        obsoleteThisPass.push_back(used);
                    }
                }
            }

            if (cleanup) {
                std::error_code ec;
                for (const auto& oldPath : obsoleteThisPass) {
                    fs::remove(oldPath, ec);
                    intermediateOwned.erase(oldPath);
                }
            }

            currentRuns = std::move(nextRuns);
            currentHasSeq = true;
        }
    } catch (...) {
        if (cleanup) {
            std::error_code ec;
            for (const auto& tmpFile : intermediateOwned) {
                fs::remove(tmpFile, ec);
            }
        }
        throw;
    }

    if (cleanup) {
        std::error_code ec;
        for (const auto& tmpFile : intermediateOwned) {
            fs::remove(tmpFile, ec);
        }
    }

    return totalStats;
}
