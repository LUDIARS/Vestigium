// Domain: search-pattern
#include "regex/syntax.hpp"

#include "regex/program.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <portus/text.hpp>

namespace vestigium::regex {
namespace {

using Kind = Node::Kind;
using NodePtr = std::unique_ptr<Node>;

[[noreturn]] void fail(const char* reason) {
    throw std::runtime_error(reason);
}

NodePtr make(Kind kind) {
    auto node = std::make_unique<Node>();
    node->kind = kind;
    return node;
}

NodePtr makeUnit(char16_t unit) {
    auto node = make(Kind::unit);
    node->unit = unit;
    return node;
}

bool isDigit(char16_t unit) { return unit >= u'0' && unit <= u'9'; }
bool isOctal(char16_t unit) { return unit >= u'0' && unit <= u'7'; }
bool isLetter(char16_t unit) { return (unit >= u'a' && unit <= u'z') || (unit >= u'A' && unit <= u'Z'); }

std::optional<unsigned> hexValue(char16_t unit) {
    if (isDigit(unit)) return unit - u'0';
    if (unit >= u'a' && unit <= u'f') return unit - u'a' + 10;
    if (unit >= u'A' && unit <= u'F') return unit - u'A' + 10;
    return {};
}

// Group names allow any unit from U+0080. ECMAScript limits those to identifier characters.
bool isNameUnit(char16_t unit, bool first) {
    return isLetter(unit) || unit == u'$' || unit == u'_' || unit >= 0x80 || (!first && isDigit(unit));
}

std::vector<UnitRange> complement(const std::vector<UnitRange>& sorted) {
    std::vector<UnitRange> result;
    unsigned next = 0;
    for (const auto& [first, last] : sorted) {
        if (first > next) result.emplace_back(static_cast<char16_t>(next), static_cast<char16_t>(first - 1));
        next = last + 1u;
    }
    if (next <= 0xffff) result.emplace_back(static_cast<char16_t>(next), char16_t{0xffff});
    return result;
}

std::vector<UnitRange> spaceRanges() {
    std::vector<UnitRange> result;
    for (unsigned unit = 0; unit <= 0xffff; ++unit) {
        if (!portus::is_ecma_whitespace(static_cast<char32_t>(unit))) continue;
        const auto value = static_cast<char16_t>(unit);
        if (!result.empty() && result.back().second + 1u == unit) result.back().second = value;
        else result.emplace_back(value, value);
    }
    return result;
}

// The ranges of \d \D \s \S \w \W, or nothing for another letter.
std::optional<std::vector<UnitRange>> classEscape(char16_t letter) {
    static const std::vector<UnitRange> digits{{u'0', u'9'}};
    static const std::vector<UnitRange> words{{u'0', u'9'}, {u'A', u'Z'}, {u'_', u'_'}, {u'a', u'z'}};
    static const std::vector<UnitRange> spaces = spaceRanges();
    switch (letter) {
    case u'd': return digits;
    case u'D': return complement(digits);
    case u's': return spaces;
    case u'S': return complement(spaces);
    case u'w': return words;
    case u'W': return complement(words);
    default: return {};
    }
}

class Parser {
public:
    explicit Parser(std::u16string_view pattern) : text_(pattern) { countGroups(); }

    Syntax parse() {
        auto root = parseAlternatives();
        if (!atEnd()) fail("Unmatched ')'");
        for (auto* reference : namedReferences_) {
            const auto found = std::ranges::find(names_, reference->name, &NamedGroup::name);
            if (found == names_.end()) fail("Invalid named capture referenced");
            reference->group = found->group;
        }
        return {std::move(root), groups_};
    }

private:
    struct NamedGroup {
        std::u16string name;
        std::uint32_t group;
    };

    struct ClassAtom {
        char16_t unit = 0;
        std::optional<std::vector<UnitRange>> ranges = {};
    };

    struct Interval {
        std::uint32_t minimum;
        std::uint32_t maximum;
    };

    bool atEnd() const { return at_ >= text_.size(); }
    bool has(std::u16string_view expected) const { return text_.substr(at_).starts_with(expected); }
    char16_t peek(std::size_t ahead = 0) const { return at_ + ahead < text_.size() ? text_[at_ + ahead] : u'\0'; }

    bool take(std::u16string_view expected) {
        if (!has(expected)) return false;
        at_ += expected.size();
        return true;
    }

    // A reference may precede its group, and \k is an escape only when some group has a name.
    void countGroups() {
        bool inClass = false;
        for (std::size_t at = 0; at < text_.size(); ++at) {
            const auto unit = text_[at];
            if (unit == u'\\') ++at;
            else if (unit == u'[') inClass = true;
            else if (unit == u']') inClass = false;
            else if (unit == u'(' && !inClass) {
                const auto rest = text_.substr(at + 1);
                if (!rest.starts_with(u"?")) ++totalGroups_;
                else if (rest.starts_with(u"?<") && !rest.starts_with(u"?<=") && !rest.starts_with(u"?<!")) {
                    ++totalGroups_;
                    hasNames_ = true;
                }
            }
        }
    }

