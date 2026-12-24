// Domain: log-reading
#include "vestigium/log_record.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <portus/util.hpp>
#include <string_view>

// Reads every line as the CLI does. A row that was accepted must print as one line of valid UTF-8.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the fuzzer passes bytes (§C2.5)
    std::string_view rest(reinterpret_cast<const char*>(data), size);
    while (!rest.empty()) {
        const auto newline = rest.find('\n');
        const auto record = vestigium::parseLogRecord(rest.substr(0, newline));
        rest = newline == std::string_view::npos ? std::string_view{} : rest.substr(newline + 1);
        if (!record) continue;
        // isoTime throws outside the range of a JavaScript Date, and the header says so.
        if (!(std::abs(record->ts) <= 8.64e15)) continue;
        const auto line = vestigium::formatLine(*record);
        if (!line.ends_with('\n') || !portus::utf8_valid(line)) std::abort();
    }
    return 0;
}
