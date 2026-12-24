// Domain: cli-and-support
#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "regex/syntax.hpp"

namespace vestigium::regex {

// The compiled form: instructions for a backtracking matcher.
struct Program {
    enum class Op : std::uint8_t {
        match,          // end of the pattern or of a lookaround body
        unit,           // value: folded unit
        any,            // any unit except a line terminator
        set,            // value: index in sets
        split,          // try value first, then other
        jump,           // go to value
        save,           // registers[value] = position
        loopStart,      // value: index in loops. Prepares the counter
        loop,           // value: index in loops. Decides between another pass and the exit
        loopEnd,        // value: index in loops. Rejects an empty optional pass
        textStart,
        textEnd,
        wordEdge,
        notWordEdge,
        backReference,  // value: first register of the group
        look,           // value: index in looks
    };

    struct Instruction {
        Op op = Op::match;
        // Read the unit before the position instead of the one after it (inside a lookbehind).
        bool backward = false;
        std::size_t value = 0;
        std::size_t other = 0;
    };

    struct Loop {
        std::uint32_t minimum = 0;
        std::uint32_t maximum = 0;
        bool greedy = true;
        // The counter register. The next register holds the position where the pass began.
        std::size_t registers = 0;
        // Group registers that each pass clears.
        std::size_t clearFirst = 0;
        std::size_t clearLast = 0;
        std::size_t exit = 0;
    };

    struct Look {
        bool negative = false;
        std::size_t next = 0;
    };

    struct Set {
        std::bitset<0x10000> folded;
        bool inverted = false;
    };

    std::vector<Instruction> code;
    std::vector<Loop> loops;
    std::vector<Look> looks;
    std::vector<Set> sets;
    std::size_t registerCount = 0;
    // The pattern begins with .* and has no reference, so a failure covers the rest of the line.
    bool startsWithAnyLoop = false;
};

inline constexpr std::uint32_t unlimited = 0x7fffffff;
inline constexpr std::size_t maxPatternUnits = 4096;
inline constexpr std::size_t maxGroupDepth = 200;

// Turn a syntax tree into instructions. Throws std::runtime_error when the pattern needs too much memory.
Program compile(const Syntax& syntax);

// RegExp#test over UTF-16 units. Throws std::runtime_error when the step or memory limit is reached.
bool test(const Program& program, std::u16string_view text);

inline bool isWordUnit(char16_t unit) {
    return (unit >= u'a' && unit <= u'z') || (unit >= u'A' && unit <= u'Z')
        || (unit >= u'0' && unit <= u'9') || unit == u'_';
}

inline bool isLineTerminator(char16_t unit) {
    return unit == u'\n' || unit == u'\r' || unit == 0x2028 || unit == 0x2029;
}

}
