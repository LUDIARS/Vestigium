// Domain: log-reading
#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vestigium {

using UtcTime = std::chrono::system_clock::time_point;

// The absolute log root: explicitDir (UTF-8), then VESTIGIUM_LOGS_DIR, then <cwd>/logs. Blank values count as absent.
std::filesystem::path resolveLogsDir(std::string_view explicitDir = {});

// Lower-case a service code. Throws std::invalid_argument when it could name anything but one directory.
std::string sanitizeServiceCode(std::string_view code);

// YYYY-MM-DD in UTC.
std::string utcDayName(UtcTime when);

// The day in YYYY-MM-DD.jsonl or YYYY-MM-DD.jsonl.gz. Months and days past the end carry over, as in Date.UTC.
std::optional<std::chrono::sys_days> logFileDay(std::string_view fileName);

// <logsDir>/<service>/YYYY-MM-DD.jsonl
std::filesystem::path dayFile(const std::filesystem::path& logsDir, std::string_view service, UtcTime when);

// The file name in UTF-8.
std::string fileNameUtf8(const std::filesystem::path& path);

// Names of the directories directly under logsDir that can be a service, sorted. Links are not followed.
// State directories such as .vestigium-victorialogs are left out, because they are not services.
std::vector<std::string> listServices(const std::filesystem::path& logsDir);

// The YYYY-MM-DD.jsonl files of a service, newest first.
std::vector<std::filesystem::path> listServiceFiles(const std::filesystem::path& logsDir, std::string_view service);

}
