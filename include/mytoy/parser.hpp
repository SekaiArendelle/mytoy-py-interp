#pragma once

#include "lexer.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mytoy {

struct Node {
    std::string kind;
    Token token;
    std::vector<Node> children;
    // Cached by the parser so iterative syntax cannot build arbitrarily deep trees.
    std::size_t depth = 1;
};

[[nodiscard]] Node parse(std::string_view source);

} // namespace mytoy
