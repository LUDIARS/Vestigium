// Domain: cli-and-support
#include "cli/arguments.hpp"
#include "vestigium/log_directory.hpp"
#include "vestigium/log_reader.hpp"
#include "vestigium/log_sweep.hpp"
#include "vestigium/log_tail.hpp"
#include "vestigium/regex.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <concepts>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {

using namespace vestigium;
namespace fs = std::filesystem;
using namespace std::chrono;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <class Error, std::invocable Function>
void requireThrows(Function&& function, const std::string& message) {
    try {
        function();
    } catch (const Error&) {
        return;
    }
    throw std::runtime_error(message);
}

// A log root that is removed at the end of a test. The name is not ASCII on purpose.
class TemporaryRoot {
public:
    TemporaryRoot() {
        const auto stamp = steady_clock::now().time_since_epoch().count();
        path_ = fs::temp_directory_path() / (u8"vestigium-ログ-" + fs::path(std::to_string(stamp)).u8string());
        fs::create_directories(path_);
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    TemporaryRoot(const TemporaryRoot&) = delete;
    TemporaryRoot& operator=(const TemporaryRoot&) = delete;

    const fs::path& path() const { return path_; }

    fs::path append(const fs::path& name, std::string_view bytes) const {
        const auto file = path_ / name;
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary | std::ios::app) << bytes;
        return file;
    }

private:
    fs::path path_;
};

std::string row(double ts, std::string_view msg, std::string_view level = "info", std::string_view service = "svc") {
    return portus::Json::object({{"ts", ts}, {"level", level}, {"service", service}, {"channel", "app"}, {"msg", msg}})
        .dump() + '\n';
}

std::vector<std::string> messages(const std::vector<LogRecord>& records) {
    std::vector<std::string> result;
    for (const auto& record : records) result.push_back(record.msg);
    return result;
}

constexpr auto noon = sys_days{2026y / June / 1} + 12h;

