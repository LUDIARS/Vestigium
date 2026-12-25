// Domain: ops-scripts
// Runs a fuzz entry over the files of a corpus directory, for compilers without libFuzzer.
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: " << argv[0] << " <corpus directory>\n";
        return 2;
    }
    std::filesystem::path current = "(empty input)";
    try {
        LLVMFuzzerTestOneInput(nullptr, 0);
        std::size_t count = 0;
        for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
            current = entry.path();
            std::ifstream file(current, std::ios::binary);
            const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            if (!file.is_open() || file.bad()) {
                std::cerr << "cannot read " << current << '\n';
                return 1;
            }
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the fuzz entry takes bytes (§C2.5)
            LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
            ++count;
        }
        // An empty corpus would pass without a check.
        if (count == 0) {
            std::cerr << "no input in " << argv[1] << '\n';
            return 1;
        }
        std::cout << count << " inputs\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << current << ": " << error.what() << '\n';
        return 1;
    }
}
