// Domain: log-reading
#include "vestigium/log_tail.hpp"

#include "vestigium/log_reader.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

namespace vestigium {
namespace {

constexpr std::uint64_t startBytesPerLine = 4 * 1024;
constexpr std::uint64_t chunkBytes = 1024 * 1024;

// The size of a file, or nothing when it does not exist yet.
std::optional<std::uint64_t> existingSize(const std::filesystem::path& file) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error == std::errc::no_such_file_or_directory) return {};
    if (error) throw std::system_error(error, "read log file size");
    return size;
}

}

LogTail::LogTail(std::filesystem::path logsDir, std::string service, UtcTime now, LineHandler onLine)
    : logsDir_(std::move(logsDir)), service_(sanitizeServiceCode(service)), onLine_(std::move(onLine)),
      day_(utcDayName(now)), file_(dayFile(logsDir_, service_, now)) {
    std::filesystem::create_directories(file_.parent_path());
}

void LogTail::start(std::size_t lineCount) {
    const auto size = existingSize(file_);
    if (!size) return;
    offset_ = *size;
    if (lineCount == 0) return;
    const auto window = lineCount > *size / startBytesPerLine ? *size : lineCount * startBytesPerLine;
    const auto bytes = readRange(file_, *size - window, window);

    std::vector<std::string_view> lines;
    std::string_view rest = bytes;
    while (!rest.empty()) {
        const auto newline = rest.find('\n');
        if (const auto line = rest.substr(0, newline); !line.empty()) lines.push_back(line);
        rest = newline == std::string_view::npos ? std::string_view{} : rest.substr(newline + 1);
    }
    const auto first = lines.size() > lineCount ? lines.size() - lineCount : 0;
    for (const auto line : std::span{lines}.subspan(first)) {
        if (const auto record = parseLogRecord(line)) onLine_(*record);
    }
}

void LogTail::poll(UtcTime now) {
    readMore();
    if (const auto today = utcDayName(now); today != day_) {
        day_ = today;
        file_ = dayFile(logsDir_, service_, now);
        offset_ = 0;
        readMore();
    }
}

void LogTail::readMore() {
    const auto size = existingSize(file_);
    if (!size) return;
    // The file was cut or replaced. Start over.
    if (*size < offset_) offset_ = 0;
    auto chunk = chunkBytes;
    while (offset_ < *size) {
        const auto bytes = readRange(file_, offset_, (std::min)(chunk, *size - offset_));
        const auto last = bytes.rfind('\n');
        if (last == std::string::npos) {
            if (bytes.size() < chunk) return;
            chunk *= 2;
            continue;
        }
        for (std::size_t start = 0; start <= last;) {
            const auto newline = bytes.find('\n', start);
            const auto record = parseLogRecord(std::string_view{bytes}.substr(start, newline - start));
            offset_ += newline + 1 - start;
            start = newline + 1;
            if (record) onLine_(*record);
        }
    }
}

}
