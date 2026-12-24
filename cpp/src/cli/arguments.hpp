// Domain: cli-and-support
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vestigium::cli {

// Command line words in UTF-8. A flag without a value is stored as nothing.
class Arguments {
public:
    // A word after -name or --name is its value unless it is empty or starts with a hyphen.
    explicit Arguments(const std::vector<std::string>& words);

    const std::vector<std::string>& positional() const { return positional_; }
    bool has(std::string_view name) const { return flags_.contains(name); }
    // The text of a flag, or nothing when it is absent or has no value.
    std::optional<std::string> text(std::string_view name) const;
    // Number(value) in JavaScript: a flag without a value is 1, and text that is not a number is NaN.
    double number(std::string_view name, double fallback) const;

private:
    std::vector<std::string> positional_;
    std::map<std::string, std::optional<std::string>, std::less<>> flags_;
};

}
