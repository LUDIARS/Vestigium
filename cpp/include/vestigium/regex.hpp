// Domain: cli-and-support
#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vestigium {

namespace regex {
struct Program;
}

// The message has the form of V8's SyntaxError.
class RegexError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Decode UTF-8 to UTF-16 units. Encoded surrogates (WTF-8) become lone units, and other invalid bytes become U+FFFD.
std::u16string toUtf16(std::string_view text);

// JavaScript's new RegExp(pattern, "i"): UTF-16 units, no u flag, Annex B syntax.
// std::regex is not used: it has no lookbehind or named groups and overflows the stack on a 64 KiB msg.
// Thread-safe: search does not change the object.
class Regex {
public:
    // Throws RegexError when the pattern is invalid or too large.
    explicit Regex(std::string_view pattern);
    ~Regex();
    Regex(Regex&&) noexcept;
    Regex& operator=(Regex&&) noexcept;

    // RegExp#test. Throws std::runtime_error when the text needs more than the step limit.
    [[nodiscard]] bool search(std::u16string_view text) const;

private:
    std::unique_ptr<const regex::Program> program_;
};

}
