// Domain: cli-and-support
#pragma once

namespace vestigium::regex {

// ECMAScript Canonicalize for the i flag without u: the upper case of one UTF-16 unit when that is also one unit.
char16_t fold(char16_t unit);

}
