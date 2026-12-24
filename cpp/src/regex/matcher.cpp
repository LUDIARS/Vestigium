// Domain: cli-and-support
#include "regex/program.hpp"

#include "regex/fold.hpp"

#include <stdexcept>
#include <utility>

namespace vestigium::regex {
namespace {

using Op = Program::Op;

constexpr std::size_t unset = static_cast<std::size_t>(-1);
constexpr std::uint64_t maxSteps = 100'000'000;
constexpr std::size_t maxStackEntries = 8'000'000;

// Backtracks on its own stack, so the length of the text never deepens the call stack.
class Matcher {
public:
    Matcher(const Program& program, std::u16string_view text)
        : program_(program), text_(text), registers_(program.registerCount, unset) {}

    bool search() {
        for (std::size_t start = 0; start <= text_.size(); ++start) {
            if (run(0, start)) return true;
            // A leading .* already tried every later start on this line.
            if (program_.startsWithAnyLoop) while (start < text_.size() && !isLineTerminator(text_[start])) ++start;
        }
        return false;
    }

private:
    struct Choice {
        std::size_t instruction;
        std::size_t position;
        std::size_t changes;
    };

    struct Change {
        std::size_t index;
        std::size_t previous;
    };

    void setRegister(std::size_t index, std::size_t value) {
        if (registers_[index] == value) return;
        checkStack();
        changes_.push_back({index, registers_[index]});
        registers_[index] = value;
    }

    void restore(std::size_t mark) {
        while (changes_.size() > mark) {
            registers_[changes_.back().index] = changes_.back().previous;
            changes_.pop_back();
        }
    }

    void pushChoice(std::size_t instruction) {
        checkStack();
        choices_.push_back({instruction, position_, changes_.size()});
    }

    void checkStack() const {
        if (choices_.size() + changes_.size() >= maxStackEntries) throw std::runtime_error("pattern needs too much memory");
    }

    // Move over one unit in the reading direction, or return false at the edge of the text.
    bool take(bool backward, char16_t& unit) {
        if (backward ? position_ == 0 : position_ == text_.size()) return false;
        unit = backward ? text_[--position_] : text_[position_++];
        return true;
    }

    bool atWordEdge() const {
        const bool before = position_ > 0 && isWordUnit(text_[position_ - 1]);
        const bool after = position_ < text_.size() && isWordUnit(text_[position_]);
        return before != after;
    }

    bool matchReference(std::size_t first, bool backward) {
        const auto begin = registers_[first];
        const auto end = registers_[first + 1];
        if (begin == unset || end == unset) return true;
        const auto length = end - begin;
        if (length > (backward ? position_ : text_.size() - position_)) return false;
        const auto start = backward ? position_ - length : position_;
        for (std::size_t index = 0; index < length; ++index) {
            if (fold(text_[begin + index]) != fold(text_[start + index])) return false;
        }
        position_ = backward ? start : start + length;
        steps_ += length;
        return true;
    }

    // Decide whether to run the loop body again. Leaves the next instruction in instruction_.
    void enterLoop(const Program::Loop& loop) {
        const auto count = registers_[loop.registers];
        const auto body = instruction_ + 1;
        if (count >= loop.maximum) {
            instruction_ = loop.exit;
            return;
        }
        if (count >= loop.minimum) {
            if (!loop.greedy) {
                // Leaving is tried first. resume() starts the next pass if that fails.
                pushChoice(instruction_ | lazyEntry);
                instruction_ = loop.exit;
                return;
            }
            pushChoice(loop.exit);
        }
        beginPass(loop);
        instruction_ = body;
    }

    void beginPass(const Program::Loop& loop) {
        setRegister(loop.registers, registers_[loop.registers] + 1);
        setRegister(loop.registers + 1, position_);
        for (auto index = loop.clearFirst; index < loop.clearLast; ++index) setRegister(index, unset);
    }

    bool look(const Program::Look& look) {
        const auto position = position_;
        const auto choices = choices_.size();
        const auto changes = changes_.size();
        const auto found = run(instruction_ + 1, position_);
        // A lookaround keeps its first match only. Its groups stay set when it succeeds.
        choices_.resize(choices);
        if (look.negative || !found) restore(changes);
        position_ = position;
        instruction_ = look.next;
        return found != look.negative;
    }

    // Execute one instruction. Return false when this path fails.
    bool step(const Program::Instruction& instruction) {
        char16_t unit = 0;
        switch (instruction.op) {
        case Op::match: return true;
        case Op::unit:
            if (!take(instruction.backward, unit) || fold(unit) != instruction.value) return false;
            break;
        case Op::any:
            if (!take(instruction.backward, unit) || isLineTerminator(unit)) return false;
            break;
        case Op::set: {
            const auto& set = program_.sets[instruction.value];
            if (!take(instruction.backward, unit) || set.folded.test(fold(unit)) == set.inverted) return false;
            break;
        }
        case Op::split:
            pushChoice(instruction.other);
            instruction_ = instruction.value;
            return true;
        case Op::jump: instruction_ = instruction.value; return true;
        case Op::save: setRegister(instruction.value, position_); break;
        case Op::loopStart: setRegister(program_.loops[instruction.value].registers, 0); break;
        case Op::loop: enterLoop(program_.loops[instruction.value]); return true;
        case Op::loopEnd: {
            const auto& loop = program_.loops[instruction.value];
            const bool optional = registers_[loop.registers] > loop.minimum;
            if (optional && registers_[loop.registers + 1] == position_) return false;
            break;
        }
        case Op::textStart: if (position_ != 0) return false; break;
        case Op::textEnd: if (position_ != text_.size()) return false; break;
        case Op::wordEdge: if (!atWordEdge()) return false; break;
        case Op::notWordEdge: if (atWordEdge()) return false; break;
        case Op::backReference: if (!matchReference(instruction.value, instruction.backward)) return false; break;
        case Op::look: return look(program_.looks[instruction.value]);
        }
        ++instruction_;
        return true;
    }

    // Run until a match instruction. The call depth is the nesting of lookarounds in the pattern.
    bool run(std::size_t instruction, std::size_t position) {
        const auto firstChoice = choices_.size();
        const auto firstChange = changes_.size();
        instruction_ = instruction;
        position_ = position;
        for (;;) {
            if (++steps_ > maxSteps) throw std::runtime_error("pattern needs too many steps for a log message");
            const auto& current = program_.code[instruction_];
            if (current.op == Op::match) return true;
            if (step(current)) continue;
            if (choices_.size() == firstChoice) {
                restore(firstChange);
                return false;
            }
            resume();
        }
    }

    void resume() {
        const auto choice = choices_.back();
        choices_.pop_back();
        restore(choice.changes);
        position_ = choice.position;
        instruction_ = choice.instruction & ~lazyEntry;
        if (choice.instruction & lazyEntry) {
            beginPass(program_.loops[program_.code[instruction_].value]);
            ++instruction_;
        }
    }

    // Marks a choice that enters the body of a lazy loop.
    static constexpr std::size_t lazyEntry = ~(static_cast<std::size_t>(-1) >> 1);

    const Program& program_;
    std::u16string_view text_;
    std::vector<std::size_t> registers_;
    std::vector<Choice> choices_;
    std::vector<Change> changes_;
    std::size_t instruction_ = 0;
    std::size_t position_ = 0;
    std::uint64_t steps_ = 0;
};

}

bool test(const Program& program, std::u16string_view text) {
    return Matcher(program, text).search();
}

}
