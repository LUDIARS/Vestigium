// Domain: cli-and-support
#include "cli/commands.hpp"

#include <csignal>
#include <filesystem>
#include <iostream>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

namespace {

std::atomic<bool> stopRequested = false;
static_assert(std::atomic<bool>::is_always_lock_free);

void requestStop(int) {
    stopRequested = true;
}

std::string text(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return {value.begin(), value.end()};
}

int runCommand(const std::vector<std::string>& words) {
    std::signal(SIGINT, requestStop);
    try {
        const auto status = vestigium::cli::run(words, stopRequested);
        std::cout << std::flush;
        return std::cout ? status : 1;
    } catch (const std::filesystem::filesystem_error& error) {
        // The message of the OS is in the ANSI code page on Windows, so report its number.
        std::cerr << "[vestigium] " << text(error.path1()) << ": system error " << error.code().value() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "[vestigium] " << error.what() << '\n';
    }
    return 1;
}

}

#ifdef _WIN32
namespace {

// Show UTF-8 on the console and put its code page back afterwards.
class Utf8Console {
public:
    Utf8Console() : previous_(GetConsoleOutputCP()) { SetConsoleOutputCP(CP_UTF8); }
    ~Utf8Console() { if (previous_ != 0) SetConsoleOutputCP(previous_); }
    Utf8Console(const Utf8Console&) = delete;
    Utf8Console& operator=(const Utf8Console&) = delete;

private:
    UINT previous_;
};

}

int wmain(int argc, wchar_t** argv) {
    const Utf8Console console;
    // Node writes LF. Text mode would turn it into CR LF.
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
    std::vector<std::string> words;
    for (int index = 1; index < argc; ++index) words.push_back(text(std::filesystem::path(argv[index])));
    return runCommand(words);
}
#else
int main(int argc, char** argv) {
    return runCommand({argv + (argc > 0 ? 1 : 0), argv + argc});
}
#endif