    NodePtr parseAlternatives() {
        if (++depth_ > maxGroupDepth) fail("Regular expression too large");
        auto alternatives = make(Kind::alternatives);
        do {
            alternatives->children.push_back(parseSequence());
        } while (take(u"|"));
        --depth_;
        return alternatives->children.size() == 1 ? std::move(alternatives->children.front()) : std::move(alternatives);
    }

    NodePtr parseSequence() {
        auto sequence = make(Kind::sequence);
        while (!atEnd() && peek() != u'|' && peek() != u')') {
            const auto firstGroup = groups_;
            bool repeatable = true;
            auto atom = parseAtom(repeatable);
            if (repeatable) atom = parseRepeat(std::move(atom), firstGroup);
            sequence->children.push_back(std::move(atom));
        }
        return sequence;
    }

    NodePtr parseRepeat(NodePtr atom, std::uint32_t firstGroup) {
        Interval interval{};
        if (take(u"*")) interval = {0, unlimited};
        else if (take(u"+")) interval = {1, unlimited};
        else if (take(u"?")) interval = {0, 1};
        else if (const auto braces = takeInterval()) interval = *braces;
        else return atom;
        if (interval.minimum > interval.maximum) fail("numbers out of order in {} quantifier");
        auto repeat = make(Kind::repeat);
        repeat->minimum = interval.minimum;
        repeat->maximum = interval.maximum;
        repeat->greedy = !take(u"?");
        repeat->firstGroup = firstGroup;
        repeat->lastGroup = groups_;
        repeat->children.push_back(std::move(atom));
        return repeat;
    }

    std::uint32_t takeNumber() {
        std::uint64_t value = 0;
        for (; isDigit(peek()); ++at_) value = (std::min)(value * 10 + (peek() - u'0'), std::uint64_t{unlimited});
        return static_cast<std::uint32_t>(value);
    }

    // {n}, {n,} or {n,m}. Anything else leaves the brace as an ordinary character.
    std::optional<Interval> takeInterval() {
        const auto start = at_;
        if (take(u"{") && isDigit(peek())) {
            Interval interval{};
            interval.minimum = takeNumber();
            interval.maximum = interval.minimum;
            if (take(u",")) interval.maximum = isDigit(peek()) ? takeNumber() : unlimited;
            if (take(u"}")) return interval;
        }
        at_ = start;
        return {};
    }

    NodePtr parseAtom(bool& repeatable) {
        const auto unit = peek();
        switch (unit) {
        case u'^':
        case u'$':
            ++at_;
            repeatable = false;
            return make(unit == u'^' ? Kind::textStart : Kind::textEnd);
        case u'(': return parseGroup(repeatable);
        case u'[': return parseClass();
        case u'\\': return parseEscape(repeatable);
        case u'.': ++at_; return make(Kind::any);
        case u'*':
        case u'+':
        case u'?': fail("Nothing to repeat");
        case u'{':
            if (takeInterval()) fail("Nothing to repeat");
            break;
        default: break;
        }
        ++at_;
        return makeUnit(unit);
    }

    NodePtr parseGroup(bool& repeatable) {
        ++at_;
        NodePtr node;
        std::optional<std::u16string> name;
        if (take(u"?:")) {
            node = nullptr;
        } else if (has(u"?=") || has(u"?!") || has(u"?<=") || has(u"?<!")) {
            node = make(Kind::look);
            ++at_;
            node->behind = take(u"<");
            node->inverted = peek() == u'!';
            ++at_;
            repeatable = !node->behind;
        } else {
            if (has(u"?") && !has(u"?<")) fail("Invalid group");
            node = make(Kind::group);
            node->group = groups_++;
            if (take(u"?<")) {
                name = takeName();
                if (!name) fail("Invalid capture group name");
            }
        }
        auto body = parseAlternatives();
        if (!take(u")")) fail("Unterminated group");
        if (name) nameGroup(std::move(*name), node->group);
        if (!node) return body;
        if (!repeatable && (has(u"*") || has(u"+") || has(u"?") || takeInterval())) fail("Invalid quantifier");
        node->children.push_back(std::move(body));
        return node;
    }

    std::optional<std::u16string> takeName() {
        const auto end = text_.find(u'>', at_);
        if (end == std::u16string_view::npos || end == at_) return {};
        const auto name = text_.substr(at_, end - at_);
        for (std::size_t index = 0; index < name.size(); ++index) {
            if (!isNameUnit(name[index], index == 0)) return {};
        }
        at_ = end + 1;
        return std::u16string{name};
    }

    void nameGroup(std::u16string name, std::uint32_t group) {
        if (std::ranges::find(names_, name, &NamedGroup::name) != names_.end()) fail("Duplicate capture group name");
        names_.push_back({std::move(name), group});
    }

