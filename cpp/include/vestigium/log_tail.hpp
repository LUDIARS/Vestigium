// Domain: log-reading
#pragma once

#include "vestigium/log_directory.hpp"
#include "vestigium/log_record.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace vestigium {

// Follows today's file of one service and moves to the next file when the UTC day changes.
// Thread-compatible: call start and poll from one thread.
class LogTail {
public:
    using LineHandler = std::function<void(const LogRecord&)>;

    // Create the service directory if needed. now selects the first file.
    LogTail(std::filesystem::path logsDir, std::string service, UtcTime now, LineHandler onLine);

    // Emit the last rows of the current file, up to lineCount, and follow from its end.
    void start(std::size_t lineCount);

    // Emit rows appended since the last call. An unfinished line waits for its newline.
    // An exception from the handler or the file leaves the remaining rows for the next call.
    void poll(UtcTime now);

private:
    void readMore();

    std::filesystem::path logsDir_;
    std::string service_;
    LineHandler onLine_;
    std::string day_;
    std::filesystem::path file_;
    std::uint64_t offset_ = 0;
};

}
