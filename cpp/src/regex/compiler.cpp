// Domain: cli-and-support
#include "regex/program.hpp"

#include "regex/fold.hpp"

#include <algorithm>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace vestigium::regex {
namespace {

using Kind = Node::Kind;
using Op = Program::Op;

// Each set takes 8 KiB.
constexpr std::size_t maxSets = 1024;

class Compiler {
public:
    explicit Compiler(const Syntax& syntax) { program_.registerCount = std::size_t{syntax.groups} * 2; }

    Program run(const Node& root) {
        emit(root, false);
        add(Op::match);
        const bool references = std::ranges::contains(program_.code, Op::backReference, &Program::Instruction::op);
        program_.startsWithAnyLoop = !references && root.kind == Kind::sequence && !root.children.empty()
            && isAnyLoop(*root.children.front());
        return std::move(program_);
    }

private:
    static bool isAnyLoop(const Node& node) {
        return node.kind == Kind::repeat && node.minimum == 0 && node.maximum == unlimited
            && node.children.front()->kind == Kind::any;
    }

    std::size_t position() const { return program_.code.size(); }

    std::size_t add(Op op, std::size_t value = 0, bool backward = false) {
        program_.code.push_back({op, backward, value, 0});
        return position() - 1;
    }

    void emit(const Node& node, bool backward) {
        switch (node.kind) {
        case Kind::sequence: emitSequence(node, backward); break;
        case Kind::alternatives: emitAlternatives(node, backward); break;
        case Kind::unit: add(Op::unit, fold(node.unit), backward); break;
        case Kind::any: add(Op::any, 0, backward); break;
        case Kind::set: emitSet(node, backward); break;
        case Kind::group:
            // The end is stored last, so a reference inside its own group finds the group unset.
            add(Op::save, std::size_t{node.group} * 2 + (backward ? 1 : 0));
            emit(*node.children.front(), backward);
            add(Op::save, std::size_t{node.group} * 2 + (backward ? 0 : 1));
            break;
        case Kind::look: emitLook(node); break;
        case Kind::repeat: emitRepeat(node, backward); break;
        case Kind::backReference: add(Op::backReference, std::size_t{node.group} * 2, backward); break;
        case Kind::textStart: add(Op::textStart); break;
        case Kind::textEnd: add(Op::textEnd); break;
        case Kind::wordEdge: add(Op::wordEdge); break;
        case Kind::notWordEdge: add(Op::notWordEdge); break;
        }
    }

    // A lookbehind matches from right to left.
    void emitSequence(const Node& node, bool backward) {
        if (backward) {
            for (const auto& child : node.children | std::views::reverse) emit(*child, backward);
        } else {
            for (const auto& child : node.children) emit(*child, backward);
        }
    }

    void emitAlternatives(const Node& node, bool backward) {
        std::vector<std::size_t> exits;
        for (std::size_t index = 0; index + 1 < node.children.size(); ++index) {
            const auto split = add(Op::split, position() + 1);
            emit(*node.children[index], backward);
            exits.push_back(add(Op::jump));
            program_.code[split].other = position();
        }
        emit(*node.children.back(), backward);
        for (const auto exit : exits) program_.code[exit].value = position();
    }

    void emitSet(const Node& node, bool backward) {
        if (program_.sets.size() == maxSets) throw std::runtime_error("Regular expression too large");
        auto& set = program_.sets.emplace_back();
        set.inverted = node.inverted;
        for (const auto& [first, last] : node.ranges) {
            for (unsigned unit = first; unit <= last; ++unit) set.folded.set(fold(static_cast<char16_t>(unit)));
        }
        add(Op::set, program_.sets.size() - 1, backward);
    }

    void emitLook(const Node& node) {
        const auto index = program_.looks.size();
        program_.looks.push_back({node.inverted, 0});
        add(Op::look, index);
        emit(*node.children.front(), node.behind);
        add(Op::match);
        program_.looks[index].next = position();
    }

    void emitRepeat(const Node& node, bool backward) {
        const auto index = program_.loops.size();
        program_.loops.push_back({node.minimum, node.maximum, node.greedy, program_.registerCount,
            std::size_t{node.firstGroup} * 2, std::size_t{node.lastGroup} * 2, 0});
        program_.registerCount += 2;
        add(Op::loopStart, index);
        const auto head = add(Op::loop, index);
        emit(*node.children.front(), backward);
        add(Op::loopEnd, index);
        add(Op::jump, head);
        program_.loops[index].exit = position();
    }

    Program program_;
};

}

Program compile(const Syntax& syntax) {
    return Compiler(syntax).run(*syntax.root);
}

}
