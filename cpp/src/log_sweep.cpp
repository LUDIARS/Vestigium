// Domain: log-reading
#include "vestigium/log_sweep.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <system_error>

namespace vestigium {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono;

// Midnight UTC of today minus the retention, in days since 1970. The day of the month is cut like a Date.UTC argument.
double cutoffDay(UtcTime now, double retentionDays) {
    const auto today = floor<days>(now);
    const year_month_day date{today};
    const auto dayOfMonth = static_cast<double>(static_cast<unsigned>(date.day()));
    const auto monthStart = static_cast<double>(sys_days{date.year() / date.month() / 1}.time_since_epoch().count());
    return monthStart - 1 + std::trunc(dayOfMonth - retentionDays);
}

std::vector<fs::directory_entry> sortedEntries(const fs::path& directory) {
    std::vector<fs::directory_entry> entries(fs::directory_iterator{directory}, fs::directory_iterator{});
    std::ranges::sort(entries, {}, &fs::directory_entry::path);
    return entries;
}

void sweepDirectory(const fs::path& directory, const SweepQuery& query, UtcTime now, SweepResult& result) {
    const auto today = utcDayName(now);
    const auto cutoff = cutoffDay(now, query.retentionDays);
    // A Date cannot hold a day beyond this, so nothing would compare as older.
    constexpr double maxDay = 100'000'000;
    for (const auto& entry : sortedEntries(directory)) {
        if (!fs::is_regular_file(entry.symlink_status())) continue;
        const auto name = fileNameUtf8(entry.path());
        const auto day = logFileDay(name);
        if (!day) continue;
        ++result.scanned;
        const auto age = static_cast<double>(day->time_since_epoch().count());
        if (name.starts_with(today) || std::abs(cutoff) > maxDay || age >= cutoff) {
            ++result.kept;
            continue;
        }
        std::error_code error;
        if (!query.dryRun) fs::remove(entry.path(), error);
        if (error) {
            ++result.kept;
            result.failed.push_back({entry.path(), std::format("system error {}", error.value())});
        } else {
            result.removed.push_back(entry.path());
        }
    }
}

}

SweepResult sweep(const fs::path& logsDir, const SweepQuery& query, UtcTime now) {
    SweepResult result;
    if (query.retentionDays == 0 || !fs::exists(logsDir)) return result;
    for (const auto& entry : sortedEntries(logsDir)) {
        if (fs::is_directory(entry.symlink_status())) sweepDirectory(entry.path(), query, now, result);
    }
    return result;
}

}
