// Domain: cli-and-support
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace vestigium::cli {

// Run one command. words excludes the program name. Returns the exit status.
// tail runs until stop becomes true. Problems with files or a pattern throw std::exception.
int run(const std::vector<std::string>& words, const std::atomic<bool>& stop);

}
