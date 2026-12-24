// Domain: log-reading
#include "vestigium/log_record.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <portus/text.hpp>
#include <portus/util.hpp>
#include <stdexcept>

namespace vestigium {
namespace {

using portus::Json;

template <std::size_t Size>
std::string knownOr(const Json& value, const std::array<std::string_view, Size>& known, std::string_view fallback) {
    const auto& text = value.as_string();
    return std::ranges::find(known, text) != known.end() ? text : std::string{fallback};
}

constexpr std::array<std::string_view, 6> levels{"trace", "debug", "info", "warn", "error", "fatal"};
constexpr std::array<std::string_view, 4> channels{"stdout", "stderr", "app", "llm"};

// Writing UTF-8 turns a lone surrogate into one U+FFFD, as Node does.
std::string withoutSurrogates(std::string text) {
    for (auto at = text.find('\xed'); at != std::string::npos; at = text.find('\xed', at + 1)) {
        if (at + 2 < text.size() && static_cast<unsigned char>(text[at + 1]) >= 0xa0) text.replace(at, 3, "\xef\xbf\xbd");
    }
    return text;
}

std::string upperPadded(std::string text, std::size_t width) {
    std::ranges::transform(text, text.begin(),
        [](char letter) { return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 32) : letter; });
    if (text.size() < width) text.resize(width, ' ');
    return text;
}

}

std::optional<LogRecord> parseLogRecord(std::string_view line) {
    const auto text = portus::utf8_decode_lossy(line, false);
    const auto trimmed = portus::ecma_trim(text);
    if (trimmed.empty()) return {};
    portus::JsonParseLimits limits;
    limits.max_depth = maxRecordDepth;
    limits.lone_surrogates = portus::JsonLoneSurrogate::keep;
    Json row;
    try {
        row = Json::parse(trimmed, limits);
    } catch (const portus::JsonError&) {
        return {};
    }
    const auto& ts = row.at("ts");
    const auto& service = row.at("service");
    const auto& msg = row.at("msg");
    if (!ts.is_number() || !service.is_string() || !msg.is_string()) return {};
    LogRecord record{ts.as_number(), knownOr(row.at("level"), levels, "info"), service.as_string(),
        knownOr(row.at("channel"), channels, "app"), msg.as_string()};
    if (const auto& pid = row.at("pid"); pid.is_number()) record.pid = pid.as_number();
    if (const auto& ctx = row.at("ctx"); ctx.is_object() || ctx.is_array()) record.ctx = ctx;
    return record;
}

std::string isoTime(double epochMs) {
    constexpr double maxEpoch = 8.64e15;
    if (!(std::abs(epochMs) <= maxEpoch)) throw std::range_error("Invalid time value");
    return portus::iso_time(static_cast<std::int64_t>(epochMs));
}

std::string formatLine(const LogRecord& record) {
    auto line = isoTime(record.ts) + ' ' + upperPadded(record.level, 5) + ' ' + withoutSurrogates(record.service) + ' ';
    if (record.channel != "app") line += '[' + record.channel + "] ";
    line += withoutSurrogates(record.msg);
    if (record.ctx) line += ' ' + record.ctx->dump();
    return line + '\n';
}

}
