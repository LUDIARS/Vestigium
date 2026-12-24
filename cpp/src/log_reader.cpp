// Domain: log-reading
#include "vestigium/log_reader.hpp"

#include "vestigium/log_directory.hpp"
#include "vestigium/regex.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <fstream>
#include <system_error>

namespace vestigium {
namespace {

// Lines of the last 256 KiB, newest first. The first line is dropped when the window starts inside the file.
std::vector<std::string> newestLines(const std::filesystem::path& file) {
    const auto size = std::filesystem::file_size(file);
    const auto offset = size > recentWindowBytes ? size - recentWindowBytes : 0;
    const auto bytes = readRange(file, offset, size - offset);
    std::string_view rest = bytes;
    if (offset > 0) {
        const auto newline = rest.find('\n');
        rest = newline == std::string_view::npos ? std::string_view{} : rest.substr(newline + 1);
    }
    std::vector<std::string> lines;
    while (!rest.empty()) {
        const auto newline = rest.rfind('\n');
        const auto start = newline == std::string_view::npos ? 0 : newline + 1;
        if (start < rest.size()) lines.emplace_back(rest.substr(start));
        rest = rest.substr(0, start == 0 ? 0 : start - 1);
    }
    return lines;
}

// The end index of Array#slice(0, end).
std::size_t sliceEnd(double end, std::size_t size) {
    if (std::isnan(end)) return 0;
    const auto whole = std::trunc(end);
    const auto count = static_cast<double>(size);
    return static_cast<std::size_t>(std::clamp(whole < 0 ? count + whole : whole, 0.0, count));
}

}

std::string readRange(const std::filesystem::path& file, std::uint64_t offset, std::uint64_t size) {
    errno = 0;
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::system_error(errno ? errno : EIO, std::generic_category(), "open log file");
    input.seekg(static_cast<std::streamoff>(offset));
    std::string bytes(static_cast<std::size_t>(size), '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (input.bad()) throw std::system_error(errno ? errno : EIO, std::generic_category(), "read log file");
    bytes.resize(static_cast<std::size_t>(input.gcount()));
    return bytes;
}

std::vector<LogRecord> recent(const std::filesystem::path& logsDir, const RecentQuery& query) {
    std::vector<LogRecord> collected;
    for (const auto& file : listServiceFiles(logsDir, query.service)) {
        for (const auto& line : newestLines(file)) {
            auto record = parseLogRecord(line);
            if (!record) continue;
            if (query.levels && std::ranges::find(*query.levels, record->level) == query.levels->end()) continue;
            if (query.since && record->ts < *query.since) return collected;
            collected.push_back(std::move(*record));
            if (static_cast<double>(collected.size()) >= query.limit) return collected;
        }
    }
    return collected;
}

std::vector<LogRecord> search(const std::filesystem::path& logsDir, const SearchQuery& query) {
    const Regex pattern(query.pattern);
    std::vector<LogRecord> found;
    for (const auto& service : query.services) {
        for (auto& record : recent(logsDir, {service, searchDepth, {}, query.since})) {
            if (pattern.search(toUtf16(record.msg))) found.push_back(std::move(record));
        }
    }
    std::ranges::stable_sort(found, std::ranges::greater{}, &LogRecord::ts);
    found.resize(sliceEnd(query.limit, found.size()));
    return found;
}

std::optional<double> lastSeenAt(const std::filesystem::path& logsDir, std::string_view service) {
    const auto files = listServiceFiles(logsDir, service);
    if (files.empty()) return {};
    for (const auto& line : newestLines(files.front())) {
        if (const auto record = parseLogRecord(line)) return record->ts;
    }
    return {};
}

}
