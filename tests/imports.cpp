#include "mytoy/imports.hpp"
#include "mytoy/parser.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
void check(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

void rejects(std::string_view source, bool inside_function = false) {
    auto tokens = mytoy::lex(source);
    std::size_t pos = 0;
    try {
        (void)mytoy::parse_import<mytoy::Node>(tokens, pos, inside_function);
    } catch (std::runtime_error const& error) {
        check(std::string_view(error.what()).find("line ") != std::string_view::npos,
              "import error must have location");
        return;
    }
    throw std::runtime_error("unexpected import acceptance: " + std::string(source));
}

void imports() {
    auto tokens = mytoy::lex("pass; lazy from ...pkg import (a as b, lazy,) ; pass");
    std::size_t pos = 2;
    auto node = mytoy::parse_import<mytoy::Node>(tokens, pos, false);
    check(node.kind == "lazy_from_import" && node.token.text == "lazy", "lazy root");
    check(node.children.size() == 3 && node.children[0].token.text == "...pkg",
          "relative module");
    check(node.children[1].kind == "alias" && node.children[1].token.text == "a" &&
          node.children[1].children[0].token.text == "b", "alias binding");
    check(node.children[2].token.text == "lazy" && node.depth == 3, "soft alias and depth");
    check(tokens[pos].text == ";", "parse leaves delimiter");

    for (auto source : {"import a.b as c, d", "from . import x", "from ... import x",
                        "from p import *", "from p import (x, y as z,)",
                        "lazy import a.b as lazy", "lazy from pkg import (a,)",
                        "from __future__ import annotations as a, division",
                        "from .__future__ import unknown", "import __debug__ as safe",
                        "from pkg import __debug__ as safe"}) {
        auto input = mytoy::lex(source);
        std::size_t start = 0;
        auto result = mytoy::parse_import<mytoy::Node>(input, start, false);
        check(!result.children.empty(), "valid import has children");
        check(input[start].kind == "newline" || input[start].kind == "eof", "import end");
    }
    for (auto source : {"import", "from", "from import x", "import .pkg", "import a,",
                        "import (a)", "from p import x,", "from p import ()",
                        "from p import (*)", "from p import x.y", "from p import x as a.b",
                        "import a as class", "import __debug__", "import a as __debug__",
                        "from p import __debug__", "from p import x as __debug__",
                        "import a trailing", "from p import x trailing",
                        "lazy import", "lazy from p import *", "lazy import a,",
                        "lazy from __future__ import annotations",
                        "from __future__ import made_up", "from __future__ import braces",
                        "from __future__ import *"})
        rejects(source);
    for (auto source : {"lazy import p", "lazy from p import x", "from p import *",
                        "from __future__ import annotations"})
        rejects(source, true);
}
} // namespace

int main() {
    try {
        imports();
        std::cout << "import tests passed\n";
        return EXIT_SUCCESS;
    } catch (std::exception const& error) {
        std::cerr << "import tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
