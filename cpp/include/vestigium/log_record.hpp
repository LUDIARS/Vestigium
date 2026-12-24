// Domain: log-reading
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <portus/json.hpp>

namespace vestigium {

// One row of DESIGN.md section 2.2. A lone surrogate in a string is kept as WTF-8, because JSON can carry one.
struct LogRecord {
    double ts = 0;
    std::string level;
    std::string service;
    std::string channel;
    std::string msg;
    std::optional<double> pid = {};
    // An object or an array. Any other type of ctx is dropped.
    std::optional<portus::Json> ctx = {};
};

// Rows nested deeper than this are rejected, so a damaged file cannot exhaust the stack.
inline constexpr std::size_t maxRecordDepth = 512;

// Read one line. Return nothing when it is blank, is not JSON, or lacks ts, service or msg.
// An unknown level becomes "info" and an unknown channel becomes "app".
std::optional<LogRecord> parseLogRecord(std::string_view line);

// Date#toISOString of epoch milliseconds. Throws std::range_error outside the range of a Date.
std::string isoTime(double epochMs);

// The line that the CLI prints for a record, including the newline. It is valid UTF-8.
std::string formatLine(const LogRecord& record);

}
