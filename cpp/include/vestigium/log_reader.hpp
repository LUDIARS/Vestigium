// Domain: log-reading
#pragma once

#include "vestigium/log_record.hpp"

#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vestigium {

// Only the last 256 KiB of each daily file is read.
inline constexpr std::uint64_t recentWindowBytes = 256 * 1024;
// search looks at this many of the newest rows of each service.
inline constexpr double searchDepth = 5000;
inline constexpr double unlimitedRows = std::numeric_limits<double>::infinity();

struct RecentQuery {
    std::string service;
    // Reading stops once this many rows are collected, so the result holds at least one row when any matches.
    double limit = 200;
    // Accepted levels. Absent accepts every level.
    std::optional<std::vector<std::string>> levels = {};
    // Stop at the first row older than this epoch time in milliseconds.
    std::optional<double> since = {};
};

struct SearchQuery {
    std::vector<std::string> services;
    // A JavaScript regular expression (UTF-8), matched against msg without regard to case.
    std::string pattern;
    // Rows to return, cut as Array#slice(0, limit) does.
    double limit = 200;
    std::optional<double> since = {};
};

// Rows of one service, newest first in file order.
std::vector<LogRecord> recent(const std::filesystem::path& logsDir, const RecentQuery& query);

// Matching rows of several services, newest first by ts. Throws RegexError for an invalid pattern.
std::vector<LogRecord> search(const std::filesystem::path& logsDir, const SearchQuery& query);

// ts of the last readable row in the newest file of a service.
std::optional<double> lastSeenAt(const std::filesystem::path& logsDir, std::string_view service);

// Read up to size bytes from offset. The result is shorter at the end of the file. OS errors throw std::system_error.
std::string readRange(const std::filesystem::path& file, std::uint64_t offset, std::uint64_t size);

}