void records() {
    const auto record = parseLogRecord(
        "\xef\xbb\xbf {\"ts\":1779843000123.9,\"level\":\"loud\",\"service\":\"cernere\",\"channel\":\"llm\",\"msg\":\"a\\nb\",\"pid\":\"x\",\"ctx\":{\"b\":1,\"2\":[null]}}\r");
    require(record && record->level == "info" && record->channel == "llm" && !record->pid, "optional fields differ");
    require(formatLine(*record) == "2026-05-27T00:50:00.123Z INFO  cernere [llm] a\nb {\"2\":[null],\"b\":1}\n", "line differs");
    for (const auto* line : {"", "  ", "not-json", "[]", "null", "{\"foo\":1}", R"({"ts":"1","service":"a","msg":"b"})"}) {
        require(!parseLogRecord(line), std::string{"accepted "} + line);
    }
    const auto deep = "{\"ts\":1,\"service\":\"a\",\"msg\":\"b\",\"ctx\":" + std::string(100'000, '[') + std::string(100'000, ']') + "}";
    require(!parseLogRecord(deep), "a deeply nested row must be rejected");
    const auto lone = parseLogRecord(R"({"ts":0,"service":"a","msg":"x\ud800y","ctx":["\udc00"]})");
    require(lone && formatLine(*lone) == "1970-01-01T00:00:00.000Z INFO  a x\xef\xbf\xbdy [\"\\udc00\"]\n", "surrogates differ");
    requireThrows<std::range_error>([] { static_cast<void>(isoTime(1e300)); }, "a time outside Date was accepted");
}

void directories() {
    require(sanitizeServiceCode("CERNERE") == "cernere", "codes are lower-cased");
    for (const auto* code : {"", "-a", "../a", "a/b", "a.b", "\xe3\x81\x82"}) {
        requireThrows<std::invalid_argument>([code] { static_cast<void>(sanitizeServiceCode(code)); }, "unsafe service code");
    }
    require(sanitizeServiceCode(std::string(64, 'a')).size() == 64, "64 bytes are allowed");
    requireThrows<std::invalid_argument>([] { static_cast<void>(sanitizeServiceCode(std::string(65, 'a'))); }, "65 bytes");
    require(logFileDay("2025-13-32.jsonl.gz") == sys_days{2026y / February / 1}, "days carry over");
    require(logFileDay("0099-01-01.jsonl") == sys_days{1999y / January / 1}, "two-digit years");
    for (const auto* name : {"2026-00-01.jsonl", "2026-01-01.json", "2026-1-001.jsonl", "+026-01-01.jsonl", "2026-01-01"}) {
        require(!logFileDay(name), std::string{"accepted "} + name);
    }

    const TemporaryRoot root;
    root.append("b/2026-06-01.jsonl", "");
    root.append("a/x.txt", "");
    root.append(".vestigium-victorialogs/key/x", "");
    root.append("contracts.jsonl", "");
    require(listServices(root.path()) == std::vector<std::string>{"a", "b"}, "service list differs");
    require(listServices(root.path() / "none").empty(), "a missing root has no services");
    const auto text = (root.path() / "sub" / ".." / "").u8string();
    require(resolveLogsDir(std::string{text.begin(), text.end()}) == root.path(), "root is not normalized");
}

void reading() {
    const TemporaryRoot root;
    root.append("svc/2026-05-31.jsonl", row(1, "old") + row(2, "older day", "error"));
    root.append("svc/2026-06-01.jsonl", row(3, "one") + "broken\n" + row(4, "two", "warn") + row(5, "three"));
    require(messages(recent(root.path(), {"svc", 2})) == std::vector<std::string>{"three", "two"}, "limit differs");
    require(messages(recent(root.path(), {"svc", 200, std::vector<std::string>{"warn", "error"}}))
        == std::vector<std::string>{"two", "older day"}, "levels differ");
    require(recent(root.path(), {"svc", 200, {}, 4}).size() == 2, "since differs");
    require(recent(root.path(), {"svc", std::nan("")}).size() == 5, "NaN does not limit");
    require(recent(root.path(), {"none"}).empty(), "a missing service has no rows");
    require(lastSeenAt(root.path(), "svc") == 5 && !lastSeenAt(root.path(), "none"), "last row differs");

    // The window starts inside the first long row, so that row is not read.
    root.append("big/2026-06-01.jsonl", row(1, std::string(200 * 1024, 'x')) + row(2, std::string(100 * 1024, 'y')) + row(3, "z"));
    require(recent(root.path(), {"big"}).size() == 2, "the window is 256 KiB");

    root.append("b/2026-06-01.jsonl", row(4, "TWO again", "info", "b"));
    require(messages(search(root.path(), {{"svc", "b"}, "two|three"}))
        == std::vector<std::string>{"three", "two", "TWO again"}, "search order differs");
    require(search(root.path(), {{"svc", "b"}, "two|three", 2}).size() == 2, "search limit differs");
    requireThrows<RegexError>([&root] { static_cast<void>(search(root.path(), {{"svc"}, "("})); }, "bad pattern");
}

void expressions() {
    struct Case {
        const char* pattern;
        const char* text;
        bool found;
    };
    // Expected values come from Node 22.
    for (const auto& [pattern, text, found] : {
             Case{"econnreset", "Error: ECONNRESET at 3", true},
             {"^\\d{3}\\b", "404 not found", true},
             {"^\\d{3}\\b", "4040", false},
             {"(?<=code=)5\\d\\d", "code=503", true},
             {"(?<!code=)5\\d\\d", "code=503", false},
             {"(?<word>ab)\\k<word>", "xABab", true},
             {"(?=.*fail)(?!.*retry).*job", "job will fail", true},
             {"(?=.*fail)(?!.*retry).*job", "job will fail, retry", false},
             {"(a*)*b", "aaaaaaaaaaaaaaaaaaaac", false},
             {"(?:a|(b))+\\1$", "ba", true},
             {"[^\\x00-\\x7f]+失敗", "起動に失敗しました", true},
             {"[ぁ-ん]{2}", "あ1い", false},
             {"ＥＲＲ", "ｅｒｒ", true},
             {"\\u{2}", "uu", true},
             {"a{,2}", "a{,2}", true},
             {"[]", "a", false},
             {"[^]", "\n", true},
             {".", "\n", false},
             {"\\101", "a", true},
             {"^.*?b.*?$", "a b c", true},
             {".*b\\nc", "a\nxb\nc", true},
         }) {
        require(Regex(pattern).search(toUtf16(text)) == found, std::string{"/"} + pattern + "/i differs on " + text);
    }
    for (const auto* pattern : {"(", ")", "[", "*", "a**", "\\", "(?<a>x)(?<a>y)", "(?<a>x)\\k<b>", "a{2,1}", "[b-a]", "(?a)"}) {
        requireThrows<RegexError>([pattern] { static_cast<void>(Regex(pattern)); }, std::string{"accepted "} + pattern);
    }
    // std::regex would overflow the stack here.
    require(Regex("^(?:x|y)*z$").search(std::u16string(65536, u'x') + u"z"), "long text differs");
    require(!Regex(".*missing.*").search(std::u16string(65536, u'x')), "a leading .* must not take quadratic time");
    requireThrows<std::runtime_error>([] {
        static_cast<void>(Regex("^(a+)+$").search(std::u16string(64, u'a') + u"b"));
    }, "a runaway pattern must stop");
    requireThrows<RegexError>([] { static_cast<void>(Regex(std::string(4097, 'a'))); }, "an oversize pattern was accepted");
    requireThrows<RegexError>([] { static_cast<void>(Regex(std::string(300, '(') + std::string(300, ')'))); }, "deep groups");
}

void following() {
    const TemporaryRoot root;
    const auto today = root.append("svc/2026-06-01.jsonl", row(1, "a") + row(2, "b") + row(3, "c"));
    std::vector<std::string> seen;
    LogTail tail(root.path(), "SVC", noon, [&seen](const LogRecord& record) { seen.push_back(record.msg); });
    const auto expect = [&seen](std::vector<std::string> expected, const char* message) {
        require(seen == expected, message);
        seen.clear();
    };
    tail.start(2);
    expect({"b", "c"}, "start must print the last rows");

    const auto split = row(4, "あ");
    root.append("svc/2026-06-01.jsonl", row(3.5, "d") + split.substr(0, split.find("\xe3") + 1));
    tail.poll(noon);
    expect({"d"}, "an unfinished row must wait");
    root.append("svc/2026-06-01.jsonl", split.substr(split.find("\xe3") + 1));
    tail.poll(noon);
    expect({"あ"}, "a row split inside a character must survive");

    std::ofstream(today, std::ios::binary | std::ios::trunc) << row(5, "cut");
    tail.poll(noon);
    expect({"cut"}, "a shorter file starts over");

    root.append("svc/2026-06-01.jsonl", row(6, "last"));
    root.append("svc/2026-06-02.jsonl", row(7, "next day"));
    tail.poll(noon + 24h);
    expect({"last", "next day"}, "the day must change after the old file is drained");

    const std::string large(3 * 1024 * 1024, 'x');
    root.append("svc/2026-06-02.jsonl", row(8, large) + row(9, "after"));
    tail.poll(noon + 24h);
    expect({large, "after"}, "a row longer than one chunk must be read");

    LogTail fresh(root.path(), "new", noon, [](const LogRecord&) {});
    fresh.start(10);
    fresh.poll(noon);
    require(fs::is_directory(root.path() / "new"), "the service directory is created");
}

void sweeping() {
    const TemporaryRoot root;
    for (const auto* name : {"svc/2026-05-01.jsonl", "svc/2026-05-17.jsonl.gz", "svc/2026-05-18.jsonl", "svc/2026-06-01.jsonl",
                             "svc/note.txt", "other/2020-01-01.jsonl", "2020-01-01.jsonl"}) {
        root.append(name, "{}\n");
    }
    const auto dry = sweep(root.path(), {14, true}, noon);
    require(dry.scanned == 5 && dry.kept == 2 && dry.removed.size() == 3, "dry run differs");
    require(fs::exists(root.path() / "svc" / "2026-05-01.jsonl"), "a dry run must not delete");
    require(sweep(root.path(), {0, false}, noon).scanned == 0, "zero disables the sweep");
    require(sweep(root.path(), {1e12, false}, noon).removed.empty(), "a huge retention keeps everything");
    require(sweep(root.path(), {14, false}, noon).removed == dry.removed, "the sweep deletes what the dry run lists");
    require(!fs::exists(root.path() / "other" / "2020-01-01.jsonl") && fs::exists(root.path() / "2020-01-01.jsonl")
        && fs::exists(root.path() / "svc" / "note.txt"), "only daily files in a directory are deleted");
    require(sweep(root.path(), {0.5, false}, noon).kept == 1, "today's file stays");
}

void commandLine() {
    const cli::Arguments arguments({"search", "a", "-n", "5", "b", "--pattern", "x y", "--dry-run", "--level", "", "-", "-q", "-1"});
    require(arguments.positional() == std::vector<std::string>{"search", "a", "b", "", "-"}, "positional words differ");
    require(arguments.number("n", 0) == 5 && arguments.number("q", 0) == 1 && arguments.number("none", 7) == 7, "numbers differ");
    require(std::isnan(arguments.number("pattern", 0)), "text is not a number");
    require(arguments.text("pattern") == "x y" && !arguments.text("dry-run") && arguments.has("dry-run"), "flags differ");
}

}

int main() {
    try {
        records();
        directories();
        reading();
        expressions();
        following();
        sweeping();
        commandLine();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
