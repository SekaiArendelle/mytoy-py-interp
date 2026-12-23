#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mytoy {

struct Token {
    std::string kind, text;
    std::size_t line, column;
};

// Locations are one-based physical character columns; tabs expand only for indentation.
// String text retains prefixes, quotes, and escapes. Formatted strings are opaque tokens.
std::vector<Token> lex(std::string_view source);

} // namespace mytoy
