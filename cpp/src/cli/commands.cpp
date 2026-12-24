// Domain: cli-and-support
#include "cli/commands.hpp"

#include "cli/arguments.hpp"
#include "vestigium/log_directory.hpp"
#include "vestigium/log_reader.hpp"
#include "vestigium/log_sweep.hpp"
#include "vestigium/log_tail.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <iostream>
#include <portus/text.hpp>
#include <ranges>
#include <thread>

namespace vestigium::cli {
namespace {

using std::chrono::system_clock;

constexpr std::string_view helpText = R"(vestigium — JSONL log inspector

Commands:
  tail <service> [-n 50]          follow service log (current day, then auto-roll)
  list                            list known services + last seen ts
  sweep [--retention 14] [--dry-run]
                                  delete files older than retentionDays
  recent <service> [-n 200] [--level error,warn]
                                  print recent N lines (latest last)
  search <service>... --pattern <regex> [-n 200]
                                  cross-service search

Global flag: --logs-dir <path>   override VESTIGIUM_LOGS_DIR / cwd/logs
)";

int usage(std::string_view text) {
    std::cerr << text << '\n';
    return 2;
}

std::string pathText(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

std::string padded(std::string text, std::size_t width) {
    const auto length = portus::utf16_length(text);
    if (length < width) text.append(width - length, ' ');
    return text;
}

double finiteOr(double value, double fallback) {
    return std::isfinite(value) ? value : fallback;
}

void printOldestFirst(const std::vector<LogRecord>& newestFirst) {
    for (const auto& record : newestFirst | std::views::reverse) std::cout << formatLine(record);
}

std::vector<std::string> splitLevels(const std::string& text) {
    std::vector<std::string> levels;
    for (const auto part : text | std::views::split(',')) levels.emplace_back(part.begin(), part.end());
    return levels;
}

int runTail(const Arguments& arguments, const std::filesystem::path& logsDir, const std::atomic<bool>& stop) {
    using namespace std::chrono_literals;
    if (arguments.positional().size() < 2) return usage("usage: vestigium tail <service> [-n 200]");
    const auto lines = finiteOr(arguments.number("n", arguments.number("from-tail", 50)), 50);
    LogTail tail(logsDir, arguments.positional()[1], system_clock::now(),
        [](const LogRecord& record) { std::cout << formatLine(record); });
    // One day never holds more rows than this. The cap keeps the conversion defined.
    tail.start(static_cast<std::size_t>(std::clamp(lines, 0.0, 1e12)));
    while (!stop) {
        std::cout << std::flush;
        for (int slice = 0; slice < 20 && !stop; ++slice) std::this_thread::sleep_for(50ms);
        try {
            tail.poll(system_clock::now());
        } catch (const std::exception& error) {
            std::cerr << "[vestigium] " << error.what() << '\n';
        }
    }
    return 0;
}

int runList(const std::filesystem::path& logsDir) {
    std::cout << "logs dir: " << pathText(logsDir) << '\n';
    const auto services = listServices(logsDir);
    if (services.empty()) std::cout << "(no services)\n";
    for (const auto& service : services) {
        const auto last = lastSeenAt(logsDir, service);
        // A ts of zero counts as no entry, as it always has.
        std::cout << "  " << padded(service, 28) << " last=" << (last && *last != 0 ? isoTime(*last) : "(no entries)") << '\n';
    }
    return 0;
}

int runSweep(const Arguments& arguments, const std::filesystem::path& logsDir) {
    const bool dryRun = arguments.has("dry-run") && !arguments.text("dry-run");
    const auto result = sweep(logsDir, {finiteOr(arguments.number("retention", 14), 14), dryRun}, system_clock::now());
    std::cout << std::format("scanned={} removed={} kept={}{}\n", result.scanned, result.removed.size(), result.kept,
        dryRun ? " (dry-run)" : "");
    for (const auto& file : result.removed) std::cout << "  - " << pathText(file) << '\n';
    for (const auto& failure : result.failed) {
        std::cerr << "[vestigium] could not delete " << pathText(failure.file) << ": " << failure.reason << '\n';
    }
    return result.failed.empty() ? 0 : 1;
}

int runRecent(const Arguments& arguments, const std::filesystem::path& logsDir) {
    if (arguments.positional().size() < 2) {
        return usage("usage: vestigium recent <service> [-n 200] [--level error,warn]");
    }
    RecentQuery query{arguments.positional()[1], arguments.number("n", 200)};
    if (const auto levels = arguments.text("level")) query.levels = splitLevels(*levels);
    printOldestFirst(recent(logsDir, query));
    return 0;
}

int runSearch(const Arguments& arguments, const std::filesystem::path& logsDir) {
    const auto pattern = arguments.text("pattern");
    if (!pattern) return usage("usage: vestigium search <service>... --pattern <regex>");
    const auto& words = arguments.positional();
    if (words.size() < 2) return usage("at least one service required");
    printOldestFirst(search(logsDir, {{words.begin() + 1, words.end()}, *pattern, arguments.number("n", 200)}));
    return 0;
}

}

int run(const std::vector<std::string>& words, const std::atomic<bool>& stop) {
    const Arguments arguments(words);
    const auto command = arguments.positional().empty() ? std::string{"help"} : arguments.positional().front();
    if (command == "help") {
        std::cout << helpText;
        return 0;
    }
    const auto logsDir = resolveLogsDir(arguments.text("logs-dir").value_or(""));
    if (command == "tail") return runTail(arguments, logsDir, stop);
    if (command == "list") return runList(logsDir);
    if (command == "sweep") return runSweep(arguments, logsDir);
    if (command == "recent") return runRecent(arguments, logsDir);
    if (command == "search") return runSearch(arguments, logsDir);
    return usage("unknown command: " + command);
}

}
