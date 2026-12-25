// Domain: log-export
#include "vestigium/batch.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace {

void require(bool condition) {
    if (!condition) std::abort();
}

void check(std::string_view input, vestigium::SourceKind kind) {
    const auto batch = vestigium::makeBatch(input, "fuzz", kind);
    require(batch.consumed <= input.size());
    require(batch.consumed == 0 || input[batch.consumed - 1] == '\n');
    std::string_view rest = batch.body;
    std::size_t rows = 0;
    for (; !rest.empty(); ++rows) {
        const auto newline = rest.find('\n');
        require(newline != std::string_view::npos);
        require(portus::Json::parse(rest.substr(0, newline)).at("service").as_string() == "fuzz");
        rest.remove_prefix(newline + 1);
    }
    require(rows == batch.rows);
}

}

// Source bytes become rows for VictoriaLogs. Every row must be JSON, and only complete lines may be consumed.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // Larger input is refused by the batch limit, which sink_test covers.
    const auto length = std::min<std::size_t>(size, 64 * 1024);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the fuzzer passes bytes (§C2.5)
    const std::string_view input(reinterpret_cast<const char*>(data), length);
    check(input, vestigium::SourceKind::service);
    check(input, vestigium::SourceKind::contract);
    return 0;
}