    NodePtr parseEscape(bool& repeatable) {
        if (at_ + 1 == text_.size()) fail("\\ at end of pattern");
        const auto letter = peek(1);
        if (letter == u'b' || letter == u'B') {
            at_ += 2;
            repeatable = false;
            return make(letter == u'b' ? Kind::wordEdge : Kind::notWordEdge);
        }
        if (auto ranges = classEscape(letter)) {
            at_ += 2;
            auto set = make(Kind::set);
            set->ranges = std::move(*ranges);
            return set;
        }
        if (letter == u'k' && hasNames_) return parseNamedReference();
        if (const auto group = takeReference()) {
            auto reference = make(Kind::backReference);
            reference->group = *group - 1;
            return reference;
        }
        return makeUnit(takeUnitEscape(false));
    }

    NodePtr parseNamedReference() {
        at_ += 2;
        auto name = take(u"<") ? takeName() : std::nullopt;
        if (!name) fail("Invalid named reference");
        auto reference = make(Kind::backReference);
        reference->name = std::move(*name);
        namedReferences_.push_back(reference.get());
        return reference;
    }

    // \N names a group only when the pattern has that many. Otherwise it is an octal or plain digit.
    std::optional<std::uint32_t> takeReference() {
        const auto start = at_;
        if (const auto digit = peek(1); digit < u'1' || digit > u'9') return {};
        ++at_;
        const auto group = takeNumber();
        if (group <= totalGroups_) return group;
        at_ = start;
        return {};
    }

    std::optional<char16_t> hexUnit(std::size_t start, std::size_t digits) const {
        unsigned value = 0;
        for (std::size_t index = 0; index < digits; ++index) {
            const auto digit = hexValue(peek(start + index));
            if (!digit) return {};
            value = value * 16 + *digit;
        }
        return static_cast<char16_t>(value);
    }

    char16_t takeOctal() {
        unsigned value = 0;
        for (int count = 0; count < 3 && value < 32 && isOctal(peek()); ++count, ++at_) value = value * 8 + (peek() - u'0');
        return static_cast<char16_t>(value);
    }

    char16_t takeUnitEscape(bool inClass) {
        ++at_;
        const auto letter = peek();
        if (isOctal(letter)) return takeOctal();
        if (letter == u'c') {
            const auto control = peek(1);
            if (!isLetter(control) && !(inClass && (isDigit(control) || control == u'_'))) return u'\\';
            at_ += 2;
            return static_cast<char16_t>(control & 0x1f);
        }
        ++at_;
        switch (letter) {
        case u'f': return u'\f';
        case u'n': return u'\n';
        case u'r': return u'\r';
        case u't': return u'\t';
        case u'v': return u'\v';
        case u'x':
        case u'u': {
            const std::size_t digits = letter == u'x' ? 2 : 4;
            if (const auto unit = hexUnit(0, digits)) {
                at_ += digits;
                return *unit;
            }
            return letter;
        }
        default: return letter;
        }
    }

    ClassAtom takeClassAtom() {
        if (peek() != u'\\') return {text_[at_++]};
        if (at_ + 1 == text_.size()) fail("\\ at end of pattern");
        if (auto ranges = classEscape(peek(1))) {
            at_ += 2;
            return {0, std::move(ranges)};
        }
        if (peek(1) == u'b') {
            at_ += 2;
            return {u'\b'};
        }
        return {takeUnitEscape(true)};
    }

    static void append(Node& set, const ClassAtom& atom) {
        if (atom.ranges) set.ranges.insert(set.ranges.end(), atom.ranges->begin(), atom.ranges->end());
        else set.ranges.emplace_back(atom.unit, atom.unit);
    }

    NodePtr parseClass() {
        ++at_;
        auto set = make(Kind::set);
        set->inverted = take(u"^");
        while (!atEnd() && peek() != u']') {
            const auto first = takeClassAtom();
            // A hyphen joins two units only when something other than the closing bracket follows it.
            if (peek() != u'-' || at_ + 1 >= text_.size() || peek(1) == u']') {
                append(*set, first);
                continue;
            }
            ++at_;
            const auto last = takeClassAtom();
            if (first.ranges || last.ranges) {
                append(*set, first);
                append(*set, {u'-'});
                append(*set, last);
            } else {
                if (first.unit > last.unit) fail("Range out of order in character class");
                set->ranges.emplace_back(first.unit, last.unit);
            }
        }
        if (!take(u"]")) fail("Unterminated character class");
        return set;
    }

    std::u16string_view text_;
    std::size_t at_ = 0;
    std::size_t depth_ = 0;
    std::uint32_t groups_ = 0;
    std::uint32_t totalGroups_ = 0;
    bool hasNames_ = false;
    std::vector<NamedGroup> names_;
    // The nodes stay where they are while their owners move.
    std::vector<Node*> namedReferences_;
};

}

Syntax parsePattern(std::u16string_view pattern) {
    if (pattern.size() > maxPatternUnits) fail("Regular expression too large");
    return Parser(pattern).parse();
}

}
