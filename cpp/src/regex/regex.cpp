// Domain: search-pattern
#include "vestigium/regex.hpp"

#include "regex/program.hpp"

#include <portus/text.hpp>

namespace vestigium {
namespace {

bool isEncodedSurrogate(std::string_view text) {
    const auto byte = [&text](std::size_t index) { return static_cast<unsigned char>(text[index]); };
    return text.size() >= 3 && byte(0) == 0xed && byte(1) >= 0xa0 && byte(1) <= 0xbf && (byte(2) & 0xc0) == 0x80;
}

void appendUtf8(std::u16string& out, std::string_view text) {
    const auto valid = portus::utf8_decode_lossy(text, false);
    for (std::size_t at = 0; at < valid.size();) {
        const auto lead = static_cast<unsigned char>(valid[at]);
        const std::size_t length = lead < 0x80 ? 1u : lead < 0xe0 ? 2u : lead < 0xf0 ? 3u : 4u;
        char32_t code = length == 1 ? lead : lead & (0xffu >> (length + 1));
        for (std::size_t index = 1; index < length; ++index) {
            code = (code << 6) | (static_cast<unsigned char>(valid[at + index]) & 0x3f);
        }
        at += length;
        if (code < 0x10000) {
            out.push_back(static_cast<char16_t>(code));
        } else {
            out.push_back(static_cast<char16_t>(0xd800 + ((code - 0x10000) >> 10)));
            out.push_back(static_cast<char16_t>(0xdc00 + ((code - 0x10000) & 0x3ff)));
        }
    }
}

}

std::u16string toUtf16(std::string_view text) {
    std::u16string out;
    out.reserve(text.size());
    std::size_t start = 0;
    for (auto at = text.find('\xed'); at != std::string_view::npos; at = text.find('\xed', at)) {
        if (!isEncodedSurrogate(text.substr(at))) {
            ++at;
            continue;
        }
        appendUtf8(out, text.substr(start, at - start));
        out.push_back(static_cast<char16_t>(0xd000 | ((static_cast<unsigned char>(text[at + 1]) & 0x3f) << 6)
            | (static_cast<unsigned char>(text[at + 2]) & 0x3f)));
        at += 3;
        start = at;
    }
    appendUtf8(out, text.substr(start));
    return out;
}

Regex::Regex(std::string_view pattern) {
    try {
        program_ = std::make_unique<const regex::Program>(regex::compile(regex::parsePattern(toUtf16(pattern))));
    } catch (const std::runtime_error& error) {
        throw RegexError("Invalid regular expression: /" + std::string{pattern} + "/i: " + error.what());
    }
}

Regex::~Regex() = default;
Regex::Regex(Regex&&) noexcept = default;
Regex& Regex::operator=(Regex&&) noexcept = default;

bool Regex::search(std::u16string_view text) const {
    return regex::test(*program_, text);
}

}
