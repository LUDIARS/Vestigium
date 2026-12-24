// Domain: log-reading
#include "vestigium/log_directory.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <format>
#include <memory>
#include <portus/text.hpp>
#include <stdexcept>
#include <system_error>
#include <type_traits>

namespace vestigium {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono;

// VESTIGIUM_LOGS_DIR in UTF-8. Windows is read as UTF-16, so that a path outside the ANSI code page survives.
std::string environmentLogsDir() {
#ifdef _WIN32
    wchar_t* value = nullptr;
    std::size_t size = 0;
    const auto error = _wdupenv_s(&value, &size, L"VESTIGIUM_LOGS_DIR");
    const std::unique_ptr<wchar_t, decltype(&std::free)> buffer(value, std::free);
    if (error != 0) throw std::runtime_error("could not read VESTIGIUM_LOGS_DIR");
    if (!buffer) return {};
    const auto text = fs::path(buffer.get()).u8string();
    return {text.begin(), text.end()};
#else
    const char* value = std::getenv("VESTIGIUM_LOGS_DIR");
    return value ? std::string{value} : std::string{};
#endif
}

// path.resolve: absolute, without . or .. and without a trailing separator.
fs::path resolvePath(std::string_view text) {
    const auto path = fs::absolute(fs::path(std::u8string{text.begin(), text.end()})).lexically_normal().make_preferred();
    return path.has_filename() || path == path.root_path() ? path : path.parent_path();
}

std::optional<int> decimal(std::string_view text) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.starts_with('-') || error != std::errc{} || end != text.data() + text.size()) return {};
    return value;
}

// Return the entries of a directory in name order, or nothing when the directory does not exist.
std::vector<fs::directory_entry> entries(const fs::path& directory) {
    std::error_code error;
    fs::directory_iterator iterator(directory, error);
    if (error == std::errc::no_such_file_or_directory) return {};
    if (error) throw fs::filesystem_error("read log directory", directory, error);
    std::vector<fs::directory_entry> result;
    for (const fs::directory_iterator end; iterator != end; iterator.increment(error)) {
        if (error) break;
        result.push_back(*iterator);
    }
    if (error) throw fs::filesystem_error("read log directory", directory, error);
    std::ranges::sort(result, {}, &fs::directory_entry::path);
    return result;
}

bool isServiceCode(std::string_view code) {
    constexpr std::string_view characters = "abcdefghijklmnopqrstuvwxyz0123456789_-";
    return !code.empty() && code.size() <= 64 && code.front() != '_' && code.front() != '-'
        && code.find_first_not_of(characters) == std::string_view::npos;
}

std::string lowerAscii(std::string_view text) {
    std::string result{text};
    std::ranges::transform(result, result.begin(),
        [](char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + 32) : letter; });
    return result;
}

}

fs::path resolveLogsDir(std::string_view explicitDir) {
    if (!portus::ecma_trim(explicitDir).empty()) return resolvePath(explicitDir);
    const auto environment = environmentLogsDir();
    return resolvePath(portus::ecma_trim(environment).empty() ? "logs" : environment);
}

std::string sanitizeServiceCode(std::string_view code) {
    auto lower = lowerAscii(code);
    if (isServiceCode(lower)) return lower;
    throw std::invalid_argument("invalid service code \"" + std::string{code}
        + "\" \xe2\x80\x94 must match ^[a-z0-9][a-z0-9_-]{0,63}$ (lowercase alnum + _ - 64 chars)");
}

std::string utcDayName(UtcTime when) {
    const year_month_day day{floor<days>(when)};
    return std::format("{:04}-{:02}-{:02}", static_cast<int>(day.year()),
        static_cast<unsigned>(day.month()), static_cast<unsigned>(day.day()));
}

std::optional<sys_days> logFileDay(std::string_view fileName) {
    if (fileName.size() < 10 || (fileName.substr(10) != ".jsonl" && fileName.substr(10) != ".jsonl.gz")) return {};
    if (fileName[4] != '-' || fileName[7] != '-') return {};
    const auto yyyy = decimal(fileName.substr(0, 4));
    const auto mm = decimal(fileName.substr(5, 2));
    const auto dd = decimal(fileName.substr(8, 2));
    if (!yyyy || !mm || !dd || *yyyy == 0 || *mm == 0 || *dd == 0) return {};
    // Date.UTC reads the years 0 to 99 as 1900 to 1999.
    const auto first = year{*yyyy <= 99 ? *yyyy + 1900 : *yyyy} / January + months{*mm - 1};
    return sys_days{first / 1} + days{*dd - 1};
}

fs::path dayFile(const fs::path& logsDir, std::string_view service, UtcTime when) {
    return logsDir / sanitizeServiceCode(service) / (utcDayName(when) + ".jsonl");
}

std::string fileNameUtf8(const fs::path& path) {
    const auto name = path.filename().u8string();
    return {name.begin(), name.end()};
}

std::vector<std::string> listServices(const fs::path& logsDir) {
    std::vector<std::string> services;
    for (const auto& entry : entries(logsDir)) {
        if (!fs::is_directory(entry.symlink_status())) continue;
        auto name = fileNameUtf8(entry.path());
        if (isServiceCode(lowerAscii(name))) services.push_back(std::move(name));
    }
    return services;
}

std::vector<fs::path> listServiceFiles(const fs::path& logsDir, std::string_view service) {
    std::vector<fs::path> files;
    for (const auto& entry : entries(logsDir / sanitizeServiceCode(service))) {
        const auto name = fileNameUtf8(entry.path());
        const bool shape = name.size() == 16 && name[4] == '-' && name[7] == '-' && name.ends_with(".jsonl")
            && decimal(std::string_view{name}.substr(0, 4)) && decimal(std::string_view{name}.substr(5, 2))
            && decimal(std::string_view{name}.substr(8, 2));
        if (shape && entry.is_regular_file()) files.push_back(entry.path());
    }
    std::ranges::reverse(files);
    return files;
}

}
