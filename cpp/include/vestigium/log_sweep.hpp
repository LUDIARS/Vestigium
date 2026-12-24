// Domain: log-reading
#pragma once

#include "vestigium/log_directory.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace vestigium {

struct SweepQuery {
    // Days to keep. Zero disables the sweep. A fraction is cut as Date.UTC cuts it.
    double retentionDays = 14;
    // List the candidates without deleting them.
    bool dryRun = false;
};

struct SweepFailure {
    std::filesystem::path file;
    std::string reason;
};

struct SweepResult {
    // Files named after a day.
    std::size_t scanned = 0;
    // Deleted files, or the candidates of a dry run, in name order.
    std::vector<std::filesystem::path> removed = {};
    // Includes files that could not be deleted.
    std::size_t kept = 0;
    std::vector<SweepFailure> failed = {};
};

// Delete the daily files that are past retention in every directory under logsDir. Today's file always stays.
SweepResult sweep(const std::filesystem::path& logsDir, const SweepQuery& query, UtcTime now);

}
