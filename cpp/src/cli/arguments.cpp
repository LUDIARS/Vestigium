// Domain: cli-and-support
#include "cli/arguments.hpp"

#include <limits>
#include <portus/text.hpp>

namespace vestigium::cli {

Arguments::Arguments(const std::vector<std::string>& words) {
    for (std::size_t index = 0; index < words.size(); ++index) {
        const std::string_view word = words[index];
        if (!word.starts_with('-') || word == "-") {
            positional_.emplace_back(word);
            continue;
        }
        const std::string name{word.substr(word.starts_with("--") ? 2 : 1)};
        const bool hasValue = index + 1 < words.size() && !words[index + 1].empty() && !words[index + 1].starts_with('-');
        flags_[name] = hasValue ? std::optional{words[++index]} : std::nullopt;
    }
}

std::optional<std::string> Arguments::text(std::string_view name) const {
    const auto flag = flags_.find(name);
    return flag == flags_.end() ? std::nullopt : flag->second;
}

double Arguments::number(std::string_view name, double fallback) const {
    const auto flag = flags_.find(name);
    if (flag == flags_.end()) return fallback;
    if (!flag->second) return 1;
    return portus::js_number(*flag->second).value_or(std::numeric_limits<double>::quiet_NaN());
}

}
