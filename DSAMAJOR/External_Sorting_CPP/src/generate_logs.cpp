#include "LogRecord.h"

#include <array>
#include <cctype>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

const std::array<const char*, 4> kLevels = {"INFO", "WARNING", "ERROR", "DEBUG"};

const std::vector<std::string> kInfoMessages = {
    "Server started",
    "User logged in",
    "Health check passed",
    "Session token issued",
    "Connection pool initialized",
    "Scheduled backup completed"
};

const std::vector<std::string> kWarningMessages = {
    "High memory usage",
    "Slow query threshold exceeded",
    "Disk queue depth elevated",
    "Retry attempt scheduled",
    "Cache eviction rate rising"
};

const std::vector<std::string> kErrorMessages = {
    "Database connection failed",
    "Login failed",
    "HTTP 504 gateway timeout",
    "Write buffer flush failed",
    "Authentication service unreachable"
};

const std::vector<std::string> kDebugMessages = {
    "Parsing request headers",
    "Acquiring lock on partition",
    "Serializing payload frame",
    "Inspecting heap allocation stats"
};

std::string trimCopy(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string escapeCsvField(const std::string& field) {
    if (field.find(',') == std::string::npos &&
        field.find('"') == std::string::npos &&
        field.find('\n') == std::string::npos) {
        return field;
    }
    std::string out = "\"";
    for (char ch : field) {
        if (ch == '"') {
            out += "\"\"";
        } else {
            out += ch;
        }
    }
    out += '"';
    return out;
}

} // namespace

bool parseLogCsvLine(const std::string& rawLine, LogRecord& outRecord, long long seqNum) {
    std::string line = rawLine;
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (trimCopy(line).empty()) {
        return false;
    }

    // Parse 3 CSV fields (timestamp,level,message), supporting optional quotes.
    std::vector<std::string> fields;
    fields.reserve(3);
    std::string current;
    bool inQuotes = false;

    for (std::size_t i = 0; i < line.size(); ++i) {
        char ch = line[i];
        if (inQuotes) {
            if (ch == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    current.push_back('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                current.push_back(ch);
            }
        } else {
            if (ch == '"') {
                inQuotes = true;
            } else if (ch == ',' && fields.size() < 2) {
                fields.push_back(current);
                current.clear();
            } else {
                current.push_back(ch);
            }
        }
    }
    fields.push_back(current);

    if (fields.size() < 3) {
        throw std::runtime_error("Malformed CSV log line: " + line);
    }

    outRecord.timestamp = std::stoll(trimCopy(fields[0]));
    outRecord.level = trimCopy(fields[1]);
    outRecord.message = fields[2];
    outRecord.sequenceNumber = seqNum;
    return true;
}

std::string formatLogCsvLine(const LogRecord& rec) {
    return std::to_string(rec.timestamp) + "," +
           escapeCsvField(rec.level) + "," +
           escapeCsvField(rec.message);
}

std::size_t estimateRecordVectorBytes(const std::vector<LogRecord>& records) {
    std::size_t total = records.capacity() * sizeof(LogRecord);
    for (const auto& rec : records) {
        total += rec.level.capacity() + rec.message.capacity();
    }
    return total;
}

void generateLogDataset(
    const fs::path& outputPath,
    long long numRecords,
    unsigned long long seed,
    const std::string& mode
) {
    if (numRecords < 0) {
        throw std::invalid_argument("numRecords must be non-negative");
    }
    if (outputPath.has_parent_path()) {
        fs::create_directories(outputPath.parent_path());
    }

    std::ofstream out(outputPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Failed to open output file for log generation: " + outputPath.string());
    }

    out << "timestamp,level,message\n";

    std::mt19937_64 rng(seed);
    std::discrete_distribution<int> levelDist({45, 20, 20, 15});
    std::uniform_int_distribution<int> nodeDist(1, 16);
    std::uniform_int_distribution<int> reqDist(100, 999);
    std::uniform_real_distribution<double> probDist(0.0, 1.0);

    const long long baseTs = 1000;
    const long long maxSpan = std::max(100LL, numRecords * 2);
    const long long dupBucketMax = std::max(1LL, std::min(40LL, numRecords / 10 > 0 ? numRecords / 10 : 1LL));

    std::uniform_int_distribution<long long> randomSpanDist(0, std::max(100LL, numRecords));
    std::uniform_int_distribution<long long> realisticSpanDist(0, maxSpan);
    std::uniform_int_distribution<long long> dupBucketDist(0, dupBucketMax);
    std::uniform_int_distribution<long long> jitterDist(0, 2);

    for (long long i = 0; i < numRecords; ++i) {
        long long ts = baseTs;
        if (mode == "sorted") {
            ts = baseTs + i * 5 + jitterDist(rng);
        } else if (mode == "reverse") {
            ts = baseTs + (numRecords - i) * 5;
        } else if (mode == "duplicates") {
            ts = baseTs + dupBucketDist(rng) * 10;
        } else if (mode == "random") {
            ts = baseTs + randomSpanDist(rng);
        } else if (mode == "realistic") {
            if (probDist(rng) < 0.15) {
                long long bMax = std::max(5LL, numRecords / 20);
                std::uniform_int_distribution<long long> bDist(0, bMax);
                ts = baseTs + bDist(rng) * 10;
            } else {
                ts = baseTs + realisticSpanDist(rng);
            }
        } else {
            throw std::invalid_argument("Unsupported dataset mode: " + mode);
        }

        const int lvlIdx = levelDist(rng);
        const std::string level = kLevels[static_cast<std::size_t>(lvlIdx)];
        const std::vector<std::string>* msgPool = &kInfoMessages;
        if (lvlIdx == 1) msgPool = &kWarningMessages;
        else if (lvlIdx == 2) msgPool = &kErrorMessages;
        else if (lvlIdx == 3) msgPool = &kDebugMessages;

        std::uniform_int_distribution<std::size_t> msgDist(0, msgPool->size() - 1);
        std::string msg = (*msgPool)[msgDist(rng)];
        if (i % 3 == 0) {
            msg += " [node-" + std::to_string(nodeDist(rng)) + " req-" + std::to_string(reqDist(rng)) + "]";
        }

        out << ts << "," << level << "," << msg << "\n";
    }
    out.flush();
    if (!out) {
        throw std::runtime_error("I/O error while writing generated logs to: " + outputPath.string());
    }
}

void createCanonicalSampleFile(const fs::path& outputPath) {
    if (outputPath.has_parent_path()) {
        fs::create_directories(outputPath.parent_path());
    }
    std::ofstream out(outputPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("Failed to create sample file: " + outputPath.string());
    }
    out << "timestamp,level,message\n"
        << "1045,ERROR,Database connection failed\n"
        << "1020,INFO,Server started\n"
        << "1080,WARNING,High memory usage\n"
        << "1010,ERROR,Login failed\n"
        << "1030,INFO,User logged in\n"
        << "1030,DEBUG,Parsing request headers\n"
        << "1005,INFO,Health check passed\n"
        << "1060,ERROR,HTTP 504 gateway timeout\n"
        << "1020,WARNING,Cache eviction rate rising\n"
        << "1050,INFO,Session token issued\n";
}
