#pragma once

#include "lexer.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mytoy {

struct ScopeInfo;

struct Node {
    std::string kind;
    Token token;
    std::vector<Node> children;
    // Cached by the parser so iterative syntax cannot build arbitrarily deep trees.
    std::size_t depth = 1;
    std::shared_ptr<ScopeInfo const> scope{}; // Static bindings on function definitions.
};

[[nodiscard]] Node parse(std::string_view source);

} // namespace mytoy
