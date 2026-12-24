// Domain: cli-and-support
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vestigium::regex {

using UnitRange = std::pair<char16_t, char16_t>;

// A syntax tree node. Only the fields that its kind names are used.
struct Node {
    enum class Kind : std::uint8_t {
        sequence,       // children
        alternatives,   // children
        unit,           // unit
        any,
        set,            // ranges, inverted
        group,          // group, children[0]
        look,           // behind, inverted, children[0]
        repeat,         // minimum, maximum, greedy, firstGroup, lastGroup, children[0]
        backReference,  // group, or name until the pattern has been read
        textStart,
        textEnd,
        wordEdge,
        notWordEdge,
    };

    Kind kind = Kind::sequence;
    char16_t unit = 0;
    bool inverted = false;
    bool behind = false;
    bool greedy = true;
    std::uint32_t group = 0;
    std::uint32_t minimum = 0;
    std::uint32_t maximum = 0;
    // Groups opened inside a repeat: [firstGroup, lastGroup).
    std::uint32_t firstGroup = 0;
    std::uint32_t lastGroup = 0;
    std::u16string name = {};
    std::vector<UnitRange> ranges = {};
    std::vector<std::unique_ptr<Node>> children = {};
};

struct Syntax {
    std::unique_ptr<Node> root;
    std::uint32_t groups = 0;
};

// Parse a pattern with the grammar of ECMAScript Annex B (no u or v flag).
// Throws std::runtime_error with V8's description of the first error.
Syntax parsePattern(std::u16string_view pattern);

}
