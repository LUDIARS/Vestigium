// Domain: search-pattern
#include "vestigium/regex.hpp"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string_view>

// The first line is the pattern and the rest is the text. The documented errors are the only exceptions allowed.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the fuzzer passes bytes (§C2.5)
    const std::string_view input(reinterpret_cast<const char*>(data), size);
    const auto newline = input.find('\n');
    const auto text = newline == std::string_view::npos ? std::string_view{} : input.substr(newline + 1);
    try {
        const vestigium::Regex pattern(input.substr(0, newline));
        static_cast<void>(pattern.search(vestigium::toUtf16(text)));
    } catch (const vestigium::RegexError&) {
        return 0;
    } catch (const std::runtime_error&) {
        // search reached the limit on steps or memory.
        return 0;
    }
    return 0;
}
